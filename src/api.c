/* Line-protocol bridge: the browser server talks to this process, and every
 * banking rule below runs in C. Input fields are separated by 0x1F bytes.
 * One JSON object goes back per request. */
#define _POSIX_C_SOURCE 200809L
#include "bank.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

#define SEP '\x1f'
#define MAX_FIELDS 10
#define FIELD_LEN 512

#define SESSION_IDLE_SECONDS 1800  /* 30 minutes */

typedef struct {
    char token[65];
    char account[ACC_LEN];
    int active;
    long long last_seen;
} Session;

static Bank bank;
static Session sessions[32];

static int session_expired(const Session *s)
{
    return s->active && now_epoch() - s->last_seen > SESSION_IDLE_SECONDS;
}

static void json_string(const char *s)
{
    putchar('"');
    for (; s && *s; s++) {
        unsigned char c = (unsigned char)*s;
        switch (c) {
        case '"':  fputs("\\\"", stdout); break;
        case '\\': fputs("\\\\", stdout); break;
        case '\n': fputs("\\n", stdout); break;
        case '\r': fputs("\\r", stdout); break;
        case '\t': fputs("\\t", stdout); break;
        default:
            if (c < 0x20) printf("\\u%04x", c);
            else putchar((char)c);
        }
    }
    putchar('"');
}

static void reply_error(const char *msg)
{
    fputs("{\"ok\":false,\"error\":", stdout);
    json_string(msg);
    fputs("}\n", stdout);
    fflush(stdout);
}

static void reply_ok_start(void) { fputs("{\"ok\":true", stdout); }

static void reply_end(void)
{
    fputs("}\n", stdout);
    fflush(stdout);
}

static void put_field_str(const char *key, const char *value)
{
    printf(",\"%s\":", key);
    json_string(value ? value : "");
}

static void put_field_num(const char *key, long long value)
{
    printf(",\"%s\":%lld", key, value);
}

static Session *session_by_token(const char *token)
{
    if (!token || !*token) return NULL;
    for (int i = 0; i < 32; i++) {
        if (sessions[i].active && strcmp(sessions[i].token, token) == 0) {
            if (session_expired(&sessions[i])) {
                memset(&sessions[i], 0, sizeof sessions[i]);
                return NULL;
            }
            sessions[i].last_seen = now_epoch();
            return &sessions[i];
        }
    }
    return NULL;
}

static Session *session_create(const char *account)
{
    for (int i = 0; i < 32; i++) {
        if (!sessions[i].active || session_expired(&sessions[i])) {
            memset(&sessions[i], 0, sizeof sessions[i]);
            security_random_hex(sessions[i].token, 32);
            v_copy(sessions[i].account, sizeof sessions[i].account, account);
            sessions[i].active = 1;
            sessions[i].last_seen = now_epoch();
            return &sessions[i];
        }
    }
    return NULL;
}

static void session_drop(const char *token)
{
    for (int i = 0; i < 32; i++) {
        if (sessions[i].active && strcmp(sessions[i].token, token) == 0) {
            memset(&sessions[i], 0, sizeof sessions[i]);
            return;
        }
    }
}

static const char *status_text(int s)
{
    switch (s) {
    case ACC_ACTIVE: return "Active";
    case ACC_FROZEN: return "Frozen";
    default:         return "Unknown";
    }
}

static void print_customer(Customer *c)
{
    fputs(",\"customer\":{\"id\":", stdout);
    json_string(c->customer_id);
    put_field_str("name", c->name);
    put_field_str("dob", c->dob);
    put_field_str("mobile", c->mobile);
    put_field_str("email", c->email);
    put_field_str("address", c->address);
    put_field_str("account", c->account_number);
    put_field_str("card", c->card_number);
    put_field_str("created_at", c->created_at);
    putchar('}');
}

static void print_account(Account *a)
{
    char masked[32], card_masked[32], balance[48];
    mask_account(a->account_number, masked, sizeof masked);
    mask_card(a->card_number, card_masked, sizeof card_masked);
    money_format(a->balance_paise, balance, sizeof balance, 1);
    fputs(",\"account\":{\"number\":", stdout);
    json_string(a->account_number);
    put_field_str("masked", masked);
    put_field_str("card_masked", card_masked);
    put_field_num("balance_paise", (long long)a->balance_paise);
    put_field_str("balance", balance);
    put_field_str("status", status_text(a->status));
    put_field_str("opened_at", a->opened_at);
    put_field_str("last_txn", a->last_txn_at);
    put_field_num("withdrawn_today_paise", (long long)a->withdrawn_today_paise);
    putchar('}');
}

