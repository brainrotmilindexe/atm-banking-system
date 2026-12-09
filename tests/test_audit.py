#!/usr/bin/env python3
"""Security and robustness audit for the ATM engine and the web bridge.

Covers input validation, PIN storage, file permissions, amount limits, session
handling, malformed history pages, corrupt data files, and HTTP errors.
"""
import ctypes
import hashlib
import json
import os
import re
import shutil
import socket
import stat
import struct
import subprocess
import sys
import time
import urllib.error
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.path.join(ROOT, "bin", "atm_api")
SEP = "\x1f"
DATA = os.path.join(ROOT, "build", "test-audit", "data")
CORRUPT = os.path.join(ROOT, "build", "test-audit", "corrupt")

passed = 0
failed = 0
log = []


def check(name, condition, detail=""):
    global passed, failed
    if condition:
        passed += 1
        log.append(f"  PASS  {name}")
    else:
        failed += 1
        log.append(f"  FAIL  {name}  {detail}")


class Engine:
    def __init__(self, data_dir):
        env = dict(os.environ, ATM_DATA_DIR=data_dir)
        self.proc = subprocess.Popen(
            [BIN], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.PIPE, env=env, text=True, bufsize=1,
        )

    def call(self, token, command, *args):
        for value in (token, command) + args:
            assert SEP not in value
        self.proc.stdin.write(SEP.join((token, command) + tuple(args)) + "\n")
        self.proc.stdin.flush()
        raw = self.proc.stdout.readline()
        if not raw:
            raise RuntimeError("engine stopped: " + self.proc.stderr.read())
        return json.loads(raw)

    def close(self):
        try:
            self.proc.stdin.close()
            self.proc.wait(timeout=10)
        except Exception:
            self.proc.kill()


def boot_ok(data_dir):
    env = dict(os.environ, ATM_DATA_DIR=data_dir)
    proc = subprocess.run([BIN], input=SEP + "PING\n", capture_output=True,
                          text=True, env=env, timeout=10)
    return proc.returncode, proc.stdout, proc.stderr


def register(eng, name, mobile, email, pin, address="12 Audit Lane, Pune"):
    return eng.call("", "REGISTER", name, "1990-04-12", mobile, email, address, pin)


class AccountRec(ctypes.Structure):
    _fields_ = [
        ("account_number", ctypes.c_char * 16),
        ("customer_id", ctypes.c_char * 16),
        ("card_number", ctypes.c_char * 24),
        ("pin_salt", ctypes.c_char * 17),
        ("pin_hash", ctypes.c_char * 65),
        ("balance_paise", ctypes.c_int64),
        ("status", ctypes.c_int),
        ("failed_attempts", ctypes.c_int),
        ("locked_until", ctypes.c_longlong),
        ("withdrawn_today_paise", ctypes.c_int64),
        ("last_withdraw_date", ctypes.c_char * 12),
        ("opened_at", ctypes.c_char * 20),
        ("last_txn_at", ctypes.c_char * 20),
    ]


def account_records(path):
    raw = open(path, "rb").read()
    count = struct.unpack_from("<I", raw, 12)[0]
    size = ctypes.sizeof(AccountRec)
    if 24 + count * size != len(raw):
        return None
    return [AccountRec.from_buffer_copy(raw[24 + i * size: 24 + (i + 1) * size])
            for i in range(count)]


def http_get(url):
    try:
        with urllib.request.urlopen(url, timeout=5) as res:
            return res.status, dict(res.headers), res.read()
    except urllib.error.HTTPError as e:
        return e.code, dict(e.headers), e.read()


