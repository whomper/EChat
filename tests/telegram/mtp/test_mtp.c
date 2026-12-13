/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * test_mtp.c - mtp.c's parts that need no network, against ref.py (Python's
 * own AES, SHA-256 and pow, a second implementation):
 *   pq factored for products of two 32-bit primes;
 *   AES-256-IGE both ways, the key derivation (mtp_kdf2), modexp;
 *   a message sent through mtp_send and read back by a stand-in server that
 *   decrypts it as Telegram would (x = 0), then a server message (x = 8)
 *   through mtp_recv, and the same with each byte changed: refused;
 *   AES-IGE chained a piece at a time and SHA-256 in pieces against the
 *   one-shot calls, and big packets opened in slices (mtp_open_step) as
 *   one-shot, a forged msg_key refused only after the last slice;
 *   messages sealed in slices (mtp_seal, mtp_seal_step) to 64 KB, the hash
 *   in pieces and in one: the packet the one-shot seal of the same
 *   plaintext gives, nothing given to the transport before the last slice,
 *   queued messages in their order with their ids and seq_no, a cancel.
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

/* ---- the receive path in slices ---- */
extern int mc_test_no_pieces;
#define BIG (65536 + 1024)
static unsigned char big_a[BIG], big_b[BIG], big_c[BIG], big_pkt[BIG + 128], big_copy[BIG + 128];

static void fill(unsigned char *p, size_t n, unsigned seed)
{
	size_t i;
	for (i = 0; i < n; i++) {
		seed = seed * 1103515245u + 12345u;
		p[i] = (unsigned char)(seed >> 16);
	}
}

/* IGE over n bytes in pieces of `piece`, each piece's iv the last
   ciphertext and plaintext blocks of the one before (as mtp_open_step) */
static void ige_pieces(const unsigned char key[32], const unsigned char iv0[32], unsigned char *d, size_t n,
		       size_t piece, int enc)
{
	unsigned char iv[32], c[16];
	size_t at, k;
	memcpy(iv, iv0, 32);
	for (at = 0; at < n; at += k) {
		k = n - at < piece ? n - at : piece;
		memcpy(c, d + at + k - 16, 16);		/* the last block as it was, before it goes */
		mc_aes_ige(key, iv, d + at, k, enc);
		if (enc) {
			memcpy(iv, d + at + k - 16, 16);
			memcpy(iv + 16, c, 16);
		} else {
			memcpy(iv, c, 16);
			memcpy(iv + 16, d + at + k - 16, 16);
		}
	}
}

/* the server's side of a message of any size into big_pkt (no framing); its length */
static size_t server_big(MTP *m, const unsigned char *body, size_t n, uint64_t msg_id, size_t extra_pad)
{
	unsigned char lg[32], key[32], iv[32], *plain = big_pkt + 24;
	size_t len, pad;
	TLW w;
	tlw_init(&w, plain, BIG);
	tlw_long(&w, m->salt);
	tlw_long(&w, m->session_id);
	tlw_long(&w, msg_id);
	tlw_int(&w, 3);
	tlw_int(&w, (uint32_t)n);
	tlw_raw(&w, body, n);
	len = tlw_len(&w);
	pad = 12 + ((16 - (len + 12) % 16) % 16) + extra_pad;
	fill(plain + len, pad, (unsigned)n);
	len += pad;
	mc_sha256(m->auth_key + 88 + 8, 32, plain, len, 0, 0, lg);
	mtp_kdf2(m->auth_key, lg + 8, 8, key, iv);
	mc_aes_ige(key, iv, plain, len, 1);
	tlw_init(&w, big_pkt, 24);
	tlw_long(&w, m->auth_key_id);
	tlw_raw(&w, lg + 8, 16);
	return 24 + len;
}

/* open big_copy (len bytes) in slices; 1 when read, -1 when refused; *steps
   how many steps answered "more" before the end */
