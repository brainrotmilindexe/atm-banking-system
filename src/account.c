/* Deposits and withdrawals with exact paise arithmetic. */
#include "bank.h"

#include <stdio.h>
#include <string.h>
#include <limits.h>

static void stamp(Account *a)
{
    now_stamp(a->last_txn_at);
}

int account_withdraw(Bank *b, Account *a, int64_t paise, Transaction *out,
                     char *err, size_t errlen)
{
    char today[DATE_LEN];
    int64_t previous;

    err[0] = '\0';
    if (!a) { snprintf(err, errlen, "Log in before a withdrawal."); return -1; }
    if (!bank_account_active(a)) { snprintf(err, errlen, "This account is frozen."); return -1; }
    if (paise <= 0) { snprintf(err, errlen, "Enter an amount greater than zero."); return -1; }
    if (paise < MIN_WITHDRAW_PAISE) {
        snprintf(err, errlen, "The minimum withdrawal is Rs 100.");
        return -1;
    }
    if (paise % DENOMINATION_PAISE != 0) {
        snprintf(err, errlen, "Withdrawals must be in multiples of Rs 100.");
        return -1;
    }
    if (paise > a->balance_paise) {
        snprintf(err, errlen, "Insufficient balance for this withdrawal.");
        return -1;
    }
    now_date(today);
    if (strcmp(a->last_withdraw_date, today) != 0) {
        a->withdrawn_today_paise = 0;
        v_copy(a->last_withdraw_date, sizeof a->last_withdraw_date, today);
    }
    if (a->withdrawn_today_paise + paise > DAILY_LIMIT_PAISE) {
        char left[32];
        money_format(DAILY_LIMIT_PAISE - a->withdrawn_today_paise, left, sizeof left, 1);
        snprintf(err, errlen, "Daily withdrawal limit of Rs 25,000 reached. Remaining limit today: %s.",
                 left);
        return -1;
    }

    previous = a->balance_paise;
    a->balance_paise -= paise;
    a->withdrawn_today_paise += paise;
    stamp(a);
    if (bank_save_accounts(b) != 0) {
        a->balance_paise = previous;
        a->withdrawn_today_paise -= paise;
        snprintf(err, errlen, "Could not update the account file. Try again.");
        return -1;
    }
    if (txn_add(b, a->account_number, TX_WITHDRAW, paise, a->balance_paise,
                "SUCCESS", "", "", out) != 0) {
        a->balance_paise = previous;
        a->withdrawn_today_paise -= paise;
        bank_save_accounts(b);
        snprintf(err, errlen, "Could not record the transaction. Withdrawal reversed.");
        return -1;
    }
    return 0;
}

int account_deposit(Bank *b, Account *a, int64_t paise, Transaction *out,
                    char *err, size_t errlen)
{
    int64_t previous;

    err[0] = '\0';
    if (!a) { snprintf(err, errlen, "Log in before a deposit."); return -1; }
    if (!bank_account_active(a)) { snprintf(err, errlen, "This account is frozen."); return -1; }
    if (paise <= 0) { snprintf(err, errlen, "Enter an amount greater than zero."); return -1; }
    if (paise > MAX_TXN_PAISE) { snprintf(err, errlen, "Amount exceeds the per-transaction limit."); return -1; }
    if (a->balance_paise > INT64_MAX - paise) {
        snprintf(err, errlen, "This deposit would overflow the account balance.");
        return -1;
    }

    previous = a->balance_paise;
    a->balance_paise += paise;
    stamp(a);
    if (bank_save_accounts(b) != 0) {
        a->balance_paise = previous;
        snprintf(err, errlen, "Could not update the account file. Try again.");
        return -1;
    }
    if (txn_add(b, a->account_number, TX_DEPOSIT, paise, a->balance_paise,
                "SUCCESS", "", "", out) != 0) {
        a->balance_paise = previous;
        bank_save_accounts(b);
        snprintf(err, errlen, "Could not record the transaction. Deposit reversed.");
        return -1;
    }
    return 0;
}
