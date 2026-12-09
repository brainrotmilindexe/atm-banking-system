#!/usr/bin/env python3
"""Print test: generate every receipt and the statement PDFs in a real browser.

The test starts the website on a fresh data directory, creates a customer with
ten transactions, signs in, then prints the welcome slip, a deposit receipt, a
transfer receipt, a withdrawal receipt and the mini statement. Each PDF must
have exactly one page.

Needs Playwright:
    pip install playwright
    python3 -m playwright install chromium

Run:
    python3 tests/test_print.py
"""
import json
import os
import re
import shutil
import socket
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "build" / "test-print"
BASE = ""
TOKEN = ""
RECIPIENT = ""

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


def free_port():
    sock = socket.socket()
    sock.bind(("127.0.0.1", 0))
    port = sock.getsockname()[1]
    sock.close()
    return port


def api(port, command, args=(), token=""):
    body = json.dumps({"token": token, "command": command, "args": list(args)}).encode()
    req = urllib.request.Request(
        f"http://127.0.0.1:{port}/api", data=body,
        headers={"Content-Type": "application/json"},
    )
    with urllib.request.urlopen(req, timeout=10) as res:
        return json.load(res)


def wait_for_server(port):
    for _ in range(100):
        try:
            with urllib.request.urlopen(f"http://127.0.0.1:{port}/api/health", timeout=1) as res:
                if json.load(res).get("ok"):
                    return True
        except Exception:
            pass
        time.sleep(0.1)
    return False


def pdf_pages(path):
    """Count page objects in a Chromium PDF."""
    data = path.read_bytes()
    check(path.name + " was written", len(data) > 1000, f"{len(data)} bytes")
    return len(re.findall(rb"/Type\s*/Page\b(?!s)", data))


def open_page(browser, signed_in=True):
    context = browser.new_context(viewport={"width": 1280, "height": 900})
    page = context.new_page()
    page.goto(BASE, wait_until="domcontentloaded")
    if signed_in:
        page.evaluate("t => localStorage.setItem('atm.token', t)", TOKEN)
        page.goto(BASE + "#/dashboard", wait_until="domcontentloaded")
        page.reload(wait_until="domcontentloaded")
        page.wait_for_selector(".balance-panel", timeout=20000)
    return context, page


def print_receipt(page, filename):
    """Print the open receipt and return the text that goes to paper."""
    page.evaluate("window.print = () => {}")
    page.click("[data-print]")
    page.wait_for_selector("#print-area .receipt", state="attached", timeout=10000)
    text = page.text_content("#print-area .receipt")
    page.pdf(path=str(OUT / filename), format="A4", print_background=True)
    return text


def receipt_check(label, text, filename, must):
    check(f"{label} receipt is only the receipt", "Dashboard" not in text and "Sign out" not in text)
    check(f"{label} receipt has the expected fields",
          all(part in text for part in must), [part for part in must if part not in text])
    check(f"{label} receipt PDF is one page", pdf_pages(OUT / filename) == 1)


def run_welcome(browser):
    import random
    context, page = open_page(browser, signed_in=False)
    try:
        phone = "98" + str(random.randint(10000000, 99999999))
        page.goto(BASE + "#/register", wait_until="domcontentloaded")
        page.fill("#reg-name", "Welcome Print")
        page.fill("#reg-dob", "1992-03-04")
        page.fill("#reg-mobile", phone)
        page.fill("#reg-email", f"welcome{phone[-4:]}@example.com")
        page.fill("#reg-address", "4 Print Lane, Pune")
        page.fill("#reg-pin", "7391")
        page.fill("#reg-pin2", "7391")
        page.click("#reg-submit")
        page.wait_for_selector(".receipt", timeout=15000)
        page.wait_for_timeout(300)
        text = print_receipt(page, "receipt-welcome.pdf")
        receipt_check("Welcome", text, "receipt-welcome.pdf",
                      ["Account welcome slip", "Customer ID", "Account number", "Debit card", "Opening balance"])
        check("Welcome receipt never shows the PIN", "7391" not in text)
    finally:
        context.close()


def run_deposit(browser):
    context, page = open_page(browser)
    try:
        page.evaluate("location.hash = '#/deposit'")
        page.wait_for_selector("#dp-amount", timeout=10000)
        page.fill("#dp-amount", "100")
        page.click("#dp-review-btn")
        page.click("#dp-confirm")
        page.wait_for_selector(".receipt", timeout=10000)
        page.wait_for_timeout(300)
        text = print_receipt(page, "receipt-deposit.pdf")
        receipt_check("Deposit", text, "receipt-deposit.pdf",
                      ["Cash Deposit", "Transaction ID", "Balance after", "100.00"])
    finally:
        context.close()


