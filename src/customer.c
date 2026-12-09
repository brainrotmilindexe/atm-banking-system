/* Customer registration: validation, unique identifiers, salted PIN storage. */
#include "bank.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static int name_ok(const char *s)
{
    size_t i, len = strlen(s);
    int letters = 0;
    if (len < 3 || len >= NAME_LEN) return 0;
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (isalpha(c)) letters++;
        else if (c != ' ' && c != '.' && c != '\'' && c != '-') return 0;
    }
    return letters > 0;
}

static int acc_exists(const Bank *b, const char *acc)
{
    for (int i = 0; i < b->account_count; i++)
        if (strcmp(b->accounts[i].account_number, acc) == 0) return 1;
    return 0;
}

static int card_exists(const Bank *b, const char *card)
{
    for (int i = 0; i < b->account_count; i++)
        if (strcmp(b->accounts[i].card_number, card) == 0) return 1;
    return 0;
}

static int id_exists(const Bank *b, const char *id)
{
    for (int i = 0; i < b->customer_count; i++)
        if (strcmp(b->customers[i].customer_id, id) == 0) return 1;
    return 0;
}

/* Fill `digits` random digits after an optional prefix. The buffer holds the
 * 32 hex characters plus the terminating NUL that security_random_hex adds. */
static void gen_digits(char *out, size_t digits, size_t prefix)
{
    char randbuf[33];
    security_random_hex(randbuf, 32);
    for (size_t i = 0; i < digits; i++) {
        unsigned char c = (unsigned char)randbuf[i % 32];
        out[prefix + i] = (char)('0' + (c % 10));
    }
    out[prefix + digits] = '\0';
}

Customer *customer_by_account(Bank *b, const char *acc)
{
    for (int i = 0; i < b->customer_count; i++)
        if (strcmp(b->customers[i].account_number, acc) == 0) return &b->customers[i];
    return NULL;
}

Customer *customer_by_id(Bank *b, const char *id)
{
    for (int i = 0; i < b->customer_count; i++)
        if (strcmp(b->customers[i].customer_id, id) == 0) return &b->customers[i];
    return NULL;
}

int customer_register(Bank *b, const RegisterInput *in, Customer *out,
                      char *err, size_t errlen)
{
    Customer c;
    Account a;
    char customer_id[ID_LEN] = "CUS";
    char account_no[ACC_LEN];
    char card_no[CARD_LEN];

    err[0] = '\0';
    if (b->customer_count >= MAX_CUSTOMERS || b->account_count >= MAX_CUSTOMERS) {
        snprintf(err, errlen, "The simulation has reached its customer capacity.");
        return -1;
    }
    if (!name_ok(in->name)) {
        snprintf(err, errlen, "Enter a full name using letters and spaces (3 to 63 characters).");
        return -1;
    }
    if (!v_dob(in->dob)) {
        snprintf(err, errlen, "Enter a valid date of birth as YYYY-MM-DD.");
        return -1;
    }
    if (!v_mobile(in->mobile)) {
        snprintf(err, errlen, "Enter a valid 10-digit Indian mobile number.");
        return -1;
    }
    if (!v_email(in->email)) {
        snprintf(err, errlen, "Enter a valid email address.");
        return -1;
    }
    if (strlen(in->address) < 10) {
        snprintf(err, errlen, "Enter a residential address of at least 10 characters.");
        return -1;
    }
    if (strlen(in->address) >= ADDR_LEN) {
        snprintf(err, errlen, "The address is too long.");
        return -1;
    }
    for (const char *p = in->address; *p; p++) {
        if ((unsigned char)*p < 0x20 || *p == 0x7f) {
            snprintf(err, errlen, "The address contains an unsupported character.");
            return -1;
        }
    }
    if (!v_pin(in->pin)) {
        snprintf(err, errlen, "The PIN must be 4 digits and must not repeat one digit.");
        return -1;
    }
    for (int i = 0; i < b->customer_count; i++) {
        if (strcmp(b->customers[i].mobile, in->mobile) == 0) {
            snprintf(err, errlen, "A customer with this mobile number already exists.");
            return -1;
        }
        if (strcmp(b->customers[i].email, in->email) == 0) {
            snprintf(err, errlen, "A customer with this email address already exists.");
            return -1;
        }
    }

    memset(&c, 0, sizeof c);
    memset(&a, 0, sizeof a);

    do {
        gen_digits(customer_id, 6, 3);
    } while (id_exists(b, customer_id));

    do {
        gen_digits(account_no, 12, 0);
        account_no[0] = '5';
        account_no[1] = '0';
    } while (acc_exists(b, account_no));

    do {
        gen_digits(card_no, 16, 0);
        card_no[0] = '4';
    } while (card_exists(b, card_no));

    v_copy(c.customer_id, sizeof c.customer_id, customer_id);
    v_copy(c.name, sizeof c.name, in->name);
    v_copy(c.dob, sizeof c.dob, in->dob);
    v_copy(c.mobile, sizeof c.mobile, in->mobile);
    v_copy(c.email, sizeof c.email, in->email);
    v_copy(c.address, sizeof c.address, in->address);
    v_copy(c.account_number, sizeof c.account_number, account_no);
    v_copy(c.card_number, sizeof c.card_number, card_no);
    now_stamp(c.created_at);

    v_copy(a.account_number, sizeof a.account_number, account_no);
    v_copy(a.customer_id, sizeof a.customer_id, customer_id);
    v_copy(a.card_number, sizeof a.card_number, card_no);
    security_make_salt(a.pin_salt);
    security_hash_pin(in->pin, a.pin_salt, a.pin_hash);
    a.balance_paise = INITIAL_BALANCE_PAISE;
    a.status = ACC_ACTIVE;
    a.failed_attempts = 0;
    a.locked_until = 0;
    a.withdrawn_today_paise = 0;
    now_date(a.last_withdraw_date);
    now_stamp(a.opened_at);
    v_copy(a.last_txn_at, sizeof a.last_txn_at, "No transactions yet");

    b->customers[b->customer_count++] = c;
    b->accounts[b->account_count++] = a;

    if (bank_save_customers(b) != 0 || bank_save_accounts(b) != 0) {
        b->customer_count--;
        b->account_count--;
        snprintf(err, errlen, "Could not write the customer record. Please try again.");
        return -1;
    }

    if (out) *out = c;
    return 0;
}
