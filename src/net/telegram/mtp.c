/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/* mtp.c - MTProto 2.0: transport, auth key, encrypted messages (mtp.h) */
#include <stdio.h>
#include <string.h>
#include "mtp.h"
#include "mtp_crypto.h"
#include "tl.h"

#define MTP_INTERMEDIATE 0xeeeeeeeeUL

static int fail(MTP *m, const char *msg)
{
	snprintf(m->err, sizeof m->err, "%s", msg);
	if (m->log)
		m->log(m->err);
	return -1;
}

static void note(MTP *m, const char *msg)
{
	if (m->log)
		m->log(msg);
}

void mtp_init(MTP *m, int dc, int test)
{
	memset(m, 0, sizeof *m);
	m->dc = dc;
	m->test = test;
}

void mtp_new_session(MTP *m)
{
	mc_random(&m->session_id, 8);
	m->content_sent = 0;
}

/* ---------------- transport: TCP "intermediate" ---------------- */

static int put_packet(MTP *m, const unsigned char *d, size_t n)
{
	unsigned char h[4];
	if (!m->started) {
		h[0] = h[1] = h[2] = h[3] = 0xee;
		if (m->send(m->ctx, h, 4))
			return fail(m, "the connection closed");
		m->started = 1;
	}
	h[0] = (unsigned char)n;
	h[1] = (unsigned char)(n >> 8);
	h[2] = (unsigned char)(n >> 16);
	h[3] = (unsigned char)(n >> 24);
	if (m->send(m->ctx, h, 4) || m->send(m->ctx, d, n))
		return fail(m, "the connection closed");
	return 0;
}

static int get_packet(MTP *m, unsigned char *d, size_t max, size_t *n)
{
	unsigned char h[4];
	uint32_t len;
	if (m->recv(m->ctx, h, 4))
		return fail(m, "the connection closed");
	len = h[0] | h[1] << 8 | (uint32_t)h[2] << 16 | (uint32_t)h[3] << 24;
	if (len == 4) {		/* a transport error: a negative code */
		char msg[60];
		int32_t code;
		if (m->recv(m->ctx, h, 4))
			return fail(m, "the connection closed");
		code = (int32_t)(h[0] | h[1] << 8 | (uint32_t)h[2] << 16 | (uint32_t)h[3] << 24);
		snprintf(msg, sizeof msg, "Telegram's transport error %ld", (long)code);
		return fail(m, msg);
	}
	if (len > max || len > MTP_MAXPACKET || len < 8)
		return fail(m, "a packet of a size that can't be");
	if (m->recv(m->ctx, d, len))
		return fail(m, "the connection closed");
	*n = len;
	return 0;
}

/* ---------------- message ids ---------------- */

uint64_t mtp_msg_id(MTP *m)
{
	int64_t t = m->now() + m->time_offset;
	uint64_t id;
	uint32_t frac;
	mc_random(&frac, 4);
	id = (uint64_t)t << 32 | (frac & ~3U);		/* a client's ids are divisible by 4 */
	if (id <= m->last_msg_id)
		id = m->last_msg_id + 4;
	m->last_msg_id = id;
	return id;
}

/* ---------------- unencrypted messages (the key exchange) ---------------- */

static int plain_send(MTP *m, const unsigned char *body, size_t n)
{
	unsigned char buf[1024];
	TLW w;
	tlw_init(&w, buf, sizeof buf);
	tlw_long(&w, 0);			/* auth_key_id 0 */
	tlw_long(&w, mtp_msg_id(m));
	tlw_int(&w, (uint32_t)n);
	tlw_raw(&w, body, n);
	if (w.err)
		return fail(m, "a key exchange message too long");
	return put_packet(m, buf, tlw_len(&w));
}

static int plain_recv(MTP *m, unsigned char *buf, size_t max, TLR *r)
{
	size_t n;
	uint32_t len;
	if (get_packet(m, buf, max, &n))
		return -1;
	tlr_init(r, buf, n);
	if (tlr_long(r) != 0)
		return fail(m, "an encrypted answer during the key exchange");
	tlr_long(r);				/* msg_id */
	len = tlr_int(r);
	if (r->err || len != (size_t)(r->end - r->p))
		return fail(m, "a key exchange answer of the wrong length");
	return 0;
}