def run_transfer(browser):
    context, page = open_page(browser)
    try:
        page.evaluate("location.hash = '#/transfer'")
        page.wait_for_selector("#tr-account", timeout=10000)
        page.fill("#tr-account", RECIPIENT)
        page.click("#tr-verify")
        page.wait_for_selector("#tr-card.show", timeout=10000)
        page.fill("#tr-amount", "100")
        page.click("#tr-review-btn")
        page.click("#tr-confirm")
        page.wait_for_selector(".receipt", timeout=10000)
        page.wait_for_timeout(300)
        text = print_receipt(page, "receipt-transfer.pdf")
        receipt_check("Transfer", text, "receipt-transfer.pdf",
                      ["Transfer Out", "Related account", "Meera Print", "Balance after"])
    finally:
        context.close()


def run_withdraw(browser):
    context, page = open_page(browser)
    try:
        page.evaluate("location.hash = '#/withdraw'")
        page.wait_for_selector("#wd-amount", timeout=10000)
        page.fill("#wd-amount", "100")
        page.click("#wd-review-btn")
        page.click("#wd-confirm")
        page.wait_for_selector(".receipt", timeout=10000)
        page.wait_for_timeout(300)
        text = print_receipt(page, "receipt-withdraw.pdf")
        receipt_check("Withdrawal", text, "receipt-withdraw.pdf",
                      ["Cash Withdrawal", "Transaction ID", "Balance after", "100.00"])
    finally:
        context.close()


def run_statement(browser):
    context, page = open_page(browser)
    try:
        page.evaluate("location.hash = '#/mini'")
        page.wait_for_selector("#mini-statement", timeout=10000)
        page.evaluate("window.print = () => {}")
        page.click("#mini-print")
        page.wait_for_selector("#print-area .statement", state="attached", timeout=10000)
        text = page.text_content("#print-area .statement")
        rows = page.eval_on_selector_all("#print-area .statement tbody tr", "els => els.length")
        check("statement shows ten transactions", rows == 10, f"{rows} rows")
        check("statement shows the customer name", "Print Test" in text)
        check("statement shows the closing balance", "Closing balance" in text)
        check("app navigation is not in the print area", "Mini statement." not in text)
        page.pdf(path=str(OUT / "statement.pdf"), format="A4", print_background=True)
        check("statement PDF is one page", pdf_pages(OUT / "statement.pdf") == 1)
    finally:
        context.close()


def main():
    global BASE, TOKEN, RECIPIENT
    try:
        import playwright  # noqa: F401
        from playwright.sync_api import sync_playwright
    except ImportError:
        print("SKIP: Playwright is not installed.")
        print("  pip install playwright")
        print("  python3 -m playwright install chromium")
        return 0

    if not (ROOT / "bin" / "atm_api").exists():
        print("Build the engine first: make")
        return 1

    shutil.rmtree(OUT, ignore_errors=True)
    OUT.mkdir(parents=True)
    port = free_port()
    env = dict(os.environ, PORT=str(port), ATM_DATA_DIR=str(OUT / "data"))
    server_log = open(OUT / "server.log", "w")
    server = subprocess.Popen(
        [sys.executable, str(ROOT / "server" / "server.py")],
        env=env, stdout=server_log, stderr=subprocess.STDOUT,
    )
    BASE = f"http://127.0.0.1:{port}/"
    try:
        if not wait_for_server(port):
            print("The web server did not start. See build/test-print/server.log.")
            return 1

        reg = api(port, "REGISTER", ["Print Test", "1991-02-03", "9876500001",
                                    "print@example.com", "1 Test Road", "4821"])
        if not reg.get("ok"):
            print("Could not create the test customer:", reg)
            return 1
        TOKEN = reg["token"]

        other = api(port, "REGISTER", ["Meera Print", "1990-01-01", "9876500002",
                                      "meera.print@example.com", "2 Test Road", "7391"])
        if not other.get("ok"):
            print("Could not create the recipient:", other)
            return 1
        RECIPIENT = other["customer"]["account"]

        # Ten entries give the statement a full page of rows.
        for _ in range(8):
            api(port, "DEPOSIT", ["1000"], TOKEN)
        for _ in range(2):
            api(port, "WITHDRAW", ["500"], TOKEN)

        with sync_playwright() as pw:
            browser = pw.chromium.launch(args=["--no-sandbox"])
            try:
                run_welcome(browser)
                run_deposit(browser)
                run_transfer(browser)
                run_withdraw(browser)
                run_statement(browser)
            finally:
                browser.close()
    finally:
        server.terminate()
        try:
            server.wait(timeout=10)
        except subprocess.TimeoutExpired:
            server.kill()
        server_log.close()

    print("\n".join(log))
    print(f"\n{passed} passed, {failed} failed")
    print(f"PDFs and the server log are in {OUT.relative_to(ROOT)}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