def http_post(url, body):
    req = urllib.request.Request(url, data=body, headers={"Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(req, timeout=5) as res:
            return res.status, dict(res.headers), res.read()
    except urllib.error.HTTPError as e:
        return e.code, dict(e.headers), e.read()


def main():
    global passed, failed
    shutil.rmtree(os.path.join(ROOT, "build", "test-audit"), ignore_errors=True)
    os.makedirs(DATA, exist_ok=True)
    eng = Engine(DATA)

    # --- Registration validation -----------------------------------------
    bad = [
        ("weak PIN rejected", "Weak Pin", "9811111111", "weak@example.com", "1111", "12 Audit Lane, Pune", "repeat"),
        ("short PIN rejected", "Short Pin", "9822222222", "short@example.com", "123", "12 Audit Lane, Pune", "4 digits"),
        ("markup in name rejected", "<script>", "9833333333", "x@example.com", "4821", "12 Audit Lane, Pune", "letters"),
        ("name without letters rejected", "...", "9833333334", "dots@example.com", "4821", "12 Audit Lane, Pune", "full name"),
        ("short address rejected", "Address Short", "9844444444", "addr@example.com", "4821", "Short", "at least 10"),
        ("future birth date rejected", "Future Born", "9855555555", "future@example.com", "4821", "12 Audit Lane, Pune", None),
        ("bad mobile rejected", "Bad Mobile", "1234567890", "mobile@example.com", "4821", "12 Audit Lane, Pune", "mobile"),
        ("control character in address rejected", "Ctrl Addr", "9866666666", "ctrl@example.com", "4821",
         "12 Audit\tLane, Pune", "unsupported"),
        ("over-long address rejected", "Long Addr", "9877777777", "long@example.com", "4821",
         "9 " + "Long Street " * 14, "too long"),
    ]
    for label, name, mobile, email, pin, addr, expect in bad:
        r = eng.call("", "REGISTER", name, "2999-01-01" if label.startswith("future") else "1990-04-12",
                     mobile, email, addr, pin)
        ok = r.get("ok") is False
        if ok and expect:
            ok = expect.lower() in r.get("error", "").lower()
        check(label if expect else "future birth date rejected", ok, r)

    r = register(eng, "Control Address", "9888888888", "ctrl2@example.com", "4821", "12 Audit Lane, Pune")
    check("valid registration succeeds", r.get("ok") is True, r)

    dup_mobile = register(eng, "Dup Mobile", "9888888888", "dup2@example.com", "4821")
    check("duplicate mobile is rejected", dup_mobile.get("ok") is False, dup_mobile)
    dup_email = register(eng, "Dup Email", "9899999999", "ctrl2@example.com", "4821")
    check("duplicate email is rejected", dup_email.get("ok") is False, dup_email)

    a = register(eng, "Audit One", "9700000001", "audit1@example.com", "4821")
    token = a["token"]
    acc_a = a["customer"]["account"]
    check("account is 12 digits", bool(re.fullmatch(r"\d{12}", acc_a)), acc_a)
    check("card is 16 digits", bool(re.fullmatch(r"\d{16}", a["customer"]["card"])), a["customer"]["card"])
    check("fresh balance is Rs 2,500", a["account"]["balance_paise"] == 250000, a["account"])
    check("PIN is not echoed in the response", "4821" not in json.dumps(a))

    b = register(eng, "Audit Two", "9700000002", "audit2@example.com", "7391")
    token_b = b["token"]
    acc_b = b["customer"]["account"]

    # --- Stored PIN material ----------------------------------------------
    recs = account_records(os.path.join(DATA, "accounts.dat"))
    if recs is None:
        failed += 1
        log.append("  FAIL  account record layout could not be parsed")
    else:
        salts, hashes = [], []
        for rec in recs:
            salt = rec.pin_salt.rstrip(b"\0").decode()
            digest = rec.pin_hash.rstrip(b"\0").decode()
            salts.append(salt)
            hashes.append(digest)
            check("salt is 16 hex characters", bool(re.fullmatch(r"[0-9a-f]{16}", salt)), salt)
            check("PIN digest is 64 hex characters", bool(re.fullmatch(r"[0-9a-f]{64}", digest)), digest)
        check("every account has a different salt", len(set(salts)) == len(salts), salts)
        pins_by_acc = {acc_a: "4821", acc_b: "7391"}
        for rec in recs:
            acc = rec.account_number.rstrip(b"\0").decode()
            if acc not in pins_by_acc:
                continue
            salt = rec.pin_salt.rstrip(b"\0").decode()
            digest = rec.pin_hash.rstrip(b"\0").decode()
            expect = hashlib.pbkdf2_hmac("sha256", pins_by_acc[acc].encode(),
                                         bytes.fromhex(salt), 4096).hex()
            check("stored digest matches PBKDF2", expect == digest, acc)
        check("no plaintext PIN in the accounts file",
              all(p.encode() not in open(os.path.join(DATA, "accounts.dat"), "rb").read()
                  for p in ("4821", "7391")))

    mode = stat.S_IMODE(os.stat(os.path.join(DATA, "accounts.dat")).st_mode)
    check("accounts file is private (0600)", mode == 0o600, oct(mode))
    mode = stat.S_IMODE(os.stat(DATA).st_mode)
    check("data directory is private (0700)", mode == 0o700, oct(mode))

    # --- Amount parsing and limits ---------------------------------------
    cases = [
        ("zero amount rejected", "0", "greater than zero"),
        ("negative amount rejected", "-100", "negative"),
        ("text amount rejected", "abc", "valid numeric"),
        ("three decimals rejected", "12.345", "2 decimal"),
        ("huge amount rejected", "999999999999999", "too large"),
        ("deposit over limit rejected", "500000.01", "limit"),
    ]
    for label, amount, expect in cases:
        r = eng.call(token, "DEPOSIT", amount)
        check(label, r.get("ok") is False and expect in r.get("error", "").lower(), r)

    r = eng.call(token, "DEPOSIT", "0.01")
    check("one paise deposit is accepted", r.get("ok") is True, r)
    r = eng.call(token, "WITHDRAW", "150")
    check("non-multiple withdrawal rejected", r.get("ok") is False and "multiple" in r.get("error", "").lower(), r)
    r = eng.call(token, "WITHDRAW", "50")
    check("below-minimum withdrawal rejected", r.get("ok") is False, r)

    # --- Sessions ---------------------------------------------------------
    check("missing token is rejected", eng.call("", "BALANCE").get("ok") is False)
    check("unknown token is rejected", eng.call("f" * 32, "BALANCE").get("ok") is False)
    tmp = eng.call("", "LOGIN", acc_a, "4821")
    check("second login succeeds", tmp.get("ok") is True, tmp)
    eng.call(tmp["token"], "LOGOUT")
    check("logout invalidates the token", eng.call(tmp["token"], "BALANCE").get("ok") is False)

    # --- History paging edge cases ---------------------------------------
    huge = eng.call(token, "HISTORY", "0", "", "", "", "", "2147483647")
    check("huge page does not crash", huge.get("ok") is True, huge)
    check("huge page is clamped", huge.get("page") == 100000, huge)
    check("huge page returns no rows", huge.get("transactions") == [], huge)
    neg = eng.call(token, "HISTORY", "0", "", "", "", "", "-9")
    check("negative page is treated as page 1", neg.get("page") == 1, neg)
    odd = eng.call(token, "HISTORY", "99", "", "", "", "", "1")
    check("unknown filter type falls back to all", odd.get("ok") is True and odd.get("total") >= 1, odd)

    # --- Transfer safeguards and ledger -----------------------------------
    before_a = eng.call(token, "BALANCE")["balance_paise"]
    before_b = eng.call(token_b, "BALANCE")["balance_paise"]
    self_transfer = eng.call(token, "TRANSFER", acc_a, "100")
    check("transfer to self is rejected", self_transfer.get("ok") is False, self_transfer)
    unknown = eng.call(token, "TRANSFER", "509999999999", "100")
    check("transfer to unknown account is rejected", unknown.get("ok") is False, unknown)
    too_much = eng.call(token, "TRANSFER", acc_b, "999999")
    check("transfer above balance is rejected", too_much.get("ok") is False, too_much)
    check("failed transfers do not change balances",
          eng.call(token, "BALANCE")["balance_paise"] == before_a and
          eng.call(token_b, "BALANCE")["balance_paise"] == before_b)

    moved = eng.call(token, "TRANSFER", acc_b, "500")
    check("valid transfer succeeds", moved.get("ok") is True, moved)
    check("sender is debited exactly 500",
          eng.call(token, "BALANCE")["balance_paise"] == before_a - 50000)
    check("receiver is credited exactly 500",
          eng.call(token_b, "BALANCE")["balance_paise"] == before_b + 50000)
    ref = moved["receipt"]["reference"]
    out_rows = [t for t in eng.call(token, "MINI")["transactions"] if t["reference"] == ref]
    in_rows = [t for t in eng.call(token_b, "MINI")["transactions"] if t["reference"] == ref]
    check("both sides share one transfer reference", len(out_rows) == 1 and len(in_rows) == 1,
          [out_rows, in_rows])

    # JSON escaping: a quote in the email must round-trip.
    q = register(eng, "Quote Mail", "9700000003", 'a"b@example.com', "4821")
    check("quotes in stored text do not break JSON",
          q.get("ok") is True and q["customer"]["email"] == 'a"b@example.com', q)

    eng.close()

    # --- Corrupt data files ----------------------------------------------
    os.makedirs(CORRUPT, exist_ok=True)
    eng = Engine(CORRUPT)
    c = register(eng, "Corrupt Test", "9700000004", "corrupt@example.com", "4821")
    acc_c = c["customer"]["account"]
    eng.close()

    cust = os.path.join(CORRUPT, "customers.dat")
    shutil.copyfile(cust, cust + ".bak")
    with open(cust, "wb") as fh:
        fh.write(b"not a database")
    rc, out, err = boot_ok(CORRUPT)
    check("corrupt primary is restored from backup", rc == 0 and '"ok":true' in out, err)
    eng = Engine(CORRUPT)
    check("login works after backup restore", eng.call("", "LOGIN", acc_c, "4821").get("ok") is True)
    eng.close()

    os.remove(cust + ".bak")
    with open(cust, "wb") as fh:
        fh.write(b"still not a database")
    rc, out, err = boot_ok(CORRUPT)
    check("corrupt file without backup stops the engine",
          rc != 0 and "corrupted" in err.lower(), (rc, err))

    # --- HTTP bridge ------------------------------------------------------
    port = free_port()
    http_data = os.path.join(ROOT, "build", "test-audit", "http-data")
    server = subprocess.Popen(
        [sys.executable, os.path.join(ROOT, "server", "server.py")],
        env=dict(os.environ, PORT=str(port), ATM_DATA_DIR=http_data),
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
    )
    base = f"http://127.0.0.1:{port}"
    try:
        for _ in range(100):
            try:
                status, _, _ = http_get(base + "/api/health")
                if status == 200:
                    break
            except Exception:
                time.sleep(0.1)
        status, headers, body = http_get(base + "/api/health")
        check("health endpoint answers", status == 200 and json.loads(body)["ok"] is True)
        check("security headers are present",
              headers.get("X-Content-Type-Options") == "nosniff" and
              headers.get("X-Frame-Options") == "DENY", headers)
        status, _, body = http_post(base + "/api", b"{bad json")
        check("invalid JSON body is rejected", status == 400, (status, body))
        status, _, body = http_post(base + "/api", b"x" * 70000)
        check("oversized body is rejected", status == 400, status)
        status, _, body = http_post(base + "/api", json.dumps(
            {"token": "", "command": "NOPE", "args": []}).encode())
        check("unknown command is reported", status == 200 and json.loads(body)["ok"] is False, body)
        status, _, body = http_post(base + "/api", json.dumps(
            {"token": "", "command": "PING", "args": ["a" + SEP + "b"]}).encode())
        check("separator character is rejected", status == 400, status)

        for path in ("/../server/server.py", "/%2e%2e/server/server.py", "/../data/customers.dat"):
            status, _, body = http_get(base + path)
            check(f"path traversal blocked: {path}", status == 404 and b"import" not in body, status)
    finally:
        server.terminate()
        try:
            server.wait(timeout=10)
        except subprocess.TimeoutExpired:
            server.kill()

    print("\n".join(log))
    print(f"\n{passed} passed, {failed} failed")
    return 1 if failed else 0


def free_port():
    sock = socket.socket()
    sock.bind(("127.0.0.1", 0))
    port = sock.getsockname()[1]
    sock.close()
    return port


if __name__ == "__main__":
    sys.exit(main())
