/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * dc_zlib.c - the Gateway's transport compression (compress=zlib-stream): one zlib stream for the whole
 * connection, every gateway message ending in a Z_SYNC_FLUSH (an empty stored block, 00 00 ff ff).
 *
 * common's inflate.c cannot do it: its streaming reader treats the end of its input as damage, and a stream
 * that goes on in the next message needs the window of the last one and a start at a block boundary. This is a
 * small decoder for exactly that: a whole message in, its blocks decoded (it ends where a stored block ends,
 * byte aligned), the 32 KB window kept for the next message, the output into a buffer of the caller's. What
 * does not fit the buffer is still decoded (the window must stay right) and counted, so a big event is skipped
 * as it is without compression and the stream stays in step. After damage the stream is of no more use: the
 * caller connects again. Table decoding after zlib's puff (bit by bit within a code): small, and a 68000's.
 * If common gets a resumable inflate, this file can go.
 */
#include <stdlib.h>
#include <string.h>
#include "dc.h"

#define WIN 32768

typedef struct {
	short count[16];
	short symbol[288];
} DH;

struct DCZ {
	unsigned char win[WIN];
	unsigned wpos;
	unsigned long total;		/* bytes unpacked so far (a distance may not reach before the start) */
	int hdr;			/* the 2-byte zlib header has been read */
	int bad;
	DH lit, dst;
};

/* one message's reading */
typedef struct {
	const unsigned char *in, *end;
	unsigned long buf;
	int cnt, bad;
	DCZ *z;
	unsigned char *out;
	long cap, n;
} RS;

static unsigned getbits(RS *s, int need)
{
	unsigned long v = s->buf;
	while (s->cnt < need) {
		if (s->in >= s->end) {
			s->bad = 1;
			return 0;
		}
		v |= (unsigned long)*s->in++ << s->cnt;
		s->cnt += 8;
	}
	s->buf = v >> need;
	s->cnt -= need;
	return (unsigned)(v & ((1UL << need) - 1));
}

static int decode(RS *s, const DH *h)
{
	int code = 0, first = 0, index = 0, len;
	for (len = 1; len <= 15; len++) {
		int count;
		code |= (int)getbits(s, 1);
		if (s->bad)
			return -1;
		count = h->count[len];
		if (code - count < first)
			return h->symbol[index + (code - first)];
		index += count;
		first += count;
		first <<= 1;
		code <<= 1;
	}
	return -1;
}

/* the canonical code of n lengths; <0 for an over-subscribed set, >0 for an incomplete one (allowed: a block
   with one distance code is) */
static int construct(DH *h, const short *length, int n)
{
	short offs[16];
	int len, symbol, left;
	memset(h->count, 0, sizeof h->count);
	for (symbol = 0; symbol < n; symbol++)
		h->count[length[symbol]]++;
	if (h->count[0] == n)
		return 0;
	left = 1;
	for (len = 1; len <= 15; len++) {
		left <<= 1;
		left -= h->count[len];
		if (left < 0)
			return left;
	}
	offs[1] = 0;
	for (len = 1; len < 15; len++)
		offs[len + 1] = (short)(offs[len] + h->count[len]);
	for (symbol = 0; symbol < n; symbol++)
		if (length[symbol])
			h->symbol[offs[length[symbol]]++] = (short)symbol;
	return left;
}

static void put(RS *s, unsigned char c)
{
	DCZ *z = s->z;
	z->win[z->wpos] = c;
	z->wpos = (z->wpos + 1) & (WIN - 1);
	z->total++;
	if (s->n < s->cap)
		s->out[s->n] = c;
	s->n++;
}

static const short lbase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115,
				 131, 163, 195, 227, 258 };
