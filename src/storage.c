/* Binary record storage with checksums, atomic replace, backups and a
 * write-ahead journal for transfers. */
#define _POSIX_C_SOURCE 200809L
#include "bank.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <errno.h>

typedef struct {
    char magic[8];
    uint32_t version;
    uint32_t count;
    uint32_t checksum;
    uint32_t reserved;
} FileHeader;

static const char *MAGIC_CUST = "ATMCU001";
static const char *MAGIC_ACCT = "ATMAC001";
static const char *MAGIC_TXNS = "ATMTX001";
static const char *MAGIC_JRNL = "ATMJR001";

const char *bank_dir(void)
{
    const char *e = getenv("ATM_DATA_DIR");
    return (e && *e) ? e : "data";
}

static int path_for(const char *name, char *out, size_t n)
{
    int r = snprintf(out, n, "%s/%s", bank_dir(), name);
    return (r > 0 && (size_t)r < n) ? 0 : -1;
}

static uint32_t fnv32(const void *data, size_t len)
{
    const unsigned char *p = (const unsigned char *)data;
    uint32_t h = 2166136261u;
    size_t i;
    for (i = 0; i < len; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

static int write_atomic(const char *path, const char *magic,
                        const void *recs, size_t recsize, uint32_t count)
{
    char tmp[512], bak[512];
    FileHeader h;
    FILE *f;

    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp) return -1;
    if (snprintf(bak, sizeof bak, "%s.bak", path) >= (int)sizeof bak) return -1;

    memset(&h, 0, sizeof h);
    memcpy(h.magic, magic, 8);
    h.version = 1;
    h.count = count;
    h.checksum = fnv32(recs, recsize * count);

    f = fopen(tmp, "wb");
    if (!f) return -1;
    (void)fchmod(fileno(f), 0600);
    if (fwrite(&h, sizeof h, 1, f) != 1 ||
        (count && fwrite(recs, recsize, count, f) != count)) {
        fclose(f);
        remove(tmp);
        return -1;
    }
    if (fflush(f) != 0 || fsync(fileno(f)) != 0) {
        fclose(f);
        remove(tmp);
        return -1;
    }
    fclose(f);

    if (rename(tmp, path) != 0) {
        /* Some filesystems refuse to replace; keep a backup and retry. */
        if (access(path, F_OK) == 0 && rename(path, bak) != 0) {
            remove(tmp);
            return -1;
        }
        if (rename(tmp, path) != 0) { remove(tmp); return -1; }
    }
    return 0;
}

static int load_file(Bank *b, const char *name, const char *magic, void *recs,
                     size_t recsize, uint32_t maxcount, uint32_t *count)
{
    char path[512], bak[512];
    FileHeader h;
    FILE *f;
    int attempt;
    int primary_exists;

    *count = 0;
    if (path_for(name, path, sizeof path) != 0) return -1;
    if (snprintf(bak, sizeof bak, "%s.bak", path) >= (int)sizeof bak) return -1;
    primary_exists = access(path, F_OK) == 0;

    for (attempt = 0; attempt < 2; attempt++) {
        const char *use = attempt == 0 ? path : bak;
        f = fopen(use, "rb");
        if (!f) continue;
        if (fread(&h, sizeof h, 1, f) != 1) { fclose(f); continue; }
        if (memcmp(h.magic, magic, 8) != 0 || h.version != 1 ||
            h.count > maxcount) { fclose(f); continue; }
        if (h.count) {
            if (fread(recs, recsize, h.count, f) != h.count) { fclose(f); continue; }
            if (fnv32(recs, recsize * h.count) != h.checksum) { fclose(f); continue; }
        }
        fclose(f);
        *count = h.count;
        if (attempt == 1) {
            fprintf(stderr, "[storage] %s was unreadable; restored from backup.\n", name);
        }
        return 0;
    }

    /* A missing file means a fresh store. A present but unreadable file means
     * the data cannot be trusted: refuse to start instead of silently
     * replacing the records with an empty set. */
    if (primary_exists) {
        fprintf(stderr, "[storage] %s is corrupted and has no usable backup.\n", name);
        return -1;
    }
    (void)b;
    return 0;
}

int bank_save_customers(const Bank *b)
{
    char p[512];
    if (path_for("customers.dat", p, sizeof p) != 0) return -1;
    return write_atomic(p, MAGIC_CUST, b->customers, sizeof(Customer),
                        (uint32_t)b->customer_count);
}

int bank_save_accounts(const Bank *b)
{
    char p[512];
    if (path_for("accounts.dat", p, sizeof p) != 0) return -1;
    return write_atomic(p, MAGIC_ACCT, b->accounts, sizeof(Account),
                        (uint32_t)b->account_count);
}

int bank_save_txns(const Bank *b)
{
    char p[512];
    if (path_for("transactions.dat", p, sizeof p) != 0) return -1;
    return write_atomic(p, MAGIC_TXNS, b->txns, sizeof(Transaction),
                        (uint32_t)b->txn_count);
}

int bank_save_journal(const Bank *b)
{
    char p[512];
    if (path_for("recovery.dat", p, sizeof p) != 0) return -1;
    return write_atomic(p, MAGIC_JRNL, &b->journal, sizeof(JournalEntry),
                        b->journal.active ? 1u : 0u);
}

/* Resolve an interrupted transfer. Balances decide whether the commit
 * reached the accounts file or not. */
static void recover_journal(Bank *b)
{
    Account *s, *r;
    uint32_t dummy;
    int changed = 0;

    if (!b->journal.active) return;
    s = NULL; r = NULL;
    for (int i = 0; i < b->account_count; i++) {
        if (strcmp(b->accounts[i].account_number, b->journal.sender) == 0) s = &b->accounts[i];
        if (strcmp(b->accounts[i].account_number, b->journal.receiver) == 0) r = &b->accounts[i];
    }
    if (s && r) {
        int untouched = s->balance_paise == b->journal.sender_before &&
                        r->balance_paise == b->journal.receiver_before;
        int completed = s->balance_paise == b->journal.sender_before - b->journal.amount_paise &&
                        r->balance_paise == b->journal.receiver_before + b->journal.amount_paise;
        if (!untouched && !completed) {
            s->balance_paise = b->journal.sender_before;
            r->balance_paise = b->journal.receiver_before;
            changed = 1;
        }
    }
    if (changed) {
        bank_save_accounts(b);
        fprintf(stderr, "[recovery] Interrupted transfer rolled back safely.\n");
    } else {
        fprintf(stderr, "[recovery] Completed transfer journal cleared.\n");
    }
    b->journal.active = 0;
    bank_save_journal(b);
    (void)dummy;
}

int bank_boot(Bank *b)
{
    char path[512];
    uint32_t n;
    int existed = 0;

    memset(b, 0, sizeof *b);
    if (mkdir(bank_dir(), 0700) != 0) {
        if (errno != EEXIST) {
            fprintf(stderr, "[storage] Cannot create data directory %s\n", bank_dir());
            return -1;
        }
        (void)chmod(bank_dir(), 0700);
    }

    if (load_file(b, "customers.dat", MAGIC_CUST, b->customers, sizeof(Customer),
                  MAX_CUSTOMERS, &n) != 0) return -1;
    b->customer_count = (int)n;
    if (load_file(b, "accounts.dat", MAGIC_ACCT, b->accounts, sizeof(Account),
                  MAX_CUSTOMERS, &n) != 0) return -1;
    b->account_count = (int)n;
    if (load_file(b, "transactions.dat", MAGIC_TXNS, b->txns, sizeof(Transaction),
                  MAX_TRANSACTIONS, &n) != 0) return -1;
    b->txn_count = (int)n;

    /* Journal file may be empty (count 0) when there is no pending transfer. */
    memset(&b->journal, 0, sizeof b->journal);
    {
        char jp[512];
        if (path_for("recovery.dat", jp, sizeof jp) == 0) {
            FILE *f = fopen(jp, "rb");
            FileHeader h;
            if (f) {
                if (fread(&h, sizeof h, 1, f) == 1 &&
                    memcmp(h.magic, MAGIC_JRNL, 8) == 0 && h.count >= 1 &&
                    h.count <= 1) {
                    if (fread(&b->journal, sizeof(JournalEntry), 1, f) == 1) {
                        if (fnv32(&b->journal, sizeof(JournalEntry)) != h.checksum) {
                            fprintf(stderr, "[storage] recovery.dat checksum mismatch; ignored.\n");
                            memset(&b->journal, 0, sizeof b->journal);
                        }
                    }
                }
                fclose(f);
            }
        }
    }

    recover_journal(b);

    /* Create any missing store so the file set always exists. */
    if (path_for("customers.dat", path, sizeof path) == 0 && access(path, F_OK) != 0) {
        bank_save_customers(b); existed = 1;
    }
    if (path_for("accounts.dat", path, sizeof path) == 0 && access(path, F_OK) != 0) {
        bank_save_accounts(b); existed = 1;
    }
    if (path_for("transactions.dat", path, sizeof path) == 0 && access(path, F_OK) != 0) {
        bank_save_txns(b); existed = 1;
    }
    if (path_for("recovery.dat", path, sizeof path) == 0 && access(path, F_OK) != 0) {
        bank_save_journal(b); existed = 1;
    }
    (void)existed;
    return 0;
}
