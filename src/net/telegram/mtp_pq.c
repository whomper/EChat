/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * mtp_pq.c - pq factored for the key exchange (mtp.h's mtp_factor): Pollard's
 * rho, Brent's way, in 64-bit Montgomery arithmetic built from 32 x 32 -> 64
 * products (the 68030's mulu.l), with a binary gcd: no 64-bit division in the
 * loop. The first version's bit-at-a-time product and libgcc's 64-bit `%`
 * took 23.7 s a pq on a stock Falcon (TGBENCH, 10 Dec 2026).
 *
 * Built twice on the Atari (atari/Makefile): as it is with -m68030, whose
 * `(uint64_t)a * b` is the 64-bit mulu.l, and with -DMTP_PQ_NW (-m68020-60,
 * the names ending _nw) where each 32 x 32 -> 64 product is four 16 x 16
 * ones. A 68040 or 68060 traps the 64-bit mulu.l into its support package
 * (an exception where none is installed), so mtp.c takes the second copy
 * there (mc_pq_nowide); a 68030 and a Vampire's 68080 keep the first.
 */
#include <stdint.h>
#include "mtp.h"

#ifdef MTP_PQ_NW
#define mtp_factor_begin mtp_factor_begin_nw
#define mtp_factor_step mtp_factor_step_nw
#define mtp_factor mtp_factor_nw
/* a 32 x 32 -> 64 product from four 16 x 16 ones: 32-bit multiplies only */
static uint64_t mul32(uint32_t a, uint32_t b)
{
	uint32_t al = a & 0xFFFF, ah = a >> 16, bl = b & 0xFFFF, bh = b >> 16;
	uint32_t ll = al * bl, lh = al * bh, hl = ah * bl, hh = ah * bh;
	uint32_t mid = (ll >> 16) + (lh & 0xFFFF) + (hl & 0xFFFF);
	return ((uint64_t)(hh + (lh >> 16) + (hl >> 16) + (mid >> 16)) << 32) | ((uint32_t)mid << 16) | (ll & 0xFFFF);
}
#else
#define mul32(a, b) ((uint64_t)(uint32_t)(a) * (uint32_t)(b))
#endif

#define MONT MTP_MONT

/* hi:lo = a * b */
static void mul64(uint64_t a, uint64_t b, uint64_t *hi, uint64_t *lo)
{
	uint32_t a0 = (uint32_t)a, a1 = (uint32_t)(a >> 32), b0 = (uint32_t)b, b1 = (uint32_t)(b >> 32);
	uint64_t p00 = mul32(a0, b0), p01 = mul32(a0, b1), p10 = mul32(a1, b0), p11 = mul32(a1, b1);
	uint64_t mid = (p00 >> 32) + (uint32_t)p01 + (uint32_t)p10;
	*lo = (mid << 32) | (uint32_t)p00;
	*hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
}

/* the low 64 bits of a * b */
static uint64_t mullo(uint64_t a, uint64_t b)
{
	uint32_t a0 = (uint32_t)a, a1 = (uint32_t)(a >> 32), b0 = (uint32_t)b, b1 = (uint32_t)(b >> 32);
	return mul32(a0, b0) + ((uint64_t)(a0 * b1 + a1 * b0) << 32);
}

/* a * b / 2^64 mod n, for a, b < n < 2^63 */
static uint64_t mmul(const MONT *m, uint64_t a, uint64_t b)
{
	uint64_t th, tl, mh, ml, u, k;
	mul64(a, b, &th, &tl);
	k = mullo(tl, m->ninv);
	mul64(k, m->n, &mh, &ml);
	/* (t + k n) / 2^64: the low halves add to 0 mod 2^64, with a carry unless both are 0 */
	u = th + mh + (tl != 0);
	return u >= m->n ? u - m->n : u;
}

static uint64_t addmod(uint64_t a, uint64_t b, uint64_t n)
{
	uint64_t s = a + b;		/* a, b < n < 2^63: no overflow */
	return s >= n ? s - n : s;
}

static uint64_t gcd64(uint64_t a, uint64_t b)
{
	int shift = 0;
	if (!a)
		return b;
	if (!b)
		return a;
	while (!((a | b) & 1)) {
		a >>= 1;
		b >>= 1;
		shift++;
	}
	while (!(a & 1))
		a >>= 1;
	do {
		while (!(b & 1))
			b >>= 1;
		if (a > b) {
			uint64_t t = a;
			a = b;
			b = t;
		}
		b -= a;
	} while (b);
	return a << shift;
}

/* Brent's rho as a job: each mtp_factor_step does at most `budget` steps of
   the sequence, so the key exchange runs between the window's events */
enum { P_C, P_X, P_ADV, P_BLK, P_IN, P_END, P_BACK, P_DONE, P_FAIL };

static uint64_t f_next(const MTP_FACTOR *f, uint64_t v)
{
	return addmod(mmul(&f->m, v, v), f->c, f->m.n);
}

int mtp_factor_begin(MTP_FACTOR *f, uint64_t pq)
{
	uint64_t inv;
	int i;
	f->ph = P_FAIL;
	if (pq < 6 || pq >> 63)
		return -1;
	f->m.n = pq;
	if (!(pq & 1)) {
		f->g = 2;
		f->ph = P_DONE;
		return 0;
	}
	inv = pq;			/* Newton: each step doubles the bits right (3, 6, ... 96) */
	for (i = 0; i < 5; i++)
		inv *= 2 - pq * inv;
	f->m.ninv = 0 - inv;
	f->c = 1;
	f->ph = P_C;
	return 0;
}

int mtp_factor_step(MTP_FACTOR *f, unsigned long budget, uint32_t *p, uint32_t *q)
{
	uint64_t n = f->m.n;
	while (budget) {
		switch (f->ph) {
		case P_C:
			if (f->c >= 40) {
				f->ph = P_FAIL;
				break;
			}
			/* in Montgomery form throughout: gcd(q R mod n, n) = gcd(q, n) for odd n */
			f->y = 2 % n;
			f->r = 1;
			f->qq = 1;
			f->g = 1;
			f->x = f->ys = f->y;
			f->ph = P_X;
			break;
		case P_X:
			if (f->g != 1) {
				f->ph = P_END;
				break;
			}
			f->x = f->y;
			f->i = 0;
			f->ph = P_ADV;
			break;
		case P_ADV:
			while (f->i < f->r && budget) {
				f->y = f_next(f, f->y);
				f->i++;
				budget--;
			}
			if (f->i == f->r) {
				f->k = 0;
				f->ph = P_BLK;
			}
			break;
		case P_BLK:
			if (f->k < f->r && f->g == 1) {
				f->ys = f->y;
				f->i = 0;
				f->ph = P_IN;
				break;
			}
			f->r <<= 1;
			f->ph = f->r > ((uint64_t)1 << 24) ? P_END : P_X;
			break;
		case P_IN:
			while (f->i < 64 && f->i < f->r - f->k && budget) {
				f->y = f_next(f, f->y);
				f->qq = mmul(&f->m, f->qq, f->x > f->y ? f->x - f->y : f->y - f->x);
				f->i++;
				budget--;
			}
			if (f->i == 64 || f->i == f->r - f->k) {
				f->g = gcd64(f->qq, n);
				f->k += 64;
				f->ph = P_BLK;
			}
			break;
		case P_END:
			if (f->g == n || f->g == 0) {	/* back up a step at a time */
				f->ph = P_BACK;
				break;
			}
			if (f->g != 1) {
				f->ph = P_DONE;
				break;
			}
			f->c++;
			f->ph = P_C;
			break;
		case P_BACK:
			f->ys = f_next(f, f->ys);
			f->g = gcd64(f->x > f->ys ? f->x - f->ys : f->ys - f->x, n);
			budget--;
			if (f->g != 1) {
				if (f->g != n) {
					f->ph = P_DONE;
				} else {
					f->c++;
					f->ph = P_C;
				}
			}
			break;
		case P_DONE: {
			uint64_t d = f->g, e = n / d;
			if (d > e) {
				uint64_t t = d;
				d = e;
				e = t;
			}
			if (d >> 32 || e >> 32 || (uint64_t)d * e != n) {
				f->ph = P_FAIL;
				return -1;
			}
			*p = (uint32_t)d;
			*q = (uint32_t)e;
			return 1;
		}
		default:
			return -1;
		}
	}
	return 0;
}

int mtp_factor(uint64_t pq, uint32_t *p, uint32_t *q)
{
	MTP_FACTOR f;
	int r;
	if (mtp_factor_begin(&f, pq))
		return -1;
	while (!(r = mtp_factor_step(&f, 100000, p, q)))
		;
	return r == 1 ? 0 : -1;
}
