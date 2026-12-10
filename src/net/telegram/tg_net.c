/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * tg_net.c - Telegram as one of EChat's networks (src/net/net.h): MTProto 2.0
 * on the Atari (mtp.c, tl.c), the Direct connection.
 *
 * Phase 0 (10 Dec 2026): start() connects to the data centre and makes the
 * auth key (the part proven against Telegram's test DCs); sign-in needs the
 * api_id, which comes into the build from outside git (TG_API_ID and
 * TG_API_HASH, docs/DESIGN.md 4.6) and isn't here yet. The chat calls answer
 * ECN_E_NOTYET until phase 1a. Phase 1a also makes the key exchange a job in
 * slices: today it runs whole inside one step().
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../net.h"
#include "mtp.h"

#ifndef TG_API_ID
#define TG_API_ID 0			/* given by the build (-DTG_API_ID=...), never in git */
#endif
#ifndef TG_TEST_DC
#define TG_TEST_DC 0			/* 1: Telegram's test DCs (phase 0, the rigs) */
#endif

enum { S_IDLE, S_CONNECT, S_KEY, S_SIGNIN, S_READY, S_FAILED };

#define QLEN 16

struct ECN {
	const ECN_HOST *h;
	MTP m;
	int sock, state;
	ECN_EVENT q[QLEN];
	int qhead, qn;
};

static void push(ECN *n, const ECN_EVENT *ev)
{
	if (n->qn < QLEN) {
		n->q[(n->qhead + n->qn) % QLEN] = *ev;
		n->qn++;
	}
}

static void status(ECN *n, const char *text)
{
	ECN_EVENT ev;
	memset(&ev, 0, sizeof ev);
	ev.type = ECN_EV_STATUS;
	snprintf(ev.text, sizeof ev.text, "%s", text);
	push(n, &ev);
}

static void error(ECN *n, const char *text)
{
	ECN_EVENT ev;
	memset(&ev, 0, sizeof ev);
	ev.type = ECN_EV_ERROR;
	snprintf(ev.text, sizeof ev.text, "%s", text);
	push(n, &ev);
}

/* mtp.c's transport hooks over the host's connection (whole reads and writes;
   phase 1a: a job in slices) */
static int t_send(void *c, const void *d, size_t len)
{
	ECN *n = c;
	const char *p = d;
	unsigned long t0 = n->h->ms();
	while (len) {
		long k = n->h->write(n->sock, p, (long)len);
		if (k < 0 || n->h->ms() - t0 > 60000)
			return -1;
		p += k;
		len -= (size_t)k;
	}
	return 0;
}

static int t_recv(void *c, void *d, size_t len)
{
	ECN *n = c;
	char *p = d;
	unsigned long t0 = n->h->ms();
	while (len) {
		long k = n->h->read(n->sock, p, (long)len);
		if (k < 0 || n->h->ms() - t0 > 60000)
			return -1;
		p += k;
		len -= (size_t)k;
	}
	return 0;
}

static const ECN_HOST *now_host;
static int64_t t_now(void)
{
	return now_host->now();
}

static ECN *tg_create(const ECN_HOST *host)
{
	ECN *n = calloc(1, sizeof *n);
	if (!n)
		return 0;
	n->h = host;
	n->sock = -1;
	mtp_init(&n->m, 2, TG_TEST_DC);
	n->m.send = t_send;
	n->m.recv = t_recv;
	n->m.ctx = n;
	n->m.now = t_now;
	n->m.log = host->log;
	return n;
}

static void tg_destroy(ECN *n)
{
	if (!n)
		return;
	if (n->sock >= 0)
		n->h->close(n->sock);
	memset(n->m.auth_key, 0, sizeof n->m.auth_key);
	free(n);
}

static int tg_start(ECN *n)
{
	if (n->state != S_IDLE && n->state != S_FAILED)
		return ECN_E_STATE;
	n->state = S_CONNECT;
	status(n, "Connecting to Telegram...");
	return ECN_OK;
}

static void tg_step(ECN *n, unsigned ms)
{
	(void)ms;
	now_host = n->h;
	switch (n->state) {
	case S_CONNECT:
		/* DC 2: the test DC's address, or the main one's (help.getConfig's list in 1a) */
		n->sock = n->h->open(TG_TEST_DC ? "149.154.167.40" : "149.154.167.50", 443);
		if (n->sock < 0) {
			n->state = S_FAILED;
			error(n, "Telegram doesn't answer: is the network on?");
			return;
		}
		n->state = S_KEY;
		status(n, "Making this Atari's key with Telegram...");
		return;
	case S_KEY:
		if (mtp_create_key(&n->m, MTP_DH_EXP_BITS)) {
			n->state = S_FAILED;
			error(n, n->m.err);
			return;
		}
		n->state = S_SIGNIN;
		return;
	case S_SIGNIN:
		if (!TG_API_ID) {
			n->state = S_FAILED;
			error(n, "This build of EChat has no Telegram api_id yet: signing in waits for it.");
			return;
		}
		{
			ECN_EVENT ev;
			memset(&ev, 0, sizeof ev);
			ev.type = ECN_EV_SIGNIN;
			ev.ask = ECN_ASK_PHONE;
			push(n, &ev);
		}
		n->state = S_READY;
		return;
	}
}

static int tg_poll(ECN *n, ECN_EVENT *ev)
{
	if (!n->qn)
		return 0;
	*ev = n->q[n->qhead];
	n->qhead = (n->qhead + 1) % QLEN;
	n->qn--;
	return 1;
}

/* phase 1a */
static int tg_sign_in(ECN *n, int ask, const char *text) { (void)n; (void)ask; (void)text; return ECN_E_NOTYET; }
static int tg_sign_out(ECN *n) { (void)n; return ECN_E_NOTYET; }
static int tg_list(ECN *n, int off, int cnt) { (void)n; (void)off; (void)cnt; return ECN_E_NOTYET; }
static int tg_open(ECN *n, const char *c, const char *b, int cnt) { (void)n; (void)c; (void)b; (void)cnt; return ECN_E_NOTYET; }
static int tg_mark_read(ECN *n, const char *c, const char *u) { (void)n; (void)c; (void)u; return ECN_E_NOTYET; }
static int tg_send_text(ECN *n, const char *c, const char *r, const char *t) { (void)n; (void)c; (void)r; (void)t; return ECN_E_NOTYET; }
static int tg_get_photo(ECN *n, const char *c, const char *m, int big) { (void)n; (void)c; (void)m; (void)big; return ECN_E_NOTYET; }
static int tg_send_photo(ECN *n, const char *c, const char *p, const char *cap) { (void)n; (void)c; (void)p; (void)cap; return ECN_E_NOTYET; }
static void tg_stop(ECN *n) { (void)n; }

const ECN_NET ecn_telegram = {
	"telegram", "Telegram",
	"An unofficial client that uses Telegram's API.",
	ECN_CAP_DIRECT | ECN_CAP_GATEWAY | ECN_CAP_GROUPS | ECN_CAP_PHOTOS | ECN_CAP_SEND_PHOTOS |
		ECN_CAP_REPLY | ECN_CAP_READ_RECEIPTS | ECN_CAP_ONLINE,
	tg_create, tg_destroy, tg_start, tg_step, tg_poll, tg_sign_in, tg_sign_out,
	tg_list, tg_open, tg_mark_read, tg_send_text, tg_get_photo, tg_send_photo, tg_stop
};
