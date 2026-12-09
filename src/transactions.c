/* Transaction ledger: append, query, filter, mini statement, totals. */
#include "bank.h"

#include <stdio.h>
#include <string.h>

const char *txn_type_name(int type)
{
    switch (type) {
    case TX_WITHDRAW:     return "Cash Withdrawal";
    case TX_DEPOSIT:      return "Cash Deposit";
    case TX_TRANSFER_OUT: return "Transfer Out";
    case TX_TRANSFER_IN:  return "Transfer In";
    default:              return "Unknown";
    }
}

static void make_txn_id(char *out, size_t n)
{
    char stamp[TIME_LEN], random[8];
    now_stamp(stamp);
    /* Digits of the timestamp plus random digits keeps IDs unique in practice. */
    int j = 0;
    out[j++] = 'T';
    out[j++] = 'X';
    for (int i = 0; stamp[i] && j < (int)n - 7; i++) {
        if (stamp[i] >= '0' && stamp[i] <= '9') out[j++] = stamp[i];
    }
    security_random_hex(random, 6);
    for (int i = 0; random[i] && j < (int)n - 1; i += 2) {
        out[j++] = '0' + (random[i] % 10);
    }
    out[j] = '\0';
}

int txn_add(Bank *b, const char *acc, int type, int64_t paise,
            int64_t balance_after, const char *status, const char *related,
            const char *reference, Transaction *out)
{
    Transaction t;
    if (b->txn_count >= MAX_TRANSACTIONS) return -1;
    memset(&t, 0, sizeof t);
    make_txn_id(t.txn_id, sizeof t.txn_id);
    v_copy(t.account_number, sizeof t.account_number, acc);
    t.type = type;
    t.amount_paise = paise;
    t.balance_after_paise = balance_after;
    now_stamp(t.timestamp);
    v_copy(t.status, sizeof t.status, status && *status ? status : "SUCCESS");
    v_copy(t.related_account, sizeof t.related_account, related ? related : "");
    v_copy(t.reference, sizeof t.reference, reference && *reference ? reference : t.txn_id);

    b->txns[b->txn_count++] = t;
    if (bank_save_txns(b) != 0) {
        b->txn_count--;
        return -1;
    }
    if (out) *out = t;
    return 0;
}

static int in_range(const Transaction *t, const TxnFilter *f)
{
    if (f->type != 0 && t->type != f->type) return 0;
    if (f->from[0] && strncmp(t->timestamp, f->from, 10) < 0) return 0;
    if (f->to[0] && strncmp(t->timestamp, f->to, 10) > 0) return 0;
    if (f->min_paise > 0 && t->amount_paise < f->min_paise) return 0;
    if (f->max_paise > 0 && t->amount_paise > f->max_paise) return 0;
    return 1;
}

int txn_query(const Bank *b, const TxnFilter *f, Transaction *out, int maxout,
              int *total)
{
    /* Use 64-bit arithmetic: a huge page number must not overflow. */
    long long skip = (f->page > 1) ? (long long)(f->page - 1) * f->page_size : 0;
    if (f->page_size <= 0) skip = 0;
    if (skip > MAX_TRANSACTIONS) skip = MAX_TRANSACTIONS;
    int matched = 0, produced = 0;
    for (int i = b->txn_count - 1; i >= 0; i--) {
        const Transaction *t = &b->txns[i];
        if (strcmp(t->account_number, f->account) != 0) continue;
        if (!in_range(t, f)) continue;
        if (matched >= skip && produced < maxout) out[produced++] = *t;
        matched++;
    }
    if (total) *total = matched;
    return produced;
}

int txn_mini(const Bank *b, const char *acc, Transaction *out, int maxout)
{
    int produced = 0;
    for (int i = b->txn_count - 1; i >= 0 && produced < maxout; i--) {
        if (strcmp(b->txns[i].account_number, acc) == 0) out[produced++] = b->txns[i];
    }
    return produced;
}

void txn_totals(const Bank *b, const char *acc, int64_t *deposits,
                int64_t *withdrawals, int *count)
{
    int64_t dep = 0, wd = 0;
    int c = 0;
    for (int i = 0; i < b->txn_count; i++) {
        const Transaction *t = &b->txns[i];
        if (strcmp(t->account_number, acc) != 0) continue;
        if (strcmp(t->status, "SUCCESS") != 0) continue;
        c++;
        if (t->type == TX_DEPOSIT || t->type == TX_TRANSFER_IN) dep += t->amount_paise;
        if (t->type == TX_WITHDRAW || t->type == TX_TRANSFER_OUT) wd += t->amount_paise;
    }
    if (deposits) *deposits = dep;
    if (withdrawals) *withdrawals = wd;
    if (count) *count = c;
}
