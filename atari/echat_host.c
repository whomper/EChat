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
 *   settings      a small table per service the program fills (echat_set),
 *                 and the user's own api_id and api_hash (DESIGN 4.6, decision 11:
 *                 typed into Settings, kept encrypted in a .DAT file of
 *                 their own, never in ECHAT.INF: echat_api_*).
 */
#include "conn.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tos.h"
#include "plat.h"
#include "ctime.h"
#include "secret.h"
#include "tlscrypto.h"
#include "tlsovl.h"
#include "net.h"
#include "mtp_crypto.h"
#include "mtp.h"
#include "echat_host.h"

char echat_dir[160];
int echat_tz_minutes;

/* ---------------- settings ---------------- */

/* one table per service slot (the program's service i is slot i): two
   services' "server" or "test" never meet. The slot is the one the
   service's ECN_HOST (echat_hosts[slot]) was made for */
#define SETS 12
static char set_name[ECHAT_SLOTS][SETS][16], set_val[ECHAT_SLOTS][SETS][64];

void echat_set(int slot, const char *name, const char *value)
{
	int i, free_i = -1;
	if (slot < 0 || slot >= ECHAT_SLOTS)
		return;
	for (i = 0; i < SETS; i++) {
		if (!strcmp(set_name[slot][i], name))
			break;
		if (free_i < 0 && !set_name[slot][i][0])
			free_i = i;
	}
	if (i == SETS)
		i = free_i;
	if (i < 0)
		return;
	snprintf(set_name[slot][i], sizeof set_name[slot][i], "%s", name);
	snprintf(set_val[slot][i], sizeof set_val[slot][i], "%s", value);
}

/* the user's api_id and api_hash, as Settings set them or echat_api_load
   read them; "" while not set */
static char api_id[ECHAT_SLOTS][16], api_hash[ECHAT_SLOTS][40];

static const char *setting_of(int slot, const char *name)
{
	int i;
	if (!strcmp(name, "api_id") && api_id[slot][0] && api_hash[slot][0])
		return api_id[slot];
	if (!strcmp(name, "api_hash") && api_id[slot][0] && api_hash[slot][0])
		return api_hash[slot];
	for (i = 0; i < SETS; i++)
		if (set_name[slot][i][0] && !strcmp(set_name[slot][i], name))
			return set_val[slot][i];
#ifdef TG_STANDIN
	/* the rigs' build (ECHATT.PRG): tests/standin's DC, its key and a made-up api_id it takes,
	   while the user has set none; a released EChat has none of this */
	if (!strcmp(name, "standin"))
		return "1";
	if (!strcmp(name, "api_id"))
		return "12345";
	if (!strcmp(name, "api_hash"))
		return "0123456789abcdef0123456789abcdef";
#endif
	return "";
}

/* ---------------- the network ---------------- */

static void h_log(const char *line);

/* a connection opened; why it wasn't, and how long it took, into the log
   (the stack's own words: STinG's or MiNTnet's error) */
