<p align="center">
  <img src="https://capsule-render.vercel.app/api?type=waving&color=0:071C14,50:0E7A45,100:38F28A&height=220&section=header&text=ATM%20SYSTEM&fontSize=62&fontColor=E9FFF2&animation=fadeIn&fontAlignY=38&desc=A%20C-powered%20banking%20simulation&descSize=17&descAlignY=60" width="100%" alt="ATM System — C-powered banking simulation" />
</p>

<p align="center">
  <img src="https://readme-typing-svg.herokuapp.com?font=JetBrains+Mono&weight=600&size=18&pause=1100&color=37E890&center=true&vCenter=true&width=640&lines=One+engine.+Two+interfaces.;Built+for+the+terminal+and+the+web.;Coursework+simulation%2C+crafted+with+care." alt="Animated ATM System tagline" />
</p>

<p align="center">
  <img src="https://img.shields.io/badge/ENGINE-C11-147D4A?style=for-the-badge&logo=c&logoColor=white" alt="C11 engine" />
  <img src="https://img.shields.io/badge/INTERFACE-WEB-168B59?style=for-the-badge&logo=html5&logoColor=white" alt="Web interface" />
  <img src="https://img.shields.io/badge/APP-TERMINAL-20A464?style=for-the-badge&logo=windowsterminal&logoColor=white" alt="Terminal app" />
  <a href="https://atm-system-demo.onrender.com"><img src="https://img.shields.io/badge/DEMO-LIVE-2CBF75?style=for-the-badge&logo=render&logoColor=white" alt="Open live demo" /></a>
</p>

---

## Project overview

An academic ATM and banking simulation with **one C banking engine** and **two
interfaces**: an interactive terminal application and a web interface.

The C engine owns every rule. The website has no balances, limits or financial
calculations in JavaScript: it sends a request to a small local bridge, the
bridge passes it to the same C functions the terminal uses, and the browser
renders the engine's actual answer.

> **Credit:** The project owner built the whole program. Only the frontend was
> upgraded with Freebuff.

**Live site:** <https://atm-system-demo.onrender.com>

> This is a simulation for coursework. It is not a bank, it holds no real
> money, and its security model is intentionally limited. Never enter a real
> banking PIN.

---

## Screenshots

| | |
|---|---|
| ![Landing page](docs/screenshots/home.png) | ![Dashboard](docs/screenshots/dashboard.png) |
| **Landing page.** The public overview and the account terminal. | **Dashboard.** Balance, totals and recent activity from the C ledger. |
| ![Cash withdrawal receipt](docs/screenshots/withdrawal-receipt.png) | ![Mini statement](docs/screenshots/mini-statement.png) |
| **Withdrawal receipt.** One executed withdrawal, as the engine recorded it. | **Mini statement.** The ten most recent entries, ready to print. |

---

## Accessibility

- **Keyboard:** every link, button and field can be reached with the Tab key. The focused control always has a clear outline.
- **Skip link:** "Skip to content" moves focus to the main part of the page.
- **Contrast:** text and background colours have enough contrast to read easily.
- **Dialog:** a receipt opens as a dialog. Focus moves inside it, Tab stays inside, Escape closes it, and focus returns to the page.
- **Landmarks:** each page has a main area and named side panels. The active menu link is marked as the current page.

---

## Features

| Module | What it does |
|---|---|
| Customer registration | Validates name, date of birth, mobile, email and address. Generates a unique customer ID, 12-digit account number and 16-digit card number. Creates the account with Rs 2,500. Stores a salted PBKDF2-HMAC-SHA256 PIN digest. Rejects duplicate mobile/email. |
| Balance enquiry | Available balance in paise, masked account and card, account status, last transaction, daily-limit position. |
| Cash withdrawal | PIN re-check, minimum Rs 100, multiples of Rs 100, sufficient balance, Rs 25,000 daily limit per account, ledger entry and receipt. |
| Cash deposit | Positive amount, overflow guard, ledger entry and receipt. |
| Money transfer | Recipient lookup and display, same-account check, balance check, write-ahead journal, both ledger entries with one shared reference, rollback on failure. |
| Change PIN | Current PIN verified, exactly 4 digits, confirmation, reuse rejected, fresh salt and digest. |

Additional screens and services:

- Dashboard with balance, recent activity, totals and quick actions.
- Full transaction history with type, date range and amount filters, plus pagination.
- Mini statement of the latest 10 transactions, printable and saved to a text file by the terminal.
- Printable receipts for withdrawals, deposits and transfers.
- Account settings with profile, account information, PIN change and logout.
- Failed-PIN counting with a 60-second lock after three wrong attempts.
- Automatic recovery of an interrupted transfer at start-up.

