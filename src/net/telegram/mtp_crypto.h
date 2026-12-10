/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * mtp_crypto.h - what MTProto 2.0 needs of cryptography. On the Atari these
 * are TLS.OVL's entries (the DSP for modexp where it is free); on the build
 * machine host/crypto_bearssl.c gives the same calls from the same BearSSL,
 * so the host tests run the code the Atari runs.
 */
#ifndef MTP_CRYPTO_H
#define MTP_CRYPTO_H
#include <stddef.h>
#include <stdint.h>

void mc_sha1(const void *a, size_t alen, const void *b, size_t blen, unsigned char out[20]);
/* SHA-256 of up to three pieces in a row (b, c may be NULL) */
void mc_sha256(const void *a, size_t alen, const void *b, size_t blen, const void *c, size_t clen,
	       unsigned char out[32]);
/* AES-256-IGE over n bytes (a multiple of 16) in place; iv is 32 bytes, kept */
void mc_aes_ige(const unsigned char key[32], const unsigned char iv[32], unsigned char *data, size_t n,
		int encrypt);
/* out = x^e mod m, big-endian, out and x mlen bytes (x < m); 0 on success */
int mc_modexp(unsigned char *out, const unsigned char *x, const unsigned char *e, size_t elen,
	      const unsigned char *m, size_t mlen);
/* PBKDF2-HMAC-SHA512 (Telegram's 2FA) as a job: begin, step until 0 is left, end */
typedef struct { unsigned long w[200]; } MC_PBKDF2;
void mc_pbkdf2_begin(MC_PBKDF2 *j, const void *pass, size_t plen, const void *salt, size_t slen,
		     unsigned long iterations);
unsigned long mc_pbkdf2_step(MC_PBKDF2 *j, unsigned long iterations);
void mc_pbkdf2_end(MC_PBKDF2 *j, unsigned char out[64]);
/* cryptographic random bytes */
void mc_random(void *out, size_t n);

#endif
