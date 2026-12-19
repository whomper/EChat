/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * test_chat_id.c - tg_chat_id writes an id's decimal digits from 32-bit
 * divisions (no 64-bit divide: on the Atari that is common's ll64.c, 64
 * shifts and subtractions a digit; libgcc's is a 68060's trap), the same
 * digits as printf's, and tg_chat_parse reads them back.
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include "tg_chats.h"

static int fails;

static void one(char kind, uint64_t id)
{
	char out[ECN_ID], want[ECN_ID], k2;
	uint64_t id2;
	tg_chat_id(kind, id, out);
	snprintf(want, sizeof(want), "%c%llu", kind, (unsigned long long)id);
	if (strcmp(out, want) || (kind != '#' && (tg_chat_parse(out, &k2, &id2) || k2 != kind || id2 != id))) {
		printf("FAIL %s, want %s\n", out, want);
		fails++;
	}
}

int main(void)
{
	uint64_t edge[] = {0, 1, 9, 10, 99, 100, 65535, 65536, 999999999, 1000000000, 4294967295ULL, 4294967296ULL,
			   4294967297ULL, 6442450943ULL, 10000000000ULL, 1000000000000ULL, 1002345678901ULL,
			   9999999999999ULL, 281474976710655ULL, 281474976710656ULL, 18446744073709551615ULL};
	int i;
	srand(60);
	for (i = 0; i < (int)(sizeof(edge) / sizeof(edge[0])); i++)
		one('u', edge[i]);
	for (i = 0; i < 20000; i++) {
		uint64_t id = ((uint64_t)rand() << 40 ^ (uint64_t)rand() << 20 ^ (uint64_t)rand()) >> (rand() % 60);
		one("ugs#"[i & 3], id);	/* (# is a message's, which tg_chat_parse doesn't read) */
	}
	printf("test_chat_id: %s\n", fails ? "FAILED" : "all the same digits as printf's");
	return fails != 0;
}