static int h_open(const char *host, int port)
{
	char err[80], l[160];
	unsigned long t0 = pf_ms();
	int h;
	err[0] = 0;
	h = net_open(host, (unsigned short)port, err, sizeof err);
	if (h < 0)
		snprintf(l, sizeof l, "the stack couldn't open %s:%d: %s (%lu ms)", host, port,
			 err[0] ? err : "no reason given", pf_ms() - t0);
	else
		snprintf(l, sizeof l, "%s:%d open through %s in %lu ms", host, port, net_stack(), pf_ms() - t0);
	h_log(l);
	return h;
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

/* NAME.DAT beside ECHAT.PRG, its name in lower case as every file the
   family names (the guidelines, 6.6): "tgkey1.dat" */
static void file_path(char *out, int n, const char *name)
{
	char *p;
	snprintf(out, (size_t)n, "%s", echat_dir);
	p = out + strlen(out);
	snprintf(p, (size_t)(n - (p - out)), "%s.dat", name);
	for (; *p; p++)
		if (*p >= 'A' && *p <= 'Z')
			*p += 32;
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

/* ---------------- the user's api_id and api_hash ---------------- */

void echat_api_set(int slot, const char *id, const char *hash)
{
	snprintf(api_id[slot], sizeof api_id[slot], "%s", id);
	snprintf(api_hash[slot], sizeof api_hash[slot], "%s", hash);
}

int echat_api_isset(int slot)
{
	return api_id[slot][0] && api_hash[slot][0];
}

const char *echat_api_id(int slot)
{
	return api_id[slot];
}

const char *echat_api_hash(int slot)
{
	return api_hash[slot];
}

/* kept as "id:hash" in FILE.DAT, encrypted like the networks' files (h_save);
   both empty: the file goes */
int echat_api_save(int slot, const char *file, const char *id, const char *hash)
{
	char t[sizeof api_id[0] + sizeof api_hash[0] + 2], path[200];
	int r;
	echat_api_set(slot, id, hash);
	if (!id[0] && !hash[0]) {
		file_path(path, sizeof path, file);
		pf_remove(path);
		return 0;
	}
	snprintf(t, sizeof t, "%s:%s", id, hash);
	r = h_save(file, t, (long)strlen(t));
	memset(t, 0, sizeof t);
	return r;
}

/* FILE.DAT read into memory: 1 when both are there */
int echat_api_load(int slot, const char *file)
{
	long n = 0;
	char *t = h_load(file, &n), *colon;
	api_id[slot][0] = api_hash[slot][0] = 0;
	if (!t)
		return 0;
	t[n] = 0;
	colon = strchr(t, ':');
	if (colon) {
		*colon = 0;
		echat_api_set(slot, t, colon + 1);
	}
	memset(t, 0, (size_t)n);
	free(t);
	return echat_api_isset(slot);
}

/* ---------------- a file the user picked (a photo to send) ---------------- */

static long h_file_size(const char *path)
{
	return pf_size(path);
}

/* a part at an offset (GEMDOS Fopen, Fseek, Fread, Fclose: plat_tos.c's),
   opened and closed for each part so nothing stays open between slices */
static long h_file_read(const char *path, long offset, void *buf, long n)
{
	int h = pf_open(path, PF_READ);
	long r = -1;
	if (h < 0)
		return -1;
	if (pf_seek(h, offset) == offset)
		r = pf_read(h, buf, n);
	pf_close(h);
	return r < 0 ? -1 : r;
}

/* the services' lines (net.h: never a message, a code or a key): the
   emulator's console, and ECHAT.LOG when Write a log is on (conn.c) */
static void h_log(const char *line)
{
	pf_debug(line);
	conn_log("net", " -- ", line, (long)strlen(line));
}

/* the screen's pens (net.h's palette): the window's, registered by ui/echat.c; none until it is (a rig without a window) */
static int (*palette_fn)(unsigned char *rgb, int max);

void echat_palette_set(int (*fn)(unsigned char *rgb, int max))
{
	palette_fn = fn;
}

static int h_palette(unsigned char *rgb, int max)
{
	return palette_fn ? palette_fn(rgb, max) : 0;
}

/* one ECN_HOST per service slot: the same calls, and the slot's own settings */
#define HOST_SLOT(n) \
	static const char *h_setting##n(const char *name) { return setting_of(n, name); }
HOST_SLOT(0) HOST_SLOT(1) HOST_SLOT(2) HOST_SLOT(3)
#define HOST_INIT(n) \
	{ h_open, h_read, h_write, h_close, h_ms, h_now, h_load, h_save, h_log, h_setting##n, (void *)n, \
	  h_file_size, h_file_read, h_palette }
const ECN_HOST echat_hosts[ECHAT_SLOTS] = { HOST_INIT(0), HOST_INIT(1), HOST_INIT(2), HOST_INIT(3) };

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

/* TLS.OVL's version at least 1.minor: asked once it is there, and kept
   (the hub's decision: by the version, no call of its own for each
   feature) */
static int ovl_minor(void)
{
	static int known, minor;
	if (!known && tlsc_have()) {
		const char *v = tls_ovl_version();
		long major = 0, m = 0;
		while (*v >= '0' && *v <= '9')
			major = major * 10 + (*v++ - '0');
		if (*v == '.')
			for (v++; *v >= '0' && *v <= '9'; v++)
				m = m * 10 + (*v - '0');
		minor = major > 1 ? 9999 : major == 1 ? (int)m : 0;
		known = 1;
	}
	return minor;
}

/* SHA-256 in pieces: TLS.OVL 1.31's. With an older one mtp.c hashes a
   packet in one piece */
int mc_sha256_pieces(void)
{
	return ovl_minor() >= 31;
}

void mc_sha256_begin(MC_SHA256 *s)
{
	tlsc_sha256_begin((TLSC_SHA256 *)s);
}

void mc_sha256_update(MC_SHA256 *s, const void *d, size_t n)
{
	tlsc_sha256_update((TLSC_SHA256 *)s, d, n);
}

void mc_sha256_end(MC_SHA256 *s, unsigned char out[32])
{
	tlsc_sha256_end((TLSC_SHA256 *)s, out);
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

/* TLS.OVL 1.28's HMAC-DRBG (tlsc_random). The program checks for it before
   any network starts (echat_crypto_ready); were it missing after all, the
   bytes are zeros and the log says so, and nothing it makes is kept */
void mc_random(void *out, size_t n)
{
	if (tlsc_random(out, n)) {
		memset(out, 0, n);
		pf_debug("EChat: no random bytes (TLS.OVL older than 1.28)");
	}
}

/* the random pool's fills (mtp_pool_fill): TLS.OVL 1.32's
   tlsc_random_fast, the same DRBG without the timer jitter stirred in at
   every call (tlscrypto.c stirs it every 16th call and every 4 KB); a
   fill came every few packets, and the stir was most of its turn. With an
   older TLS.OVL, tlsc_random. The draws that bypass the pool (the key
   exchange's and SRP's big ones, mtp_random) stay mc_random's */
void mc_random_fill(void *out, size_t n)
{
	if (ovl_minor() >= 32 && tlsc_random_fast(out, n) == 0)
		return;
	mc_random(out, n);
}

int echat_crypto_ready(void)
{
	unsigned char b[4];
	return tlsc_have() && tlsc_random(b, sizeof b) == 0;
}

/* pq's factoring (mtp_pq.c) has a copy without the 68030's 64-bit mulu.l: a 68040 or
   68060 traps that into its support package, an exception where none is installed
   (a CT60 or CT63 without one, a Milan, a Hades, a FireBee's FireTOS, which says
   _CPU 60). Those take the copy; a 68030 keeps the faster one, and so does a
   Vampire's 68080, which does the instruction in hardware whatever _CPU says (its
   TOS 80, EmuTOS 40, FreeMiNT 60 or 80; decided 15 Dec 2026) */
int mc_pq_nowide(void)
{
	static signed char v = -1;
	if (v < 0)
		v = mtp_pq_nowide_for(get_cookie(0x5F435055L), cpu_is_080());	/* '_CPU' */
	return v;
}