/* ---------------- the auth key ---------------- */

static void be_bytes(uint32_t v, unsigned char *out, int *n)
{
	unsigned char b[4];
	int i, k = 0;
	b[0] = (unsigned char)(v >> 24);
	b[1] = (unsigned char)(v >> 16);
	b[2] = (unsigned char)(v >> 8);
	b[3] = (unsigned char)v;
	for (i = 0; i < 4 && !b[i]; i++)
		;
	for (; i < 4; i++)
		out[k++] = b[i];
	*n = k;
}

/* a >= b, both big-endian 256 bytes */
static int ge256(const unsigned char *a, const unsigned char *b)
{
	return memcmp(a, b, 256) >= 0;
}

/* 2^(2048-64) <= x <= p - 2^(2048-64), and 1 < x < p - 1 follows */
static int dh_in_range(const unsigned char x[256], const unsigned char p[256])
{
	unsigned char lo[256], hi[256];
	int i, borrow = 0;
	memset(lo, 0, sizeof lo);
	lo[7] = 1;			/* 2^1984: byte 7 from the top of 256 */
	/* hi = p - 2^1984 */
	memcpy(hi, p, 256);
	for (i = 7; i >= 0; i--) {
		int v = hi[i] - (i == 7) - borrow;
		borrow = v < 0;
		hi[i] = (unsigned char)(v & 0xff);
	}
	return ge256(x, lo) && ge256(hi, x);
}

/* p mod a small number, p big-endian 256 bytes */
static unsigned pmod(const unsigned char *p, unsigned k)
{
	unsigned r = 0;
	int i;
	for (i = 0; i < 256; i++)
		r = (r * 256 + p[i]) % k;
	return r;
}

/* the generator's condition for a safe prime p (the MTProto specification's,
   as TDLib's DhHandshake checks it): g generates the subgroup of order (p-1)/2 */
static int g_ok(unsigned g, const unsigned char *p)
{
	unsigned r;
	switch (g) {
	case 2:
		return pmod(p, 8) == 7;
	case 3:
		return pmod(p, 3) == 2;
	case 4:
		return 1;
	case 5:
		r = pmod(p, 5);
		return r == 1 || r == 4;
	case 6:
		r = pmod(p, 24);
		return r == 19 || r == 23;
	case 7:
		r = pmod(p, 7);
		return r == 3 || r == 5 || r == 6;
	}
	return 0;
}

/* RSA_PAD (MTProto 2.0): data (at most 144 bytes) to the 256 encrypted under the key */
static int rsa_pad(MTP *m, const MTP_RSAKEY *key, const unsigned char *data, size_t n, unsigned char out[256])
{
	unsigned char padded[192], rev[192], temp_key[32], with_hash[224], h[32], x[256], iv[32];
	int i, tries;
	if (n > 144)
		return fail(m, "RSA_PAD's data too long");
	memcpy(padded, data, n);
	mc_random(padded + n, 192 - n);
	for (i = 0; i < 192; i++)
		rev[i] = padded[191 - i];
	memset(iv, 0, sizeof iv);
	for (tries = 0; tries < 20; tries++) {
		mc_random(temp_key, 32);
		memcpy(with_hash, rev, 192);
		mc_sha256(temp_key, 32, padded, 192, 0, 0, with_hash + 192);
		mc_aes_ige(temp_key, iv, with_hash, 224, 1);
		mc_sha256(with_hash, 224, 0, 0, 0, 0, h);
		for (i = 0; i < 32; i++)
			x[i] = temp_key[i] ^ h[i];
		memcpy(x + 32, with_hash, 224);
		if (memcmp(x, key->n, 256) < 0)
			return mc_modexp(out, x, key->e, (size_t)key->elen, key->n, 256) ? fail(m, "RSA failed") : 0;
	}
	return fail(m, "RSA_PAD found no number below the key");
}

