/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/* crypto_bearssl.c - mtp_crypto.h on the build machine, from common's BearSSL */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "bearssl.h"
#include "inner.h"
#include "../../src/net/telegram/mtp_crypto.h"

void mc_sha1(const void *a, size_t alen, const void *b, size_t blen, unsigned char out[20])
{
	br_sha1_context c;
	br_sha1_init(&c);
	br_sha1_update(&c, a, alen);
	if (b)
		br_sha1_update(&c, b, blen);
	br_sha1_out(&c, out);
}

void mc_sha256(const void *a, size_t alen, const void *b, size_t blen, const void *c, size_t clen,
	       unsigned char out[32])
{
	br_sha256_context x;
	br_sha256_init(&x);
	br_sha256_update(&x, a, alen);
	if (b)
		br_sha256_update(&x, b, blen);
	if (c)
		br_sha256_update(&x, c, clen);
	br_sha256_out(&x, out);
}

/* SHA-256 in pieces: BearSSL's context in the caller's MC_SHA256 */
typedef char mc_sha256_fits[sizeof(br_sha256_context) <= sizeof(MC_SHA256) ? 1 : -1];
int mc_test_no_pieces;		/* the tests: as with a TLS.OVL older than 1.31 */
int mc_sha256_pieces(void)
{
	return !mc_test_no_pieces;
}
void mc_sha256_begin(MC_SHA256 *s)
{
	br_sha256_init((br_sha256_context *)s);
}
void mc_sha256_update(MC_SHA256 *s, const void *d, size_t n)
{
	br_sha256_update((br_sha256_context *)s, d, n);
}
void mc_sha256_end(MC_SHA256 *s, unsigned char out[32])
{
	br_sha256_out((br_sha256_context *)s, out);
	memset(s, 0, sizeof *s);
}

/* one AES block through BearSSL's CBC with a zero IV: plain ECB */
static void block(const void *keys, int enc, unsigned char b[16])
{
	unsigned char iv[16] = { 0 };
	if (enc)
		br_aes_big_cbcenc_run(keys, iv, b, 16);
	else
		br_aes_big_cbcdec_run(keys, iv, b, 16);
}

void mc_aes_ige(const unsigned char key[32], const unsigned char iv[32], unsigned char *data, size_t n,
		int encrypt)
{
	br_aes_big_cbcenc_keys ek;
	br_aes_big_cbcdec_keys dk;
	unsigned char x[16], y[16], t[16], keep[16];
	size_t i, k;
	/* IGE: c_i = E(p_i ^ c_{i-1}) ^ p_{i-1}, with c_0 = iv[0..15], p_0 = iv[16..31] */
	memcpy(x, iv, 16);		/* the previous ciphertext block */
	memcpy(y, iv + 16, 16);		/* the previous plaintext block */
	if (encrypt)
		br_aes_big_cbcenc_init(&ek, key, 32);
	else
		br_aes_big_cbcdec_init(&dk, key, 32);
	for (i = 0; i + 16 <= n; i += 16) {
		unsigned char *b = data + i;
		memcpy(keep, b, 16);
		if (encrypt) {
			for (k = 0; k < 16; k++)
				t[k] = b[k] ^ x[k];
			block(&ek, 1, t);
			for (k = 0; k < 16; k++)
				b[k] = t[k] ^ y[k];
			memcpy(y, keep, 16);	/* p_i */
			memcpy(x, b, 16);	/* c_i */
		} else {
			for (k = 0; k < 16; k++)
				t[k] = b[k] ^ y[k];
			block(&dk, 0, t);
			for (k = 0; k < 16; k++)
				b[k] = t[k] ^ x[k];
			memcpy(x, keep, 16);	/* c_i */
			memcpy(y, b, 16);	/* p_i */
		}
	}
}

int mc_modexp(unsigned char *out, const unsigned char *x, const unsigned char *e, size_t elen,
	      const unsigned char *m, size_t mlen)
{
	/* BearSSL's i31: words of 31 bits, plus a header word */
	uint32_t mm[2 + 4096 / 31], xx[2 + 4096 / 31], tmp[6 * (2 + 4096 / 31)];
	uint32_t m0i;
	if (mlen > 512 || !(m[mlen - 1] & 1))
		return -1;
	br_i31_decode(mm, m, mlen);
	m0i = br_i31_ninv31(mm[1]);
	br_i31_zero(xx, mm[0]);
	if (!br_i31_decode_mod(xx, x, mlen, mm))
		return -1;		/* x >= m */
	if (!br_i31_modpow_opt(xx, e, elen, mm, m0i, tmp, sizeof tmp / sizeof tmp[0]))
		return -1;
	br_i31_encode(out, mlen, xx);
	return 0;
}

void mc_random(void *out, size_t n)
{
	FILE *f = fopen("/dev/urandom", "rb");
	if (!f || fread(out, 1, n, f) != n) {
		fprintf(stderr, "no /dev/urandom\n");
		exit(1);
	}
	fclose(f);
}

/* PBKDF2-HMAC-SHA512 for the BearSSL backend: common's tlscrypto.c's way,
   written here again so the two backends check each other */
typedef struct {
	br_sha512_context in, out;
	unsigned char u[64], t[64];
	unsigned long left;
} PB;

static void hmac512(const PB *p, const void *d, size_t n, const void *d2, size_t n2, unsigned char mac[64])
{
	br_sha512_context c = p->in;
	unsigned char h[64];
	br_sha512_update(&c, d, n);
	if (d2)
		br_sha512_update(&c, d2, n2);
	br_sha512_out(&c, h);
	c = p->out;
	br_sha512_update(&c, h, 64);
	br_sha512_out(&c, mac);
}

void mc_pbkdf2_begin(MC_PBKDF2 *j, const void *pass, size_t plen, const void *salt, size_t slen,
		     unsigned long iterations)
{
	PB *p = (PB *)j;
	unsigned char key[128], pad[128];
	static const unsigned char one[4] = { 0, 0, 0, 1 };
	int i;
	memset(key, 0, sizeof key);
	if (plen > 128) {
		br_sha512_context c;
		br_sha512_init(&c);
		br_sha512_update(&c, pass, plen);
		br_sha512_out(&c, key);
	} else
		memcpy(key, pass, plen);
	for (i = 0; i < 128; i++)
		pad[i] = key[i] ^ 0x36;
	br_sha512_init(&p->in);
	br_sha512_update(&p->in, pad, 128);
	for (i = 0; i < 128; i++)
		pad[i] = key[i] ^ 0x5c;
	br_sha512_init(&p->out);
	br_sha512_update(&p->out, pad, 128);
	hmac512(p, salt, slen, one, 4, p->u);
	memcpy(p->t, p->u, 64);
	p->left = iterations ? iterations - 1 : 0;
}

unsigned long mc_pbkdf2_step(MC_PBKDF2 *j, unsigned long iterations)
{
	PB *p = (PB *)j;
	int i;
	while (iterations-- && p->left) {
		hmac512(p, p->u, 64, 0, 0, p->u);
		for (i = 0; i < 64; i++)
			p->t[i] ^= p->u[i];
		p->left--;
	}
	return p->left;
}

void mc_pbkdf2_end(MC_PBKDF2 *j, unsigned char out[64])
{
	memcpy(out, ((PB *)j)->t, 64);
}

/* the pool's fills: the same bytes */
void mc_random_fill(void *out, size_t n)
{
	mc_random(out, n);
}
