/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * test_pq_nw.c - mtp_pq.c's second copy (-DMTP_PQ_NW: the 32 x 32 -> 64
 * products from 16 x 16 ones, for a 68040 and 68060, which trap the 68030's
 * 64-bit mulu.l) factors as the first copy does: the same p and q for
 * random semiprimes, whole and in small slices (the Atari's, a budget at a
 * time). The Makefile builds mtp_pq.c twice and links both.
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include "mtp.h"

static int fails;

static int is_prime(uint32_t n)
{
	uint32_t d;
	if (n < 2 || (n % 2 == 0 && n != 2))
		return 0;
	for (d = 3; (uint64_t)d * d <= n; d += 2)
		if (n % d == 0)
			return 0;
	return 1;
}

static uint32_t rnd_prime(uint32_t bits)
{
	for (;;) {
		uint32_t n = ((uint32_t)rand() << 12 ^ (uint32_t)rand()) & (bits == 32 ? 0xFFFFFFFFu : (1u << bits) - 1);
		n |= 1u << (bits - 1) | 1;
		if (is_prime(n))
			return n;
	}
}

/* which copy each machine runs (mtp.h's mtp_pq_nowide_for: _CPU, and common's cpu_is_080()) */
static void table(void)
{
	static const struct { const char *machine; long cpu; int is080, nowide; } t[] = {
		{"an ST (no _CPU)", 0, 0, 0},
		{"a 68020", 20, 0, 0},
		{"a TT or Falcon's 68030", 30, 0, 0},
		{"a 68040", 40, 0, 1},
		{"a CT60 or CT63's 68060", 60, 0, 1},
		{"a FireBee (FireTOS says _CPU 60)", 60, 0, 1},
		{"a V4SA on its own TOS (_CPU 80)", 80, 1, 0},
		{"a V4SA on EmuTOS (_CPU 40)", 40, 1, 0},
		{"a V4SA on FreeMiNT's 060 kernel (_CPU 60)", 60, 1, 0},
		{"a V4SA on FreeMiNT's 080 kernel (_CPU 80)", 80, 1, 0},
	};
	unsigned i;
	for (i = 0; i < sizeof(t) / sizeof(t[0]); i++)
		if (mtp_pq_nowide_for(t[i].cpu, t[i].is080) != t[i].nowide) {
			printf("FAIL %s: nowide %d, want %d\n", t[i].machine, !t[i].nowide, t[i].nowide);
			fails++;
		}
}

int main(void)
{
	int i, n = 0;
	srand(60);
	table();
	for (i = 0; i < 120; i++) {
		uint32_t a = rnd_prime(i % 3 == 0 ? 31 : i % 3 == 1 ? 24 : 16), b = rnd_prime(i % 2 ? 31 : 20), p, q, p2, q2, p3, q3;
		uint64_t pq;
		int r, slices = 0;
		MTP_FACTOR f;
		if (a == b)
			continue;
		if (a > b) {
			uint32_t t = a;
			a = b;
			b = t;
		}
		pq = (uint64_t)a * b;
		if (pq >> 63)
			continue;
		n++;
		if (mtp_factor(pq, &p, &q) || p != a || q != b) {
			printf("FAIL the 68030 copy: %llu\n", (unsigned long long)pq);
			fails++;
		}
		if (mtp_factor_nw(pq, &p2, &q2) || p2 != a || q2 != b) {
			printf("FAIL the _nw copy: %llu = %lu * %lu, got %lu * %lu\n", (unsigned long long)pq, (unsigned long)a,
			       (unsigned long)b, (unsigned long)p2, (unsigned long)q2);
			fails++;
		}
		r = mtp_factor_begin_nw(&f, pq);
		while (!r && !(r = mtp_factor_step_nw(&f, 7, &p3, &q3)))
			slices++;
		if (r != 1 || p3 != a || q3 != b) {
			printf("FAIL the _nw copy in slices: %llu\n", (unsigned long long)pq);
			fails++;
		}
	}
	printf("test_pq_nw: %d semiprimes, %s\n", n, fails ? "FAILED" : "all factored alike");
	return fails != 0;
}
