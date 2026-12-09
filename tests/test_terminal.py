#!/usr/bin/env python3
"""Automated test of the interactive terminal application (bin/atm).

It drives the real menu over stdin, reads the printed output, then restarts
the program to prove that the C files persist the account.
"""
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.path.join(ROOT, "bin", "atm")
DATA = os.path.join(ROOT, "build", "test-terminal")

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


def run(keys):
    env = dict(os.environ)
    env["ATM_DATA_DIR"] = DATA
    proc = subprocess.run(
        [BIN], input="\n".join(keys) + "\n", text=True,
        capture_output=True, env=env, timeout=60, cwd=ROOT,
    )
    return proc.stdout + proc.stderr


def main():
    shutil.rmtree(DATA, ignore_errors=True)
    os.makedirs(DATA, exist_ok=True)

    if not os.path.exists(BIN):
        print("Build the project first: make")
        return 1

    reg = run([
        "1", "CLI Customer", "1994-06-15", "9876500011", "cli@example.com",
        "9 Terminal Road, Pune", "4821", "4821", "9",
    ])
    check("terminal registration completes", "Registration complete" in reg, reg[-400:])
    check("terminal shows the generated account", "Account number" in reg)
    check("terminal opens with Rs 2,500", "Rs 2,500.00" in reg)
    check("terminal never prints the PIN back", "4821" not in reg.split("Registration complete")[-1])
    match = re.search(r"Account number\s*:\s*(\d{12})", reg)
    check("terminal prints a 12-digit account", bool(match), reg[-400:])
    if not match:
        print("\n".join(log))
        return 1
    account = match.group(1)

    second = run([
        "2", account, "4821",
        "3", "500",
        "4", "1000",
        "8",
        "9",
    ])
    check("terminal login succeeds after restart", "Welcome, CLI Customer" in second)
    check("terminal balance starts at 2,500", "Available funds : Rs 2,500.00" in second)
    check("terminal withdrawal creates a receipt", "WITHDRAWAL RECEIPT" in second)
    check("terminal withdrawal leaves 2,000", "2,000.00" in second)
    check("terminal deposit creates a receipt", "DEPOSIT RECEIPT" in second)
    check("terminal deposit updates the balance", "Balance (Rs)   : 3,000.00" in second)
    check("terminal mini statement lists entries", "MINI STATEMENT" in second)
    check("terminal mini statement shows a withdrawal", "Cash Withdrawal" in second)

    mini_path = os.path.join(ROOT, f"mini-statement-{account}.txt")
    check("terminal saves the mini statement", os.path.exists(mini_path))
    if os.path.exists(mini_path):
        with open(mini_path, encoding="utf-8") as fh:
            saved = fh.read()
        check("saved statement holds the balance", "Balance: Rs 3,000.00" in saved, saved)
        os.remove(mini_path)

    third = run(["6", account, "4821", "4821", "5391", "5391", "9"])
    check("terminal changes the PIN", "PIN changed successfully" in third, third[-300:])

    fourth = run(["2", account, "5391", "9"])
    check("new PIN authenticates in the terminal", "Welcome, CLI Customer" in fourth)
    fifth = run(["2", account, "4821", "9"])
    check("old PIN no longer authenticates", "Incorrect PIN" in fifth, fifth[-300:])

    sixth = run(["42", "9"])
    check("invalid menu choice is handled", "[ERROR] Invalid selection" in sixth)
    check("terminal exits cleanly on end of input", "Thank you for using ATM SYSTEM" in sixth)

    print("\n".join(log))
    print(f"\n{passed} passed, {failed} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
