/* Money transfer with a write-ahead journal and rollback. */
#include "bank.h"

#include <stdio.h>
#include <string.h>

static void set_err(TransferResult *res, const char *msg)
{
    res->status = -1;
    v_copy(res->err, sizeof res->err, msg);
}

static void make_ref(char *out, size_t n)
{
    char rnd[24];
    security_random_hex(rnd, 20);
    snprintf(out, n, "TRF%s", rnd);
}

void transfer_execute(Bank *b, Account *sender, const char *receiver_acc,
                      int64_t paise, TransferResult *res)
{
    Account *receiver;
    JournalEntry *j = &b->journal;
    int64_t sender_before, receiver_before;
    char reference[REF_LEN];
    char today[DATE_LEN];

    memset(res, 0, sizeof *res);
    res->err[0] = '\0';

    if (!sender) { set_err(res, "Log in before a transfer."); return; }
    if (!sender->account_number[0]) { set_err(res, "Sender account is missing."); return; }
    if (!bank_account_active(sender)) { set_err(res, "This account is frozen."); return; }
    if (!receiver_acc || !*receiver_acc) { set_err(res, "Recipient account number is required."); return; }
    if (strcmp(sender->account_number, receiver_acc) == 0) {
        set_err(res, "You cannot transfer money to the same account.");
        return;
    }
    receiver = account_by_number(b, receiver_acc);
    if (!receiver) { set_err(res, "No registered account matches the recipient number."); return; }
    if (!bank_account_active(receiver)) { set_err(res, "The recipient account is frozen."); return; }
    if (paise <= 0) { set_err(res, "Enter an amount greater than zero."); return; }
    if (paise > sender->balance_paise) { set_err(res, "Insufficient balance for this transfer."); return; }

    sender_before = sender->balance_paise;
    receiver_before = receiver->balance_paise;
    make_ref(reference, sizeof reference);

    /* 1. Write the intent so a crash can be repaired at next start. */
    memset(j, 0, sizeof *j);
    j->active = 1;
    v_copy(j->reference, sizeof j->reference, reference);
    v_copy(j->sender, sizeof j->sender, sender->account_number);
    v_copy(j->receiver, sizeof j->receiver, receiver->account_number);
    j->amount_paise = paise;
    j->sender_before = sender_before;
    j->receiver_before = receiver_before;
    now_stamp(j->created_at);
    if (bank_save_journal(b) != 0) {
        memset(j, 0, sizeof *j);
        set_err(res, "Could not open the transfer journal. Nothing was debited.");
        return;
    }

    /* 2. Apply both sides, then persist once. */
    sender->balance_paise -= paise;
    receiver->balance_paise += paise;
    now_stamp(sender->last_txn_at);
    now_stamp(receiver->last_txn_at);
    if (bank_save_accounts(b) != 0) {
        sender->balance_paise = sender_before;
        receiver->balance_paise = receiver_before;
        memset(j, 0, sizeof *j);
        bank_save_journal(b);
        set_err(res, "Could not save both accounts. The transfer was reversed.");
        return;
    }

    /* 3. Ledger entries for both accounts. If the second entry fails, remove
     * the first one so the ledger never holds a lone debit. */
    int sender_ok = txn_add(b, sender->account_number, TX_TRANSFER_OUT, paise,
                            sender->balance_paise, "SUCCESS", receiver->account_number,
                            reference, &res->sender_txn) == 0;
    int receiver_ok = 0;
    if (sender_ok) {
        receiver_ok = txn_add(b, receiver->account_number, TX_TRANSFER_IN, paise,
                              receiver->balance_paise, "SUCCESS", sender->account_number,
                              reference, &res->receiver_txn) == 0;
    }
    if (!sender_ok || !receiver_ok) {
        if (sender_ok && b->txn_count > 0) {
            b->txn_count--;
            bank_save_txns(b);
        }
        sender->balance_paise = sender_before;
        receiver->balance_paise = receiver_before;
        bank_save_accounts(b);
        memset(j, 0, sizeof *j);
        bank_save_journal(b);
        set_err(res, "The ledger could not be written. The transfer was reversed.");
        return;
    }

    /* 4. Commit: clear the journal. */
    memset(j, 0, sizeof *j);
    bank_save_journal(b);

    (void)today;
    res->status = 0;
    v_copy(res->err, sizeof res->err, "Transfer completed.");
    res->sender_balance = sender->balance_paise;
    res->receiver_balance = receiver->balance_paise;
    v_copy(res->sender_txn.reference, sizeof res->sender_txn.reference, reference);
    v_copy(res->receiver_txn.reference, sizeof res->receiver_txn.reference, reference);
}
