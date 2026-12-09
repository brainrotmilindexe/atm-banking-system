/* Authentication and PIN management. */
#include "bank.h"

#include <stdio.h>
#include <string.h>

Account *account_by_number(Bank *b, const char *acc)
{
    for (int i = 0; i < b->account_count; i++)
        if (strcmp(b->accounts[i].account_number, acc) == 0) return &b->accounts[i];
    return NULL;
}

Account *account_by_card(Bank *b, const char *card)
{
    for (int i = 0; i < b->account_count; i++)
        if (strcmp(b->accounts[i].card_number, card) == 0) return &b->accounts[i];
    return NULL;
}

int bank_account_active(const Account *a) { return a->status == ACC_ACTIVE; }

int auth_login(Bank *b, const char *acc, const char *pin, Account **out,
               char *err, size_t errlen)
{
    Account *a;
    char hash[HASH_LEN];
    long long now = now_epoch();

    err[0] = '\0';
    if (!acc || !*acc) { snprintf(err, errlen, "Account number is required."); return -1; }
    a = account_by_number(b, acc);
    if (!a && v_is_digits(acc, 16)) a = account_by_card(b, acc);
    if (!a) { snprintf(err, errlen, "No account matches that number."); return -1; }

    if (a->locked_until > now) {
        snprintf(err, errlen, "Too many failed PIN attempts. Try again in %lld seconds.",
                 a->locked_until - now);
        return -1;
    }
    if (a->status != ACC_ACTIVE) {
        snprintf(err, errlen, "This account is frozen. Contact the branch.");
        return -1;
    }
    security_hash_pin(pin, a->pin_salt, hash);
    if (!security_safe_equal(hash, a->pin_hash)) {
        a->failed_attempts++;
        if (a->failed_attempts >= PIN_MAX_FAILS) {
            a->locked_until = now + PIN_LOCK_SECONDS;
            a->failed_attempts = 0;
            bank_save_accounts(b);
            snprintf(err, errlen, "Too many failed PIN attempts. The account is locked for %d seconds.",
                     PIN_LOCK_SECONDS);
        } else {
            int left = PIN_MAX_FAILS - a->failed_attempts;
            bank_save_accounts(b);
            snprintf(err, errlen, "Incorrect PIN. %d attempt%s remaining.", left,
                     left == 1 ? "" : "s");
        }
        return -1;
    }
    if (a->failed_attempts != 0 || a->locked_until != 0) {
        a->failed_attempts = 0;
        a->locked_until = 0;
        bank_save_accounts(b);
    }
    if (out) *out = a;
    return 0;
}

int auth_change_pin(Bank *b, Account *a, const char *cur, const char *pin,
                    const char *confirm, char *err, size_t errlen)
{
    char cur_hash[HASH_LEN], new_hash[HASH_LEN];

    err[0] = '\0';
    if (!a) { snprintf(err, errlen, "Log in before changing the PIN."); return -1; }
    if (!v_is_digits(cur, 4)) { snprintf(err, errlen, "Enter your current 4-digit PIN."); return -1; }
    security_hash_pin(cur, a->pin_salt, cur_hash);
    if (!security_safe_equal(cur_hash, a->pin_hash)) {
        snprintf(err, errlen, "The current PIN is incorrect.");
        return -1;
    }
    if (!v_pin(pin)) {
        snprintf(err, errlen, "The new PIN must be 4 digits and must not repeat one digit.");
        return -1;
    }
    if (strcmp(cur, pin) == 0) {
        snprintf(err, errlen, "The new PIN must be different from the current PIN.");
        return -1;
    }
    if (!confirm || strcmp(pin, confirm) != 0) {
        snprintf(err, errlen, "The two new PIN entries do not match.");
        return -1;
    }
    security_make_salt(a->pin_salt);
    security_hash_pin(pin, a->pin_salt, new_hash);
    v_copy(a->pin_hash, sizeof a->pin_hash, new_hash);
    a->failed_attempts = 0;
    a->locked_until = 0;
    if (bank_save_accounts(b) != 0) {
        snprintf(err, errlen, "Could not save the new PIN. Try again.");
        return -1;
    }
    return 0;
}
