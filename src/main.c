/* ATM SYSTEM - interactive terminal application. */
#include "bank.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Bank bank;
static char session_account[ACC_LEN];
static char session_name[NAME_LEN];
static int input_eof = 0;

static void line(void)
{
    puts("========================================");
}

static void read_line(const char *prompt, char *buf, size_t n)
{
    size_t len;
    printf("%s", prompt);
    fflush(stdout);
    if (!fgets(buf, (int)n, stdin)) {
        buf[0] = '\0';
        input_eof = 1;
        return;
    }
    /* Discard the rest of an over-long line so the next prompt is not fed
     * characters that belonged to this answer. */
    if (!strchr(buf, '\n') && !feof(stdin)) {
        int ch;
        while ((ch = getchar()) != '\n' && ch != EOF) { }
    }
    len = strlen(buf);
    while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r')) buf[--len] = '\0';
    v_trim(buf);
}

static int read_int(const char *prompt, int fallback)
{
    char buf[32];
    char *end;
    long v;
    read_line(prompt, buf, sizeof buf);
    if (!buf[0]) return fallback;
    v = strtol(buf, &end, 10);
    if (*end != '\0') return fallback;
    return (int)v;
}

static void banner(void)
{
    printf("\n");
    line();
    puts("              ATM SYSTEM");
    puts("        Banking Simulation (C)");
    line();
    printf("\n");
}

static void menu(void)
{
    printf("\n");
    line();
    puts(" 1. Customer Registration");
    puts(" 2. Balance Enquiry");
    puts(" 3. Cash Withdrawal");
    puts(" 4. Cash Deposit");
    puts(" 5. Money Transfer");
    puts(" 6. Change ATM PIN");
    puts(" 7. Transaction History");
    puts(" 8. Mini Statement");
    puts(" 9. Exit");
    puts(" 0. Logout");
    line();
}

static Account *current_account(void)
{
    return session_account[0] ? account_by_number(&bank, session_account) : NULL;
}

static int do_login(void)
{
    char acc[ACC_LEN], pin[8], err[224];
    Account *a;

    read_line("  Account or card number: ", acc, sizeof acc);
    read_line("  4-digit ATM PIN: ", pin, sizeof pin);
    if (auth_login(&bank, acc, pin, &a, err, sizeof err) != 0) {
        printf("\n  [ERROR] %s\n", err);
        return -1;
    }
    v_copy(session_account, sizeof session_account, a->account_number);
    {
        Customer *c = customer_by_account(&bank, a->account_number);
        v_copy(session_name, sizeof session_name, c ? c->name : "");
    }
    printf("\n  Welcome, %s.\n", session_name);
    return 0;
}

static int ensure_login(void)
{
    if (current_account()) return 0;
    puts("\n  Please authenticate to continue.");
    return do_login();
}

static void op_register(void)
{
    RegisterInput in;
    Customer c;
    char err[224];
    char pin2[8];

    puts("\n  NEW CUSTOMER REGISTRATION");
    puts("  Initial balance is fixed at Rs 2,500.");
    memset(&in, 0, sizeof in);
    read_line("  Full name            : ", in.name, sizeof in.name);
    read_line("  Date of birth (YYYY-MM-DD): ", in.dob, sizeof in.dob);
    read_line("  Mobile number        : ", in.mobile, sizeof in.mobile);
    read_line("  Email address        : ", in.email, sizeof in.email);
    read_line("  Residential address  : ", in.address, sizeof in.address);
    read_line("  Choose a 4-digit PIN : ", in.pin, sizeof in.pin);
    read_line("  Confirm PIN          : ", pin2, sizeof pin2);
    if (strcmp(in.pin, pin2) != 0) {
        puts("\n  [ERROR] The PIN entries do not match.");
        return;
    }
    if (customer_register(&bank, &in, &c, err, sizeof err) != 0) {
        printf("\n  [ERROR] %s\n", err);
        return;
    }
    {
        Account *a = account_by_number(&bank, c.account_number);
        char bal[48];
        money_format(a->balance_paise, bal, sizeof bal, 1);
        printf("\n  Registration complete.\n\n");
        printf("  Customer ID    : %s\n", c.customer_id);
        printf("  Customer name  : %s\n", c.name);
        printf("  Account number : %s\n", c.account_number);
        printf("  Debit card     : %s\n", c.card_number);
        printf("  Opening balance: %s\n", bal);
        printf("\n  Your PIN is stored hashed and is never displayed again.\n");
    }
}