static void print_txn_array(const Transaction *list, int n)
{
    fputs(",\"transactions\":[", stdout);
    for (int i = 0; i < n; i++) {
        const Transaction *t = &list[i];
        char amount[48], balance[48];
        money_format(t->amount_paise, amount, sizeof amount, 1);
        money_format(t->balance_after_paise, balance, sizeof balance, 1);
        if (i) putchar(',');
        putchar('{');
        fputs("\"id\":", stdout); json_string(t->txn_id);
        fputs(",\"reference\":", stdout); json_string(t->reference);
        fputs(",\"type\":", stdout); json_string(txn_type_name(t->type));
        printf(",\"type_code\":%d", t->type);
        fputs(",\"date\":", stdout); json_string(t->timestamp);
        printf(",\"amount_paise\":%lld", (long long)t->amount_paise);
        fputs(",\"amount\":", stdout); json_string(amount);
        printf(",\"balance_paise\":%lld", (long long)t->balance_after_paise);
        fputs(",\"balance\":", stdout); json_string(balance);
        fputs(",\"direction\":", stdout);
        json_string((t->type == TX_DEPOSIT || t->type == TX_TRANSFER_IN) ? "credit" : "debit");
        fputs(",\"status\":", stdout); json_string(t->status);
        fputs(",\"related\":", stdout); json_string(t->related_account);
        putchar('}');
    }
    putchar(']');
}

static void print_receipt(const Transaction *t, const char *related_name)
{
    char amount[48], balance[48], masked[32];
    money_format(t->amount_paise, amount, sizeof amount, 1);
    money_format(t->balance_after_paise, balance, sizeof balance, 1);
    mask_account(t->account_number, masked, sizeof masked);
    fputs(",\"receipt\":{", stdout);
    fputs("\"id\":", stdout); json_string(t->txn_id);
    fputs(",\"reference\":", stdout); json_string(t->reference);
    fputs(",\"type\":", stdout); json_string(txn_type_name(t->type));
    fputs(",\"date\":", stdout); json_string(t->timestamp);
    printf(",\"amount_paise\":%lld", (long long)t->amount_paise);
    fputs(",\"amount\":", stdout); json_string(amount);
    printf(",\"balance_paise\":%lld", (long long)t->balance_after_paise);
    fputs(",\"balance\":", stdout); json_string(balance);
    fputs(",\"status\":", stdout); json_string(t->status);
    fputs(",\"account\":", stdout); json_string(masked);
    fputs(",\"related\":", stdout); json_string(t->related_account);
    fputs(",\"related_name\":", stdout); json_string(related_name ? related_name : "");
    putchar('}');
}

static int require(Session **s, const char *token, Account **a)
{
    *s = session_by_token(token);
    if (!*s) { reply_error("Your session has ended. Please log in again."); return 0; }
    *a = account_by_number(&bank, (*s)->account);
    if (!*a) { reply_error("The account for this session no longer exists."); return 0; }
    return 1;
}

static void cmd_register(char f[][FIELD_LEN])
{
    RegisterInput in;
    Customer c;
    char err[224];
    Session *s;

    if (strlen(f[2]) >= NAME_LEN) { reply_error("The name is too long."); return; }
    if (strlen(f[5]) >= EMAIL_LEN) { reply_error("The email address is too long."); return; }
    if (strlen(f[6]) >= ADDR_LEN) { reply_error("The address is too long."); return; }

    memset(&in, 0, sizeof in);
    v_copy(in.name, sizeof in.name, f[2]);
    v_copy(in.dob, sizeof in.dob, f[3]);
    v_copy(in.mobile, sizeof in.mobile, f[4]);
    v_copy(in.email, sizeof in.email, f[5]);
    v_copy(in.address, sizeof in.address, f[6]);
    v_copy(in.pin, sizeof in.pin, f[7]);

    if (customer_register(&bank, &in, &c, err, sizeof err) != 0) {
        reply_error(err);
        return;
    }
    s = session_create(c.account_number);
    if (!s) {
        reply_error("Registration succeeded, but no session slot is free. Please log in.");
        return;
    }
    reply_ok_start();
    put_field_str("token", s->token);
    print_customer(&c);
    print_account(account_by_number(&bank, c.account_number));
    put_field_str("message", "Account opened. Your card and account are now active.");
    reply_end();
}