---

## Technology stack

- **C11** — the banking engine, terminal application and API process.
- **gcc** + **make** — build.
- **Python 3 standard library** — static file server and a transport-only bridge to the C process. No third-party packages.
- **HTML, CSS and vanilla JavaScript** — the web interface, no frameworks.
- Binary files — persistent storage (`data/*.dat`).

WebAssembly/Emscripten was not used: the environment has no Emscripten
toolchain, and a native C process is available. The site therefore runs the C
engine as a server-side process and reaches it through a private line protocol.

---

## Architecture

```
 Browser (web/)
     │  POST /api  {token, command, args}
     ▼
 server/server.py           transport only: static files + forwarding
     │  0x1F-separated line over stdin/stdout
     ▼
 bin/atm_api  ──────────────┐
     │                      │  same linked C modules
     ▼                      ▼
 bank.c modules          bin/atm (terminal menu)
     │
     ▼
 data/customers.dat  accounts.dat  transactions.dat  recovery.dat  (*.bak)
```

- `bin/atm_api` is a long-lived C process. It keeps login sessions in memory and
  answers one JSON object per request.
- `server/server.py` adds no banking logic. It validates the request shape,
  forwards the fields and parses nothing about balances.
- `bin/atm` links the same modules and drives them from a numbered menu.

### Request protocol

Each request is one line, fields separated by the ASCII unit separator `0x1F`:

```
<token> 0x1F <COMMAND> 0x1F <arg1> 0x1F <arg2> ...
```

Commands: `REGISTER`, `LOGIN`, `LOGOUT`, `BALANCE`, `WITHDRAW`, `DEPOSIT`,
`LOOKUP`, `TRANSFER`, `CHANGE_PIN`, `HISTORY`, `MINI`, `PROFILE`, `STATS`,
`PING`. The engine replies with one JSON object on one line. The bridge returns
that object to the browser unchanged.

The bridge is not reachable from the internet in normal use: it binds to the
local machine and is started by the user. It has no TLS and no production
authentication.

---

## Folder structure

```
.
├── Makefile
├── README.md
├── src/
│   ├── bank.h              shared structures, limits and prototypes
│   ├── main.c              interactive terminal application
│   ├── api.c               C-side API process (JSON responses)
│   ├── customer.c/.h       registration and lookup
│   ├── authentication.c/.h login, failed attempts, PIN change
│   ├── account.c/.h        deposit and withdrawal rules
│   ├── transactions.c/.h   ledger append, filters, mini statement, totals
│   ├── transfer.c/.h       journalled transfer with rollback
│   ├── storage.c/.h        binary files, checksums, backups, recovery
│   ├── security.c/.h       SHA-256, HMAC, PBKDF2, salts, random IDs
│   ├── validation.c/.h     field rules, amount parser, money formatting
│   └── receipt.c/.h        printable terminal receipts
├── web/
│   ├── index.html          shell
│   ├── styles.css          identity and layouts
│   └── app.js              interface only (routes, forms, receipts)
├── server/
│   └── server.py           static server + C bridge
├── tests/
│   ├── test_api.py         55 engine tests through the API process
│   └── test_terminal.py    20 terminal tests through the menu
├── bin/                    built binaries (make)
└── data/                   persistent stores (created at run time)
```

`customer.h`, `authentication.h`, `account.h`, `transactions.h`, `transfer.h`,
`storage.h`, `validation.h`, `security.h` and `receipt.h` are declarations-only
headers; the implementation of each module is in the matching `.c` file.

---

## C programming concepts used

- `struct` records for customers, accounts, transactions and the journal.
- `enum` values for account status and transaction types.
- Modular compilation: one `.c` file per concern, linked into both binaries.
- Function pointers are not used; the menu uses a `switch` and separate
  functions for each operation, as required by the assignment.
- Fixed arrays with explicit bounds (`MAX_CUSTOMERS`, `MAX_TRANSACTIONS`).
- Pointers to records returned from lookups, with `NULL` checks.
- Strings handled with bounded copies (`v_copy`), explicit lengths and
  truncation.
- Loops for ledger scans, filters and pagination.
- Input validation, error codes and caller-supplied error messages.
- Binary file handling with `fread`/`fwrite`, headers, checksums and atomic
  `rename`.