/* the temporary AES key and IV from the nonces (step 4) */
static void tmp_key(const unsigned char new_nonce[32], const unsigned char server_nonce[16],
		    unsigned char key[32], unsigned char iv[32])
{
	unsigned char a[20], b[20], c[20];
	mc_sha1(new_nonce, 32, server_nonce, 16, a);
	mc_sha1(server_nonce, 16, new_nonce, 32, b);
	mc_sha1(new_nonce, 32, new_nonce, 32, c);
	memcpy(key, a, 20);
	memcpy(key + 20, b, 12);
	memcpy(iv, b + 12, 8);
	memcpy(iv + 8, c, 20);
	memcpy(iv + 28, new_nonce, 4);
}

int mtp_create_key(MTP *m, int exp_bits)
{
	static unsigned char buf[4096];
	unsigned char nonce[16], server_nonce[16], new_nonce[32], body[1024], enc[256];
	unsigned char key[32], iv[32], ans[1024], g_a[256], g_b[256], b[256], gbytes[256], auth_key[256];
	const MTP_RSAKEY *rsa = m->test ? &mtp_rsa_test : &mtp_rsa_main;
	const unsigned char *pqs, *d;
	uint32_t pqlen, n, i, count, p, q, g;
	uint64_t pq = 0, fp;
	int found = 0, plen, qlen, server_time;
	unsigned char pb[4], qb[4];
	TLR r;
	TLW w;
	size_t len;
	unsigned long t0;

	/* 1. req_pq_multi */
	mc_random(nonce, 16);
	tlw_init(&w, body, sizeof body);
	tlw_int(&w, (uint32_t)TL_req_pq_multi);
	tlw_raw(&w, nonce, 16);
	if (plain_send(m, body, tlw_len(&w)) || plain_recv(m, buf, sizeof buf, &r))
		return -1;
	if (tlr_int(&r) != (uint32_t)TL_resPQ)
		return fail(m, "no resPQ");
	tlr_raw(&r, ans, 16);
	if (memcmp(ans, nonce, 16))
		return fail(m, "resPQ for another nonce");
	tlr_raw(&r, server_nonce, 16);
	pqs = tlr_bytes(&r, &pqlen);
	if (tlr_int(&r) != 0x1cb5c415UL)
		return fail(m, "resPQ without its fingerprints");
	count = tlr_int(&r);
	for (i = 0; i < count && i < 64 && !r.err; i++) {
		fp = tlr_long(&r);
		if (fp == rsa->fingerprint)
			found = 1;
	}
	if (r.err || !pqs || pqlen == 0 || pqlen > 8)
		return fail(m, "a resPQ that doesn't fit");
	if (!found)
		return fail(m, "the DC offered none of the keys EChat knows");
	for (i = 0; i < pqlen; i++)
		pq = pq << 8 | pqs[i];

	/* 2. factor pq */
	t0 = (unsigned long)m->now();
	if (mtp_factor(pq, &p, &q))
		return fail(m, "pq would not factor");
	(void)t0;
	be_bytes(p, pb, &plen);
	be_bytes(q, qb, &qlen);

	/* 3. p_q_inner_data_dc, RSA_PAD, req_DH_params */
	mc_random(new_nonce, 32);
	tlw_init(&w, body, sizeof body);
	tlw_int(&w, (uint32_t)TL_p_q_inner_data_dc);
	tlw_bytes(&w, pqs, pqlen);
	tlw_bytes(&w, pb, (size_t)plen);
	tlw_bytes(&w, qb, (size_t)qlen);
	tlw_raw(&w, nonce, 16);
	tlw_raw(&w, server_nonce, 16);
	tlw_raw(&w, new_nonce, 32);
	tlw_int(&w, (uint32_t)(m->test ? 10000 + m->dc : m->dc));
	if (w.err || rsa_pad(m, rsa, body, tlw_len(&w), enc))
		return -1;
	tlw_init(&w, body, sizeof body);
	tlw_int(&w, (uint32_t)TL_req_DH_params);
	tlw_raw(&w, nonce, 16);
	tlw_raw(&w, server_nonce, 16);
	tlw_bytes(&w, pb, (size_t)plen);
	tlw_bytes(&w, qb, (size_t)qlen);
	tlw_long(&w, rsa->fingerprint);
	tlw_bytes(&w, enc, 256);
	if (plain_send(m, body, tlw_len(&w)) || plain_recv(m, buf, sizeof buf, &r))
		return -1;

	/* 4. server_DH_params_ok, decrypted and checked */
	if (tlr_int(&r) != (uint32_t)TL_server_DH_params_ok)
		return fail(m, "the DC refused our DH request");
	tlr_raw(&r, ans, 16);
	if (memcmp(ans, nonce, 16))
		return fail(m, "server_DH_params for another nonce");
	tlr_raw(&r, ans, 16);
	if (memcmp(ans, server_nonce, 16))
		return fail(m, "server_DH_params for another server nonce");
	d = tlr_bytes(&r, &n);
	if (r.err || !d || n % 16 || n > sizeof ans || n < 20 + 16)
		return fail(m, "an encrypted answer of the wrong size");
	memcpy(ans, d, n);
	tmp_key(new_nonce, server_nonce, key, iv);
	mc_aes_ige(key, iv, ans, n, 0);
	{
		unsigned char h[20];
		TLR in;
		uint32_t gl, pl;
		const unsigned char *gp, *pp;
		tlr_init(&in, ans + 20, n - 20);
		if (tlr_int(&in) != (uint32_t)TL_server_DH_inner_data)
			return fail(m, "no server_DH_inner_data");
		tlr_raw(&in, b, 16);
		if (memcmp(b, nonce, 16))
			return fail(m, "server_DH_inner_data for another nonce");
		tlr_raw(&in, b, 16);
		if (memcmp(b, server_nonce, 16))
			return fail(m, "server_DH_inner_data for another server nonce");
		g = tlr_int(&in);
		pp = tlr_bytes(&in, &pl);
		gp = tlr_bytes(&in, &gl);
		server_time = (int)tlr_int(&in);
		if (in.err || !pp || !gp)
			return fail(m, "a server_DH_inner_data that doesn't fit");
		/* its SHA-1 covers exactly the object; the rest (up to 15) is padding */
		if ((size_t)(in.p - (ans + 20)) + 20 > n || n - 20 - (size_t)(in.p - (ans + 20)) > 15)
			return fail(m, "server_DH_inner_data's padding is wrong");
		mc_sha1(ans + 20, (size_t)(in.p - (ans + 20)), 0, 0, h);
		if (memcmp(h, ans, 20))
			return fail(m, "server_DH_inner_data's hash is wrong");
		if (pl != 256 || memcmp(pp, mtp_dh_prime, 256))
			return fail(m, "the DC offered a DH prime EChat doesn't know");
		/* the prime is the known safe prime (no primality test needed); g must suit it */
		if (!g_ok(g, mtp_dh_prime))
			return fail(m, "a DH generator that doesn't suit the prime");
		if (gl == 0 || gl > 256)
			return fail(m, "g_a of the wrong size");
		memset(g_a, 0, 256);
		memcpy(g_a + 256 - gl, gp, gl);
		if (!dh_in_range(g_a, mtp_dh_prime))
			return fail(m, "g_a is out of the safe range");
		m->time_offset = (int64_t)server_time - m->now();
	}

	/* 5. b, g_b = g^b, auth_key = g_a^b */
	{
		size_t blen = (size_t)(exp_bits + 7) / 8;
		unsigned long t1;
		memset(gbytes, 0, 256);
		gbytes[255] = (unsigned char)g;
		for (;;) {
			mc_random(b, blen);
			b[0] |= 0x80 >> ((8 - exp_bits % 8) % 8);	/* its top bit set: exactly exp_bits */
			t1 = (unsigned long)m->now();
			if (mc_modexp(g_b, gbytes, b, blen, mtp_dh_prime, 256))
				return fail(m, "the exponentiation failed");
			if (dh_in_range(g_b, mtp_dh_prime))
				break;
		}
		if (mc_modexp(auth_key, g_a, b, blen, mtp_dh_prime, 256))
			return fail(m, "the exponentiation failed");
		(void)t1;
	}

	/* set_client_DH_params with client_DH_inner_data */
	{
		unsigned char inner[512], plain[512];
		TLW iw;
		size_t il, pl;
		tlw_init(&iw, inner, sizeof inner);
		tlw_int(&iw, (uint32_t)TL_client_DH_inner_data);
		tlw_raw(&iw, nonce, 16);
		tlw_raw(&iw, server_nonce, 16);
		tlw_long(&iw, 0);			/* retry_id */
		tlw_bytes(&iw, g_b, 256);
		il = tlw_len(&iw);
		mc_sha1(inner, il, 0, 0, plain);
		memcpy(plain + 20, inner, il);
		pl = (20 + il + 15) & ~(size_t)15;
		mc_random(plain + 20 + il, pl - 20 - il);
		mc_aes_ige(key, iv, plain, pl, 1);
		tlw_init(&w, body, sizeof body);
		tlw_int(&w, (uint32_t)TL_set_client_DH_params);
		tlw_raw(&w, nonce, 16);
		tlw_raw(&w, server_nonce, 16);
		tlw_bytes(&w, plain, pl);
		if (w.err || plain_send(m, body, tlw_len(&w)) || plain_recv(m, buf, sizeof buf, &r))
			return -1;
	}

	/* dh_gen_ok, with new_nonce_hash1 checked */
	{
		uint32_t id = tlr_int(&r);
		unsigned char h[20], aux[20], hn[16], s[41];
		tlr_raw(&r, ans, 16);
		if (memcmp(ans, nonce, 16))
			return fail(m, "dh_gen for another nonce");
		tlr_raw(&r, ans, 16);
		if (memcmp(ans, server_nonce, 16))
			return fail(m, "dh_gen for another server nonce");
		tlr_raw(&r, hn, 16);
		if (r.err)
			return fail(m, "a dh_gen that doesn't fit");
		if (id != (uint32_t)TL_dh_gen_ok)
			return fail(m, id == (uint32_t)TL_dh_gen_retry ? "the DC asked to retry the key exchange"
								 : "the DC refused the key exchange");
		mc_sha1(auth_key, 256, 0, 0, aux);
		memcpy(s, new_nonce, 32);
		s[32] = 1;
		memcpy(s + 33, aux, 8);
		mc_sha1(s, 41, 0, 0, h);
		if (memcmp(h + 4, hn, 16))
			return fail(m, "dh_gen_ok's hash is wrong");
		memcpy(m->auth_key, auth_key, 256);
		m->auth_key_id = 0;
		for (i = 0; i < 8; i++)
			m->auth_key_id |= (uint64_t)aux[12 + i] << (8 * i);
		m->salt = 0;
		for (i = 0; i < 8; i++)
			m->salt |= (uint64_t)(new_nonce[i] ^ server_nonce[i]) << (8 * i);
		m->have_key = 1;
	}
	mtp_new_session(m);
	{
		char msg[120];
		snprintf(msg, sizeof msg, "auth key made with DC %d%s: id %016llx, clock off by %lld s", m->dc,
			 m->test ? " (test)" : "", (unsigned long long)m->auth_key_id, (long long)m->time_offset);
		note(m, msg);
	}
	(void)len;
	return 0;
}