static int open_sliced(MTP *m, size_t len, size_t slice, unsigned char **body, size_t *n, int *steps)
{
	int r;
	*steps = 0;
	if (mtp_open_begin(m, big_copy, len))
		return -1;
	while ((r = mtp_open_step(m, slice, body, n)) == 0)
		++*steps;
	return r;
}

static void sliced_tests(void)
{
	static const size_t sizes[] = { 16, 512, 4096, 65536, 65536 + 48 };
	static const size_t pieces[] = { 16, 48, 512, 4096 };
	unsigned char key[32], iv[32], h1[32], h2[32];
	size_t i, j, k;
	fill(key, 32, 1);
	fill(iv, 32, 2);
	for (i = 0; i < sizeof sizes / sizeof *sizes; i++) {
		size_t n = sizes[i];
		int ok_e = 1, ok_d = 1, ok_h = 1;
		fill(big_a, n, (unsigned)n);
		memcpy(big_b, big_a, n);
		mc_aes_ige(key, iv, big_b, n, 1);		/* the one-shot ciphertext */
		for (j = 0; j < sizeof pieces / sizeof *pieces; j++) {
			MC_SHA256 sh;
			memcpy(big_c, big_a, n);
			ige_pieces(key, iv, big_c, n, pieces[j], 1);
			ok_e &= !memcmp(big_c, big_b, n);
			ige_pieces(key, iv, big_c, n, pieces[j], 0);
			ok_d &= !memcmp(big_c, big_a, n);
			/* SHA-256: msg_key's way, 32 bytes of the key, then the plaintext a piece at a time */
			mc_sha256(key, 32, big_a, n, 0, 0, h1);
			mc_sha256_begin(&sh);
			mc_sha256_update(&sh, key, 32);
			for (k = 0; k < n; k += pieces[j])
				mc_sha256_update(&sh, big_a + k, n - k < pieces[j] ? n - k : pieces[j]);
			mc_sha256_end(&sh, h2);
			ok_h &= !memcmp(h1, h2, 32);
		}
		check(ok_e, "AES-IGE encrypted in pieces as in one");
		check(ok_d, "AES-IGE decrypted in pieces as in one");
		check(ok_h, "SHA-256 in pieces as in one");
	}

	{	/* big packets opened in slices, with the hash in pieces and in one (an older TLS.OVL) */
		MTP m;
		int no;
		mtp_init(&m, 2, 1);
		m.now = fixed_now;
		fill(m.auth_key, 256, 7);
		m.auth_key_id = 0x0102030405060708ULL;
		m.salt = 0x55;
		m.have_key = 1;
		m.session_id = 0x1234567890abcdefULL;
		for (no = 0; no <= 1; no++) {
			mc_test_no_pieces = no;
			for (i = 0; i < sizeof sizes / sizeof *sizes; i++) {
				size_t bn = sizes[i] - sizes[i] % 4, len, got, got1;
				unsigned char *body, *body1;
				uint64_t id = ((uint64_t)1796900000 << 32) | 0x101, before;
				int steps, r, ok;
				fill(big_a, bn, (unsigned)bn + 3);
				len = server_big(&m, big_a, bn, id, 64);
				memcpy(big_copy, big_pkt, len);
				r = open_sliced(&m, len, 512, &body, &got, &steps);
				ok = r == 1 && got == bn && !memcmp(body, big_a, bn) && m.in_msg_id == id &&
				     (size_t)steps == (len - 24 + 511) / 512 - 1;
				check(ok, no ? "a packet opened in slices, hashed in one" : "a packet opened in slices");
				memcpy(big_copy, big_pkt, len);
				check(mtp_open(&m, big_copy, len, &body1, &got1) == 0 && got1 == bn &&
				      !memcmp(body1, big_a, bn), "the same packet opened in one go");
				/* a forged msg_key: every slice taken, refused only at the end, nothing given */
				memcpy(big_copy, big_pkt, len);
				big_copy[8 + (i % 16)] ^= 0x10;
				before = m.in_msg_id = 0;
				body = 0;
				r = open_sliced(&m, len, 512, &body, &got, &steps);
				check(r == -1 && (size_t)steps == (len - 24 + 511) / 512 - 1 && !body &&
				      m.in_msg_id == before && !m.rx.on, "a forged msg_key refused after the last slice");
				/* a changed byte in the middle of the ciphertext: refused too */
				memcpy(big_copy, big_pkt, len);
				big_copy[24 + (len - 24) / 2] ^= 1;
				check(open_sliced(&m, len, 512, &body, &got, &steps) == -1, "a changed byte refused at the end");
			}
		}
		mc_test_no_pieces = 0;
		check(mtp_open_step(&m, 512, 0, 0) == -1, "no step without a packet begun");
	}
}

