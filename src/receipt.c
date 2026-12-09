/* Printable terminal receipts. */
#include "bank.h"

#include <stdio.h>
#include <string.h>

static void rule(void)
{
    puts("+----------------------------------------------------+");
}

void receipt_print(const char *kind, const Transaction *t, const char *name,
                   const char *account, const char *related, const char *title)
{
    char amount[48], balance[48], masked[32];
    const char *status;
    mask_account(account, masked, sizeof masked);
    money_format(t->amount_paise, amount, sizeof amount, 0);
    money_format(t->balance_after_paise, balance, sizeof balance, 0);
    status = t->status[0] ? t->status : "SUCCESS";

    printf("\n");
    rule();
    printf("|  %-48s|\n", title && *title ? title : "ATM SYSTEM - RECEIPT");
    rule();
    printf("|  Transaction ID : %-31s|\n", t->txn_id);
    printf("|  Reference      : %-31s|\n", t->reference);
    printf("|  Type           : %-31s|\n", kind);
    printf("|  Date and time  : %-31s|\n", t->timestamp);
    printf("|  Account        : %-31s|\n", masked);
    printf("|  Customer       : %-31s|\n", name && *name ? name : "-");
    printf("|  Amount (Rs)    : %-31s|\n", amount);
    if (related && *related) {
        char rel[32];
        mask_account(related, rel, sizeof rel);
        printf("|  Related account: %-31s|\n", rel);
    }
    printf("|  Balance (Rs)   : %-31s|\n", balance);
    printf("|  Status         : %-31s|\n", status);
    rule();
    printf("|  %-48s|\n", "Educational simulation. Not a bank document.");
    rule();
    printf("\n");
}