/* ---------------- encrypted messages ---------------- */

void mtp_kdf2(const unsigned char *auth_key, const unsigned char msg_key[16], int x,
	      unsigned char key[32], unsigned char iv[32])
{
	unsigned char a[32], b[32];
	mc_sha256(msg_key, 16, auth_key + x, 36, 0, 0, a);
	mc_sha256(auth_key + 40 + x, 36, msg_key, 16, 0, 0, b);
	memcpy(key, a, 8);
	memcpy(key + 8, b + 8, 16);
	memcpy(key + 24, a + 24, 8);
	memcpy(iv, b, 8);
	memcpy(iv + 8, a + 8, 16);
	memcpy(iv + 24, b + 24, 8);
}

int mtp_send(MTP *m, const void *body, size_t n, int content, uint64_t *msg_id)
{
	static unsigned char buf[MTP_MAXPACKET];
	unsigned char msg_key_large[32], key[32], iv[32];
	size_t plain, pad;
	uint64_t id;
	uint32_t seq;
	TLW w;
	if (!m->have_key)
		return fail(m, "no auth key");
	if (n % 4 || n > MTP_MAXPACKET - 1200)
		return fail(m, "a message of a size that can't be sent");
	id = mtp_msg_id(m);
	seq = content ? m->content_sent++ * 2 + 1 : m->content_sent * 2;
	/* the plaintext after auth_key_id and msg_key: salt, session, id, seq, length, body, padding */
	tlw_init(&w, buf + 24, sizeof buf - 24);
	tlw_long(&w, m->salt);
	tlw_long(&w, m->session_id);
	tlw_long(&w, id);
	tlw_int(&w, seq);
	tlw_int(&w, (uint32_t)n);
	tlw_raw(&w, body, n);
	plain = tlw_len(&w);
	/* 12..1024 random bytes, the whole a multiple of 16 */
	pad = 12 + ((16 - (plain + 12) % 16) % 16);
	{
		unsigned char extra;
		mc_random(&extra, 1);
		pad += (size_t)(extra % 4) * 16;	/* a little more, at random */
	}
	mc_random(buf + 24 + plain, pad);
	plain += pad;
	mc_sha256(m->auth_key + 88, 32, buf + 24, plain, 0, 0, msg_key_large);
	mtp_kdf2(m->auth_key, msg_key_large + 8, 0, key, iv);
	mc_aes_ige(key, iv, buf + 24, plain, 1);
	tlw_init(&w, buf, 24);
	tlw_long(&w, m->auth_key_id);
	tlw_raw(&w, msg_key_large + 8, 16);
	if (msg_id)
		*msg_id = id;
	return put_packet(m, buf, 24 + plain);
}

