/* Input validation and money/time formatting. */
#define _POSIX_C_SOURCE 200809L
#include "bank.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <limits.h>

void v_copy(char *dst, size_t size, const char *src)
{
    size_t n;
    if (!size) return;
    if (!src) src = "";
    n = strlen(src);
    if (n >= size) n = size - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

void v_trim(char *s)
{
    char *p = s;
    size_t n;
    while (*p && isspace((unsigned char)*p)) p++;
    if (p != s) memmove(s, p, strlen(p) + 1);
    n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n - 1])) s[--n] = '\0';
}

int v_is_digits(const char *s, size_t n)
{
    size_t i;
    if (!s || strlen(s) != n) return 0;
    for (i = 0; i < n; i++) if (!isdigit((unsigned char)s[i])) return 0;
    return 1;
}

int v_mobile(const char *s)
{
    if (!v_is_digits(s, 10)) return 0;
    return s[0] >= '6' && s[0] <= '9';
}

int v_email(const char *s)
{
    const char *at, *dot, *p;
    size_t len = strlen(s);
    if (len < 6 || len >= EMAIL_LEN) return 0;
    at = strchr(s, '@');
    if (!at || at == s) return 0;
    if (strchr(at + 1, '@')) return 0;
    dot = strrchr(at + 1, '.');
    if (!dot || dot == at + 1 || dot[1] == '\0') return 0;
    if (strlen(dot + 1) < 2) return 0;
    for (p = s; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == ' ' || c == '\t' || c < 0x20 || c == 0x7f) return 0;
    }
    return 1;
}

static int leap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