/* ---- the send path in slices ---- */
static int fail_send(void *c, const void *d, size_t n)
{
	(void)c;
	(void)d;
	(void)n;
	return -1;
}

/* what the server reads of the packet at pipe_buf + at, len bytes: its
   msg_key checked, then its id, seq_no and body; 0 when it is right */
static int server_reads(MTP *m, size_t at, size_t len, const unsigned char *body, size_t n, uint64_t *id,
			uint32_t *seq)
{
	unsigned char lg[32], key[32], iv[32];
	TLR r;
	memcpy(big_copy, pipe_buf + at, len);
	if (len < 24 + 48 || (len - 24) % 16)
		return -1;
	mtp_kdf2(m->auth_key, big_copy + 8, 0, key, iv);
	mc_aes_ige(key, iv, big_copy + 24, len - 24, 0);
	mc_sha256(m->auth_key + 88, 32, big_copy + 24, len - 24, 0, 0, lg);
	if (memcmp(lg + 8, big_copy + 8, 16))
		return -1;
	tlr_init(&r, big_copy + 24, len - 24);
	if (tlr_long(&r) != m->salt || tlr_long(&r) != m->session_id)
		return -1;
	*id = tlr_long(&r);
	*seq = tlr_int(&r);
	return tlr_int(&r) == n && !memcmp(big_copy + 24 + 32, body, n) ? 0 : -1;
}