int mtp_recv(MTP *m, unsigned char *out, size_t max, size_t *n)
{
	static unsigned char buf[MTP_MAXPACKET];
	unsigned char msg_key_large[32], key[32], iv[32];
	size_t len, plain;
	uint32_t dlen;
	TLR r;
	if (get_packet(m, buf, sizeof buf, &len))
		return -1;
	if (len < 24 + 32 || (len - 24) % 16)
		return fail(m, "an encrypted message of the wrong size");
	tlr_init(&r, buf, len);
	if (tlr_long(&r) != m->auth_key_id)
		return fail(m, "a message for another auth key");
	plain = len - 24;
	mtp_kdf2(m->auth_key, buf + 8, 8, key, iv);
	mc_aes_ige(key, iv, buf + 24, plain, 0);
	/* msg_key must be what this plaintext gives (the MTProto 2.0 check) */
	mc_sha256(m->auth_key + 88 + 8, 32, buf + 24, plain, 0, 0, msg_key_large);
	if (memcmp(msg_key_large + 8, buf + 8, 16))
		return fail(m, "a message whose msg_key is wrong");
	tlr_init(&r, buf + 24, plain);
	tlr_long(&r);					/* the salt: the server's, not checked */
	if (tlr_long(&r) != m->session_id)
		return fail(m, "a message for another session");
	m->in_msg_id = tlr_long(&r);
	m->in_seq = tlr_int(&r);
	dlen = tlr_int(&r);
	if (r.err || dlen % 4 || dlen > plain - 32 || plain - 32 - dlen < 12 || plain - 32 - dlen > 1024)
		return fail(m, "a message whose length or padding is wrong");
	if ((m->in_msg_id & 3) != 1 && (m->in_msg_id & 3) != 3)
		return fail(m, "a server message id of the wrong parity");
	if (dlen > max)
		return fail(m, "a message too long for the buffer");
	memcpy(out, buf + 24 + 32, dlen);
	*n = dlen;
	return 0;
}
