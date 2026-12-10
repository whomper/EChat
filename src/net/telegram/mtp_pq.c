/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * mtp_pq.c - pq factored for the key exchange (mtp.h's mtp_factor): Pollard's
 * rho, Brent's way, in 64-bit Montgomery arithmetic built from 32 x 32 -> 64
 * products (the 68030's mulu.l), with a binary gcd: no 64-bit division in the
 * loop. The first version's bit-at-a-time product and libgcc's 64-bit `%`
 * took 23.7 s a pq on a stock Falcon (TGBENCH, 10 Dec 2026).
 */
#include <stdint.h>
#include "mtp.h"

typedef struct {
	uint64_t n, ninv;		/* ninv = -n^-1 mod 2^64 */
} MONT;

/* hi:lo = a * b */
static void mul64(uint64_t a, uint64_t b, uint64_t *hi, uint64_t *lo)
{
	uint32_t a0 = (uint32_t)a, a1 = (uint32_t)(a >> 32), b0 = (uint32_t)b, b1 = (uint32_t)(b >> 32);
	uint64_t p00 = (uint64_t)a0 * b0, p01 = (uint64_t)a0 * b1, p10 = (uint64_t)a1 * b0, p11 = (uint64_t)a1 * b1;
	uint64_t mid = (p00 >> 32) + (uint32_t)p01 + (uint32_t)p10;
	*lo = (mid << 32) | (uint32_t)p00;
	*hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
}

/* the low 64 bits of a * b */
static uint64_t mullo(uint64_t a, uint64_t b)
{
	uint32_t a0 = (uint32_t)a, a1 = (uint32_t)(a >> 32), b0 = (uint32_t)b, b1 = (uint32_t)(b >> 32);
	return (uint64_t)a0 * b0 + ((uint64_t)(a0 * b1 + a1 * b0) << 32);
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

int mtp_factor(uint64_t pq, uint32_t *p, uint32_t *q)
{
	MONT m;
	uint64_t c, y, x, g, r, k, i, qq, ys, d, inv;
	if (pq < 6 || pq >> 63)
		return -1;
	if (!(pq & 1)) {
		d = 2;
		goto found;
	}
	m.n = pq;
	inv = pq;			/* Newton: each step doubles the bits right (3, 6, ... 96) */
	for (i = 0; i < 5; i++)
		inv *= 2 - pq * inv;
	m.ninv = 0 - inv;
	for (c = 1; c < 40; c++) {
		/* in Montgomery form throughout: gcd(q R mod n, n) = gcd(q, n) for odd n */
		y = 2 % pq;
		r = 1;
		qq = 1;
		g = 1;
		x = y;
		ys = y;
		while (g == 1) {
			x = y;
			for (i = 0; i < r; i++)
				y = addmod(mmul(&m, y, y), c, pq);
			for (k = 0; k < r && g == 1; k += 64) {
				ys = y;
				for (i = 0; i < 64 && i < r - k; i++) {
					y = addmod(mmul(&m, y, y), c, pq);
					qq = mmul(&m, qq, x > y ? x - y : y - x);
				}
				g = gcd64(qq, pq);
			}
			r <<= 1;
			if (r > ((uint64_t)1 << 24))
				break;
		}
		if (g == pq || g == 0) {	/* back up a step at a time */
			do {
				ys = addmod(mmul(&m, ys, ys), c, pq);
				g = gcd64(x > ys ? x - ys : ys - x, pq);
			} while (g == 1);
		}
		if (g != 1 && g != pq) {
			d = g;
			goto found;
		}
	}
	return -1;
found:
	{
		uint64_t e = pq / d;
		if (d > e) {
			uint64_t t = d;
			d = e;
			e = t;
		}
		if (d >> 32 || e >> 32 || (uint64_t)d * e != pq)
			return -1;
		*p = (uint32_t)d;
		*q = (uint32_t)e;
	}
	return 0;
}