static void seal_tests(void)
{
	static const size_t sizes[] = { 16, 400, 464, 480, 512, 1024, 4096, 32768, 32768 + 4, 65536 };
	MTP m;
	int no;
	size_t i;
	mtp_init(&m, 2, 1);
	m.send = lo_send;
	m.now = fixed_now;
	fill(m.auth_key, 256, 9);
	m.auth_key_id = 0x0807060504030201ULL;
	m.salt = 0x77;
	m.have_key = 1;
	mtp_new_session(&m);
	for (no = 0; no <= 1; no++) {
		mc_test_no_pieces = no;
		for (i = 0; i < sizeof sizes / sizeof *sizes; i++) {
			size_t n = sizes[i], len = 0, plain = 0;
			unsigned char lg[32], key[32], iv[32];
			uint64_t id = 0, rid;
			uint32_t seq, rseq;
			int steps = 0, early = 0, r, small, want;
			fill(big_a, n, (unsigned)n + 11);
			pipe_w = 0;
			seq = m.content_sent;
			check(mtp_seal(&m, big_a, n, 1, &id) == 0, "mtp_seal takes the message");
			small = m.ntx == 0;
			check(small == (n + 44 <= MTP_SEAL_SMALL), "small messages sealed at once, big ones queued");
			if (!small) {
				/* the plaintext as it will be sealed: the one-shot seal's input */
				plain = m.tx[0].len;
				memcpy(big_b, m.tx[0].buf + 24, plain);
				while ((r = mtp_seal_step(&m, 512)) == 1) {
					steps++;
					early |= pipe_w != 0;
				}
				check(r == 0 && !early && m.ntx == 0, "nothing given to the link before the last slice");
				/* hashing: a step a slice (in pieces) or one; then a step a slice encrypting */
				want = (int)(no ? 1 : (plain + 511) / 512) + (int)((plain + 511) / 512) - 1;
				check(steps == want, no ? "sealed in slices, hashed in one: its steps" : "sealed in slices: its steps");
				/* the one-shot seal of the same plaintext: byte for byte */
				len = 24 + plain;
				mc_sha256(m.auth_key + 88, 32, big_b, plain, 0, 0, lg);
				mtp_kdf2(m.auth_key, lg + 8, 0, key, iv);
				mc_aes_ige(key, iv, big_b, plain, 1);
				check(pipe_w == len && !memcmp(pipe_buf + 8, lg + 8, 16) && !memcmp(pipe_buf + 24, big_b, plain) &&
				      !memcmp(pipe_buf, "\x01\x02\x03\x04\x05\x06\x07\x08", 8),
				      no ? "sealed in slices, hashed in one, as one-shot" : "sealed in slices as one-shot");
			}
			len = pipe_w;
			check(server_reads(&m, 0, len, big_a, n, &rid, &rseq) == 0 && rid == id && rseq == seq * 2 + 1,
			      "the server reads the sealed message, its id and seq_no");
		}
	}
	mc_test_no_pieces = 0;

	{	/* two big messages queued, a small one between: the small at once,
		   the big ones in their order; ids rising, seq_no as given */
		uint64_t id1, id2, id3, g1, g2, g3;
		uint32_t s1, s2, s3;
		size_t l1, l2, l3;
		int r;
		fill(big_a, 8192, 5);
		fill(big_c, 4096, 6);
		pipe_w = 0;
		check(mtp_seal(&m, big_a, 8192, 1, &id1) == 0 && mtp_seal(&m, big_a, 64, 0, &id2) == 0 &&
		      mtp_seal(&m, big_c, 4096, 1, &id3) == 0 && m.ntx == 2, "two big queued, the small one sent");
		l2 = pipe_w;
		while ((r = mtp_seal_step(&m, 512)) == 1)
			;
		/* the packets in the pipe: the small, then the first big (its length
		   found by reading it: its padding is random), then the second */
		check(r == 0 && server_reads(&m, 0, l2, big_a, 64, &g2, &s2) == 0 && g2 == id2, "the small one first");
		for (l1 = 24 + 8192 + 32; l1 <= 24 + 8192 + 32 + 80; l1 += 4)
			if (server_reads(&m, l2, l1, big_a, 8192, &g1, &s1) == 0)
				break;
		l3 = pipe_w - l2 - l1;
		check(g1 == id1 && server_reads(&m, l2 + l1, l3, big_c, 4096, &g3, &s3) == 0 && g3 == id3,
		      "then the big ones, in their order");
		check(id1 < id2 && id2 < id3 && s2 == s1 + 1 && s3 == s1 + 2, "ids rising, seq_no as given");
	}
	{	/* a cancel: nothing sent, nothing kept */
		uint64_t id;
		pipe_w = 0;
		mtp_seal(&m, big_a, 20000, 1, &id);
		mtp_seal_step(&m, 512);
		mtp_seal_cancel(&m);
		check(m.ntx == 0 && mtp_seal_step(&m, 512) == 0 && pipe_w == 0, "a cancelled message never sent");
		/* a new session lets its messages go too */
		mtp_seal(&m, big_a, 20000, 1, &id);
		mtp_new_session(&m);
		check(m.ntx == 0 && pipe_w == 0, "a new session's: the old messages let go");
		/* the transport refusing the sealed message: -1 at its last slice */
		m.send = fail_send;
		mtp_seal(&m, big_a, 2048, 1, &id);
		{
			int r;
			while ((r = mtp_seal_step(&m, 512)) == 1)
				;
			check(r == -1 && m.ntx == 0, "a sealed message the link refused: -1");
		}
		m.send = lo_send;
	}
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
	sliced_tests();
	seal_tests();
	printf("test_mtp: %d checks, %d failures\n", checks, fails);
	return fails != 0;
}
