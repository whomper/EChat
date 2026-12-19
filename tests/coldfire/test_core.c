/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * test_core.c - EChat's network core as ColdFire code (-mcpu=5475, the FireBee) under
 * qemu-m68k -cpu cfv4e, as common/tests/coldfire runs common's: pq's factoring (both copies of
 * mtp_pq.c, the 68030's with its (uint64_t)a * b and the one without the 64-bit mulu.l: on a
 * ColdFire both are ll64.c's __muldi3) and tg_chat_id's digits. Every answer is checked against
 * its own expected value, and the same file built for the host (-DHOST) gives the same lines.
 */
#ifdef HOST
#include <stdio.h>
#define say(s) fputs(s, stdout)
#else
#include "rt.h"
#define say(s) out(s)
#endif
#include <stdint.h>
#include <string.h>
#include "mtp.h"
#include "tg_chats.h"

static int fails;

#ifndef HOST
/* what tg_chats.c asks of a C library and tests/coldfire's libc.c hasn't */
char *strcpy(char *d, const char *s)
{
	char *r = d;
	while ((*d++ = *s++))
		;
	return r;
}
char *strchr(const char *s, int c)
{
	for (; *s; s++)
		if (*s == (char)c)
			return (char *)s;
	return c ? 0 : (char *)s;
}
size_t strcspn(const char *s, const char *rej)
{
	size_t n = 0;
	for (; s[n]; n++)
		if (strchr(rej, s[n]))
			break;
	return n;
}
#endif

static void num(unsigned long long v)
{
	char b[24];
	int k = 24;
	b[--k] = 0;
	do {
		b[--k] = (char)('0' + v % 10);
		v /= 10;
	} while (v);
	say(b + k);
}

static void pq(uint32_t a, uint32_t b)
{
	uint64_t n = (uint64_t)a * b;
	uint32_t p, q, p2, q2;
	int r1 = mtp_factor(n, &p, &q), r2 = mtp_factor_nw(n, &p2, &q2);
	say("pq ");
	num(n);
	say(" = ");
	num(p);
	say(" * ");
	num(q);
	say(r1 == 0 && r2 == 0 && p == a && q == b && p2 == a && q2 == b ? "\n" : " FAIL\n");
	if (r1 || r2 || p != a || q != b || p2 != a || q2 != b)
		fails++;
}

static void id(char kind, uint64_t v, const char *want)
{
	char out_[ECN_ID];
	tg_chat_id(kind, v, out_);
	say(out_);
	if (strcmp(out_, want)) {
		say(" FAIL, want ");
		say(want);
		fails++;
	}
	say("\n");
}

int main(void)
{
	pq(1229, 1237);
	pq(65537, 65539);
	pq(2147483629UL, 2147483647UL);
	pq(1000003, 3037000493UL);
	pq(2, 4294967291UL);
	id('u', 0, "u0");
	id('u', 4294967295ULL, "u4294967295");
	id('u', 4294967296ULL, "u4294967296");
	id('g', 6442450943ULL, "g6442450943");
	id('s', 1002345678901ULL, "s1002345678901");
	id('s', 281474976710656ULL, "s281474976710656");
	id('u', 18446744073709551615ULL, "u18446744073709551615");
	say(fails ? "test_core: FAILED\n" : "test_core: all as expected\n");
#ifdef HOST
	return fails != 0;
#else
	sys_exit(fails != 0);
#endif
}
