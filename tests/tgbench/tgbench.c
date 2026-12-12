/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * TGBENCH.PRG: what MTProto costs on an Atari (docs/DESIGN.md 3½), timed on
 * the 200 Hz clock, each figure over a second or more, for run.py:
 *   SHA-256 and SHA-512 (BearSSL's, as in TLS.OVL), AES-256-IGE (BearSSL's
 *   aes_big, as TLS.OVL's CBC), the 2048-bit DH's exponentiation with a
 *   320-bit exponent (the 68030's rsa030.c + mont030.S, or BearSSL's i31 on
 *   the 68000; the DSP's rsa.a56 where there is one), and pq factored
 *   (mtp_pq.c). The exponentiations' results are checked against Python's.
 * Lines go to the emulator's console as "TGB ...", the last "TGB done".
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "tos.h"
#include "plat.h"
#include "bearssl.h"
#include "inner.h"
#include "mtp.h"

#ifndef TGB_VERSION
#define TGB_VERSION "?"
#endif
#include "expected.h"
#include "mtp_crypto.h"
#ifdef TGB_030
#include "rsa030.h"
#include "dsprsa.h"
#endif

long nf_on = 1;
void (*pf_idle)(void);
unsigned long pf_ms(void) { return tos_ms(); }
void conn_log(const char *who, const char *dir, const char *text, long n)
{
	(void)who;
	(void)dir;
	(void)text;
	(void)n;
}
unsigned long tls_turn_ms;

static char line[200];
static unsigned char buf[16384];

/* every line to the emulator's console (the rigs), the screen and TGBENCH.LOG
   beside the program (a real Atari: no NatFeats there) */
static int logh = -1;
static void say(const char *s)
{
	nf_debug(s);
	nf_debug("\n");
	Cconws(s);
	Cconws("\r\n");
	if (logh < 0)
		logh = (int)Fcreate("TGBENCH.LOG", 0);
	if (logh >= 0) {
		Fwrite(logh, strlen(s), s);
		Fwrite(logh, 2, "\r\n");
	}
}

/* run f until a second has passed; its calls and the ms */
static void timed(const char *name, long bytes, void (*f)(void))
{
	unsigned long t0 = pf_ms(), t;
	long n = 0;
	do {
		f();
		n++;
		t = pf_ms() - t0;
	} while (t < 1000);
	sprintf(line, "TGB %s %ld calls %ld bytes %lu ms", name, n, bytes, t);
	say(line);
}

static void f_sha256(void)
{
	br_sha256_context c;
	unsigned char out[32];
	br_sha256_init(&c);
	br_sha256_update(&c, buf, 4096);
	br_sha256_out(&c, out);
	buf[0] ^= out[0];
}

static void f_sha512(void)
{
	br_sha512_context c;
	unsigned char out[64];
	int i;
	/* PBKDF2-HMAC-SHA512's inner loop: two one-block hashes from saved states */
	for (i = 0; i < 8; i++) {
		br_sha512_init(&c);
		br_sha512_update(&c, buf, 64);
		br_sha512_out(&c, out);
		buf[1] ^= out[1];
	}
}

static br_aes_big_cbcenc_keys aes_e;
static void f_ige(void)
{
	/* IGE over 4 KB: AES a block at a time and the two XORs a block */
	unsigned char x[16], y[16], t[16], keep[16], iv0[16];
	int i, k;
	memset(x, 1, 16);
	memset(y, 2, 16);
	for (i = 0; i < 4096; i += 16) {
		unsigned char *b = buf + 4096 + i;
		memcpy(keep, b, 16);
		for (k = 0; k < 16; k++)
			t[k] = b[k] ^ x[k];
		memset(iv0, 0, 16);
		br_aes_big_cbcenc_run(&aes_e, iv0, t, 16);
		for (k = 0; k < 16; k++)
			b[k] = t[k] ^ y[k];
		memcpy(y, keep, 16);
		memcpy(x, b, 16);
	}
}

/* EChat's real send path: mtp_send, padding, msg_key, the key derivation and
   AES-IGE, to a network that takes the bytes and does nothing */
static int sink(void *c, const void *d, size_t n)
{
	(void)c;
	(void)d;
	(void)n;
	return 0;
}
static int64_t fixed_now(void)
{
	return 1796900000;
}
static MTP mt;
static unsigned char msg[100 * 1024];

static void real_sends(void)
{
	static const long sizes[] = { 200, 1024, 25 * 1024, 100 * 1024 };
	int i;
	mtp_init(&mt, 2, 1);
	mt.send = sink;
	mt.now = fixed_now;
	mc_random(mt.auth_key, 256);
	mt.auth_key_id = 1;
	mt.have_key = 1;
	mtp_new_session(&mt);
	for (i = 0; i < 4; i++) {
		unsigned long t0 = pf_ms(), t;
		long n = 0;
		uint64_t id;
		do {
			mtp_send(&mt, msg, (size_t)sizes[i], 1, &id);
			n++;
			t = pf_ms() - t0;
		} while (t < 1000);
		sprintf(line, "TGB send %ld bytes %ld calls %lu ms", sizes[i], n, t);
		say(line);
	}
}

static uint32_t crc(const unsigned char *d, int n)
{
	uint32_t c = 0;
	while (n--)
		c = (c << 5 | c >> 27) ^ *d++;
	return c;
}

static unsigned char result[256];

#ifndef TGB_030
static void i31_pow(void)
{
	static uint32_t mm[2 + 2048 / 31], xx[2 + 2048 / 31], tmp[6 * (2 + 2048 / 31)];
	uint32_t m0i;
	br_i31_decode(mm, tgb_prime, 256);
	m0i = br_i31_ninv31(mm[1]);
	br_i31_zero(xx, mm[0]);
	br_i31_decode_mod(xx, tgb_x, 256, mm);
	br_i31_modpow_opt(xx, tgb_e, sizeof tgb_e, mm, m0i, tmp, sizeof tmp / sizeof tmp[0]);
	br_i31_encode(result, 256, xx);
}
#endif

int main(void)
{
	unsigned long t0, t;
	int i, ok;
	say("TGB start TGBENCH " TGB_VERSION);
	for (i = 0; i < (int)sizeof buf; i++)
		buf[i] = (unsigned char)(i * 13);
	br_aes_big_cbcenc_init(&aes_e, buf, 32);
	timed("sha256", 4096, f_sha256);
	timed("sha512 blocks", 8, f_sha512);
	timed("aes-ige", 4096, f_ige);
	real_sends();

#ifdef TGB_030
	/* the 68030: rsa030.c's exponentiation, 320-bit exponent, the DH prime */
	t0 = pf_ms();
	memcpy(result, tgb_x, 256);
	rsa030_public(result, 256, tgb_prime, 256, tgb_e, sizeof tgb_e);
	t = pf_ms() - t0;
	ok = !memcmp(result, tgb_want, 256);
	sprintf(line, "TGB modexp 68030 %d-bit exponent %lu ms %s", (int)sizeof tgb_e * 8, t, ok ? "right" : "WRONG");
	say(line);
	if (dsp_rsa_present()) {
		/* the DSP program takes exponents up to 23 bits (dsprsa.c); one
		   2048-bit multiplication's cost from two of them: 65537 (16
		   squarings, 1 multiplication) and 0x7fffff (22 and 22): the
		   difference is 27 multiplications, the setup the same */
		static const unsigned char e1[3] = { 0x01, 0x00, 0x01 }, e2[3] = { 0x7f, 0xff, 0xff };
		unsigned long ta, tb;
		int k, okk = 1;
		t0 = pf_ms();
		for (k = 0; k < 8; k++) {
			memcpy(result, tgb_x, 256);
			okk &= dsp_rsa_public(result, 256, tgb_prime, 256, e1, 3);
		}
		ta = pf_ms() - t0;
		t0 = pf_ms();
		for (k = 0; k < 8; k++) {
			memcpy(result, tgb_x, 256);
			okk &= dsp_rsa_public(result, 256, tgb_prime, 256, e2, 3);
		}
		tb = pf_ms() - t0;
		ok = okk && !memcmp(result, tgb_want_7fffff, 256);
		sprintf(line, "TGB dsp e=65537 8 calls %lu ms, e=0x7fffff 8 calls %lu ms, %s", ta, tb,
			!okk ? "not done" : ok ? "right" : "WRONG");
		say(line);
		/* the streamed exponent (dsp_modexp, AERA-Atari's second EChat patch) */
		memcpy(result, tgb_x, 256);
		t0 = pf_ms();
		okk = dsp_modexp(result, 256, tgb_prime, 256, tgb_e, sizeof tgb_e);
		t = pf_ms() - t0;
		sprintf(line, "TGB dsp_modexp %d-bit exponent %lu ms %s", (int)sizeof tgb_e * 8, t,
			!okk ? "not done" : !memcmp(result, tgb_want, 256) ? "right" : "WRONG");
		say(line);
	} else
		say("TGB modexp DSP none");
#else
	t0 = pf_ms();
	i31_pow();
	t = pf_ms() - t0;
	ok = !memcmp(result, tgb_want, 256);
	sprintf(line, "TGB modexp 68000-i31 %d-bit exponent %lu ms %s", (int)sizeof tgb_e * 8, t, ok ? "right" : "WRONG");
	say(line);
#endif

	/* pq as Telegram sends it */
	t0 = pf_ms();
	ok = 1;
#ifdef TGB_030
#define NPQ TGB_NPQ
#else
#define NPQ 1			/* the 68000: minutes each (64-bit arithmetic in calls) */
#endif
	for (i = 0; i < NPQ; i++) {
		uint32_t p, q;
		if (mtp_factor(tgb_pq[i].pq, &p, &q) || p != tgb_pq[i].p || q != tgb_pq[i].q)
			ok = 0;
	}
	t = pf_ms() - t0;
	sprintf(line, "TGB pq %d factored %lu ms %s", NPQ, t, ok ? "right" : "WRONG");
	say(line);
	sprintf(line, "TGB check %08lx", (unsigned long)crc(buf, 64));
	say(line);
	say("TGB done");
	if (logh >= 0)
		Fclose(logh);
	Cconws("\r\nThe figures are in TGBENCH.LOG. Press a key.\r\n");
	trap1_w(0x01);			/* Cconin */
	return 0;
}
