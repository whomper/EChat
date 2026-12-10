/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * test_tl.c - tl.c against objects made by mkobjects.py's own encoder:
 *   every object is taken whole, to its last byte;
 *   every object cut short is refused, never read past;
 *   every object with a byte changed is taken or refused, never read past
 *   (AddressSanitizer watches: each copy is in a buffer of its exact size);
 *   the writer's strings and bytes read back the same.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../../src/net/telegram/tl.h"

static int fails;

static void check(int ok, const char *what, long i)
{
	if (!ok) {
		if (fails < 20)
			printf("FAIL %s (object %ld)\n", what, i);
		fails++;
	}
}

static int walk(const uint8_t *d, uint32_t n, int type, size_t *used)
{
	uint8_t *copy = malloc(n ? n : 1);	/* exactly n: ASan catches a read past */
	TLR r;
	int rc;
	memcpy(copy, d, n);
	tlr_init(&r, copy, n);
	rc = tl_skip_type(&r, type);
	*used = (size_t)(r.p - copy);
	free(copy);
	return rc;
}

int main(int argc, char **argv)
{
	FILE *f;
	long count = 0, cut = 0, changed = 0, refused = 0;
	uint8_t head[8];
	if (argc < 2 || !(f = fopen(argv[1], "rb"))) {
		printf("usage: test_tl OBJECTS\n");
		return 2;
	}
	while (fread(head, 1, 8, f) == 8) {
		uint32_t type = head[0] | head[1] << 8 | head[2] << 16 | (uint32_t)head[3] << 24;
		uint32_t n = head[4] | head[5] << 8 | head[6] << 16 | (uint32_t)head[7] << 24;
		uint8_t *d = malloc(n ? n : 1);
		size_t used;
		uint32_t k;
		if (fread(d, 1, n, f) != n)
			break;
		check(walk(d, n, (int)type, &used) == 0 && used == n, "taken whole", count);
		{	/* field by field: every field visited in order, then closed, ends where the walk did */
			TLR r;
			TLOBJ o;
			int k, nf;
			tlr_init(&r, d, n);
			if (tl_open(&o, &r, (int)type) == 0) {
				nf = tl_ctors[o.ctor].n;
				for (k = 0; k < nf; k += 1 + (int)(count % 3))
					tl_field(&o, k);
				check(tl_close(&o) == 0 && r.p == r.end, "fields whole", count);
			} else
				check(0, "opened", count);
		}
		/* cut short: always refused */
		for (k = 0; k < n; k += 1 + n / 16) {
			check(walk(d, k, (int)type, &used) != 0, "cut short refused", count);
			cut++;
		}
		/* a byte changed: anything but reading past */
		for (k = 0; k < n && k < 64; k += 3) {
			uint8_t keep = d[k];
			d[k] ^= (uint8_t)(0x5a + k);
			refused += walk(d, n, (int)type, &used) != 0;
			d[k] = keep;
			changed++;
		}
		free(d);
		count++;
	}
	fclose(f);

	{	/* the writer: lengths 0..300 read back */
		static uint8_t buf[2048], src[300];
		int i;
		for (i = 0; i < 300; i++)
			src[i] = (uint8_t)(i * 7);
		for (i = 0; i <= 300; i++) {
			TLW w;
			TLR r;
			uint32_t n;
			const uint8_t *p;
			tlw_init(&w, buf, sizeof buf);
			tlw_bytes(&w, src, (size_t)i);
			tlw_int(&w, 0x12345678);
			check(!w.err && tlw_len(&w) % 4 == 0, "written padded", i);
			tlr_init(&r, buf, tlw_len(&w));
			p = tlr_bytes(&r, &n);
			check(p && n == (uint32_t)i && !memcmp(p, src, (size_t)i), "bytes back", i);
			check(tlr_int(&r) == 0x12345678 && r.p == r.end, "after bytes", i);
		}
	}
	printf("test_tl: %ld objects taken whole, %ld cut short refused, %ld changed (%ld refused), "
	       "%d failures\n", count, cut, changed, refused, fails);
	return fails != 0;
}
