/* Password hashing: PBKDF2-HMAC-SHA256 with a random salt. */
#include "bank.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

static uint32_t rotr32(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

static const uint32_t K256[64] = {
    0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
    0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
    0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
    0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
    0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
    0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
    0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
    0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
};

static void sha256_block(uint32_t h[8], const unsigned char *p)
{
    uint32_t w[64], a, b, c, d, e, f, g, hh, s0, s1, ch, maj, t1, t2;
    int i;
    for (i = 0; i < 16; i++) {
        w[i] = ((uint32_t)p[i * 4] << 24) | ((uint32_t)p[i * 4 + 1] << 16) |
               ((uint32_t)p[i * 4 + 2] << 8) | (uint32_t)p[i * 4 + 3];
    }
    for (i = 16; i < 64; i++) {
        s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = h[0]; b = h[1]; c = h[2]; d = h[3];
    e = h[4]; f = h[5]; g = h[6]; hh = h[7];
    for (i = 0; i < 64; i++) {
        s1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        ch = (e & f) ^ ((~e) & g);
        t1 = hh + s1 + ch + K256[i] + w[i];
        s0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        maj = (a & b) ^ (a & c) ^ (b & c);
        t2 = s0 + maj;
        hh = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d;
    h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

void security_sha256(const void *data, size_t len, unsigned char out[32])
{
    uint32_t h[8] = {0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
                     0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u};
    const unsigned char *p = (const unsigned char *)data;
    size_t full = len / 64, i, rem = len % 64;
    unsigned char block[128];
    uint64_t bits = (uint64_t)len * 8;

    for (i = 0; i < full; i++) sha256_block(h, p + i * 64);

    memset(block, 0, sizeof block);
    if (rem) memcpy(block, p + full * 64, rem);
    block[rem] = 0x80;
    if (rem >= 56) {
        for (i = 0; i < 8; i++) block[63 - i] = (unsigned char)(bits >> (i * 8));
        sha256_block(h, block);
        memset(block, 0, sizeof block);
    }
    for (i = 0; i < 8; i++) block[63 - i] = (unsigned char)(bits >> (i * 8));
    sha256_block(h, block);

    for (i = 0; i < 8; i++) {
        out[i * 4]     = (unsigned char)(h[i] >> 24);
        out[i * 4 + 1] = (unsigned char)(h[i] >> 16);
        out[i * 4 + 2] = (unsigned char)(h[i] >> 8);
        out[i * 4 + 3] = (unsigned char)h[i];
    }
}

static void hmac_sha256(const unsigned char *key, size_t keylen,
                        const unsigned char *msg, size_t msglen,
                        unsigned char out[32])
{
    unsigned char k[64], ipad[64], opad[64], inner[32], buf[64];
    size_t i;
    memset(k, 0, sizeof k);
    if (keylen > 64) security_sha256(key, keylen, k);
    else memcpy(k, key, keylen);
    for (i = 0; i < 64; i++) {
        ipad[i] = (unsigned char)(k[i] ^ 0x36);
        opad[i] = (unsigned char)(k[i] ^ 0x5c);
    }
    /* inner = H(ipad || msg) */
    {
        size_t total = 64 + msglen;
        unsigned char *m = malloc(total ? total : 1);
        if (!m) { memset(out, 0, 32); return; }
        memcpy(m, ipad, 64);
        if (msglen) memcpy(m + 64, msg, msglen);
        security_sha256(m, total, inner);
        free(m);
    }
    memcpy(buf, opad, 64);
    {
        size_t total = 64 + 32;
        unsigned char *m = malloc(total);
        if (!m) { memset(out, 0, 32); return; }
        memcpy(m, opad, 64);
        memcpy(m + 64, inner, 32);
        security_sha256(m, total, out);
        free(m);
    }
}

static void pbkdf2_sha256(const char *pass, const unsigned char *salt,
                          size_t saltlen, unsigned char out[32])
{
    unsigned char msg[128];
    unsigned char block[4] = {0, 0, 0, 1};
    unsigned char u[32];
    size_t plen = strlen(pass);
    int iter;
    if (saltlen > 96) saltlen = 96;
    memcpy(msg, salt, saltlen);
    memcpy(msg + saltlen, block, 4);
    hmac_sha256((const unsigned char *)pass, plen, msg, saltlen + 4, u);
    memcpy(out, u, 32);
    for (iter = 1; iter < 4096; iter++) {
        hmac_sha256((const unsigned char *)pass, plen, u, 32, u);
        for (int i = 0; i < 32; i++) out[i] ^= u[i];
    }
}

static void to_hex(const unsigned char *in, size_t n, char *out)
{
    static const char *d = "0123456789abcdef";
    size_t i;
    for (i = 0; i < n; i++) {
        out[i * 2] = d[in[i] >> 4];
        out[i * 2 + 1] = d[in[i] & 0x0f];
    }
    out[n * 2] = '\0';
}

void security_random_hex(char *out, size_t hex_chars)
{
    unsigned char buf[32];
    size_t need = (hex_chars + 1) / 2;
    size_t got = 0;
    FILE *f;
    if (need > sizeof buf) need = sizeof buf;
    f = fopen("/dev/urandom", "rb");
    if (f) {
        got = fread(buf, 1, need, f);
        fclose(f);
    }
    if (got < need) {
        static unsigned int seed;
        if (!seed) seed = (unsigned int)time(NULL) ^ (unsigned int)getpid();
        for (size_t i = got; i < need; i++) {
            seed = seed * 1103515245u + 12345u;
            buf[i] = (unsigned char)(seed >> 16);
        }
    }
    to_hex(buf, need, out);
    out[hex_chars] = '\0';
}

void security_make_salt(char out[SALT_LEN])
{
    security_random_hex(out, 16);
}

void security_hash_pin(const char *pin, const char *salt, char out[HASH_LEN])
{
    unsigned char digest[32];
    unsigned char raw[8];
    size_t i, slen = strlen(salt) / 2;
    if (slen > sizeof raw) slen = sizeof raw;
    for (i = 0; i < slen; i++) {
        int hi = salt[i * 2], lo = salt[i * 2 + 1];
        int vh = (hi >= 'a') ? hi - 'a' + 10 : (hi >= 'A') ? hi - 'A' + 10 : hi - '0';
        int vl = (lo >= 'a') ? lo - 'a' + 10 : (lo >= 'A') ? lo - 'A' + 10 : lo - '0';
        raw[i] = (unsigned char)((vh << 4) | vl);
    }
    pbkdf2_sha256(pin, raw, slen, digest);
    to_hex(digest, 32, out);
}

int security_safe_equal(const char *a, const char *b)
{
    size_t la = strlen(a), lb = strlen(b);
    unsigned char diff = 0;
    size_t i;
    if (la != lb) return 0;
    for (i = 0; i < la; i++) diff |= (unsigned char)(a[i] ^ b[i]);
    return diff == 0;
}
