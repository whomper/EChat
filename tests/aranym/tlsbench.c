/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * TLSBENCH.TOS - what a key exchange costs through TLS.OVL's crypto and EChat's pq factoring, without a
 * network: the 2048-bit modular exponentiation with a 320-bit exponent (the DH half, twice a key
 * exchange), SHA-256 and AES-256-IGE over 64 KB, and pq factored (the 68030 copy of mtp_pq.c and the one
 * without the 64-bit mulu.l). The file loaded as TLS.OVL is whichever is beside it (run.py puts tls.ovl
 * or tls060.ovl's bytes there under that name); a trapped instruction would stop it. Lines go to the
 * emulator's console as "TLB ...", the last "TLB done", and to TLSBENCH.LOG.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include "tos.h"
#include "plat.h"
#include "tlscrypto.h"
#include "tlsovl.h"
#include "mtp.h"
#include "echat_host.h"

int tls_ovl_load(char *err, int errlen);
void tls_ovl_dsp(int ec, int use);
extern char tls_ovl_path[200];
const char *tls_ovl_version(void);

static char line[240];
static int logh = -1;

static void say(const char *s)
{
	nf_debug(s);
	nf_debug("\n");
	Cconws(s);
	Cconws("\r\n");
	if (logh < 0)
		logh = (int)Fcreate("TLSBENCH.LOG", 0);
	if (logh >= 0) {
		Fwrite(logh, strlen(s), s);
		Fwrite(logh, 2, "\r\n");
	}
}

static uint32_t rs = 0x12345678;
static uint32_t rnd(void)
{
	rs ^= rs << 13;
	rs ^= rs >> 17;
	rs ^= rs << 5;
	return rs;
}

static void hex(char *out, const unsigned char *p, int n)
{
	int i;
	for (i = 0; i < n; i++)
		sprintf(out + 2 * i, "%02x", p[i]);
}

int main(void)
{
	static unsigned char m[256], x[256], e[40], r[256], buf[65536];
	unsigned char key[32], iv[32], h[32];
	char err[120], hx[80];
	unsigned long t0, t1;
	int i, k;
	nf_on = 1;
	say("TLB start");
	strcpy(tls_ovl_path, "TLS.OVL");
	tls_ovl_dsp(0, 0);
	err[0] = 0;
	if (!tls_ovl_load(err, sizeof err) || !echat_crypto_ready()) {
		sprintf(line, "TLB TLS.OVL: %s", err);
		say(line);
		say("TLB FAIL");
		say("TLB done");
		return 1;
	}
	sprintf(line, "TLB TLS.OVL %s loaded; _CPU %ld, 080 %d", tls_ovl_version(), get_cookie(0x5F435055L),
		cpu_is_080());
	say(line);
	for (i = 0; i < 256; i++) {
		m[i] = (unsigned char)rnd();
		x[i] = (unsigned char)rnd();
	}
	m[0] |= 0x80;
	m[255] |= 1;
	x[0] = 0x01;			/* x < m */
	for (i = 0; i < 40; i++)
		e[i] = (unsigned char)rnd();
	e[0] |= 0x80;
	t0 = pf_ms();
	for (k = 0; k < 6; k++)
		if (tlsc_modexp(r, x, e, sizeof e, m, sizeof m)) {
			say("TLB modexp failed");
			return 1;
		}
	t1 = pf_ms();
	hex(hx, r, 16);
	sprintf(line, "TLB modexp x6 %lu ms by %s result %s", t1 - t0, tlsc_modexp_by(), hx);
	say(line);
	hex(hx, r + 240, 16);
	sprintf(line, "TLB modexp tail %s", hx);
	say(line);
	for (i = 0; i < 65536; i++)
		buf[i] = (unsigned char)rnd();
	t0 = pf_ms();
	for (k = 0; k < 4; k++)
		tlsc_sha256(buf, sizeof buf, 0, 0, 0, 0, h);
	t1 = pf_ms();
	hex(hx, h, 16);
	sprintf(line, "TLB sha256 4 x 64 KB %lu ms %s", t1 - t0, hx);
	say(line);
	for (i = 0; i < 32; i++) {
		key[i] = (unsigned char)i;
		iv[i] = (unsigned char)(i * 7);
	}
	t0 = pf_ms();
	for (k = 0; k < 4; k++)
		tlsc_aes_ige(key, iv, buf, sizeof buf, 1);
	t1 = pf_ms();
	hex(hx, buf, 16);
	sprintf(line, "TLB aes-ige 4 x 64 KB %lu ms %s", t1 - t0, hx);
	say(line);
	{
		uint32_t p, q;
		uint64_t n = 2147483629ULL * 2147483647ULL;
		t0 = pf_ms();
		k = mtp_factor(n, &p, &q);
		t1 = pf_ms();
		sprintf(line, "TLB pq 68030 copy: %lu ms, %s (%lu * %lu)", t1 - t0, k == 0 && p == 2147483629UL ? "ok" : "WRONG",
			(unsigned long)p, (unsigned long)q);
		say(line);
		t0 = pf_ms();
		k = mtp_factor_nw(n, &p, &q);
		t1 = pf_ms();
		sprintf(line, "TLB pq no-64-bit copy: %lu ms, %s (%lu * %lu)", t1 - t0, k == 0 && p == 2147483629UL ? "ok" : "WRONG",
			(unsigned long)p, (unsigned long)q);
		say(line);
	}
	say("TLB PASS");
	say("TLB done");
	if (logh >= 0)
		Fclose(logh);
	return 0;
}
