/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * echat_host.c - what the Atari lends EChat's networks (src/net/net.h's
 * ECN_HOST) and MTProto's cryptography (mtp_crypto.h) on TLS.OVL 1.26.
 *
 *   the network   common's net_tos.c (STinG, MiNTnet): non-blocking reads
 *                 and writes, a connection's handle as the slot;
 *   the clock     pf_ms, and Unix time from the clock with the time zone's
 *                 offset in minutes (echat_tz_minutes); MTProto corrects a
 *                 clock that is off from the server's;
 *   files         in the program's folder (echat_dir), kept encrypted with
 *                 common's secret.c (NAME.KEY: G 7.2), as hex text;
 *   settings      a small table the program fills (echat_set).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tos.h"
#include "plat.h"
#include "ctime.h"
#include "secret.h"
#include "tlscrypto.h"
#include "net.h"
#include "mtp_crypto.h"
#include "echat_host.h"

char echat_dir[160];
int echat_tz_minutes;

/* ---------------- settings ---------------- */

#define SETS 12
static char set_name[SETS][16], set_val[SETS][64];

void echat_set(const char *name, const char *value)
{
	int i, free_i = -1;
	for (i = 0; i < SETS; i++) {
		if (!strcmp(set_name[i], name))
			break;
		if (free_i < 0 && !set_name[i][0])
			free_i = i;
	}
	if (i == SETS)
		i = free_i;
	if (i < 0)
		return;
	snprintf(set_name[i], sizeof set_name[i], "%s", name);
	snprintf(set_val[i], sizeof set_val[i], "%s", value);
}

static const char *h_setting(const char *name)
{
	int i;
	for (i = 0; i < SETS; i++)
		if (set_name[i][0] && !strcmp(set_name[i], name))
			return set_val[i];
	return "";
}

/* ---------------- the network ---------------- */

static int h_open(const char *host, int port)
{
	char err[80];
	return net_open(host, (unsigned short)port, err, sizeof err);
}

static long h_read(int h, void *buf, long max)
{
	return net_read(h, buf, max);
}

static long h_write(int h, const void *buf, long n)
{
	return net_write(h, buf, n);
}

static void h_close(int h)
{
	net_close(h);
}

/* ---------------- the clock ---------------- */

static unsigned long h_ms(void)
{
	return pf_ms();
}

static int64_t h_now(void)
{
	PFTIME t;
	int64_t s;
	pf_now(&t);
	s = (int64_t)days_from_civil(t.year, t.mon, t.day) * 86400 + t.hour * 3600L + t.min * 60L + t.sec;
	return s - (int64_t)echat_tz_minutes * 60;
}

/* ---------------- files, encrypted ---------------- */

static void file_path(char *out, int n, const char *name)
{
	snprintf(out, (size_t)n, "%s%s.DAT", echat_dir, name);
}

static const char hexd[] = "0123456789abcdef";

static int h_save(const char *name, const void *data, long len)
{
	char path[200], *hex, *enc;
	const unsigned char *d = data;
	long i;
	int r = -1;
	if (len <= 0 || len * 2 >= SECRET_MAX)
		return -1;
	hex = malloc((size_t)len * 2 + 1);
	enc = malloc(SECRET_MAX * 2 + 64);
	if (hex && enc) {
		for (i = 0; i < len; i++) {
			hex[2 * i] = hexd[d[i] >> 4];
			hex[2 * i + 1] = hexd[d[i] & 15];
		}
		hex[2 * len] = 0;
		/* never written as it is: without a key file, not kept (G 7.2) */
		if (secret_encode(hex, enc, SECRET_MAX * 2 + 64)) {
			file_path(path, sizeof path, name);
			r = pf_save(path, enc, (long)strlen(enc));
		}
		memset(hex, 0, (size_t)len * 2 + 1);
	}
	free(hex);
	free(enc);
	return r;
}