static void op_balance(void)
{
    Account *a;
    char masked[32], card[32], bal[48], limit[48], used[48];
    Customer *c;

    if (ensure_login() != 0) return;
    a = current_account();
    c = customer_by_account(&bank, a->account_number);
    if (!c) { puts("\n  [ERROR] The customer record for this account is missing."); return; }
    mask_account(a->account_number, masked, sizeof masked);
    mask_card(c->card_number, card, sizeof card);
    money_format(a->balance_paise, bal, sizeof bal, 1);
    money_format(DAILY_LIMIT_PAISE, limit, sizeof limit, 1);
    money_format(a->withdrawn_today_paise, used, sizeof used, 1);
    printf("\n");
    line();
    puts("           BALANCE ENQUIRY");
    line();
    printf("  Customer        : %s\n", c->name);
    printf("  Account         : %s\n", masked);
    printf("  Card            : %s\n", card);
    printf("  Available funds : %s\n", bal);
    printf("  Account status  : %s\n", a->status == ACC_ACTIVE ? "Active" : "Frozen");
    printf("  Last transaction: %s\n", a->last_txn_at);
    printf("  Daily limit     : %s (used %s)\n", limit, used);
    line();
}

static void op_withdraw(void)
{
    Account *a;
    char buf[32], err[224];
    int64_t paise;
    Transaction t;

    if (ensure_login() != 0) return;
    a = current_account();
    {
        char bal[48];
        money_format(a->balance_paise, bal, sizeof bal, 1);
        printf("\n  Available balance: %s\n", bal);
    }
    puts("  Withdrawals must be in multiples of Rs 100. Daily limit Rs 25,000.");
    read_line("  Amount to withdraw: Rs ", buf, sizeof buf);
    if (v_parse_amount(buf, &paise, err, sizeof err) != 0) { printf("\n  [ERROR] %s\n", err); return; }
    if (account_withdraw(&bank, a, paise, &t, err, sizeof err) != 0) {
        printf("\n  [ERROR] %s\n", err);
        return;
    }
    receipt_print(txn_type_name(t.type), &t, session_name, a->account_number, "", "WITHDRAWAL RECEIPT");
}

static void op_deposit(void)
{
    Account *a;
    char buf[32], err[224];
    int64_t paise;
    Transaction t;

    if (ensure_login() != 0) return;
    a = current_account();
    read_line("\n  Amount to deposit: Rs ", buf, sizeof buf);
    if (v_parse_amount(buf, &paise, err, sizeof err) != 0) { printf("\n  [ERROR] %s\n", err); return; }
    if (account_deposit(&bank, a, paise, &t, err, sizeof err) != 0) {
        printf("\n  [ERROR] %s\n", err);
        return;
    }
    receipt_print(txn_type_name(t.type), &t, session_name, a->account_number, "", "DEPOSIT RECEIPT");
}

