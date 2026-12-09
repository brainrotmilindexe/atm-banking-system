#!/usr/bin/env python3
"""Automated tests for the C banking engine (bin/atm_api).

Each request is a 0x1F separated line; each response is one JSON object.
The harness starts a fresh data directory, then restarts the engine to prove
that records persist on disk.
"""
import json
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.path.join(ROOT, "bin", "atm_api")
SEP = "\x1f"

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
        env = dict(os.environ)
        env["ATM_DATA_DIR"] = data_dir
        self.proc = subprocess.Popen(
            [BIN], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.PIPE, env=env, text=True, bufsize=1,
        )

    def call(self, token, command, *args):
        for value in (token, command) + args:
            assert SEP not in value, "field contains separator"
        line = SEP.join((token, command) + tuple(args)) + "\n"
        self.proc.stdin.write(line)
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


def rupees(paise):
    return f"Rs {paise / 100:,.2f}"


def main():
    data = os.path.join(ROOT, "build", "test-data")
    shutil.rmtree(data, ignore_errors=True)
    os.makedirs(data, exist_ok=True)

    eng = Engine(data)
    ping = eng.call("", "PING")
    check("engine responds to PING", ping.get("ok") is True, ping)

    # --- Registration -----------------------------------------------------
    a = eng.call("", "REGISTER", "Asha Rao", "1990-04-12", "9876543210",
                 "asha@example.com", "12 Lake Road, Pune", "4821")
    check("register customer A", a.get("ok") is True, a)
    if not a.get("ok"):
        print("\n".join(log))
        print(json.dumps(a, indent=2))
        return 1
    acc_a = a["customer"]["account"]
    token_a = a["token"]
    check("initial balance is 2500 paise 250000", a["account"]["balance_paise"] == 250000,
          a["account"]["balance_paise"])
    check("account number has 12 digits", len(acc_a) == 12 and acc_a.isdigit(), acc_a)
    check("card number has 16 digits", len(a["customer"]["card"]) == 16, a["customer"]["card"])
    check("response does not contain the PIN", "4821" not in json.dumps(a))

    b = eng.call("", "REGISTER", "Rohan Mehta", "1985-11-30", "9123456780",
                 "rohan@example.com", "44 Hill View, Mumbai", "7391")
    check("register customer B", b.get("ok") is True, b)
    acc_b = b["customer"]["account"]
    token_b = b["token"]

    dup = eng.call("", "REGISTER", "Asha Copy", "1991-01-01", "9876543210",
                   "copy@example.com", "Somewhere 1", "5511")
    check("duplicate mobile is rejected", dup.get("ok") is False, dup)
    badpin = eng.call("", "REGISTER", "Weak Pin", "1992-02-02", "9000000001",
                      "weak@example.com", "Somewhere 2", "1111")
    check("repeated-digit PIN is rejected", badpin.get("ok") is False, badpin)
    badmail = eng.call("", "REGISTER", "Bad Mail", "1992-02-02", "9000000002",
                       "not-an-email", "Somewhere 3", "2468")
    check("invalid email is rejected", badmail.get("ok") is False, badmail)

    # --- Authentication ---------------------------------------------------
    wrong = eng.call("", "LOGIN", acc_a, "0000")
    check("wrong PIN is rejected", wrong.get("ok") is False, wrong)
    login = eng.call("", "LOGIN", acc_a, "4821")
    check("correct PIN authenticates", login.get("ok") is True, login)
    token_a = login["token"]

    bal = eng.call(token_a, "BALANCE")
    check("balance enquiry returns 2500", bal.get("balance_paise") == 250000, bal)
    check("balance masks the account", "XXXX" in bal.get("account_masked", ""), bal)

    # --- Withdrawal -------------------------------------------------------
    w = eng.call(token_a, "WITHDRAW", "500")
    check("withdraw 500 succeeds", w.get("ok") is True, w)
    check("balance after withdrawal is 2000", w.get("account", {}).get("balance_paise") == 200000, w)
    check("receipt has a transaction id", bool(w.get("receipt", {}).get("id")), w)
    check("receipt amount is 500", w.get("receipt", {}).get("amount_paise") == 50000, w)

    denom = eng.call(token_a, "WITHDRAW", "150")
    check("non-multiple of 100 is rejected", denom.get("ok") is False, denom)
    small = eng.call(token_a, "WITHDRAW", "50")
    check("below minimum is rejected", small.get("ok") is False, small)
    over = eng.call(token_a, "WITHDRAW", "999999")
    check("insufficient balance is rejected", over.get("ok") is False, over)

    # --- Deposit ----------------------------------------------------------
    d = eng.call(token_a, "DEPOSIT", "1000")
    check("deposit 1000 succeeds", d.get("ok") is True, d)
    check("balance after deposit is 3000", d.get("account", {}).get("balance_paise") == 300000, d)
    neg = eng.call(token_a, "DEPOSIT", "-500")
    check("negative deposit is rejected", neg.get("ok") is False, neg)
    zero = eng.call(token_a, "DEPOSIT", "0")
    check("zero deposit is rejected", zero.get("ok") is False, zero)

    # --- Transfer ---------------------------------------------------------
    lookup = eng.call(token_a, "LOOKUP", acc_b)
    check("recipient lookup shows the name", lookup.get("name") == "Rohan Mehta", lookup)
    missing = eng.call(token_a, "LOOKUP", "509999999999")
    check("unknown recipient is rejected", missing.get("ok") is False, missing)
    samerec = eng.call(token_a, "TRANSFER", acc_a, "100")
    check("transfer to self is rejected", samerec.get("ok") is False, samerec)
    too_much = eng.call(token_a, "TRANSFER", acc_b, "999999")
    check("transfer above balance is rejected", too_much.get("ok") is False, too_much)
    tr = eng.call(token_a, "TRANSFER", acc_b, "500")
    check("transfer 500 succeeds", tr.get("ok") is True, tr)
    check("sender balance after transfer is 2500", tr.get("account", {}).get("balance_paise") == 250000, tr)

    bal_b = eng.call(token_b, "BALANCE")
    check("recipient balance after transfer is 3000", bal_b.get("balance_paise") == 300000, bal_b)

    # --- Daily withdrawal limit ------------------------------------------
    c = eng.call("", "REGISTER", "Kiran Shah", "1995-07-07", "9333333333",
                 "kiran@example.com", "7 Green Lane, Surat", "9182")
    token_c = c["token"]
    acc_c = c["customer"]["account"]
    eng.call(token_c, "DEPOSIT", "30000")
    first = eng.call(token_c, "WITHDRAW", "25000")
    check("withdraw up to the daily limit works", first.get("ok") is True, first)
    second = eng.call(token_c, "WITHDRAW", "100")
    check("withdrawal above the daily limit is rejected", second.get("ok") is False, second)
    bal_c = eng.call(token_c, "BALANCE")
    check("limit test balance is 7500", bal_c.get("balance_paise") == 750000, bal_c)

    # --- Change PIN -------------------------------------------------------
    cp = eng.call(token_b, "CHANGE_PIN", "7391", "2648", "2648")
    check("PIN change succeeds", cp.get("ok") is True, cp)
    same = eng.call(token_b, "CHANGE_PIN", "2648", "2648", "2648")
    check("new PIN equal to old PIN is rejected", same.get("ok") is False, same)
    mismatch = eng.call(token_b, "CHANGE_PIN", "2648", "9753", "1111")
    check("PIN confirmation mismatch is rejected", mismatch.get("ok") is False, mismatch)
    wrong_old = eng.call(token_b, "CHANGE_PIN", "7391", "9753", "9753")
    check("old PIN is rejected after change", wrong_old.get("ok") is False, wrong_old)
    old_login = eng.call("", "LOGIN", acc_b, "7391")
    check("old PIN cannot log in", old_login.get("ok") is False, old_login)
    new_login = eng.call("", "LOGIN", acc_b, "2648")
    check("new PIN logs in", new_login.get("ok") is True, new_login)
    token_b = new_login["token"]

    # --- History and mini statement --------------------------------------
    hist = eng.call(token_a, "HISTORY", "0", "", "", "", "", "1")
    check("history returns records", hist.get("ok") is True and hist.get("total", 0) >= 3, hist)
    check("history is paginated", hist.get("page_size") == 8, hist)
    deposits_only = eng.call(token_a, "HISTORY", "2", "", "", "", "", "1")
    types = {t["type_code"] for t in deposits_only.get("transactions", [])}
    check("history filters by type", types == {2}, deposits_only)

    mini = eng.call(token_a, "MINI")
    check("mini statement returns 10 or fewer", 0 < len(mini.get("transactions", [])) <= 10, mini)

    empty = eng.call("", "REGISTER", "No Txn", "1990-01-01", "9444444444",
                     "notxn@example.com", "8 Quiet Street, Kochi", "8264")
    empty_mini = eng.call(empty["token"], "MINI")
    check("empty transaction history is handled", empty_mini.get("ok") is True and
          empty_mini.get("transactions") == [], empty_mini)

    # --- Data storage -----------------------------------------------------
    with open(os.path.join(data, "accounts.dat"), "rb") as fh:
        accounts_raw = fh.read()
    with open(os.path.join(data, "customers.dat"), "rb") as fh:
        customers_raw = fh.read()
    check("PIN is not stored in plaintext", b"4821" not in accounts_raw and
          b"4821" not in customers_raw)
    check("accounts file has a header and records", len(accounts_raw) > 100)

    before = eng.call(token_a, "BALANCE")
    eng.close()

    # --- Persistence across restart --------------------------------------
    eng = Engine(data)
    login2 = eng.call("", "LOGIN", acc_a, "4821")
    check("login works after restart", login2.get("ok") is True, login2)
    token_a = login2["token"]
    after = eng.call(token_a, "BALANCE")
    check("balance persists after restart",
          after.get("balance_paise") == before.get("balance_paise"), after)
    check("account number persists after restart",
          after.get("account") == acc_a, after)
    hist2 = eng.call(token_a, "HISTORY", "0", "", "", "", "", "1")
    check("history persists after restart", hist2.get("total", 0) >= 3, hist2)

    # --- Missing data file ------------------------------------------------
    eng.close()
    os.remove(os.path.join(data, "transactions.dat"))
    eng = Engine(data)
    check("engine starts when a data file is missing", eng.call("", "PING").get("ok") is True)
    restored = eng.call(token_a if False else "", "LOGIN", acc_a, "4821")
    check("accounts still load after ledger file is recreated",
          restored.get("ok") is True, restored)

    # --- Failed-attempt lock ---------------------------------------------
    eng.close()
    os.remove(os.path.join(data, "transactions.dat"))
    eng = Engine(data)
    for _ in range(3):
        eng.call("", "LOGIN", acc_a, "0000")
    locked = eng.call("", "LOGIN", acc_a, "4821")
    check("three failed attempts lock the account", locked.get("ok") is False, locked)
    eng.close()

    print("\n".join(log))
    print(f"\n{passed} passed, {failed} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