static void cmd_login(char f[][FIELD_LEN])
{
    Account *a;
    Session *s;
    char err[224];

    if (auth_login(&bank, f[2], f[3], &a, err, sizeof err) != 0) {
        reply_error(err);
        return;
    }
    s = session_create(a->account_number);
    if (!s) { reply_error("No session slot is free. Please try again later."); return; }
    reply_ok_start();
    put_field_str("token", s->token);
    print_customer(customer_by_account(&bank, a->account_number));
    print_account(a);
    put_field_str("message", "Signed in.");
    reply_end();
}

static void cmd_balance(const char *token)
{
    Session *s;
    Account *a;
    Customer *c;
    char masked[32], balance[48], card_masked[32];
    char used_s[48], left_s[48], limit_s[48];

    if (!require(&s, token, &a)) return;
    c = customer_by_account(&bank, a->account_number);
    mask_account(a->account_number, masked, sizeof masked);
    mask_card(a->card_number, card_masked, sizeof card_masked);
    money_format(a->balance_paise, balance, sizeof balance, 1);
    money_format(a->withdrawn_today_paise, used_s, sizeof used_s, 1);
    money_format(DAILY_LIMIT_PAISE - a->withdrawn_today_paise, left_s, sizeof left_s, 1);
    money_format(DAILY_LIMIT_PAISE, limit_s, sizeof limit_s, 1);
    reply_ok_start();
    if (c) put_field_str("name", c->name);
    put_field_str("account", a->account_number);
    put_field_str("account_masked", masked);
    put_field_str("card_masked", card_masked);
    put_field_num("balance_paise", (long long)a->balance_paise);
    put_field_str("balance", balance);
    put_field_str("status", status_text(a->status));
    put_field_str("last_txn", a->last_txn_at);
    put_field_num("daily_limit_paise", DAILY_LIMIT_PAISE);
    put_field_str("daily_limit", limit_s);
    put_field_num("withdrawn_today_paise", (long long)a->withdrawn_today_paise);
    put_field_str("withdrawn_today", used_s);
    put_field_num("daily_remaining_paise",
                  (long long)(DAILY_LIMIT_PAISE - a->withdrawn_today_paise));
    put_field_str("daily_remaining", left_s);
    reply_end();
}

static void cmd_withdraw(const char *token, const char *amount_in)
{
    Session *s;
    Account *a;
    int64_t paise;
    char err[224];
    Transaction t;

    if (!require(&s, token, &a)) return;
    if (v_parse_amount(amount_in, &paise, err, sizeof err) != 0) { reply_error(err); return; }
    if (account_withdraw(&bank, a, paise, &t, err, sizeof err) != 0) { reply_error(err); return; }
    reply_ok_start();
    print_receipt(&t, "");
    print_account(a);
    put_field_str("message", "Cash dispensed. Collect your receipt.");
    reply_end();
}

static void cmd_deposit(const char *token, const char *amount_in)
{
    Session *s;
    Account *a;
    int64_t paise;
    char err[224];
    Transaction t;

    if (!require(&s, token, &a)) return;
    if (v_parse_amount(amount_in, &paise, err, sizeof err) != 0) { reply_error(err); return; }
    if (account_deposit(&bank, a, paise, &t, err, sizeof err) != 0) { reply_error(err); return; }
    reply_ok_start();
    print_receipt(&t, "");
    print_account(a);
    put_field_str("message", "Deposit credited to your account.");
    reply_end();
}

static void cmd_lookup(const char *token, const char *target)
{
    Session *s;
    Account *a;
    Account *r;
    Customer *rc;

    if (!require(&s, token, &a)) return;
    if (!target || !*target) { reply_error("Enter a recipient account number."); return; }
    if (strcmp(target, a->account_number) == 0) {
        reply_error("You cannot transfer money to the same account.");
        return;
    }
    r = account_by_number(&bank, target);
    if (!r) { reply_error("No registered account matches the recipient number."); return; }
    rc = customer_by_account(&bank, target);
    reply_ok_start();
    put_field_str("account", r->account_number);
    put_field_str("name", rc ? rc->name : "");
    put_field_str("status", status_text(r->status));
    reply_end();
}