static void op_transfer(void)
{
    Account *a;
    Account *r;
    Customer *rc;
    char target[ACC_LEN], buf[32], err[224], confirm[8];
    int64_t paise;
    TransferResult res;

    if (ensure_login() != 0) return;
    a = current_account();
    read_line("\n  Recipient account number: ", target, sizeof target);
    if (strcmp(target, a->account_number) == 0) {
        puts("\n  [ERROR] You cannot transfer money to the same account.");
        return;
    }
    r = account_by_number(&bank, target);
    if (!r) {
        puts("\n  [ERROR] No registered account matches the recipient number.");
        return;
    }
    rc = customer_by_account(&bank, target);
    printf("\n  Recipient: %s (account ending %s)\n", rc ? rc->name : "-",
           target + (strlen(target) > 4 ? strlen(target) - 4 : 0));
    read_line("  Amount to transfer: Rs ", buf, sizeof buf);
    if (v_parse_amount(buf, &paise, err, sizeof err) != 0) { printf("\n  [ERROR] %s\n", err); return; }
    {
        char disp[48];
        money_format(paise, disp, sizeof disp, 1);
        printf("  Confirm transfer of %s to %s? (y/n): ", disp, rc ? rc->name : target);
    }
    read_line("", confirm, sizeof confirm);
    if (confirm[0] != 'y' && confirm[0] != 'Y') { puts("\n  Transfer cancelled."); return; }

    transfer_execute(&bank, a, target, paise, &res);
    if (res.status != 0) {
        printf("\n  [ERROR] %s\n", res.err);
        return;
    }
    receipt_print(txn_type_name(res.sender_txn.type), &res.sender_txn, session_name,
                  a->account_number, target, "TRANSFER RECEIPT");
    printf("  Recipient balance after transfer: ");
    {
        char bal[48];
        money_format(res.receiver_balance, bal, sizeof bal, 1);
        printf("%s\n\n", bal);
    }
}

static void op_change_pin(void)
{
    Account *a;
    char cur[8], pin[8], confirm[8], err[224];

    if (ensure_login() != 0) return;
    a = current_account();
    read_line("\n  Current PIN : ", cur, sizeof cur);
    read_line("  New PIN     : ", pin, sizeof pin);
    read_line("  Confirm PIN : ", confirm, sizeof confirm);
    if (auth_change_pin(&bank, a, cur, pin, confirm, err, sizeof err) != 0) {
        printf("\n  [ERROR] %s\n", err);
        return;
    }
    puts("\n  PIN changed successfully. Use the new PIN from now on.");
}

static void print_txn_row(const Transaction *t)
{
    char amount[40];
    money_format(t->amount_paise, amount, sizeof amount, 1);
    printf("  %-20s %-16s %-18s %14s %s\n",
           t->txn_id, t->timestamp, txn_type_name(t->type), amount,
           (t->type == TX_DEPOSIT || t->type == TX_TRANSFER_IN) ? "CR" : "DR");
}

static void op_history(void)
{
    Account *a;
    TxnFilter f;
    Transaction list[8];
    int total = 0, n, type_choice, page = 1;
    char buf[64];

    if (ensure_login() != 0) return;
    a = current_account();
    memset(&f, 0, sizeof f);
    f.account = a->account_number;
    f.page_size = 8;

    puts("\n  Filters (press Enter to keep the default)");
    type_choice = read_int("  Type 0=all 1=withdrawal 2=deposit 3=transfer out 4=transfer in: ", 0);
    if (type_choice < 0 || type_choice > 4) type_choice = 0;
    f.type = type_choice;
    read_line("  From date (YYYY-MM-DD): ", f.from, sizeof f.from);
    read_line("  To date   (YYYY-MM-DD): ", f.to, sizeof f.to);
    read_line("  Minimum amount: Rs ", buf, sizeof buf);
    if (buf[0]) {
        char err[128];
        if (v_parse_amount(buf, &f.min_paise, err, sizeof err) != 0) {
            printf("\n  [ERROR] %s\n", err);
            return;
        }
    }
    read_line("  Maximum amount: Rs ", buf, sizeof buf);
    if (buf[0]) {
        char err[128];
        if (v_parse_amount(buf, &f.max_paise, err, sizeof err) != 0) {
            printf("\n  [ERROR] %s\n", err);
            return;
        }
    }

    for (;;) {
        f.page = page;
        n = txn_query(&bank, &f, list, 8, &total);
        printf("\n");
        line();
        if (total == 0) {
            puts("  No transactions match these filters.");
            printf("  Account: %s\n", a->account_number);
        } else {
            printf("  TRANSACTION HISTORY - %d record(s), page %d of %d\n",
                   total, page, (total + 7) / 8);
            line();
            puts("  ID                   Date and time      Type                      Amount  DR/CR");
            for (int i = 0; i < n; i++) print_txn_row(&list[i]);
            line();
        }
        read_line("  [n]ext [p]revious [q]uit: ", buf, sizeof buf);
        if (buf[0] == 'n' || buf[0] == 'N') {
            if (page * 8 < total) page++;
        } else if (buf[0] == 'p' || buf[0] == 'P') {
            if (page > 1) page--;
        } else {
            break;
        }
    }
}

