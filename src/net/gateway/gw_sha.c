/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/* gw_sha.c - SHA-256 (FIPS 180-4) and HMAC (RFC 2104), small and in plain C: the Gateway's proofs are made with it,
   and an ST has no TLS.OVL to ask. About 600 bytes of tables and 1.2 KB of code on a 68000. See gw.h. */
#include <string.h>
#include "gw.h"

static const uint32_t K[64] = {
	0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
	0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
	0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
	0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
	0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
	0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
	0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
	0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void block(GW_SHA *s, const unsigned char *p)
{
	uint32_t w[64], a, b, c, d, e, f, g, h, t1, t2;
	int i;
	for (i = 0; i < 16; i++)
		w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
	for (i = 16; i < 64; i++) {
		uint32_t s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
		uint32_t s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
		w[i] = w[i - 16] + s0 + w[i - 7] + s1;
	}
	a = s->h[0], b = s->h[1], c = s->h[2], d = s->h[3], e = s->h[4], f = s->h[5], g = s->h[6], h = s->h[7];
	for (i = 0; i < 64; i++) {
		t1 = h + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
		t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
		h = g, g = f, f = e, e = d + t1, d = c, c = b, b = a, a = t1 + t2;
	}
	s->h[0] += a, s->h[1] += b, s->h[2] += c, s->h[3] += d, s->h[4] += e, s->h[5] += f, s->h[6] += g, s->h[7] += h;
}

void gw_sha_begin(GW_SHA *s)
{
	static const uint32_t iv[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c,
					0x1f83d9ab, 0x5be0cd19 };
	memcpy(s->h, iv, sizeof iv);
	s->lo = s->hi = 0;
	s->n = 0;
}

void gw_sha_update(GW_SHA *s, const void *d, size_t n)
{
	const unsigned char *p = d;
	uint32_t old = s->lo;
	s->lo += (uint32_t)n;
	if (s->lo < old)
		s->hi++;
	while (n) {
		size_t k = 64 - (size_t)s->n;
		if (k > n)
			k = n;
		memcpy(s->buf + s->n, p, k);
		s->n += (int)k, p += k, n -= k;
		if (s->n == 64) {
			block(s, s->buf);
			s->n = 0;
		}
	}
}

void gw_sha_end(GW_SHA *s, unsigned char out[32])
{
	unsigned char pad[72];
	uint32_t lo = s->lo, hi = s->hi;	/* the length in bits: (hi:lo) << 3 */
	uint32_t bl = lo << 3, bh = hi << 3 | lo >> 29;
	int k = s->n < 56 ? 56 - s->n : 120 - s->n, i;
	memset(pad, 0, sizeof pad);
	pad[0] = 0x80;
	gw_sha_update(s, pad, (size_t)k);
	for (i = 0; i < 4; i++) {
		pad[i] = (unsigned char)(bh >> (24 - 8 * i));
		pad[4 + i] = (unsigned char)(bl >> (24 - 8 * i));
	}
	gw_sha_update(s, pad, 8);
	for (i = 0; i < 8; i++) {
		out[4 * i] = (unsigned char)(s->h[i] >> 24);
		out[4 * i + 1] = (unsigned char)(s->h[i] >> 16);
		out[4 * i + 2] = (unsigned char)(s->h[i] >> 8);
		out[4 * i + 3] = (unsigned char)s->h[i];
	}
}

void gw_hmac(const void *key, size_t klen, const void *msg, size_t mlen, unsigned char out[32])
{
	unsigned char k[64], pad[64], inner[32];
	GW_SHA s;
	int i;
	memset(k, 0, sizeof k);
	if (klen > 64) {
		gw_sha_begin(&s);
		gw_sha_update(&s, key, klen);
		gw_sha_end(&s, k);
	} else
		memcpy(k, key, klen);
	for (i = 0; i < 64; i++)
		pad[i] = k[i] ^ 0x36;
	gw_sha_begin(&s);
	gw_sha_update(&s, pad, 64);
	gw_sha_update(&s, msg, mlen);
	gw_sha_end(&s, inner);
	for (i = 0; i < 64; i++)
		pad[i] = k[i] ^ 0x5c;
	gw_sha_begin(&s);
	gw_sha_update(&s, pad, 64);
	gw_sha_update(&s, inner, 32);
	gw_sha_end(&s, out);
	memset(k, 0, sizeof k);
}

void gw_proof(const char *secret, const char *kind, const char *net, const char *a, const char *b, char out[65])
{
	char m[112];
	unsigned char d[32];
	size_t n = 0, k;
	k = strlen(kind), memcpy(m + n, kind, k), n += k;
	m[n++] = ':';
	k = strlen(net) > 12 ? 12 : strlen(net), memcpy(m + n, net, k), n += k;
	m[n++] = ':';
	k = strlen(a) > 40 ? 40 : strlen(a), memcpy(m + n, a, k), n += k;
	m[n++] = ':';
	k = strlen(b) > 40 ? 40 : strlen(b), memcpy(m + n, b, k), n += k;
	gw_hmac(secret, strlen(secret), m, n, d);
	gw_hex(d, 32, out);
	memset(m, 0, sizeof m);
}
