/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/* tg_srp.c - two-step verification's SRP as a job (tg_srp.h) */
#include <string.h>
#include "tg_srp.h"
#include "mtp_keys.h"
#include "mtp.h"

enum { ST_PBKDF2 = 1, ST_X, ST_V, ST_A, ST_U, ST_TA, ST_TU, ST_TUX, ST_DONE };

/* ---------------- 2048-bit numbers, big-endian, mod p ---------------- */

static int cmp(const unsigned char *a, const unsigned char *b)
{
	return memcmp(a, b, 256);
}

/* r = a + b mod p (a, b < p) */
static void add_mod(unsigned char *r, const unsigned char *a, const unsigned char *b, const unsigned char *p)
{
	unsigned c = 0, k;
	int i;
	for (i = 255; i >= 0; i--) {
		k = a[i] + b[i] + c;
		r[i] = (unsigned char)k;
		c = k >> 8;
	}
	if (c || cmp(r, p) >= 0) {
		unsigned bw = 0;
		for (i = 255; i >= 0; i--) {
			k = (unsigned)r[i] - p[i] - bw;
			r[i] = (unsigned char)k;
			bw = (k >> 8) & 1;
		}
	}
}

/* r = a - b mod p (a, b < p) */
static void sub_mod(unsigned char *r, const unsigned char *a, const unsigned char *b, const unsigned char *p)
{
	unsigned bw = 0, k;
	int i;
	for (i = 255; i >= 0; i--) {
		k = (unsigned)a[i] - b[i] - bw;
		r[i] = (unsigned char)k;
		bw = (k >> 8) & 1;
	}
	if (bw) {
		unsigned c = 0;
		for (i = 255; i >= 0; i--) {
			k = r[i] + p[i] + c;
			r[i] = (unsigned char)k;
			c = k >> 8;
		}
	}
}

/* r = a / 2 mod p (p odd): a even halves; odd, (a + p) / 2 */
static void half_mod(unsigned char *r, const unsigned char *a, const unsigned char *p)
{
	unsigned char t[256];
	unsigned c = 0, k;
	int i;
	if (a[255] & 1) {
		for (i = 255; i >= 0; i--) {
			k = a[i] + p[i] + c;
			t[i] = (unsigned char)k;
			c = k >> 8;
		}
	} else {
		memcpy(t, a, 256);
	}
	for (i = 0; i < 256; i++) {		/* the carry out of the top goes in at the top */
		unsigned nc = t[i] & 1;
		r[i] = (unsigned char)(t[i] >> 1 | c << 7);
		c = nc;
	}
}

/* r = a b mod p, from two squares; 0, or -1 */
static int mul_mod(unsigned char *r, const unsigned char *a, const unsigned char *b, const unsigned char *p)
{
	static const unsigned char two = 2;
	unsigned char s[256], d[256];
	add_mod(s, a, b, p);
	sub_mod(d, a, b, p);
	if (mc_modexp(s, s, &two, 1, p, 256) || mc_modexp(d, d, &two, 1, p, 256))
		return -1;
	sub_mod(r, s, d, p);
	half_mod(r, r, p);
	half_mod(r, r, p);
	memset(s, 0, sizeof s);
	memset(d, 0, sizeof d);
	return 0;
}

/* 2^(2048-64) <= x <= p - 2^(2048-64): the range SRP's numbers must keep to */
static int in_range(const unsigned char *x, const unsigned char *p)
{
	unsigned char lo[256], hi[256];
	memset(lo, 0, 256);
	lo[7] = 1;
	sub_mod(hi, p, lo, p);
	return cmp(x, lo) >= 0 && cmp(hi, x) >= 0;
}

static void pad_g(unsigned char out[256], unsigned g)
{
	memset(out, 0, 256);
	out[252] = (unsigned char)(g >> 24);
	out[253] = (unsigned char)(g >> 16);
	out[254] = (unsigned char)(g >> 8);
	out[255] = (unsigned char)g;
}

/* SH(data, salt) = H(salt | data | salt) */
static void sh(const void *d, size_t n, const unsigned char *salt, size_t sl, unsigned char out[32])
{
	mc_sha256(salt, sl, d, n, salt, sl, out);
}

static int fail(TG_SRP *s, const char *why)
{
	size_t n = strlen(why);
	if (n >= sizeof s->why)
		n = sizeof s->why - 1;
	memcpy(s->why, why, n);
	s->why[n] = 0;
	s->err = 1;
	return -1;
}

/* ---------------- the job ---------------- */

int tg_srp_begin(TG_SRP *s, const char *password, const unsigned char *salt1, size_t l1, const unsigned char *salt2,
		 size_t l2, unsigned g, const unsigned char *p, size_t plen, const unsigned char *gb, size_t gblen)
{
	unsigned char ph[32];
	memset(s, 0, sizeof *s);
	if (plen != 256 || memcmp(p, mtp_dh_prime, 256))
		return fail(s, "a prime EChat doesn't know");
	if (g < 2 || g > 7 || l1 > sizeof s->salt1 || l2 > sizeof s->salt2 || gblen == 0 || gblen > 256)
		return fail(s, "parameters that can't be right");
	memcpy(s->p, p, 256);
	memset(s->gb, 0, 256);
	memcpy(s->gb + 256 - gblen, gb, gblen);
	if (!in_range(s->gb, s->p))
		return fail(s, "the server's number is out of the safe range");
	memcpy(s->salt1, salt1, l1);
	memcpy(s->salt2, salt2, l2);
	s->l1 = l1;
	s->l2 = l2;
	s->g = g;
	/* PH1 = SH(SH(password, salt1), salt2), then PBKDF2-HMAC-SHA512 of it with salt1 */
	sh(password, strlen(password), salt1, l1, ph);
	sh(ph, 32, salt2, l2, ph);
	s->total = 100000UL;
	mc_pbkdf2_begin(&s->pb, ph, 32, salt1, l1, s->total);
	memset(ph, 0, sizeof ph);
	s->state = ST_PBKDF2;
	return 0;
}