- Integer money: `int64_t` paise, no floating point for balances.
- Cryptographic primitives implemented in C: SHA-256, HMAC-SHA256,
  PBKDF2 with 4,096 iterations and a random 8-byte salt.
- Constant-time comparison for PIN digests.
- A write-ahead journal with rollback and start-up recovery.

---

## File handling and data storage

Four stores live in `data/` (override with `ATM_DATA_DIR`):

| File | Contents |
|---|---|
| `customers.dat` | Customer profiles, IDs, account and card numbers, address, timestamps. |
| `accounts.dat` | Account number, customer link, card, salt, PIN digest, balance in paise, status, failed attempts, lock time, daily withdrawal total and date. |
| `transactions.dat` | Every successful transaction: ID, account, type, amount, balance after, timestamp, status, related account, shared reference. |
| `recovery.dat` | The pending-transfer journal: reference, both accounts, amount and both pre-transfer balances. |

Every file begins with a 24-byte header: 8-byte magic, version, record count
and a 32-bit FNV-1a checksum of the records.

Writes:

1. Serialise to `<file>.tmp`.
2. Flush and close.
3. Rename over `<file>` (replacing it). A failed replace keeps a `.bak` copy.
4. Readers verify magic, version, count limit and checksum. If the main file is
   unreadable, the `.bak` copy is tried and the event is reported on stderr.

Transfers use `recovery.dat`:

1. Write the journal entry and flush.
2. Apply both balances in memory and save `accounts.dat` once.
3. Append both ledger entries.
4. Clear the journal.

At start-up, a non-empty journal is resolved by comparing actual balances with
the stored before/after values: an untouched or completed transfer is cleared,
anything partial is rolled back to the recorded pre-transfer balances.

---

## Compilation

Requirements: `gcc`, `make`, and `python3` (for the server and tests).

```bash
make            # builds bin/atm and bin/atm_api
make test       # builds, then runs both automated test suites
make clean      # removes bin/ and data/ (destructive: deletes the ledger)
```

Both binaries compile with `-std=c11 -Wall -Wextra -Wpedantic -O2` and no
warnings.

---

## Terminal application

```bash
./bin/atm
```

```
========================================
              ATM SYSTEM
        Banking Simulation (C)
========================================

 1. Customer Registration
 2. Balance Enquiry
 3. Cash Withdrawal
 4. Cash Deposit
 5. Money Transfer
 6. Change ATM PIN
 7. Transaction History
 8. Mini Statement
 9. Exit
 0. Logout
========================================
```

Services 2–8 ask for the account (or card) and PIN once, then keep the session
until you choose Logout. History supports filters and next/previous paging.
The mini statement is printed and also saved as
`mini-statement-<account>.txt` in the current directory.

To use a different store:

```bash
ATM_DATA_DIR=/tmp/atm-demo ./bin/atm
```

---

## Website

```bash
make
python3 server/server.py
```

Open <http://localhost:3000>. The server prints the data directory it uses.
Set `PORT` to change the port.

A hosted demo runs at <https://atm-system-demo.onrender.com>. It uses the demo
customers below. The free host sleeps after 15 minutes without a request, so
the first visit can take about a minute. The hosted data resets to the demo
data when the service restarts.

Registration, login, dashboard, balance, withdrawal, deposit, transfer, PIN
change, history, mini statement, settings and the about page all call the C
engine. Tokens are held in the C process; the browser stores only the session
token in `localStorage`.

The website cannot run without the C engine. If the engine stops, the bridge
restarts it once and the interface reports the failure instead of inventing a
result.

### Demo customers

The `data/` folder contains two customers with real transaction history,
created through the same C functions as a normal registration.

| Customer | Account number | ATM PIN | Balance |
|---|---|---|---|
| Ananya Sharma | `503226518002` | `4821` | Rs 15,500 |
| Vikram Nair | `500828974001` | `7391` | Rs 6,000 |

Each has six ledger entries: deposits, withdrawals and transfers between the
two accounts. Sign in as Ananya to see the dashboard totals and activity, and
use Vikram's account number to try the transfer verification step.

To start again with empty data, stop the server, delete `data/`, and start it
again. The engine recreates the four files.

### Printing

Each receipt and the mini statement has a **Print / Save PDF** button. The page
copies only that document into a hidden print area, then opens the browser's
print dialog. Choose a printer, or choose "Save as PDF" to keep a file. Nothing
else on the screen is printed, and the page returns to normal after the dialog
closes.

Print styles:

- A receipt prints as a centered 88 mm slip, black on white.
- The statement prints full width on the chosen paper. Long tables do not split
  a row across pages.