int v_dob(const char *s)
{
    static const int mdays[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    int y, m, d, dim;
    time_t t = time(NULL);
    struct tm *tm = localtime(&t);
    int cy, cm, cd;
    if (!s || strlen(s) != 10) return 0;
    if (s[4] != '-' || s[7] != '-') return 0;
    if (!isdigit((unsigned char)s[0]) || !isdigit((unsigned char)s[1]) ||
        !isdigit((unsigned char)s[2]) || !isdigit((unsigned char)s[3]) ||
        !isdigit((unsigned char)s[5]) || !isdigit((unsigned char)s[6]) ||
        !isdigit((unsigned char)s[8]) || !isdigit((unsigned char)s[9])) return 0;
    y = (s[0]-'0')*1000 + (s[1]-'0')*100 + (s[2]-'0')*10 + (s[3]-'0');
    m = (s[5]-'0')*10 + (s[6]-'0');
    d = (s[8]-'0')*10 + (s[9]-'0');
    if (y < 1900 || m < 1 || m > 12) return 0;
    dim = mdays[m - 1] + (m == 2 && leap(y) ? 1 : 0);
    if (d < 1 || d > dim) return 0;
    if (!tm) return 0;
    cy = tm->tm_year + 1900; cm = tm->tm_mon + 1; cd = tm->tm_mday;
    if (y > cy || (y == cy && (m > cm || (m == cm && d > cd)))) return 0;
    return 1;
}

int v_pin(const char *s)
{
    if (!v_is_digits(s, 4)) return 0;
    /* Reject weak repeated PINs such as 0000 or 1111. */
    if (s[0] == s[1] && s[1] == s[2] && s[2] == s[3]) return 0;
    return 1;
}

int v_parse_amount(const char *in, int64_t *paise, char *err, size_t errlen)
{
    char buf[40];
    const char *p;
    int64_t whole = 0, frac = 0;
    int digits = 0, dec = 0, seen_dot = 0;

    if (!in || !*in) { snprintf(err, errlen, "Amount is required."); return -1; }
    v_copy(buf, sizeof buf, in);
    v_trim(buf);
    if (!buf[0]) { snprintf(err, errlen, "Amount is required."); return -1; }

    p = buf;
    if (*p == '-' ) { snprintf(err, errlen, "Amount cannot be negative."); return -1; }
    if (*p == '+') p++;
    for (; *p; p++) {
        if (isdigit((unsigned char)*p)) {
            if (seen_dot) {
                if (dec >= 2) { snprintf(err, errlen, "Use at most 2 decimal places."); return -1; }
                frac = frac * 10 + (*p - '0');
                dec++;
            } else {
                if (digits >= 12) { snprintf(err, errlen, "Amount is too large."); return -1; }
                whole = whole * 10 + (*p - '0');
                digits++;
            }
        } else if (*p == '.' && !seen_dot) {
            seen_dot = 1;
        } else if (*p == ',' || *p == ' ') {
            continue;
        } else {
            snprintf(err, errlen, "Enter a valid numeric amount.");
            return -1;
        }
    }
    if (digits == 0) { snprintf(err, errlen, "Enter a valid numeric amount."); return -1; }
    if (seen_dot && dec == 0) { snprintf(err, errlen, "Enter a valid numeric amount."); return -1; }
    if (dec == 1) frac *= 10;
    if (whole > MAX_TXN_PAISE / 100) { snprintf(err, errlen, "Amount is too large."); return -1; }
    *paise = whole * 100 + frac;
    if (*paise <= 0) { snprintf(err, errlen, "Amount must be greater than zero."); return -1; }
    if (*paise > MAX_TXN_PAISE) { snprintf(err, errlen, "Amount exceeds the per-transaction limit."); return -1; }
    return 0;
}

void money_format(int64_t paise, char *out, size_t n, int symbol)
{
    char num[40], grouped[48];
    int64_t rupees = paise / 100;
    int64_t frac = paise % 100;
    int len, i, g = 0, count = 0;
    const char *src = num;

    if (paise < 0) {
        snprintf(out, n, symbol ? "-Rs %lld.%02lld" : "-%lld.%02lld",
                 (long long)(-rupees), (long long)(-frac));
        return;
    }
    snprintf(num, sizeof num, "%lld", (long long)rupees);
    len = (int)strlen(num);
    /* Indian grouping: last three digits, then groups of two. */
    for (i = len - 1; i >= 0; i--) {
        grouped[g++] = num[i];
        count++;
        if (count == 3 || (i > 0 && count > 3 && (count - 3) % 2 == 0)) {
            if (i > 0) grouped[g++] = ',';
        }
    }
    grouped[g] = '\0';
    for (i = 0; i < g / 2; i++) {
        char t = grouped[i];
        grouped[i] = grouped[g - 1 - i];
        grouped[g - 1 - i] = t;
    }
    src = grouped;
    if (symbol) snprintf(out, n, "Rs %s.%02lld", src, (long long)frac);
    else snprintf(out, n, "%s.%02lld", src, (long long)frac);
}

void mask_account(const char *acc, char *out, size_t n)
{
    size_t len = strlen(acc);
    if (len <= 4) { v_copy(out, n, acc); return; }
    snprintf(out, n, "XXXX XXXX %s", acc + len - 4);
}

void mask_card(const char *card, char *out, size_t n)
{
    size_t len = strlen(card);
    if (len < 4) { v_copy(out, n, card); return; }
    snprintf(out, n, "XXXX XXXX XXXX %s", card + len - 4);
}

void now_stamp(char out[TIME_LEN])
{
    time_t t = time(NULL);
    struct tm tm;
    if (localtime_r(&t, &tm)) strftime(out, TIME_LEN, "%Y-%m-%d %H:%M:%S", &tm);
    else v_copy(out, TIME_LEN, "1970-01-01 00:00:00");
}

void now_date(char out[DATE_LEN])
{
    time_t t = time(NULL);
    struct tm tm;
    if (localtime_r(&t, &tm)) strftime(out, DATE_LEN, "%Y-%m-%d", &tm);
    else v_copy(out, DATE_LEN, "1970-01-01");
}

long long now_epoch(void) { return (long long)time(NULL); }