static void op_mini(void)
{
    Account *a;
    Customer *c;
    Transaction list[10];
    int n;
    char bal[48], masked[32], file[128];

    if (ensure_login() != 0) return;
    a = current_account();
    c = customer_by_account(&bank, a->account_number);
    if (!c) { puts("\n  [ERROR] The customer record for this account is missing."); return; }
    n = txn_mini(&bank, a->account_number, list, 10);
    mask_account(a->account_number, masked, sizeof masked);
    money_format(a->balance_paise, bal, sizeof bal, 1);

    printf("\n");
    line();
    puts("              MINI STATEMENT");
    line();
    printf("  %-22s %s\n", "Customer", c->name);
    printf("  %-22s %s\n", "Account", masked);
    printf("  %-22s %s\n", "Available balance", bal);
    line();
    if (n == 0) {
        puts("  No transactions yet. Use a service to create the first entry.");
    } else {
        puts("  Date and time        Type                  Amount  Balance");
        for (int i = 0; i < n; i++) {
            char amt[40], after[40];
            money_format(list[i].amount_paise, amt, sizeof amt, 0);
            money_format(list[i].balance_after_paise, after, sizeof after, 0);
            printf("  %-20s %-18s %10s %10s\n", list[i].timestamp,
                   txn_type_name(list[i].type), amt, after);
        }
    }
    line();
    puts("  Last 10 transactions. Save this screen for your records.");
    snprintf(file, sizeof file, "mini-statement-%s.txt", a->account_number);
    {
        FILE *f = fopen(file, "w");
        if (f) {
            fprintf(f, "ATM SYSTEM - MINI STATEMENT\nCustomer: %s\nAccount: %s\nBalance: %s\n\n",
                    c->name, masked, bal);
            for (int i = 0; i < n; i++) {
                char amt[40];
                money_format(list[i].amount_paise, amt, sizeof amt, 1);
                fprintf(f, "%s  %-18s %s\n", list[i].timestamp,
                        txn_type_name(list[i].type), amt);
            }
            fprintf(f, "\nEducational simulation. Not a bank document.\n");
            fclose(f);
            printf("  Saved to %s\n", file);
        }
    }
}

int main(void)
{
    int choice;

    if (bank_boot(&bank) != 0) {
        fprintf(stderr, "Cannot start the ATM system.\n");
        return 1;
    }
    banner();
    for (;;) {
        if (session_account[0]) printf("  Signed in as %s.\n", session_name);
        menu();
        choice = read_int("  Select an option: ", -1);
        if (input_eof) {
            puts("\n  Input closed. Exiting ATM SYSTEM.\n");
            return 0;
        }
        switch (choice) {
        case 1: op_register(); break;
        case 2: op_balance(); break;
        case 3: op_withdraw(); break;
        case 4: op_deposit(); break;
        case 5: op_transfer(); break;
        case 6: op_change_pin(); break;
        case 7: op_history(); break;
        case 8: op_mini(); break;
        case 0:
            session_account[0] = '\0';
            session_name[0] = '\0';
            puts("\n  Signed out.\n");
            break;
        case 9:
            puts("\n  Thank you for using ATM SYSTEM.\n");
            return 0;
        default:
            puts("\n  [ERROR] Invalid selection. Choose a number from the menu.");
        }
    }
}
