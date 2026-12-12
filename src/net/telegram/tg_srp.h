/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * tg_srp.h - Telegram's two-step verification (2FA): the account's password
 * proven with SRP (core.telegram.org/api/srp) as a job in slices, as the
 * auth key is (DESIGN 3.4, decision 3). PBKDF2-HMAC-SHA512's 100,000
 * iterations are the long part, run a budget at a time; the exponentiations
 * go to mc_modexp (the DSP where there is one), each a slice.
 *
 * A product mod p is made of two squares, since mc_modexp is all the big
 * arithmetic there is: ab = ((a+b)^2 - (a-b)^2) / 4 (mod p), the halvings
 * mod p being shifts. t^(a + u x) is t^a (t^u)^x, so no big product of
 * exponents is needed either.
 */
#ifndef TG_SRP_H
#define TG_SRP_H
#include <stddef.h>
#include <stdint.h>
#include "mtp_crypto.h"

#define SRP_A_BYTES 40			/* the secret a: 320 bits, as the DH's (decided 10 Dec 2026) */

typedef struct {
	int state, err;
	unsigned g;
	unsigned char p[256], gb[256];	/* the server's prime and its B */
	unsigned char salt1[64], salt2[64];
	size_t l1, l2;
	MC_PBKDF2 pb;
	unsigned char x[32], v[256], a[SRP_A_BYTES], ga[256], u[32], t[256], ta[256], tux[256];
	unsigned char A[256], M1[32];	/* what auth.checkPassword sends */
	unsigned long done, total;	/* PBKDF2's iterations so far, of total: the progress */
	char why[80];
} TG_SRP;

/* the password and the account's algorithm (passwordKdfAlgoSHA256SHA256PBKDF2HMACSHA512iter100000SHA256ModPow);
   0, or -1 with s->why when the parameters can't be right */
int tg_srp_begin(TG_SRP *s, const char *password, const unsigned char *salt1, size_t l1, const unsigned char *salt2,
		 size_t l2, unsigned g, const unsigned char *p, size_t plen, const unsigned char *gb, size_t gblen);
/* a slice: at most `budget` PBKDF2 iterations, or one exponentiation; 0 more to do, 1 done (A, M1), -1 failed */
int tg_srp_step(TG_SRP *s, unsigned long budget);
/* PBKDF2's share done, 0..1000 */
int tg_srp_permille(const TG_SRP *s);
void tg_srp_wipe(TG_SRP *s);

#endif
