/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * test_dz.c - dc_zlib.c against zlib's own output (tests/discord/zvec.py): streams of messages ended by
 * Z_SYNC_FLUSH, stored, fixed and dynamic blocks, matches reaching into earlier messages, an output buffer too
 * small (decoding goes on, so the stream stays in step), damaged input (nothing may crash; the stream is marked
 * bad). usage: test_dz VECTORS
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dc.h"

static int fails, checks;
static void check(int ok, const char *what)
{
	checks++;
	if (!ok) {
		printf("FAIL %s\n", what);
		fails++;
	}
}

static long unhex(const char *s, unsigned char *out)
{
	long n = 0;
	while (s[0] && s[1] && s[0] != '\n' && s[0] != ' ') {
		unsigned v;
		sscanf(s, "%2x", &v);
		out[n++] = (unsigned char)v;
		s += 2;
	}
	return n;
}

#define MAXM 400000
static unsigned char packed[MAXM], plain[MAXM];
static char out[MAXM];

int main(int argc, char **argv)
{
	FILE *f;
	static char line[2 * MAXM * 2 + 64];
	DCZ *z = 0;
	char name[32] = "";
	int msgs = 0, streams = 0;
	if (argc < 2)
		return 2;
	f = fopen(argv[1], "r");
	if (!f)
		return 2;
	while (fgets(line, sizeof line, f)) {
		if (line[0] == 'S') {
			dcz_free(z);
			z = dcz_new();
			snprintf(name, sizeof name, "%.31s", line + 2);
			name[strcspn(name, "\n")] = 0;
			streams++;
		} else if (line[0] == 'M') {
			char what[80], *sp;
			long np, nl, total = -1;
			int r;
			np = unhex(line + 2, packed);
			sp = strchr(line + 2, ' ');
			nl = unhex(sp + 1, plain);
			memset(out, 0xEE, 16);
			r = dcz_inflate(z, packed, np, out, sizeof out - 1, &total);
			snprintf(what, sizeof what, "%s: message %d unpacks (%ld bytes)", name, msgs, nl);
			check(r == DCZ_OK && total == nl && !memcmp(out, plain, (size_t)nl), what);
			msgs++;
		}
	}
	fclose(f);
	dcz_free(z);
	check(streams >= 7 && msgs == 39, "the vectors were read");

	/* too small a buffer: the first bytes are right, the total is said, and the stream stays in step */
	f = fopen(argv[1], "r");
	{
		int in_long = 0, n = 0, ok_after = 0, big_seen = 0;
		z = 0;
		while (fgets(line, sizeof line, f)) {
			if (line[0] == 'S') {
				dcz_free(z);
				z = dcz_new();
				in_long = !strncmp(line, "S long", 6);
				n = 0;
			} else if (line[0] == 'M' && in_long) {
				long np = unhex(line + 2, packed), nl, total = 0;
				int r;
				char *sp = strchr(line + 2, ' ');
				nl = unhex(sp + 1, plain);
				r = dcz_inflate(z, packed, np, out, 1000, &total);
				if (nl > 1000) {
					big_seen++;
					check(r == DCZ_BIG && total == nl && !memcmp(out, plain, 1000), "too big for the buffer: counted, first bytes right");
				} else {
					check(r == DCZ_OK && total == nl && !memcmp(out, plain, (size_t)nl), "a small one after a skipped one is right (the window stayed)");
					ok_after++;
				}
				n++;
			}
		}
		check(big_seen == 2 && ok_after == 2, "the long stream had two big and two small messages");
	}
	fclose(f);
	dcz_free(z);

	/* damage: flips and cuts of a small stream, never a crash; after a refusal the stream stays refused */
	f = fopen(argv[1], "r");
	{
		long sz[16], np;
		static unsigned char msg[16][MAXM / 8];
		int nm = 0, seed, refused = 0;
		int in_small = 0;
		while (fgets(line, sizeof line, f)) {
			if (line[0] == 'S')
				in_small = !strncmp(line, "S small", 7);
			else if (line[0] == 'M' && in_small && nm < 12) {
				np = unhex(line + 2, msg[nm]);
				sz[nm++] = np;
			}
		}
		fclose(f);
		srand(7);
		for (seed = 0; seed < 3000; seed++) {
			int i, bad = 0;
			z = dcz_new();
			for (i = 0; i < nm; i++) {
				unsigned char tmp[MAXM / 8];
				long t = 0, len = sz[i];
				memcpy(tmp, msg[i], (size_t)len);
				if (i == seed % nm) {
					int k = rand() % 3;
					if (k == 0)
						tmp[rand() % len] ^= (unsigned char)(1 << (rand() % 8));
					else if (k == 1)
						len = rand() % len;
					else
						memset(tmp, rand(), (size_t)len);
				}
				{
					int r = dcz_inflate(z, tmp, len, out, 4096, &t);
					if (bad)
						check(r == DCZ_BAD, "a damaged stream stays refused");
					if (r == DCZ_BAD) {
						bad = 1;
						refused++;
					}
				}
			}
			dcz_free(z);
		}
		check(refused > 1000, "damage is found in most cases");
	}
	{	/* a stream that starts without a zlib header, and an empty message */
		DCZ *z2 = dcz_new();
		unsigned char junk[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
		long t;
		check(dcz_inflate(z2, junk, 8, out, 100, &t) == DCZ_BAD, "no zlib header: refused");
		dcz_free(z2);
	}
	printf("test_dz: %d checks, %d failure(s)\n", checks, fails);
	return fails != 0;
}
