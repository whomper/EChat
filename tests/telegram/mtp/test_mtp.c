/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * test_mtp.c - mtp.c's parts that need no network, against ref.py (Python's
 * own AES, SHA-256 and pow, a second implementation):
 *   pq factored for products of two 32-bit primes;
 *   AES-256-IGE both ways, the key derivation (mtp_kdf2), modexp;
 *   a message sent through mtp_send and read back by a stand-in server that
 *   decrypts it as Telegram would (x = 0), then a server message (x = 8)
 *   through mtp_recv, and the same with each byte changed: refused.
 * usage: test_mtp VECTORS (ref.py's output)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../../src/net/telegram/mtp.h"
#include "../../../src/net/telegram/mtp_crypto.h"
#include "../../../src/net/telegram/tl.h"

static int fails, checks;

static void check(int ok, const char *what)
{
	checks++;
	if (!ok) {
		printf("FAIL %s\n", what);
		fails++;
	}
}

static int unhex(const char *h, unsigned char *out, size_t max)
{
	size_t n = 0;
	while (h[0] && h[1] && h[0] != '\n' && n < max) {
		unsigned v;
		sscanf(h, "%2x", &v);
		out[n++] = (unsigned char)v;
		h += 2;
	}
	return (int)n;
}

/* ---- a loopback "connection" ---- */
static unsigned char pipe_buf[1 << 21];
static size_t pipe_w;
static int lo_send(void *c, const void *d, size_t n)
{
	(void)c;
	if (pipe_w + n > sizeof pipe_buf)
		return -1;
	memcpy(pipe_buf + pipe_w, d, n);
	pipe_w += n;
	return 0;
}
static int64_t fixed_now(void)
{
	return 1796900000;
}

/* the server's side of one message: x = 8, salt and session as given */
static size_t server_message(MTP *m, const unsigned char *body, size_t n, uint64_t msg_id, unsigned char *out)
{
	unsigned char plain[4096], big[32], key[32], iv[32];
	size_t len = 0, pad;
	TLW w;
	tlw_init(&w, plain, sizeof plain);
	tlw_long(&w, m->salt);
	tlw_long(&w, m->session_id);
	tlw_long(&w, msg_id);
	tlw_int(&w, 1);
	tlw_int(&w, (uint32_t)n);
	tlw_raw(&w, body, n);
	len = tlw_len(&w);
	pad = 12 + ((16 - (len + 12) % 16) % 16);
	memset(plain + len, 0xab, pad);
	len += pad;
	mc_sha256(m->auth_key + 88 + 8, 32, plain, len, 0, 0, big);
	mtp_kdf2(m->auth_key, big + 8, 8, key, iv);
	mc_aes_ige(key, iv, plain, len, 1);
	out[0] = (unsigned char)(24 + len);
	out[1] = (unsigned char)((24 + len) >> 8);
	out[2] = out[3] = 0;
	tlw_init(&w, out + 4, 24);
	tlw_long(&w, m->auth_key_id);
	tlw_raw(&w, big + 8, 16);
	memcpy(out + 28, plain, len);
	return 28 + len;
}

int main(int argc, char **argv)
{
	FILE *f;
	char line[8192];
	if (argc < 2 || !(f = fopen(argv[1], "r"))) {
		printf("usage: test_mtp VECTORS\n");
		return 2;
	}
	while (fgets(line, sizeof line, f)) {
		char kind[16];
		static unsigned char a[4096], b[4096], c[4096], d[4096], e[4096], out[4096];
		int na, nb, nc, nd, ne;
		char *s = line, *t[6];
		int k = 0;
		sscanf(line, "%15s", kind);
		while (k < 6 && (s = strchr(s, ' '))) {
			*s++ = 0;
			t[k++] = s;
		}
		if (!strcmp(kind, "factor")) {
			unsigned long long pq;
			unsigned p0, q0;
			uint32_t p, q;
			sscanf(t[0], "%llu", &pq);
			sscanf(t[1], "%u", &p0);
			sscanf(t[2], "%u", &q0);
			check(mtp_factor(pq, &p, &q) == 0 && p == p0 && q == q0, "factor");
			{	/* the same in slices of 7 steps, as the window's turns run it */
				MTP_FACTOR f;
				int r = mtp_factor_begin(&f, pq), slices = 0;
				p = q = 0;
				while (!r && !(r = mtp_factor_step(&f, 7, &p, &q)))
					slices++;
				check(r == 1 && p == p0 && q == q0 && slices > 1, "factor in slices");
			}
		} else if (!strcmp(kind, "ige")) {	/* key iv plain cipher */
			na = unhex(t[0], a, sizeof a);
			nb = unhex(t[1], b, sizeof b);
			nc = unhex(t[2], c, sizeof c);
			nd = unhex(t[3], d, sizeof d);
			(void)na;
			(void)nb;
			memcpy(out, c, (size_t)nc);
			mc_aes_ige(a, b, out, (size_t)nc, 1);
			check(nc == nd && !memcmp(out, d, (size_t)nd), "AES-IGE encrypt");
			mc_aes_ige(a, b, out, (size_t)nc, 0);
			check(!memcmp(out, c, (size_t)nc), "AES-IGE decrypt");
		} else if (!strcmp(kind, "kdf")) {	/* auth_key msg_key x key iv */
			unsigned char key[32], iv[32];
			int x;
			unhex(t[0], a, sizeof a);
			unhex(t[1], b, sizeof b);
			sscanf(t[2], "%d", &x);
			unhex(t[3], c, sizeof c);
			unhex(t[4], d, sizeof d);
			mtp_kdf2(a, b, x, key, iv);
			check(!memcmp(key, c, 32) && !memcmp(iv, d, 32), "kdf2");
		} else if (!strcmp(kind, "pow")) {	/* x e m result */
			na = unhex(t[0], a, sizeof a);
			nb = unhex(t[1], b, sizeof b);
			nc = unhex(t[2], c, sizeof c);
			ne = unhex(t[3], e, sizeof e);
			check(na == nc && ne == nc && mc_modexp(out, a, b, (size_t)nb, c, (size_t)nc) == 0 &&
			      !memcmp(out, e, (size_t)ne), "modexp");
		} else if (!strcmp(kind, "pbkdf2")) {	/* pass salt iterations key */
			MC_PBKDF2 j;
			unsigned long it;
			na = unhex(t[0], a, sizeof a);
			nb = unhex(t[1], b, sizeof b);
			sscanf(t[2], "%lu", &it);
			unhex(t[3], c, sizeof c);
			mc_pbkdf2_begin(&j, a, (size_t)na, b, (size_t)nb, it);
			while (mc_pbkdf2_step(&j, 7))
				;
			mc_pbkdf2_end(&j, out);
			check(!memcmp(out, c, 64), "pbkdf2-sha512");
		} else if (!strcmp(kind, "sha256")) {
			na = unhex(t[0], a, sizeof a);
			unhex(t[1], b, sizeof b);
			mc_sha256(a, (size_t)na, 0, 0, 0, 0, out);
			check(!memcmp(out, b, 32), "sha256");
		}
	}
	fclose(f);

	{	/* the message layer, both ways, through a loopback */
		MTP m;
		unsigned char body[64], pkt[4096], copy[4096], key[32], iv[32], big[32], *back;
		size_t n, len, i;
		uint64_t id;
		int refused = 0, tried = 0;
		mtp_init(&m, 2, 1);
		m.send = lo_send;
		m.now = fixed_now;
		mc_random(m.auth_key, 256);
		m.auth_key_id = 0x1122334455667788ULL;
		m.salt = 0xabcdef;
		m.have_key = 1;
		mtp_new_session(&m);
		for (i = 0; i < sizeof body; i++)
			body[i] = (unsigned char)i;
		check(mtp_send(&m, body, sizeof body, 1, &id) == 0, "mtp_send");
		/* as Telegram reads it: the packet, its framing the transport's */
		len = pipe_w;
		memcpy(pkt, pipe_buf, len);
		mtp_kdf2(m.auth_key, pkt + 8, 0, key, iv);
		mc_aes_ige(key, iv, pkt + 24, len - 24, 0);
		mc_sha256(m.auth_key + 88, 32, pkt + 24, len - 24, 0, 0, big);
		check(!memcmp(big + 8, pkt + 8, 16), "the server finds our msg_key right");
		check(!memcmp(pkt + 24 + 32, body, sizeof body) && (id & 3) == 0, "the server reads our body");
		check(pkt[24 + 24] == 1, "a content message's seq_no is 1");
		/* a server message back */
		n = server_message(&m, body, 40, ((uint64_t)1796900000 << 32) | 1, pkt) - 4;
		memcpy(copy, pkt + 4, n);
		check(mtp_open(&m, copy, n, &back, &len) == 0 && len == 40 && !memcmp(back, body, 40),
		      "mtp_open reads the server's message");
		/* every byte changed: refused */
		for (i = 0; i < n; i++) {
			memcpy(copy, pkt + 4, n);
			copy[i] ^= 0x41;
			tried++;
			refused += mtp_open(&m, copy, n, &back, &len) != 0;
		}
		check(refused == tried, "every changed byte refused");
		printf("message layer: %d of %d changed messages refused\n", refused, tried);
	}
	printf("test_mtp: %d checks, %d failures\n", checks, fails);
	return fails != 0;
}
