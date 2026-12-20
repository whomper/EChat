/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * tgnet.c - TGNET.TOS, the Atari rig for EChat's Telegram adapter without a
 * window: the same objects ECHAT.PRG links (the adapter, MTProto, TLS.OVL's
 * crypto through atari/echat_host.c, STinG), driven as the window drives
 * them, 20 ms slices, the events printed. run.py runs it in Hatari through
 * FAKESTNG against Telegram's test DC (or a stand-in), twice: the key made,
 * then the kept key.
 *
 * TGNET.INF beside it: one setting a line, NAME=VALUE (net.h's: transport,
 * test, server). Lines go to the emulator's console as "TGN ...", the last
 * "TGN done".
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "tos.h"
#include "plat.h"
#include "tls.h"
#include "secret.h"
#include "tlscrypto.h"
#include "net.h"
#include "echat_host.h"



void tls_ovl_dsp(int ec, int use);
int tls_ovl_load(char *err, int errlen);
extern char tls_ovl_path[200];

static char line[220];
static int logh = -1;

static void say(const char *s)
{
	nf_debug(s);
	nf_debug("\n");
	Cconws(s);
	Cconws("\r\n");
	if (logh < 0)
		logh = (int)Fcreate("TGNET.LOG", 0);
	if (logh >= 0) {
		Fwrite(logh, strlen(s), s);
		Fwrite(logh, 2, "\r\n");
	}
}

static void settings(void)
{
	long n;
	char *s = pf_load("TGNET.INF", &n), *l, *e;
	if (!s)
		return;
	for (l = s; *l; l = e) {
		char *eq;
		for (e = l; *e && *e != '\r' && *e != '\n'; e++)
			;
		while (*e == '\r' || *e == '\n')
			*e++ = 0;
		eq = strchr(l, '=');
		if (eq) {
			*eq = 0;
			echat_set(0, l, eq + 1);
		}
	}
	free(s);
}

/* one start: until Online and what follows, or an error */
static int run(const char *what, unsigned long limit)
{
	const ECN_NET *t = ecn_find("telegram");
	ECN *n = t->create(&echat_host);
	ECN_EVENT ev;
	unsigned long t0 = pf_ms(), longest = 0, a;
	int online = 0, done = 0;
	long steps = 0;
	sprintf(line, "TGN %s", what);
	say(line);
	t->start(n);
	while (!done && pf_ms() - t0 < limit) {
		a = pf_ms();
		t->step(n, 20);
		steps++;
		if (pf_ms() - a > longest)
			longest = pf_ms() - a;
		while (t->poll(n, &ev)) {
			sprintf(line, "TGN %lu ms %s: %s", pf_ms() - t0,
				ev.type == ECN_EV_STATUS ? "status" : ev.type == ECN_EV_ERROR ? "error" : "event", ev.text);
			say(line);
			if (ev.type == ECN_EV_STATUS && !strcmp(ev.text, "Online"))
				online = 1;
			if (ev.type == ECN_EV_ERROR || ev.type == ECN_EV_SIGNIN)
				done = 1;
		}
	}
	sprintf(line, "TGN %s: %ld steps, the longest %lu ms; modexp by %s", online ? "online" : "NOT online", steps,
		longest, tlsc_modexp_by());
	say(line);
	t->destroy(n);
	return online;
}

int main(void)
{
	char err[120];
	int ok = 1;
	nf_on = 1;
	say("TGN start");
	settings();
	if (!net_init()) {
		say("TGN no TCP/IP stack (STinG or MiNTnet)");
		ok = 0;
		goto out;
	}
	strcpy(tls_ovl_path, "TLS.OVL");
	tls_ovl_dsp(0, 1);
	err[0] = 0;
	if (!tls_ovl_load(err, sizeof err) || !echat_crypto_ready()) {
		sprintf(line, "TGN TLS.OVL 1.28 or later is needed: %s", err);
		say(line);
		ok = 0;
		goto out;
	}
	secret_init("ECHAT.KEY");
	ok &= run("1. a fresh start: the key made, then the session", 600000UL);
	ok &= run("2. again with the kept key", 300000UL);
out:
	say(ok ? "TGN PASS" : "TGN FAIL");
	say("TGN done");
	if (logh >= 0)
		Fclose(logh);
	return ok ? 0 : 1;
}