- Page margins are 14 mm. The receipt and a ten-row statement fit on one page.

A printed receipt contains:

- The ATM SYSTEM heading and the transaction status (SUCCESS, DEBIT or CREDIT).
- The amount, transaction ID, reference, date and time.
- The masked account number, the transaction type and the balance after.
- For a transfer, the masked related account and the recipient name.
- A footer that marks the document as an educational simulation.

A printed mini statement contains:

- The customer name, full account number and the generation time.
- The available balance and the last ten transactions, each with date, type,
  amount and balance after.
- The closing balance and a simulation footer.

These documents come from the C engine's transaction records, not from a
separate template. The terminal app prints receipts on screen and saves the
mini statement as `mini-statement-<account>.txt`.

---

## Tests

```bash
make test
# or separately
python3 tests/test_api.py
python3 tests/test_terminal.py
python3 tests/test_audit.py
```

`test_api.py` starts a fresh data directory, exercises registration, duplicate
checks, authentication, withdrawal rules, deposits, transfers, the daily limit,
PIN change, history filters, mini statement, the empty-history state, restart
persistence, a missing ledger file and the failed-attempt lock, and inspects
`accounts.dat` to prove the PIN is not stored in plaintext.

`test_terminal.py` drives the menu over stdin: registration, restart, balance,
withdrawal, deposit, mini statement (including the saved text file), PIN change,
old-PIN rejection, new-PIN login and an invalid menu choice.

`test_audit.py` covers the security and error paths: weak and duplicate
registration data, control characters, amount limits, session tokens and
logout, huge history pages, transfer safeguards, PBKDF2 digests on disk, file
permissions, corrupt and missing data files, and malformed HTTP requests.

All three suites assert real output from the binaries. The test data is written
under `build/`, not your normal `data/` directory. The C suites also pass under
AddressSanitizer and UndefinedBehaviorSanitizer.

```bash
make test-print
```

`test_print.py` opens the site in a real browser and makes the welcome slip,
the deposit, transfer and withdrawal receipts, and a full mini statement. It
prints each to PDF and checks that each PDF has one page and the right fields. It
writes the PDFs and a server log to `build/test-print/`. The browser comes from
Playwright; install it with `pip install playwright` and
`python3 -m playwright install chromium`.

Latest run in this environment:

```
tests/test_api.py       55 passed, 0 failed
tests/test_terminal.py  20 passed, 0 failed
tests/test_audit.py     67 passed, 0 failed
tests/test_print.py     23 passed, 0 failed
```

Equivalent scenarios were also checked through the website with a real browser:
registration produced Rs 2,500, a Rs 500 withdrawal produced Rs 2,000, a
Rs 1,000 deposit produced Rs 3,000, and a Rs 500 transfer left the sender at
Rs 2,500 with the recipient credited. The receipts shown were the C engine's
actual responses.

---

## Security notes and known limitations

What is implemented:

- PINs are never stored or returned in plaintext; only a salted
  PBKDF2-HMAC-SHA256 digest is kept.
- Fresh random salt on registration and on every PIN change.
- Constant-time PIN digest comparison.
- Three failed attempts start a 60-second account lock.
- Session tokens expire after 30 minutes without a request; logout drops them
  at once.
- Server-side validation of every field and amount in C.
- Bounded string copies and file checksums.
- The data directory is private (0700) and each data file is private (0600).
- A corrupt data file stops the engine instead of silently loading an empty
  set. A valid `.bak` file is restored when it exists.
- No PIN appears in logs, JSON responses or receipts.

Limitations (deliberate, for an academic project):

- Data files are not encrypted; file permissions limit access but do not
  protect a copied file.
- The local HTTP bridge has no TLS and no rate limiting beyond the PIN lock.
- Sessions are in engine memory and are lost when the process restarts.
- PBKDF2 uses 4,096 iterations. That is low for an offline attack on a copied
  file, even with random salts.
- The file checksum finds accidental damage, not deliberate edits.
- A crash between the two transfer ledger writes can leave one ledger row
  missing. Account balances are still repaired from the journal.
- There is no admin branch tool, no interest, fees, statements or regulatory
  reporting.
- The terminal and the website do not use file locking against each other; run
  one writer at a time for fully consistent multi-process use.
- Fixed capacities (256 customers, 4,096 ledger entries).
- Random identifiers use `/dev/urandom` with a time-based fallback; this is not
  suitable for production identifiers.
- This is not production-grade banking security and must not be used as one.