static const short lext[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const short dbase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537,
				 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
static const short dext[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

static int codes(RS *s, const DH *lc, const DH *dc)
{
	for (;;) {
		int sym = decode(s, lc);
		if (sym < 0)
			return -1;
		if (sym < 256) {
			put(s, (unsigned char)sym);
		} else if (sym == 256) {
			return 0;
		} else {
			int len, d;
			unsigned dist;
			sym -= 257;
			if (sym >= 29)
				return -1;
			len = lbase[sym] + (int)getbits(s, lext[sym]);
			d = decode(s, dc);
			if (d < 0 || d >= 30)
				return -1;
			dist = (unsigned)dbase[d] + getbits(s, dext[d]);
			if (s->bad || dist > s->z->total || dist > WIN)
				return -1;
			while (len--)
				put(s, s->z->win[(s->z->wpos - dist) & (WIN - 1)]);
		}
		if (s->bad)
			return -1;
	}
}

static int fixed(RS *s)
{
	static DH fl, fd;
	static int done;
	if (!done) {
		short l[288];
		int i;
		for (i = 0; i < 144; i++)
			l[i] = 8;
		for (; i < 256; i++)
			l[i] = 9;
		for (; i < 280; i++)
			l[i] = 7;
		for (; i < 288; i++)
			l[i] = 8;
		construct(&fl, l, 288);
		for (i = 0; i < 30; i++)
			l[i] = 5;
		construct(&fd, l, 30);
		done = 1;
	}
	return codes(s, &fl, &fd);
}

static int dynamic(RS *s)
{
	static const unsigned char order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
	short lengths[320];
	int nlen, ndist, ncode, i, err;
	DH *lit = &s->z->lit, *dst = &s->z->dst;
	nlen = (int)getbits(s, 5) + 257;
	ndist = (int)getbits(s, 5) + 1;
	ncode = (int)getbits(s, 4) + 4;
	if (s->bad || nlen > 286 || ndist > 30)
		return -1;
	for (i = 0; i < ncode; i++)
		lengths[order[i]] = (short)getbits(s, 3);
	for (; i < 19; i++)
		lengths[order[i]] = 0;
	if (s->bad || construct(lit, lengths, 19) != 0)
		return -1;
	for (i = 0; i < nlen + ndist;) {
		int sym = decode(s, lit);
		if (sym < 0)
			return -1;
		if (sym < 16) {
			lengths[i++] = (short)sym;
		} else {
			int rep, val = 0;
			if (sym == 16) {
				if (!i)
					return -1;
				val = lengths[i - 1];
				rep = 3 + (int)getbits(s, 2);
			} else if (sym == 17) {
				rep = 3 + (int)getbits(s, 3);
			} else {
				rep = 11 + (int)getbits(s, 7);
			}
			if (s->bad || i + rep > nlen + ndist)
				return -1;
			while (rep--)
				lengths[i++] = (short)val;
		}
	}
	if (lengths[256] == 0)
		return -1;
	err = construct(lit, lengths, nlen);
	if (err < 0 || (err > 0 && nlen - lit->count[0] != 1))
		return -1;
	err = construct(dst, lengths + nlen, ndist);
	if (err < 0 || (err > 0 && ndist - dst->count[0] != 1))
		return -1;
	return codes(s, lit, dst);
}

DCZ *dcz_new(void)
{
	return calloc(1, sizeof(DCZ));
}

void dcz_free(DCZ *z)
{
	free(z);
}

int dcz_inflate(DCZ *z, const unsigned char *in, long n, char *out, long cap, long *total)
{
	RS s;
	if (total)
		*total = 0;
	if (z->bad)
		return DCZ_BAD;
	memset(&s, 0, sizeof s);
	s.in = in;
	s.end = in + n;
	s.z = z;
	s.out = (unsigned char *)out;
	s.cap = cap;
	if (!z->hdr) {			/* the zlib header of the stream's first message */
		if (n < 2 || (in[0] & 15) != 8 || ((in[0] << 8) | in[1]) % 31 || (in[1] & 0x20)) {
			z->bad = 1;
			return DCZ_BAD;
		}
		s.in += 2;
		z->hdr = 1;
	}
	while (s.in < s.end || s.cnt >= 8) {
		int last = (int)getbits(&s, 1), type = (int)getbits(&s, 2), err;
		if (s.bad)
			break;
		if (type == 0) {
			unsigned len, nlen;
			s.buf = 0;	/* to the byte: what is left of this one is padding */
			s.cnt = 0;
			if (s.end - s.in < 4)
				goto bad;
			len = s.in[0] | (unsigned)s.in[1] << 8;
			nlen = s.in[2] | (unsigned)s.in[3] << 8;
			s.in += 4;
			if (len != (~nlen & 0xffff) || (long)len > s.end - s.in)
				goto bad;
			while (len--)
				put(&s, *s.in++);
			err = 0;
		} else if (type == 1) {
			err = fixed(&s);
		} else if (type == 2) {
			err = dynamic(&s);
		} else
			err = -1;
		if (err || s.bad)
			goto bad;
		if (last)
			break;
	}
	if (s.bad)
		goto bad;
	if (total)
		*total = s.n;
	return s.n > cap ? DCZ_BIG : DCZ_OK;
bad:
	z->bad = 1;
	return DCZ_BAD;
}