static void cmd_transfer(const char *token, const char *target, const char *amount_in)
{
    Session *s;
    Account *a;
    int64_t paise;
    char err[224];
    TransferResult res;
    Customer *rc;

    if (!require(&s, token, &a)) return;
    if (v_parse_amount(amount_in, &paise, err, sizeof err) != 0) { reply_error(err); return; }
    transfer_execute(&bank, a, target, paise, &res);
    if (res.status != 0) { reply_error(res.err); return; }
    rc = customer_by_account(&bank, target);
    reply_ok_start();
    print_receipt(&res.sender_txn, rc ? rc->name : "");
    print_account(a);
    put_field_str("message", "Transfer completed.");
    reply_end();
}

static void cmd_change_pin(char f[][FIELD_LEN], const char *token)
{
    Session *s;
    Account *a;
    char err[224];

    if (!require(&s, token, &a)) return;
    if (auth_change_pin(&bank, a, f[2], f[3], f[4], err, sizeof err) != 0) {
        reply_error(err);
        return;
    }
    reply_ok_start();
    put_field_str("message", "Your ATM PIN has been changed.");
    reply_end();
}

static void cmd_history(char f[][FIELD_LEN], const char *token)
{
    Session *s;
    Account *a;
    TxnFilter filter;
    Transaction page[16];
    int total = 0, n;

    if (!require(&s, token, &a)) return;
    memset(&filter, 0, sizeof filter);
    filter.account = a->account_number;
    filter.type = atoi(f[2]);
    if (filter.type < 0 || filter.type > 4) filter.type = 0;
    v_copy(filter.from, sizeof filter.from, f[3]);
    v_copy(filter.to, sizeof filter.to, f[4]);
    filter.page_size = 8;
    filter.page = atoi(f[7]);
    if (filter.page < 1) filter.page = 1;
    if (filter.page > 100000) filter.page = 100000;

    if (f[5][0]) {
        char err[128];
        if (v_parse_amount(f[5], &filter.min_paise, err, sizeof err) != 0) { reply_error(err); return; }
    }
    if (f[6][0]) {
        char err[128];
        if (v_parse_amount(f[6], &filter.max_paise, err, sizeof err) != 0) { reply_error(err); return; }
    }

    n = txn_query(&bank, &filter, page, 8, &total);
    reply_ok_start();
    printf(",\"page\":%d", filter.page);
    printf(",\"page_size\":%d", filter.page_size);
    printf(",\"total\":%d", total);
    printf(",\"pages\":%d", (total + filter.page_size - 1) / filter.page_size);
    print_txn_array(page, n);
    reply_end();
}

static void cmd_mini(const char *token)
{
    Session *s;
    Account *a;
    Customer *c;
    Transaction list[10];
    int n;

    if (!require(&s, token, &a)) return;
    c = customer_by_account(&bank, a->account_number);
    n = txn_mini(&bank, a->account_number, list, 10);
    reply_ok_start();
    put_field_str("name", c ? c->name : "");
    {
        char stamp[TIME_LEN];
        now_stamp(stamp);
        put_field_str("generated", stamp);
    }
    print_account(a);
    print_txn_array(list, n);
    reply_end();
}

static void cmd_profile(const char *token)
{
    Session *s;
    Account *a;
    Customer *c;

    if (!require(&s, token, &a)) return;
    c = customer_by_account(&bank, a->account_number);
    if (!c) { reply_error("Customer record not found."); return; }
    reply_ok_start();
    print_customer(c);
    print_account(a);
    reply_end();
}

