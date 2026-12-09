/* ATM SYSTEM - shared banking engine header.
 * All money values are stored as paise (1 rupee = 100 paise) in int64_t.
 */
#ifndef BANK_H
#define BANK_H

#include <stdint.h>
#include <stddef.h>

#define MAX_CUSTOMERS     256
#define MAX_TRANSACTIONS  4096

#define NAME_LEN    64
#define DATE_LEN    12   /* YYYY-MM-DD */
#define MOBILE_LEN  16
#define EMAIL_LEN   96
#define ADDR_LEN    161
#define ACC_LEN     16
#define CARD_LEN    24
#define ID_LEN      16
#define REF_LEN     28
#define SALT_LEN    17   /* 16 hex chars + NUL */
#define HASH_LEN    65   /* 64 hex chars + NUL */
#define TIME_LEN    20   /* YYYY-MM-DD HH:MM:SS */
#define NOTE_LEN    64

#define INITIAL_BALANCE_PAISE  250000LL      /* Rs 2,500 */
#define DAILY_LIMIT_PAISE      2500000LL     /* Rs 25,000 */
#define MIN_WITHDRAW_PAISE     10000LL       /* Rs 100 */
#define DENOMINATION_PAISE     10000LL       /* multiples of Rs 100 */
#define MAX_TXN_PAISE          50000000LL    /* Rs 5,00,000 */
#define PIN_MAX_FAILS          3
#define PIN_LOCK_SECONDS       60

enum { ACC_ACTIVE = 0, ACC_FROZEN = 1 };
enum { TX_WITHDRAW = 1, TX_DEPOSIT = 2, TX_TRANSFER_OUT = 3, TX_TRANSFER_IN = 4 };

typedef struct {
    char customer_id[ID_LEN];
    char name[NAME_LEN];
    char dob[DATE_LEN];
    char mobile[MOBILE_LEN];
    char email[EMAIL_LEN];
    char address[ADDR_LEN];
    char account_number[ACC_LEN];
    char card_number[CARD_LEN];
    char created_at[TIME_LEN];
} Customer;

typedef struct {
    char account_number[ACC_LEN];
    char customer_id[ID_LEN];
    char card_number[CARD_LEN];
    char pin_salt[SALT_LEN];
    char pin_hash[HASH_LEN];
    int64_t balance_paise;
    int status;
    int failed_attempts;
    long long locked_until;      /* epoch seconds */
    int64_t withdrawn_today_paise;
    char last_withdraw_date[DATE_LEN];
    char opened_at[TIME_LEN];
    char last_txn_at[TIME_LEN];
} Account;

typedef struct {
    char txn_id[REF_LEN];
    char account_number[ACC_LEN];
    int type;
    int64_t amount_paise;
    int64_t balance_after_paise;
    char timestamp[TIME_LEN];
    char status[12];
    char related_account[ACC_LEN];
    char reference[REF_LEN];
} Transaction;

/* Write-ahead entry for a transfer that is not yet committed. */
typedef struct {
    int active;
    char reference[REF_LEN];
    char sender[ACC_LEN];
    char receiver[ACC_LEN];
    int64_t amount_paise;
    int64_t sender_before;
    int64_t receiver_before;
    char created_at[TIME_LEN];
} JournalEntry;

typedef struct {
    Customer customers[MAX_CUSTOMERS];
    int customer_count;
    Account accounts[MAX_CUSTOMERS];
    int account_count;
    Transaction txns[MAX_TRANSACTIONS];
    int txn_count;
    JournalEntry journal;
} Bank;

typedef struct {
    char name[NAME_LEN];
    char dob[DATE_LEN];
    char mobile[MOBILE_LEN];
    char email[EMAIL_LEN];
    char address[ADDR_LEN];
    char pin[8];
} RegisterInput;

/* validation.c */
void v_copy(char *dst, size_t size, const char *src);
void v_trim(char *s);
int  v_is_digits(const char *s, size_t n);
int  v_mobile(const char *s);
int  v_email(const char *s);
int  v_dob(const char *s);
int  v_pin(const char *s);
int  v_parse_amount(const char *in, int64_t *paise, char *err, size_t errlen);
void money_format(int64_t paise, char *out, size_t n, int symbol);
void mask_account(const char *acc, char *out, size_t n);
void mask_card(const char *card, char *out, size_t n);
void now_stamp(char out[TIME_LEN]);
void now_date(char out[DATE_LEN]);
long long now_epoch(void);

/* security.c */
void security_sha256(const void *data, size_t len, unsigned char out[32]);
void security_random_hex(char *out, size_t hex_chars);
void security_hash_pin(const char *pin, const char *salt, char out[HASH_LEN]);
void security_make_salt(char out[SALT_LEN]);
int  security_safe_equal(const char *a, const char *b);

/* storage.c */
const char *bank_dir(void);
int  bank_boot(Bank *b);
int  bank_save_customers(const Bank *b);
int  bank_save_accounts(const Bank *b);
int  bank_save_txns(const Bank *b);
int  bank_save_journal(const Bank *b);

/* customer.c */
Customer *customer_by_account(Bank *b, const char *acc);
Customer *customer_by_id(Bank *b, const char *id);
int  customer_register(Bank *b, const RegisterInput *in, Customer *out,
                       char *err, size_t errlen);

/* authentication.c */
Account *account_by_number(Bank *b, const char *acc);
Account *account_by_card(Bank *b, const char *card);
int  auth_login(Bank *b, const char *acc, const char *pin, Account **out,
                char *err, size_t errlen);
int  auth_change_pin(Bank *b, Account *a, const char *cur, const char *pin,
                     const char *confirm, char *err, size_t errlen);

/* account.c */
int  account_withdraw(Bank *b, Account *a, int64_t paise, Transaction *out,
                      char *err, size_t errlen);
int  account_deposit(Bank *b, Account *a, int64_t paise, Transaction *out,
                     char *err, size_t errlen);

/* transactions.c */
int  txn_add(Bank *b, const char *acc, int type, int64_t paise,
             int64_t balance_after, const char *status, const char *related,
             const char *reference, Transaction *out);
const char *txn_type_name(int type);

typedef struct {
    const char *account;
    int type;               /* 0 = all */
    char from[DATE_LEN];    /* empty = no bound */
    char to[DATE_LEN];
    int64_t min_paise;      /* 0 = no bound */
    int64_t max_paise;
    int page;
    int page_size;
} TxnFilter;

int  txn_query(const Bank *b, const TxnFilter *f, Transaction *out, int maxout,
               int *total);
int  txn_mini(const Bank *b, const char *acc, Transaction *out, int maxout);
void txn_totals(const Bank *b, const char *acc, int64_t *deposits,
                int64_t *withdrawals, int *count);

/* transfer.c */
typedef struct {
    int status; /* 0 ok, -1 failed */
    char err[224];
    Transaction sender_txn;
    Transaction receiver_txn;
    int64_t sender_balance;
    int64_t receiver_balance;
} TransferResult;

void transfer_execute(Bank *b, Account *sender, const char *receiver_acc,
                      int64_t paise, TransferResult *res);

/* receipt.c */
void receipt_print(const char *kind, const Transaction *t, const char *name,
                   const char *account, const char *related, const char *title);

/* helpers shared by api.c and main.c */
int  bank_account_active(const Account *a);

#endif
