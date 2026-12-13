/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/* crypto_tlsc.c - mtp_crypto.h through common's tlscrypto.c (TLS.OVL 1.26's
   entries, proposed): the same tests as crypto_bearssl.c, so the proposed
   common code is checked against Python's own before the hub lands it */
#include <stdio.h>
#include <stdlib.h>
#include "tlscrypto.h"
#include "../../src/net/telegram/mtp_crypto.h"

/* tls.c's hook for the DSP: none on the build machine */
int (*tls_rsa_accel)(unsigned char *x, size_t xlen, const unsigned char *n, size_t nlen,
		     const unsigned char *e, size_t elen);

void mc_sha1(const void *a, size_t alen, const void *b, size_t blen, unsigned char out[20])
{
	tlsc_sha1(a, alen, b, blen, out);
}
void mc_sha256(const void *a, size_t alen, const void *b, size_t blen, const void *c, size_t clen,
	       unsigned char out[32])
{
	tlsc_sha256(a, alen, b, blen, c, clen, out);
}
/* common's tlscrypto.c is linked as it is here: its pieces always work */
int mc_test_no_pieces;		/* the tests: as with a TLS.OVL older than 1.31 */
int mc_sha256_pieces(void)
{
	return !mc_test_no_pieces;
}
void mc_sha256_begin(MC_SHA256 *s)
{
	tlsc_sha256_begin((TLSC_SHA256 *)s);
}
void mc_sha256_update(MC_SHA256 *s, const void *d, size_t n)
{
	tlsc_sha256_update((TLSC_SHA256 *)s, d, n);
}
void mc_sha256_end(MC_SHA256 *s, unsigned char out[32])
{
	tlsc_sha256_end((TLSC_SHA256 *)s, out);
}
void mc_aes_ige(const unsigned char key[32], const unsigned char iv[32], unsigned char *data, size_t n,
		int encrypt)
{
	tlsc_aes_ige(key, iv, data, n, encrypt);
}
int mc_modexp(unsigned char *out, const unsigned char *x, const unsigned char *e, size_t elen,
	      const unsigned char *m, size_t mlen)
{
	return tlsc_modexp(out, x, e, elen, m, mlen);
}
void mc_pbkdf2_begin(MC_PBKDF2 *j, const void *pass, size_t plen, const void *salt, size_t slen,
		     unsigned long iterations)
{
	tlsc_pbkdf2_begin((TLSC_PBKDF2 *)j, pass, plen, salt, slen, iterations);
}
unsigned long mc_pbkdf2_step(MC_PBKDF2 *j, unsigned long iterations)
{
	return tlsc_pbkdf2_step((TLSC_PBKDF2 *)j, iterations);
}
void mc_pbkdf2_end(MC_PBKDF2 *j, unsigned char out[64])
{
	tlsc_pbkdf2_end((TLSC_PBKDF2 *)j, out);
}
void mc_random(void *out, size_t n)
{
	FILE *f = fopen("/dev/urandom", "rb");
	if (!f || fread(out, 1, n, f) != n)
		exit(1);
	fclose(f);
}

/* the pool's fills: the same bytes */
void mc_random_fill(void *out, size_t n)
{
	mc_random(out, n);
}