static void cmd_stats(const char *token)
{
    Session *s;
    Account *a;
    Customer *c;
    int64_t dep, wd;
    int count;
    char dep_s[48], wd_s[48], bal[48], used_s[48], left_s[48], limit_s[48];

    if (!require(&s, token, &a)) return;
    c = customer_by_account(&bank, a->account_number);
    txn_totals(&bank, a->account_number, &dep, &wd, &count);
    money_format(dep, dep_s, sizeof dep_s, 1);
    money_format(wd, wd_s, sizeof wd_s, 1);
    money_format(a->balance_paise, bal, sizeof bal, 1);
    money_format(a->withdrawn_today_paise, used_s, sizeof used_s, 1);
    money_format(DAILY_LIMIT_PAISE - a->withdrawn_today_paise, left_s, sizeof left_s, 1);
    money_format(DAILY_LIMIT_PAISE, limit_s, sizeof limit_s, 1);
    reply_ok_start();
    put_field_str("name", c ? c->name : "");
    put_field_num("balance_paise", (long long)a->balance_paise);
    put_field_str("balance", bal);
    put_field_num("total_deposits_paise", (long long)dep);
    put_field_str("total_deposits", dep_s);
    put_field_num("total_withdrawals_paise", (long long)wd);
    put_field_str("total_withdrawals", wd_s);
    printf(",\"transaction_count\":%d", count);
    put_field_num("daily_limit_paise", DAILY_LIMIT_PAISE);
    put_field_str("daily_limit", limit_s);
    put_field_num("withdrawn_today_paise", (long long)a->withdrawn_today_paise);
    put_field_str("withdrawn_today", used_s);
    put_field_num("daily_remaining_paise",
                  (long long)(DAILY_LIMIT_PAISE - a->withdrawn_today_paise));
    put_field_str("daily_remaining", left_s);
    print_account(a);
    reply_end();
}

static void handle(char *line)
{
    char fields[MAX_FIELDS][FIELD_LEN];
    int nf = 0;
    char *p = line;
    char *token;

    memset(fields, 0, sizeof fields);
    while (nf < MAX_FIELDS) {
        char *sep = strchr(p, SEP);
        size_t len;
        if (sep) *sep = '\0';
        len = strlen(p);
        if (len >= FIELD_LEN) len = FIELD_LEN - 1;
        memcpy(fields[nf], p, len);
        fields[nf][len] = '\0';
        nf++;
        if (!sep) break;
        p = sep + 1;
    }
    if (nf < 2) { reply_error("Malformed request."); return; }

    token = fields[0];
    if (strcmp(fields[1], "PING") == 0) {
        reply_ok_start();
        put_field_str("message", "ATM banking engine is running.");
        reply_end();
        return;
    }
    if (strcmp(fields[1], "REGISTER") == 0) { cmd_register(fields); return; }
    if (strcmp(fields[1], "LOGIN") == 0) { cmd_login(fields); return; }
    if (strcmp(fields[1], "LOGOUT") == 0) {
        session_drop(token);
        reply_ok_start();
        put_field_str("message", "Signed out.");
        reply_end();
        return;
    }
    if (strcmp(fields[1], "BALANCE") == 0) { cmd_balance(token); return; }
    if (strcmp(fields[1], "WITHDRAW") == 0) { cmd_withdraw(token, fields[2]); return; }
    if (strcmp(fields[1], "DEPOSIT") == 0) { cmd_deposit(token, fields[2]); return; }
    if (strcmp(fields[1], "LOOKUP") == 0) { cmd_lookup(token, fields[2]); return; }
    if (strcmp(fields[1], "TRANSFER") == 0) { cmd_transfer(token, fields[2], fields[3]); return; }
    if (strcmp(fields[1], "CHANGE_PIN") == 0) { cmd_change_pin(fields, token); return; }
    if (strcmp(fields[1], "HISTORY") == 0) { cmd_history(fields, token); return; }
    if (strcmp(fields[1], "MINI") == 0) { cmd_mini(token); return; }
    if (strcmp(fields[1], "PROFILE") == 0) { cmd_profile(token); return; }
    if (strcmp(fields[1], "STATS") == 0) { cmd_stats(token); return; }
    reply_error("Unknown command.");
}

int main(void)
{
    char *line = NULL;
    size_t cap = 0;
    ssize_t len;

    if (bank_boot(&bank) != 0) {
        fprintf(stderr, "Cannot start the banking engine.\n");
        return 1;
    }
    while ((len = getline(&line, &cap, stdin)) != -1) {
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';
        if (len == 0) continue;
        handle(line);
    }
    free(line);
    return 0;
}
