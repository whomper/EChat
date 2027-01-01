/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/* mtp.c - MTProto 2.0: transport, auth key, encrypted messages (mtp.h) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mtp.h"
#include "mtp_crypto.h"
#include "tl.h"

/* a rig build (-DTG_STANDIN) also knows the stand-in's key (tests/standin),
   taken when the adapter says so; a released EChat never has it */
#ifdef TG_STANDIN
#include "../../../tests/standin/standin_key.h"
#endif

static const MTP_RSAKEY *dc_key(const MTP *m)
{
#ifdef TG_STANDIN
	if (m->standin)
		return &mtp_rsa_standin;
#endif
	return m->test ? &mtp_rsa_test : &mtp_rsa_main;
}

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

/* ---------------- the random pool ----------------
   TLS.OVL's random bytes cost much more for each call than for each byte
   (the entropy and the DRBG's update: about 65 ms on a Falcon for one call
   of 256 bytes), so they are drawn MTP_POOL_STEP bytes at a time, each in
   a turn of the adapter's own (mtp_pool_fill, through mc_random_fill: on
   the Atari TLS.OVL 1.32's call without a jitter stir each time), from
   when the pool falls to half until it is nearly full, and used up by the
   messages: their ids, padding, nonces. Bytes handed out are wiped and never handed out again;
   a need the pool can't meet whole is drawn from TLS.OVL at once. */
static unsigned char pool[MTP_POOL_SIZE];
static size_t pool_pos, pool_len;
static int pool_filling;

void mtp_random(void *out, size_t n)
{
	if (pool_len - pool_pos >= n) {
		memcpy(out, pool + pool_pos, n);
		memset(pool + pool_pos, 0, n);
		pool_pos += n;
	} else {
		mc_random(out, n);
	}
}

int mtp_pool_low(void)
{
	size_t have = pool_len - pool_pos;
	if (have <= MTP_POOL_SIZE / 2)
		pool_filling = 1;
	else if (have + MTP_POOL_STEP > MTP_POOL_SIZE)
		pool_filling = 0;
	return pool_filling;
}

void mtp_pool_fill(void)
{
	size_t have = pool_len - pool_pos;
	if (have + MTP_POOL_STEP > MTP_POOL_SIZE)
		return;
	memmove(pool, pool + pool_pos, have);
	memset(pool + have, 0, sizeof pool - have);
	pool_pos = 0;
	mc_random_fill(pool + have, MTP_POOL_STEP);
	pool_len = have + MTP_POOL_STEP;
}

void mtp_pool_wipe(void)
{
	memset(pool, 0, sizeof pool);
	pool_pos = pool_len = 0;
	pool_filling = 0;
}

void mtp_init(MTP *m, int dc, int test)
{
	memset(m, 0, sizeof *m);
	m->dc = dc;
	m->test = test;
}

void mtp_new_session(MTP *m)
{
	m->old_session_id = m->session_id;	/* its answers on their way are let go */
	mtp_random(&m->session_id, 8);
	m->content_sent = 0;
	mtp_seal_cancel(m);		/* the old session's messages: theirs no more */
}

/* ---------------- message ids ---------------- */

uint64_t mtp_msg_id(MTP *m)
{
	int64_t t = m->now() + m->time_offset;
	uint64_t id;
	uint32_t frac;
	mtp_random(&frac, 4);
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
	return m->send(m->ctx, buf, tlw_len(&w)) ? fail(m, "the connection closed") : 0;
}