static int unhex(char c)
{
	return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static char *h_load(const char *name, long *len)
{
	char path[200], *enc, *hex;
	unsigned char *out = 0;
	long n, i;
	file_path(path, sizeof path, name);
	enc = pf_load(path, &n);
	if (!enc)
		return 0;
	hex = malloc(SECRET_MAX + 1);
	if (hex && !strncmp(enc, SECRET_TAG, strlen(SECRET_TAG)) && secret_decode(enc, hex, SECRET_MAX + 1)) {
		n = (long)strlen(hex) / 2;
		out = malloc((size_t)n + 1);
		for (i = 0; out && i < n; i++) {
			int a = unhex(hex[2 * i]), b = unhex(hex[2 * i + 1]);
			if (a < 0 || b < 0)
				break;
			out[i] = (unsigned char)(a << 4 | b);
		}
		if (out && i < n) {
			free(out);
			out = 0;
		}
		*len = n;
	}
	if (hex) {
		memset(hex, 0, SECRET_MAX + 1);
		free(hex);
	}
	free(enc);
	return (char *)out;
}

static void h_log(const char *line)
{
	pf_debug(line);
}

const ECN_HOST echat_host = {
	h_open, h_read, h_write, h_close, h_ms, h_now, h_load, h_save, h_log, h_setting, 0
};

/* ---------------- MTProto's cryptography: TLS.OVL 1.26 ---------------- */

void mc_sha1(const void *a, size_t alen, const void *b, size_t blen, unsigned char out[20])
{
	tlsc_sha1(a, alen, b, blen, out);
}

void mc_sha256(const void *a, size_t alen, const void *b, size_t blen, const void *c, size_t clen,
	       unsigned char out[32])
{
	tlsc_sha256(a, alen, b, blen, c, clen, out);
}

void mc_aes_ige(const unsigned char key[32], const unsigned char iv[32], unsigned char *data, size_t n,
		int encrypt)
{
	tlsc_aes_ige(key, iv, data, n, encrypt);
}

int mc_modexp(unsigned char *out, const unsigned char *x, const unsigned char *e, size_t elen,
	      const unsigned char *m, size_t mlen)
{
	return tlsc_modexp(out, x, e, elen, m, mlen);
}

void mc_pbkdf2_begin(MC_PBKDF2 *j, const void *pass, size_t plen, const void *salt, size_t slen,
		     unsigned long iterations)
{
	tlsc_pbkdf2_begin((TLSC_PBKDF2 *)j, pass, plen, salt, slen, iterations);
}

unsigned long mc_pbkdf2_step(MC_PBKDF2 *j, unsigned long iterations)
{
	return tlsc_pbkdf2_step((TLSC_PBKDF2 *)j, iterations);
}

void mc_pbkdf2_end(MC_PBKDF2 *j, unsigned char out[64])
{
	tlsc_pbkdf2_end((TLSC_PBKDF2 *)j, out);
}

/* STOPGAP until TLS.OVL has tlsc_random (asked of the hub, 12 Dec 2026):
   timer jitter (pf_entropy) hashed with a counter and a pool that every call
   stirs, the pool started from a seed file in the program's folder that is
   replaced at the first use in each run, as tls.c's get_seed does */
static unsigned char pool[32];
static unsigned long pool_n;
static int pool_ready;

static void pool_start(void)
{
	char path[200];
	unsigned char raw[64], next[32];
	long n = 0;
	char *old;
	snprintf(path, sizeof path, "%sECHAT.RND", echat_dir);
	old = pf_load(path, &n);
	pf_entropy(raw, sizeof raw);
	tlsc_sha256("start", 5, old ? old : "", old ? (size_t)n : 0, raw, sizeof raw, pool);
	if (old) {
		memset(old, 0, (size_t)n);
		free(old);
	}
	tlsc_sha256("file", 4, pool, 32, 0, 0, next);
	pf_save(path, next, sizeof next);
	memset(raw, 0, sizeof raw);
	pool_ready = 1;
}

void mc_random(void *out, size_t n)
{
	unsigned char *o = out, raw[16], blk[32];
	if (!pool_ready)
		pool_start();
	while (n) {
		size_t k = n < 32 ? n : 32;
		pf_entropy(raw, sizeof raw);
		pool_n++;
		tlsc_sha256(pool, 32, raw, sizeof raw, &pool_n, sizeof pool_n, blk);
		memcpy(o, blk, k);
		/* the pool moves on, never what was given out */
		tlsc_sha256("next", 4, pool, 32, blk, 32, pool);
		o += k;
		n -= k;
	}
	memset(blk, 0, sizeof blk);
}