int tg_srp_permille(const TG_SRP *s)
{
	if (s->state > ST_PBKDF2)
		return 1000;
	return s->total ? (int)(s->done / (s->total / 1000)) : 0;
}

int tg_srp_step(TG_SRP *s, unsigned long budget)
{
	unsigned char gp[256], k[32], kv[256], hp[32], hg[32], buf[32 + 32 + 32 + 256 + 256 + 32];
	int i;
	if (s->err)
		return -1;
	switch (s->state) {
	case ST_PBKDF2: {
		unsigned long left = mc_pbkdf2_step(&s->pb, budget);
		s->done = s->total - left;
		if (!left)
			s->state = ST_X;
		return 0;
	}
	case ST_X: {	/* x = SH(PBKDF2's 64 bytes, salt2) */
		unsigned char key[64];
		mc_pbkdf2_end(&s->pb, key);
		sh(key, 64, s->salt2, s->l2, s->x);
		memset(key, 0, sizeof key);
		s->state = ST_V;
		return 0;
	}
	case ST_V:	/* v = g^x */
		pad_g(gp, s->g);
		if (mc_modexp(s->v, gp, s->x, 32, s->p, 256))
			return fail(s, "the exponentiation failed");
		s->state = ST_A;
		return 0;
	case ST_A:	/* a at random, g_a = g^a, again while g_a is out of range */
		pad_g(gp, s->g);
		mtp_random(s->a, SRP_A_BYTES);
		s->a[0] |= 0x80;
		if (mc_modexp(s->ga, gp, s->a, SRP_A_BYTES, s->p, 256))
			return fail(s, "the exponentiation failed");
		if (in_range(s->ga, s->p))
			s->state = ST_U;
		return 0;
	case ST_U:	/* u = H(g_a | g_b); k = H(p | g); t = g_b - k v */
		mc_sha256(s->ga, 256, s->gb, 256, 0, 0, s->u);
		for (i = 0; i < 32 && !s->u[i]; i++)
			;
		if (i == 32)
			return fail(s, "u is zero");
		pad_g(gp, s->g);
		mc_sha256(s->p, 256, gp, 256, 0, 0, k);
		memset(kv, 0, 256);
		memcpy(kv + 224, k, 32);
		if (mul_mod(kv, kv, s->v, s->p))
			return fail(s, "the exponentiation failed");
		sub_mod(s->t, s->gb, kv, s->p);
		s->state = ST_TA;
		return 0;
	case ST_TA:	/* t^a */
		if (mc_modexp(s->ta, s->t, s->a, SRP_A_BYTES, s->p, 256))
			return fail(s, "the exponentiation failed");
		s->state = ST_TU;
		return 0;
	case ST_TU:	/* t^u */
		if (mc_modexp(s->tux, s->t, s->u, 32, s->p, 256))
			return fail(s, "the exponentiation failed");
		s->state = ST_TUX;
		return 0;
	case ST_TUX: {	/* (t^u)^x; s_a = t^a (t^u)^x = t^(a + u x); K = H(s_a); M1 */
		unsigned char sa[256], kk[32];
		if (mc_modexp(s->tux, s->tux, s->x, 32, s->p, 256) || mul_mod(sa, s->ta, s->tux, s->p))
			return fail(s, "the exponentiation failed");
		mc_sha256(sa, 256, 0, 0, 0, 0, kk);
		pad_g(gp, s->g);
		mc_sha256(s->p, 256, 0, 0, 0, 0, hp);
		mc_sha256(gp, 256, 0, 0, 0, 0, hg);
		for (i = 0; i < 32; i++)
			buf[i] = hp[i] ^ hg[i];
		mc_sha256(s->salt1, s->l1, 0, 0, 0, 0, buf + 32);
		mc_sha256(s->salt2, s->l2, 0, 0, 0, 0, buf + 64);
		memcpy(buf + 96, s->ga, 256);
		memcpy(buf + 352, s->gb, 256);
		memcpy(buf + 608, kk, 32);
		mc_sha256(buf, sizeof buf, 0, 0, 0, 0, s->M1);
		memcpy(s->A, s->ga, 256);
		memset(sa, 0, sizeof sa);
		memset(kk, 0, sizeof kk);
		memset(buf, 0, sizeof buf);
		s->state = ST_DONE;
		return 1;
	}
	case ST_DONE:
		return 1;
	}
	return fail(s, "the job lost its place");
}

void tg_srp_wipe(TG_SRP *s)
{
	volatile unsigned char *v = (volatile unsigned char *)s;
	size_t n = sizeof *s;
	while (n--)
		*v++ = 0;
}