static int plain_recv(MTP *m, const unsigned char *pkt, size_t n, TLR *r)
{
	uint32_t len;
	if (!pkt)
		return fail(m, "the key exchange lost its place");
	tlr_init(r, pkt, n);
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
	mtp_random(padded + n, 192 - n);
	for (i = 0; i < 192; i++)
		rev[i] = padded[191 - i];
	memset(iv, 0, sizeof iv);
	for (tries = 0; tries < 20; tries++) {
		mtp_random(temp_key, 32);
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

/* the job's states: what the next call does */
enum { K_RESPQ = 1, K_FACTOR, K_REQDH, K_DHPARAMS, K_GB, K_AUTHKEY, K_DHGEN };

int mtp_key_waits(const MTP_KEYJOB *j)
{
	return j->state == K_RESPQ || j->state == K_DHPARAMS || j->state == K_DHGEN;
}

int mtp_key_begin(MTP *m, MTP_KEYJOB *j, int exp_bits)
{
	unsigned char body[64];
	TLW w;
	memset(j, 0, sizeof *j);
	j->exp_bits = exp_bits;
	m->have_key = 0;
	/* 1. req_pq_multi */
	mtp_random(j->nonce, 16);
	tlw_init(&w, body, sizeof body);
	tlw_int(&w, (uint32_t)TL_req_pq_multi);
	tlw_raw(&w, j->nonce, 16);
	if (plain_send(m, body, tlw_len(&w)))
		return -1;
	j->state = K_RESPQ;
	note(m, "key exchange 1/4: req_pq_multi sent");
	return 0;
}

/* pq's factoring by the copy of mtp_pq.c this CPU runs (mtp.h's MTP_PQ_NW: the Atari's) */
static int pq_begin(MTP_FACTOR *f, uint64_t pq)
{
#ifdef MTP_PQ_NW
	f->nw = mc_pq_nowide();
	if (f->nw)
		return mtp_factor_begin_nw(f, pq);
#endif
	f->nw = 0;
	return mtp_factor_begin(f, pq);
}

static int pq_step(MTP_FACTOR *f, unsigned long budget, uint32_t *p, uint32_t *q)
{
#ifdef MTP_PQ_NW
	if (f->nw)
		return mtp_factor_step_nw(f, budget, p, q);
#endif
	return mtp_factor_step(f, budget, p, q);
}

static int k_respq(MTP *m, MTP_KEYJOB *j, TLR *r)
{
	const MTP_RSAKEY *rsa = dc_key(m);
	unsigned char ans[16];
	const unsigned char *pqs;
	uint32_t pqlen, i, count;
	uint64_t pq = 0;
	int found = 0;
	if (tlr_int(r) != (uint32_t)TL_resPQ)
		return fail(m, "no resPQ");
	tlr_raw(r, ans, 16);
	if (memcmp(ans, j->nonce, 16))
		return fail(m, "resPQ for another nonce");
	tlr_raw(r, j->server_nonce, 16);
	pqs = tlr_bytes(r, &pqlen);
	if (tlr_int(r) != 0x1cb5c415UL)
		return fail(m, "resPQ without its fingerprints");
	count = tlr_int(r);
	for (i = 0; i < count && i < 64 && !r->err; i++)
		if (tlr_long(r) == rsa->fingerprint)
			found = 1;
	if (r->err || !pqs || pqlen == 0 || pqlen > 8)
		return fail(m, "a resPQ that doesn't fit");
	if (!found)
		return fail(m, "the DC offered none of the keys EChat knows");
	memcpy(j->pqs, pqs, pqlen);
	j->pqlen = pqlen;
	for (i = 0; i < pqlen; i++)
		pq = pq << 8 | pqs[i];
	/* 2. factor pq, in slices */
	if (pq_begin(&j->f, pq))
		return fail(m, "pq would not factor");
	return 0;
}

/* 3. p_q_inner_data_dc, RSA_PAD, req_DH_params */
static int k_reqdh(MTP *m, MTP_KEYJOB *j)
{
	const MTP_RSAKEY *rsa = dc_key(m);
	unsigned char body[1024], enc[256], pb[4], qb[4];
	int plen, qlen;
	TLW w;
	be_bytes(j->p, pb, &plen);
	be_bytes(j->q, qb, &qlen);
	mtp_random(j->new_nonce, 32);
	tlw_init(&w, body, sizeof body);
	tlw_int(&w, (uint32_t)TL_p_q_inner_data_dc);
	tlw_bytes(&w, j->pqs, j->pqlen);
	tlw_bytes(&w, pb, (size_t)plen);
	tlw_bytes(&w, qb, (size_t)qlen);
	tlw_raw(&w, j->nonce, 16);
	tlw_raw(&w, j->server_nonce, 16);
	tlw_raw(&w, j->new_nonce, 32);
	tlw_int(&w, (uint32_t)(m->test ? 10000 + m->dc : m->dc));
	if (w.err || rsa_pad(m, rsa, body, tlw_len(&w), enc))
		return -1;
	tlw_init(&w, body, sizeof body);
	tlw_int(&w, (uint32_t)TL_req_DH_params);
	tlw_raw(&w, j->nonce, 16);
	tlw_raw(&w, j->server_nonce, 16);
	tlw_bytes(&w, pb, (size_t)plen);
	tlw_bytes(&w, qb, (size_t)qlen);
	tlw_long(&w, rsa->fingerprint);
	tlw_bytes(&w, enc, 256);
	return plain_send(m, body, tlw_len(&w));
}

/* 4. server_DH_params_ok, decrypted and checked */
static int k_dhparams(MTP *m, MTP_KEYJOB *j, TLR *r)
{
	unsigned char ans[1024], h[20], t[16];
	const unsigned char *d, *gp, *pp;
	uint32_t n, gl, pl;
	TLR in;
	if (tlr_int(r) != (uint32_t)TL_server_DH_params_ok)
		return fail(m, "the DC refused our DH request");
	tlr_raw(r, t, 16);
	if (memcmp(t, j->nonce, 16))
		return fail(m, "server_DH_params for another nonce");
	tlr_raw(r, t, 16);
	if (memcmp(t, j->server_nonce, 16))
		return fail(m, "server_DH_params for another server nonce");
	d = tlr_bytes(r, &n);
	if (r->err || !d || n % 16 || n > sizeof ans || n < 20 + 16)
		return fail(m, "an encrypted answer of the wrong size");
	memcpy(ans, d, n);
	tmp_key(j->new_nonce, j->server_nonce, j->key, j->iv);
	mc_aes_ige(j->key, j->iv, ans, n, 0);
	tlr_init(&in, ans + 20, n - 20);
	if (tlr_int(&in) != (uint32_t)TL_server_DH_inner_data)
		return fail(m, "no server_DH_inner_data");
	tlr_raw(&in, t, 16);
	if (memcmp(t, j->nonce, 16))
		return fail(m, "server_DH_inner_data for another nonce");
	tlr_raw(&in, t, 16);
	if (memcmp(t, j->server_nonce, 16))
		return fail(m, "server_DH_inner_data for another server nonce");
	j->g = tlr_int(&in);
	pp = tlr_bytes(&in, &pl);
	gp = tlr_bytes(&in, &gl);
	j->server_time = (int32_t)tlr_int(&in);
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
	if (!g_ok(j->g, mtp_dh_prime))
		return fail(m, "a DH generator that doesn't suit the prime");
	if (gl == 0 || gl > 256)
		return fail(m, "g_a of the wrong size");
	memset(j->g_a, 0, 256);
	memcpy(j->g_a + 256 - gl, gp, gl);
	if (!dh_in_range(j->g_a, mtp_dh_prime))
		return fail(m, "g_a is out of the safe range");
	mtp_set_offset(m, j->server_time - m->now());
	return 0;
}

/* 5a. b and g_b = g^b (again while g_b falls outside the safe range) */
static int k_gb(MTP *m, MTP_KEYJOB *j)
{
	unsigned char gbytes[256];
	size_t blen = (size_t)(j->exp_bits + 7) / 8;
	memset(gbytes, 0, 256);
	gbytes[255] = (unsigned char)j->g;
	mtp_random(j->b, blen);
	j->b[0] |= 0x80 >> ((8 - j->exp_bits % 8) % 8);	/* its top bit set: exactly exp_bits */
	if (mc_modexp(j->g_b, gbytes, j->b, blen, mtp_dh_prime, 256))
		return fail(m, "the exponentiation failed");
	return dh_in_range(j->g_b, mtp_dh_prime);
}

/* 5b. auth_key = g_a^b, and set_client_DH_params with client_DH_inner_data */
static int k_authkey(MTP *m, MTP_KEYJOB *j)
{
	unsigned char inner[512], plain[512], body[1024];
	size_t il, pl, blen = (size_t)(j->exp_bits + 7) / 8;
	TLW iw, w;
	if (mc_modexp(j->auth_key, j->g_a, j->b, blen, mtp_dh_prime, 256))
		return fail(m, "the exponentiation failed");
	memset(j->b, 0, sizeof j->b);
	tlw_init(&iw, inner, sizeof inner);
	tlw_int(&iw, (uint32_t)TL_client_DH_inner_data);
	tlw_raw(&iw, j->nonce, 16);
	tlw_raw(&iw, j->server_nonce, 16);
	tlw_long(&iw, 0);			/* retry_id */
	tlw_bytes(&iw, j->g_b, 256);
	il = tlw_len(&iw);
	mc_sha1(inner, il, 0, 0, plain);
	memcpy(plain + 20, inner, il);
	pl = (20 + il + 15) & ~(size_t)15;
	mtp_random(plain + 20 + il, pl - 20 - il);
	mc_aes_ige(j->key, j->iv, plain, pl, 1);
	tlw_init(&w, body, sizeof body);
	tlw_int(&w, (uint32_t)TL_set_client_DH_params);
	tlw_raw(&w, j->nonce, 16);
	tlw_raw(&w, j->server_nonce, 16);
	tlw_bytes(&w, plain, pl);
	if (w.err)
		return fail(m, "set_client_DH_params too long");
	return plain_send(m, body, tlw_len(&w));
}

/* dh_gen_ok, with new_nonce_hash1 checked */
static int k_dhgen(MTP *m, MTP_KEYJOB *j, TLR *r)
{
	uint32_t id = tlr_int(r), i;
	unsigned char t[16], h[20], aux[20], hn[16], s[41];
	tlr_raw(r, t, 16);
	if (memcmp(t, j->nonce, 16))
		return fail(m, "dh_gen for another nonce");
	tlr_raw(r, t, 16);
	if (memcmp(t, j->server_nonce, 16))
		return fail(m, "dh_gen for another server nonce");
	tlr_raw(r, hn, 16);
	if (r->err)
		return fail(m, "a dh_gen that doesn't fit");
	if (id != (uint32_t)TL_dh_gen_ok)
		return fail(m, id == (uint32_t)TL_dh_gen_retry ? "the DC asked to retry the key exchange"
							 : "the DC refused the key exchange");
	mc_sha1(j->auth_key, 256, 0, 0, aux);
	memcpy(s, j->new_nonce, 32);
	s[32] = 1;
	memcpy(s + 33, aux, 8);
	mc_sha1(s, 41, 0, 0, h);
	if (memcmp(h + 4, hn, 16))
		return fail(m, "dh_gen_ok's hash is wrong");
	memcpy(m->auth_key, j->auth_key, 256);
	m->auth_key_id = 0;
	for (i = 0; i < 8; i++)
		m->auth_key_id |= (uint64_t)aux[12 + i] << (8 * i);
	m->salt = 0;
	for (i = 0; i < 8; i++)
		m->salt |= (uint64_t)(j->new_nonce[i] ^ j->server_nonce[i]) << (8 * i);
	m->have_key = 1;
	mtp_new_session(m);
	{
		char msg[120];
		snprintf(msg, sizeof msg, "auth key made with DC %d%s: id %08lx%08lx, clock off by %ld s", m->dc,
			 m->test ? " (test)" : "", (unsigned long)(m->auth_key_id >> 32),
			 (unsigned long)(uint32_t)m->auth_key_id, (long)m->time_offset);
		note(m, msg);
	}
	return 0;
}

int mtp_key_step(MTP *m, MTP_KEYJOB *j, const unsigned char *pkt, size_t n, unsigned long budget)
{
	TLR r;
	int k;
	if (mtp_key_waits(j) && plain_recv(m, pkt, n, &r))
		goto bad;
	switch (j->state) {
	case K_RESPQ:
		if (k_respq(m, j, &r))
			goto bad;
		j->state = K_FACTOR;
		note(m, "key exchange 2/4: resPQ came, our RSA key among the DC's");
		return MTP_K_MORE;
	case K_FACTOR:
		k = pq_step(&j->f, budget, &j->p, &j->q);
		if (k < 0) {
			fail(m, "pq would not factor");
			goto bad;
		}
		if (k)
			j->state = K_REQDH;
		return MTP_K_MORE;
	case K_REQDH:
		if (k_reqdh(m, j))
			goto bad;
		j->state = K_DHPARAMS;
		note(m, "key exchange 3/4: pq factored, req_DH_params sent");
		return MTP_K_WAIT;
	case K_DHPARAMS:
		if (k_dhparams(m, j, &r))
			goto bad;
		j->state = K_GB;
		note(m, "key exchange: the DC's DH parameters came and check out");
		return MTP_K_MORE;
	case K_GB:
		k = k_gb(m, j);
		if (k < 0)
			goto bad;
		if (k)
			j->state = K_AUTHKEY;
		return MTP_K_MORE;
	case K_AUTHKEY:
		if (k_authkey(m, j))
			goto bad;
		j->state = K_DHGEN;
		note(m, "key exchange 4/4: our half computed, set_client_DH_params sent");
		return MTP_K_WAIT;
	case K_DHGEN:
		if (k_dhgen(m, j, &r))
			goto bad;
		memset(j, 0, sizeof *j);
		return MTP_K_DONE;
	}
	fail(m, "the key exchange lost its place");
bad:
	memset(j, 0, sizeof *j);
	return -1;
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

/* the plaintext after auth_key_id and msg_key at p: salt, session, id,
   seq, length, body, padding (p has room for n + 32 + 76); its length */
static size_t plaintext(MTP *m, unsigned char *p, const void *body, size_t n, int content, uint64_t *msg_id)
{
	size_t plain, pad;
	uint64_t id;
	uint32_t seq;
	unsigned char extra;
	TLW w;
	id = mtp_msg_id(m);
	seq = content ? m->content_sent++ * 2 + 1 : m->content_sent * 2;
	tlw_init(&w, p, n + 32);
	tlw_long(&w, m->salt);
	tlw_long(&w, m->session_id);
	tlw_long(&w, id);
	tlw_int(&w, seq);
	tlw_int(&w, (uint32_t)n);
	tlw_raw(&w, body, n);
	plain = tlw_len(&w);
	/* 12..1024 random bytes, the whole a multiple of 16 */
	pad = 12 + ((16 - (plain + 12) % 16) % 16);
	mtp_random(&extra, 1);
	pad += (size_t)(extra % 4) * 16;	/* a little more, at random */
	mtp_random(p + plain, pad);
	if (msg_id)
		*msg_id = id;
	return plain + pad;
}

/* auth_key_id and msg_key before the plaintext */
static void seal_head(MTP *m, unsigned char *buf, const unsigned char msg_key_large[32])
{
	TLW w;
	tlw_init(&w, buf, 24);
	tlw_long(&w, m->auth_key_id);
	tlw_raw(&w, msg_key_large + 8, 16);
}

static int send_check(MTP *m, size_t n)
{
	if (!m->have_key)
		return fail(m, "no auth key");
	if (n % 4 || n > MTP_MAXPACKET - 1200)
		return fail(m, "a message of a size that can't be sent");
	return 0;
}

int mtp_send(MTP *m, const void *body, size_t n, int content, uint64_t *msg_id)
{
	static unsigned char buf[MTP_MAXPACKET];
	unsigned char msg_key_large[32], key[32], iv[32];
	size_t plain;
	if (send_check(m, n))
		return -1;
	plain = plaintext(m, buf + 24, body, n, content, msg_id);
	/* msg_key = SHA-256(auth_key[88 .. +32], plaintext)[8..23] (x = 0) */
	mc_sha256(m->auth_key + 88, 32, buf + 24, plain, 0, 0, msg_key_large);
	mtp_kdf2(m->auth_key, msg_key_large + 8, 0, key, iv);
	mc_aes_ige(key, iv, buf + 24, plain, 1);
	seal_head(m, buf, msg_key_large);
	return m->send(m->ctx, buf, 24 + plain) ? fail(m, "the connection closed") : 0;
}

void mtp_seal_cancel(MTP *m)
{
	int i;
	for (i = 0; i < m->ntx; i++)
		free(m->tx[i].buf);
	memset(m->tx, 0, sizeof m->tx);
	m->ntx = 0;
}

int mtp_seal(MTP *m, const void *body, size_t n, int content, uint64_t *msg_id)
{
	MTP_TX *t;
	if (send_check(m, n))
		return -1;
	if (n + 32 + 12 <= MTP_SEAL_SMALL || m->ntx >= MTP_TXQ)
		return mtp_send(m, body, n, content, msg_id);
	t = &m->tx[m->ntx];
	memset(t, 0, sizeof *t);
	t->buf = malloc(24 + n + 32 + 76);
	if (!t->buf)
		return mtp_send(m, body, n, content, msg_id);
	t->len = plaintext(m, t->buf + 24, body, n, content, msg_id);
	t->phase = 1;
	t->pieces = mc_sha256_pieces();
	if (t->pieces) {
		mc_sha256_begin(&t->sha);
		mc_sha256_update(&t->sha, m->auth_key + 88, 32);
	}
	m->ntx++;
	return 0;
}

int mtp_seal_step(MTP *m, size_t bytes)
{
	MTP_TX *t = &m->tx[0];
	unsigned char msg_key_large[32], last[16], *p;
	size_t k;
	int r;
	if (!m->ntx)
		return 0;
	bytes &= ~(size_t)15;
	if (bytes < 16)
		bytes = 16;
	k = t->len - t->done;
	if (k > bytes)
		k = bytes;
	p = t->buf + 24 + t->done;
	if (t->phase == 1) {
		/* msg_key's hash: the plaintext a slice at a time (or whole, in one) */
		if (t->pieces) {
			mc_sha256_update(&t->sha, p, k);
			t->done += k;
			if (t->done < t->len)
				return 1;
			mc_sha256_end(&t->sha, msg_key_large);
		} else {
			mc_sha256(m->auth_key + 88, 32, t->buf + 24, t->len, 0, 0, msg_key_large);
		}
		mtp_kdf2(m->auth_key, msg_key_large + 8, 0, t->key, t->iv);
		seal_head(m, t->buf, msg_key_large);
		t->phase = 2;
		t->done = 0;
		return 1;
	}
	/* encrypted in place, the chain carried to the next slice (IGE's iv:
	   the previous ciphertext block, then the previous plaintext block) */
	memcpy(last, p + k - 16, 16);
	mc_aes_ige(t->key, t->iv, p, k, 1);
	memcpy(t->iv, p + k - 16, 16);
	memcpy(t->iv + 16, last, 16);
	t->done += k;
	if (t->done < t->len)
		return 1;
	/* sealed: to the transport whole, and out of the queue */
	r = m->send(m->ctx, t->buf, 24 + t->len);
	free(t->buf);
	memmove(m->tx, m->tx + 1, sizeof *t * (size_t)(m->ntx - 1));
	m->ntx--;
	memset(&m->tx[m->ntx], 0, sizeof *t);
	if (r)
		return fail(m, "the connection closed");
	return m->ntx > 0;
}

void mtp_open_cancel(MTP *m)
{
	memset(&m->rx, 0, sizeof m->rx);
}

int mtp_open_begin(MTP *m, unsigned char *buf, size_t len)
{
	MTP_RX *x = &m->rx;
	TLR r;
	mtp_open_cancel(m);
	if (len < 24 + 32 || (len - 24) % 16)
		return fail(m, "an encrypted message of the wrong size");
	tlr_init(&r, buf, len);
	if (tlr_long(&r) != m->auth_key_id)
		return fail(m, "a message for another auth key");
	x->buf = buf;
	x->len = len - 24;
	mtp_kdf2(m->auth_key, buf + 8, 8, x->key, x->iv);
	/* msg_key = SHA-256(auth_key[88+8 .. +32], plaintext)[8..23]: begun now,
	   each slice's plaintext added as it is decrypted */
	x->pieces = mc_sha256_pieces();
	if (x->pieces) {
		mc_sha256_begin(&x->sha);
		mc_sha256_update(&x->sha, m->auth_key + 88 + 8, 32);
	}
	x->on = 1;
	return 0;
}

int mtp_open_step(MTP *m, size_t bytes, unsigned char **body, size_t *n)
{
	MTP_RX *x = &m->rx;
	unsigned char msg_key_large[32], last[16], *p, *plain;
	size_t k, len;
	uint32_t dlen, seq;
	uint64_t id, sid;
	int wrong;
	TLR r;
	if (!x->on)
		return fail(m, "no message being read");
	k = x->len - x->done;
	bytes &= ~(size_t)15;
	if (bytes < 16)
		bytes = 16;
	if (k > bytes)
		k = bytes;
	/* this slice: decrypted in place, the chain carried to the next (IGE's
	   iv is the previous ciphertext block, then the previous plaintext block) */
	p = x->buf + 24 + x->done;
	memcpy(last, p + k - 16, 16);
	mc_aes_ige(x->key, x->iv, p, k, 0);
	memcpy(x->iv, last, 16);
	memcpy(x->iv + 16, p + k - 16, 16);
	if (x->pieces)
		mc_sha256_update(&x->sha, p, k);
	x->done += k;
	if (x->done < x->len)
		return 0;

	/* whole: nothing of it is used until these checks pass */
	plain = x->buf + 24;
	len = x->len;
	if (x->pieces)
		mc_sha256_end(&x->sha, msg_key_large);
	else
		mc_sha256(m->auth_key + 88 + 8, 32, plain, len, 0, 0, msg_key_large);
	wrong = memcmp(msg_key_large + 8, x->buf + 8, 16) != 0;
	mtp_open_cancel(m);
	/* msg_key must be what this plaintext gives (the MTProto 2.0 check) */
	if (wrong)
		return fail(m, "a message whose msg_key is wrong");
	tlr_init(&r, plain, len);
	tlr_long(&r);					/* the salt: the server's, not checked */
	sid = tlr_long(&r);
	if (sid != m->session_id) {
		if (!sid || sid != m->old_session_id)
			return fail(m, "a message for another session");
		*body = plain;		/* the session before this one's: let go */
		*n = 0;
		return 1;
	}
	id = tlr_long(&r);
	seq = tlr_int(&r);
	dlen = tlr_int(&r);
	if (r.err || dlen % 4 || dlen > len - 32 || len - 32 - dlen < 12 || len - 32 - dlen > 1024)
		return fail(m, "a message whose length or padding is wrong");
	if ((id & 3) != 1 && (id & 3) != 3)
		return fail(m, "a server message id of the wrong parity");
	m->in_msg_id = id;
	m->in_seq = seq;
	*body = plain + 32;
	*n = dlen;
	return 1;
}

int mtp_open(MTP *m, unsigned char *buf, size_t len, unsigned char **body, size_t *n)
{
	if (mtp_open_begin(m, buf, len))
		return -1;
	return mtp_open_step(m, len, body, n) == 1 ? 0 : -1;
}

/* the server's time learned (the key exchange's server_time, a
   bad_msg_notification 16/17's msg_id): the ids from here on by it. The
   ids are made to rise (mtp_msg_id), so those made by a clock that was
   ahead (an Atari's in local time, hours ahead of UTC) would have kept
   every id after them as far ahead: Telegram refused each (17, too high)
   and each was sent again, for good (EChat 0.3) */
void mtp_set_offset(MTP *m, int64_t offset)
{
	uint64_t base;
	m->time_offset = offset;
	base = (uint64_t)(m->now() + offset) << 32;
	if (m->last_msg_id > base)
		m->last_msg_id = base;
}
