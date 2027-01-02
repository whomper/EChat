/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * gw_net.c - a network of EChat's (src/net/net.h) through the Gateway's chat service (docs/GATEWAY-PROTOCOL.md,
 * protocol 1; Signal's side docs/GATEWAY-SIGNAL.md): the chat list, history, new messages, replies, sending text and
 * photos, photos shown, read marks, and the link flow (the Gateway gives the QR's text, the core draws it as a QR code:
 * ECN_ASK_QR). The engine is one for every network: what is a network's own (its name in HELLO and in the proofs, the
 * files its keys are kept in, its QR scheme, its words) is a GW_PROFILE (gw_net.h); gw_signal.c is Signal's, with the
 * ECN_NET table (ecn_signal).
 *
 * One plain TCP connection to the Gateway's chat service, lent by the host (ECN_HOST: open, read and write never
 * block, so neither does anything here but the host's own connect). In slices from step(): the handshake (HELLO,
 * the Gateway's proof of the pairing secret, AUTH), then lines in and out. A line is read into one 5 KB buffer and
 * turned into at most two events at once; the next one is not read until the core has taken them (poll), so a
 * history page of any length never sits in memory: a photo is the one thing held whole (up to 192 KB, handed to the
 * core without a copy as take_data). A photo sent is streamed from its file 1 KB at a time. No history is kept.
 *
 * Nothing is logged but counts, codes and states: never a message, a name, a number, a secret, a proof or an id
 * (the Gateway's address is not logged either). The pairing secret is asked for as ECN_ASK_TOKEN and kept by the
 * host (encrypted) under the profile's secret file (Signal: SGSECRET); the Gateway's address is the setting "server", or
 * asked as ECN_ASK_SERVER and kept under its server file (SGSERVER).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "gw.h"
#include "gw_net.h"

#define RXN 5120		/* the input: a full line (4096) and what follows it */
#define TXN 6144		/* the output: a SEND of 2000 bytes escaped, or a picture's header and a chunk */
#define QN 6			/* events waiting for poll() */
#define TEXTN 2048		/* a message's text as given (the Gateway's limit is 2000 bytes) */
#define CHUNK 1024		/* a sent picture's bytes read from its file at a time */
#define PW_N 6			/* photos wanted (asked for by the core) */
#define PIC_OUT 2		/* of them asked of the Gateway at once */
#define PHOTO_MAX 196608L	/* the most of a photo taken: a baseline JPEG of a screen's size */
#define SMALL_MAX 32768L
#define PUT_MAX 8388608L	/* the most of a photo sent: Telegram announces 8 MB (Signal 1 MB: OK's own value rules) */
#define TAGN 9

enum { S_IDLE, S_NEEDADDR, S_NEEDSECRET, S_WAIT, S_HELLO, S_AUTH, S_LIVE, S_FATAL };
enum { L_UNKNOWN, L_READY, L_UNLINKED, L_QR };
enum { W_FREE, W_WANT, W_SENT, W_FAIL };
enum { SAY_NONE, SAY_CONNECTING, SAY_ONLINE, SAY_OFFLINE };

typedef struct {
	ECN_EVENT ev;
	char text[TEXTN];
	char what[48];
} QE;

typedef struct {
	char chat[ECN_ID], msg[ECN_ID];
	unsigned char st, big, tries;	/* tries: K need answers to it (pens) */
	char why[64];
} WISH;

enum { PAL_NONE, PAL_SENT, PAL_OK };	/* picture=pens: the palette is to be sent, was, and the Gateway holds it */
#define PENS_WHY "Pictures for this screen are not available"	/* EChat's own words for a Gateway without aerapens */

struct ECN {
	const ECN_HOST *h;
	const GW_PROFILE *pf;
	int state, link, said;
	int fd;
	char addr[64];
	int port;
	char secret[17];
	char cnonce[33], gnonce[33];
	unsigned long t_deadline, last_rx, last_tx, retry_at, backoff, backoff0, ping_ms, dead_ms, send_ms;
	unsigned long pause_until, last_list, rnd;
	int have_pause, listed_once, want_list, first_fail_said, manual_link, ever_live, refill;
	long max_text, max_put, max_photo, max_icon;
	/* the pictures asked for (HELLO's caps): jpeg, or the screen's own pens with the palette the Gateway holds */
	int pens, pens_n, pal_state, nopens, maxw, maxh;
	char palcrc[9];
	unsigned long palsum;		/* a sum of the pens the Gateway was last sent: the screen's pens may change under a connection */
	long total;
	/* the lines in and out */
	char rx[RXN];
	int rxn, skipping;
	char tx[TXN];
	int txn;
	unsigned long nskipped, nlines;
	/* a photo block coming in */
	struct {
		int on, skip, big, w, h, icon;
		char ver[ECN_NAME];		/* an icon block: the picture's version */
		long need, have, len;
		unsigned char *buf;
		char chat[ECN_ID], msg[ECN_ID];
	} blk;
	unsigned char *pbuf;
	int pfree;
	/* a chat's small picture asked for (get_icon, docs/PROPOSAL-GATEWAY-ICONS.md): one at a time */
	struct {
		int st;			/* W_FREE, W_WANT (to send), W_SENT (asked), W_FAIL (to say) */
		char chat[ECN_ID], why[64];
	} ic;
	/* a message or picture going out */
	struct {
		int on;
		char tag[TAGN];
		unsigned long t0;
	} snd;
	struct {
		int on;
		char path[200];
		long size, pos;
	} put;
	unsigned long seq;
	char open_chat[ECN_ID];
	WISH w[PW_N];
	QE q[QN];
	int qhead, qn;
	QE out;
};

static void dlog(ECN *n, const char *fmt, ...)
{
	char b[100];
	va_list ap;
	int k = snprintf(b, sizeof b, "%s: ", n->pf->name);
	va_start(ap, fmt);
	vsnprintf(b + k, sizeof b - (size_t)k, fmt, ap);
	va_end(ap);
	if (n->h->log)
		n->h->log(b);
}

static int after(unsigned long now, unsigned long t)
{
	return (long)(now - t) >= 0;
}

/* ---- the events waiting ---- */

static QE *qpush(ECN *n)
{
	QE *e;
	if (n->qn >= QN)
		return 0;
	e = &n->q[(n->qhead + n->qn++) % QN];
	memset(&e->ev, 0, sizeof e->ev);
	e->text[0] = e->what[0] = 0;
	return e;
}

static void say(ECN *n, int type, const char *text, int code)
{
	QE *e = qpush(n);
	if (!e)
		return;
	e->ev.type = type;
	e->ev.code = code;
	gw_copy(e->ev.text, (int)sizeof e->ev.text, text);
}

/* an event with the network's title in its words (the Gateway's networks differ only by this) */
static void sayf(ECN *n, int type, int code, const char *fmt, const char *title)
{
	char b[160];
	snprintf(b, sizeof b, fmt, title, title);	/* (one or two %s) */
	say(n, type, b, code);
}

static void status(ECN *n, int which, const char *text)
{
	if (which && n->said == which)
		return;
	n->said = which;
	say(n, ECN_EV_STATUS, text, 0);
}

static void ask(ECN *n, int what, const char *hint)
{
	QE *e = qpush(n);
	if (!e)
		return;
	e->ev.type = ECN_EV_SIGNIN;
	e->ev.ask = what;
	gw_copy(e->ev.hint, (int)sizeof e->ev.hint, hint);
}

/* ---- the output ---- */

/* a line made of the fields (const char *, ended by 0), escaped, with its LF, at the end of the output: 0, or -1 when it
   does not fit (nothing is added then) */
static int tx_line(ECN *n, const char *verb, ...)
{
	va_list ap;
	int start = n->txn, k;
	const char *f = verb;
	int first = 1;
	va_start(ap, verb);
	while (f) {
		if (!first) {
			if (n->txn + 1 >= TXN)
				goto fail;
			n->tx[n->txn++] = '\t';
		}
		if (TXN - n->txn < 4)
			goto fail;
		k = gw_esc(n->tx + n->txn, TXN - n->txn - 2, f);
		if (k < 0)
			goto fail;
		n->txn += k;
		first = 0;
		f = va_arg(ap, const char *);
	}
	va_end(ap);
	if (n->txn - start + 1 > GW_LINE)
		goto fail2;
	n->tx[n->txn++] = '\n';
	n->last_tx = n->h->ms();
	return 0;
fail:
	va_end(ap);
fail2:
	n->txn = start;
	return -1;
}

static int ok_id(const char *s)
{
	int k = 0;
	if (!s[0])
		return 0;
	for (; *s; s++, k++)
		if (!((*s >= '0' && *s <= '9') || (*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || *s == '_' ||
		      *s == '.' || *s == '-'))
			return 0;
	return k <= 40;
}

static int digits(const char *s)
{
	int k = 0;
	if (!s[0])
		return 0;
	for (; *s; s++, k++)
		if (*s < '0' || *s > '9')
			return 0;
	return k <= 20;
}

/* ---- the connection ---- */

static void free_blk(ECN *n)
{
	free(n->blk.buf);
	n->blk.buf = 0;
	n->blk.on = n->blk.skip = 0;
}

static void drop(ECN *n, const char *why, int hold)
{
	unsigned long now = n->h->ms();
	int i;
	if (n->fd >= 0 && n->h->close)
		n->h->close(n->fd);
	n->fd = -1;
	n->rxn = n->txn = n->skipping = 0;
	free_blk(n);
	if (n->snd.on) {
		n->snd.on = 0;
		say(n, ECN_EV_ERROR, "The link to the Gateway was lost: the last message may not have been sent.", 0);
	}
	n->put.on = 0;
	if (n->ic.st == W_SENT || n->ic.st == W_WANT) {
		n->ic.st = W_FAIL;
		gw_copy(n->ic.why, (int)sizeof n->ic.why, "The link to the Gateway was lost");
	}
	for (i = 0; i < PW_N; i++)
		if (n->w[i].st == W_SENT || n->w[i].st == W_WANT) {
			n->w[i].st = W_FAIL;
			gw_copy(n->w[i].why, (int)sizeof n->w[i].why, "The link to the Gateway was lost");
		}
	if (n->state == S_LIVE) {
		n->want_list = n->listed_once;
		n->refill = n->open_chat[0] != 0;
	}
	n->have_pause = 0;
	n->pal_state = PAL_NONE;
	n->link = L_UNKNOWN;
	if (hold) {
		unsigned long d = hold > 1 ? (unsigned long)hold : n->backoff ? n->backoff : n->backoff0;
		dlog(n, "link lost (%s), again in %lu ms", why, d);
		n->state = S_WAIT;
		n->retry_at = now + d;
		n->backoff = d * 2 > 30000UL ? 30000UL : d * 2;
		status(n, SAY_OFFLINE, "Offline: the Gateway is not answering, trying again");
	}
}

static void rand_hex(ECN *n, char *out)
{
	/* not a secret of any strength: the Gateway's own nonce is what a replay would need */
	GW_SHA s;
	unsigned char d[32];
	unsigned long v[4];
	v[0] = n->h->ms();
	v[1] = (unsigned long)n->h->now();
	v[2] = ++n->rnd;
	v[3] = (unsigned long)(size_t)n;
	gw_sha_begin(&s);
	gw_sha_update(&s, v, sizeof v);
	gw_sha_update(&s, n->secret, 16);
	gw_sha_end(&s, d);
	gw_hex(d, 16, out);
}

/* one setting of the host's, "" when it has none */
static const char *setting(ECN *n, const char *name)
{
	const char *v = n->h->setting ? n->h->setting(name) : 0;
	return v ? v : "";
}

static int in_list(const char *v, const char *list)	/* v is one of the words of list (space between) */
{
	size_t k = strlen(v);
	const char *p = list;
	if (!k)
		return 0;
	while ((p = strstr(p, v)) != 0) {
		if ((p == list || p[-1] == ' ') && (p[k] == ' ' || p[k] == 0))
			return 1;
		p += k;
	}
	return 0;
}

/* HELLO's caps (GATEWAY-PROTOCOL 3.3) from the program's settings for this network: machine (st ste tt falcon ct60 other),
   picture (pens or jpeg), colors (the pens' count), maxpic (WxH), lang. Pictures as pens only when the host can give
   the screen's pens (net.h's palette) and they are 2, 4, 16 or 256, and the colors setting, where there is one, says
   so too; else jpeg, and the log says why */
static void make_caps(ECN *n, char *out, int cap)
{
	const char *m = setting(n, "machine"), *pic = setting(n, "picture"), *col = setting(n, "colors"), *lang = setting(n, "lang");
	char c[16], l[12];
	n->pens = 0;
	n->nopens = 0;
	if (!strcmp(pic, "pens")) {
		int k = n->h->palette ? n->h->palette((unsigned char *)n->tx + TXN - 768, 256) : 0;
		if (k != 2 && k != 4 && k != 16 && k != 256)
			dlog(n, "pictures: no palette from the host, asking for jpeg");
		else if (col[0] && gw_num(col) != k)
			dlog(n, "pictures: the colors setting is not the screen's, asking for jpeg");
		else
			n->pens = 1, n->pens_n = k;
	}
	n->pal_state = PAL_NONE;
	c[0] = 0;
	if (n->pens)
		snprintf(c, sizeof c, "colors=%d;", n->pens_n);
	l[0] = 0;
	if (lang[0] >= 'a' && lang[0] <= 'z' && lang[1] >= 'a' && lang[1] <= 'z' && !lang[2])
		snprintf(l, sizeof l, "lang=%s;", lang);
	snprintf(out, (size_t)cap, "machine=%s;picture=%s;%smaxpic=%dx%d;%scharset=utf8;asks=qr",
		 in_list(m, "st ste tt falcon ct60 other") ? m : "other", n->pens ? "pens" : "jpeg", c, n->maxw, n->maxh, l);
}

static void connect_now(ECN *n)
{
	unsigned long now = n->h->ms();
	n->fd = n->h->open(n->addr, n->port);
	if (n->fd < 0) {
		if (!n->first_fail_said) {
			n->first_fail_said = 1;
			say(n, ECN_EV_ERROR, "The Gateway does not answer. Is it running, and is its address right?", ECN_ERR_NOANSWER);
		}
		drop(n, "no connection", 1);
		return;
	}
	n->rxn = n->txn = n->skipping = 0;
	n->last_rx = n->last_tx = now;
	rand_hex(n, n->cnonce);
	{
		const char *v = n->h->setting ? n->h->setting("version") : 0;
		char caps[128];
		make_caps(n, caps, (int)sizeof caps);
		if (tx_line(n, "HELLO", "1", n->pf->name, v && v[0] ? v : "0", n->cnonce, caps, (const char *)0)) {
			drop(n, "hello", 1);
			return;
		}
	}
	n->state = S_HELLO;
	n->t_deadline = now + 10000UL;
	status(n, SAY_CONNECTING, "Connecting...");
}

static void ask_secret(ECN *n, const char *hint)
{
	memset(n->secret, 0, sizeof n->secret);
	n->state = S_NEEDSECRET;
	ask(n, ECN_ASK_TOKEN, hint);
}

/* ---- what the Gateway says ---- */

static int has(int nf, int need)
{
	return nf >= need;
}

static int wish_find(ECN *n, const char *chat, const char *msg, int st)
{
	int i;
	for (i = 0; i < PW_N; i++)
		if (n->w[i].st == st && !strcmp(n->w[i].chat, chat) && !strcmp(n->w[i].msg, msg))
			return i;
	return -1;
}

static void photo_failed(ECN *n, const char *chat, const char *msg, int big, const char *why)
{
	QE *e = qpush(n);
	if (!e)
		return;
	e->ev.type = ECN_EV_PHOTO;
	e->ev.code = big;
	gw_copy(e->ev.msg.chat, ECN_ID, chat);
	gw_copy(e->ev.msg.id, ECN_ID, msg);
	gw_copy(e->ev.text, (int)sizeof e->ev.text, why[0] ? why : "The picture is not available");
}

static void on_message(ECN *n, char **f, int nf)
{
	QE *e;
	ECN_MSG *m;
	const char *fl, *kind;
	if (!has(nf, 10))
		return;
	e = qpush(n);
	if (!e)
		return;
	m = &e->ev.msg;
	e->ev.type = ECN_EV_MESSAGE;
	gw_copy(m->chat, ECN_ID, f[1]);
	gw_copy(m->id, ECN_ID, f[2]);
	m->time = (int64_t)gw_num(f[3]);
	for (fl = f[4]; *fl; fl++)
		m->flags |= *fl == 'o' ? ECN_MSG_OUT : *fl == 'r' ? ECN_MSG_READ : *fl == 'e' ? ECN_MSG_EDITED :
			    *fl == 's' ? ECN_MSG_SERVICE : 0;
	if (!gw_none(f[5]))
		gw_copy(m->sender, ECN_NAME, f[5]);
	if (!gw_none(f[6]))
		gw_copy(m->reply_to, ECN_ID, f[6]);
	kind = f[7];
	m->kind = *kind == 'P' ? ECN_KIND_PHOTO : *kind == 'X' ? ECN_KIND_OTHER : ECN_KIND_TEXT;
	if (m->kind == ECN_KIND_PHOTO)
		gw_wxh(f[8], &m->photo_w, &m->photo_h);
	else if (m->kind == ECN_KIND_OTHER)
		gw_copy(e->what, (int)sizeof e->what, gw_none(f[8]) ? "Attachment" : f[8]);
	if (has(nf, 11))
		gw_copy(e->text, TEXTN, f[10]);
	/* the answer to what this machine sent: the next one may go */
	if (n->snd.on && !gw_none(f[9]) && !strcmp(f[9], n->snd.tag))
		n->snd.on = 0;
}

static void on_row(ECN *n, char **f, int nf)
{
	QE *e;
	ECN_CHAT *c;
	const char *fl;
	if (!has(nf, 8))
		return;
	e = qpush(n);
	if (!e)
		return;
	c = &e->ev.chat;
	e->ev.type = ECN_EV_CHAT;
	gw_copy(c->id, ECN_ID, f[1]);
	if (f[2][0] == 'G')
		c->flags |= ECN_CHAT_GROUP;
	for (fl = f[3]; *fl; fl++)
		c->flags |= *fl == 'P' ? ECN_CHAT_PINNED : *fl == 'M' ? ECN_CHAT_MUTED : *fl == 'R' ? ECN_CHAT_READONLY : 0;
	c->time = (int64_t)gw_num(f[4]);
	c->unread = (int)gw_num(f[5]);
	gw_copy(c->title, ECN_NAME, f[6]);
	gw_copy(c->preview, ECN_NAME, f[7]);
	if (has(nf, 9) && !gw_none(f[8]) && n->max_icon > 0)
		gw_copy(c->icon, (int)sizeof c->icon, f[8]);	/* the picture's version token (a later field: an old Gateway has none) */
}

/* N <chat> <version> <WxH> <why> <bytes>, then the bytes: the answer to ICON */
static void on_icon_header(ECN *n, char **f, int nf)
{
	long bytes;
	if (!has(nf, 6))
		return;
	bytes = gw_num(f[5]);
	if (n->ic.st == W_SENT && !strcmp(n->ic.chat, f[1]))
		n->ic.st = W_FREE;
	if (bytes <= 0 || bytes > n->max_icon) {
		QE *e = qpush(n);
		if (e) {
			e->ev.type = ECN_EV_ICON;
			e->ev.code = ECN_ICON_CHAT;
			gw_copy(e->ev.msg.chat, ECN_ID, f[1]);
			gw_copy(e->ev.text, (int)sizeof e->ev.text, bytes > 0 ? "The picture is too big" : gw_none(f[4]) ? "No picture" : f[4]);
		}
		if (bytes <= 0)
			return;
	}
	n->blk.skip = bytes > n->max_icon;
	if (!n->blk.skip) {
		n->blk.buf = (unsigned char *)malloc((size_t)bytes);
		if (!n->blk.buf)
			n->blk.skip = 1;
	}
	n->blk.on = 1;
	n->blk.icon = 1;
	n->blk.need = bytes + 1;
	n->blk.have = 0;
	n->blk.len = bytes;
	n->blk.big = 0;
	gw_copy(n->blk.chat, ECN_ID, f[1]);
	gw_copy(n->blk.ver, (int)sizeof n->blk.ver, gw_none(f[2]) ? "" : f[2]);
}

static void on_photo_header(ECN *n, char **f, int nf)
{
	long bytes;
	int w = 0, h = 0, k, big = 0;
	if (!has(nf, 6))
		return;
	gw_wxh(f[3], &w, &h);
	bytes = gw_num(f[5]);
	k = wish_find(n, f[1], f[2], W_SENT);
	if (k >= 0) {
		big = n->w[k].big;
		n->w[k].st = W_FREE;
	}
	if (bytes <= 0) {
		if (n->pens && !gw_none(f[4]) && strstr(f[4], "for this screen are not available")) {
			/* a Gateway without aerapens: EChat's own words to the user, the Gateway's only in the log, and no
			   more asking on this connection */
			dlog(n, "pictures refused by the Gateway: %.50s", f[4]);
			n->nopens = 1;
			photo_failed(n, f[1], f[2], big, PENS_WHY);
			return;
		}
		photo_failed(n, f[1], f[2], big, gw_none(f[4]) ? "" : f[4]);
		return;
	}
	n->blk.skip = 0;
	n->blk.icon = 0;
	if (bytes > n->max_photo || bytes > PHOTO_MAX) {
		n->blk.skip = 1;
		photo_failed(n, f[1], f[2], big, "The picture is too big for this machine");
	} else {
		n->blk.buf = malloc((size_t)bytes);
		if (!n->blk.buf) {
			n->blk.skip = 1;
			photo_failed(n, f[1], f[2], big, "Not enough memory for the picture");
		}
	}
	n->blk.on = 1;
	n->blk.need = bytes + 1;	/* and the LF after it */
	n->blk.have = 0;
	n->blk.len = bytes;
	n->blk.big = big;
	n->blk.w = w, n->blk.h = h;
	gw_copy(n->blk.chat, ECN_ID, f[1]);
	gw_copy(n->blk.msg, ECN_ID, f[2]);
}

static void block_done(ECN *n)
{
	if (n->blk.buf && n->blk.icon) {
		QE *e = qpush(n);
		if (e) {
			e->ev.type = ECN_EV_ICON;
			e->ev.code = ECN_ICON_CHAT;
			gw_copy(e->ev.msg.chat, ECN_ID, n->blk.chat);
			gw_copy(e->ev.hint, (int)sizeof e->ev.hint, n->blk.ver);
			e->ev.data = n->blk.buf;
			e->ev.len = n->blk.len;
			n->blk.buf = 0;
		}
	} else if (n->blk.buf) {
		QE *e = qpush(n);
		if (e) {
			e->ev.type = ECN_EV_PHOTO;
			e->ev.code = n->blk.big ? ECN_PHOTO_BIG : 0;
			/* pens: what came is the EWPN file (the Gateway of an older make may send a JPEG still) */
			if (n->pens && n->blk.len >= 20 && !memcmp(n->blk.buf, "EWPN", 4))
				e->ev.code |= ECN_PHOTO_PENS;
			gw_copy(e->ev.msg.chat, ECN_ID, n->blk.chat);
			gw_copy(e->ev.msg.id, ECN_ID, n->blk.msg);
			e->ev.msg.photo_w = n->blk.w;
			e->ev.msg.photo_h = n->blk.h;
			e->ev.msg.kind = ECN_KIND_PHOTO;
			e->ev.data = n->blk.buf;
			e->ev.len = n->blk.len;
			n->blk.buf = 0;
		}
	}
	free_blk(n);
}

/* bytes of a block taken from p (n of them): how many were used */
static long block_feed(ECN *n, const unsigned char *p, long cnt)
{
	long take = n->blk.need - n->blk.have;
	if (take > cnt)
		take = cnt;
	if (n->blk.buf && n->blk.have < n->blk.len) {
		long k = n->blk.len - n->blk.have;
		if (k > take)
			k = take;
		memcpy(n->blk.buf + n->blk.have, p, (size_t)k);
	}
	n->blk.have += take;
	if (n->blk.have >= n->blk.need)
		block_done(n);
	return take;
}

static void on_auth_x(ECN *n, long code, const char *text)
{
	if (code == 401) {
		drop(n, "refused", 0);
		ask_secret(n, "The Gateway does not accept that secret");
	} else if (code == 423) {
		say(n, ECN_EV_ERROR, text[0] ? text : "The Gateway has locked this address out for a while.", ECN_ERR_LOCKED);
		drop(n, "locked", 60000);
	} else {
		say(n, ECN_EV_ERROR, text, (int)code);
		drop(n, "auth", 1);
	}
}

static void on_x(ECN *n, char **f, int nf)
{
	long code;
	const char *ctx, *text;
	if (!has(nf, 3))
		return;
	code = gw_num(f[1]);
	ctx = f[2];
	text = has(nf, 4) ? f[3] : "";
	if (!strcmp(ctx, "AUTH")) {
		on_auth_x(n, code, text);
	} else if (!strcmp(ctx, "HELLO") && code == 426) {
		sayf(n, ECN_EV_ERROR, 426, "This Gateway speaks another version of the %s protocol. Update it or EChat.", n->pf->title);
		drop(n, "version", 0);
		n->state = S_FATAL;
	} else if (!strcmp(ctx, "HELLO") && code == 421) {
		sayf(n, ECN_EV_ERROR, 421, "This Gateway does not serve %s.", n->pf->title);
		drop(n, "network not served", 0);
		n->state = S_FATAL;
	} else if (!strncmp(ctx, "SEND:", 5) || !strncmp(ctx, "PUT:", 4)) {
		const char *tag = ctx[0] == 'S' ? ctx + 5 : ctx + 4;
		if (n->snd.on && !strcmp(tag, n->snd.tag)) {
			n->snd.on = 0;
			say(n, ECN_EV_ERROR, text[0] ? text : "The message was not sent.", (int)code);
		}
	} else if (!strcmp(ctx, "PAL") && code == 409) {
		/* not signed in (unlinked while running): no alert; the pens go again when an A line says READY */
		if (n->pal_state == PAL_SENT)
			n->pal_state = PAL_NONE;
		if (n->link == L_READY)
			n->link = L_UNKNOWN;
	} else if (!strcmp(ctx, "ICON")) {
		if (n->ic.st == W_SENT) {
			n->ic.st = W_FAIL;
			gw_copy(n->ic.why, (int)sizeof n->ic.why, "No picture");
		}
	} else if (!strcmp(ctx, "PIC")) {
		int i;
		for (i = 0; i < PW_N; i++)
			if (n->w[i].st == W_SENT) {
				n->w[i].st = W_FAIL;
				gw_copy(n->w[i].why, (int)sizeof n->w[i].why, text);
				break;
			}
	} else if (code != 405 && code != 429) {
		say(n, ECN_EV_ERROR, text[0] ? text : "The Gateway refused that.", (int)code);
	}
}

static void on_a(ECN *n, char **f, int nf)
{
	const char *s;
	if (!has(nf, 2))
		return;
	s = f[1];
	if (!strcmp(s, "READY")) {
		n->link = L_READY;
		{
			QE *e = qpush(n);
			if (e)
				e->ev.type = ECN_EV_SIGNIN, e->ev.ask = ECN_ASK_NONE;
		}
		if (n->want_list) {
			n->want_list = 0;
			tx_line(n, "LIST", "0", "50", (const char *)0);
			n->last_list = n->h->ms();
		}
		if (n->refill && n->open_chat[0]) {
			n->refill = 0;
			tx_line(n, "OPEN", n->open_chat, "0", "30", (const char *)0);
		}
	} else if (!strcmp(s, "UNLINKED")) {
		n->link = L_UNLINKED;
		if (!n->manual_link) {
			n->manual_link = 1;	/* once: after this the user asks */
			tx_line(n, "LINK", (const char *)0);
		}
	} else if (!strcmp(s, "QR") && has(nf, 4)) {
		QE *e;
		if (strncmp(f[3], n->pf->qr_prefix, strlen(n->pf->qr_prefix)) || strlen(f[3]) >= sizeof e->ev.text)
			return;
		e = qpush(n);
		if (!e)
			return;
		n->link = L_QR;
		e->ev.type = ECN_EV_SIGNIN;
		e->ev.ask = ECN_ASK_QR;
		e->ev.seconds = (int)gw_num(f[2]);
		gw_copy(e->ev.text, (int)sizeof e->ev.text, f[3]);
		gw_copy(e->ev.hint, (int)sizeof e->ev.hint, n->pf->qr_hint);
	} else if (!strcmp(s, "WAIT")) {
		if (has(nf, 3))
			status(n, SAY_NONE, f[2]);
	} else if (!strcmp(s, "OUT")) {
		const char *why = has(nf, 3) ? f[2] : "";
		n->link = L_UNLINKED;
		n->manual_link = 1;
		n->open_chat[0] = 0;
		if (!strcmp(why, "signout"))
			status(n, SAY_NONE, "Signed out");
		else
			sayf(n, ECN_EV_ERROR, !strcmp(why, "expired") ? ECN_ERR_EXPIRED : ECN_ERR_UNLINKED, !strcmp(why, "expired") ?
			     "Your phone was not online for 30 days, so %s removed this device. Link it again to use %s here." :
			     "This device was unlinked on your phone. Link it again to use %s here.", n->pf->title);
	} else if (!strcmp(s, "LINKFAIL")) {
		const char *why = has(nf, 3) ? f[2] : "";
		n->link = L_UNLINKED;
		n->manual_link = 1;
		if (!strcmp(why, "timeout"))
			say(n, ECN_EV_ERROR, "The code was not scanned in time.", ECN_ERR_LINK_TIMEOUT);
		else if (!strcmp(why, "refused"))
			say(n, ECN_EV_ERROR, "The phone refused to link.", ECN_ERR_LINK_REFUSED);
		else if (!strcmp(why, "limit"))
			say(n, ECN_EV_ERROR, "The phone has too many linked devices.", ECN_ERR_LINK_LIMIT);
		else
			sayf(n, ECN_EV_ERROR, ECN_ERR_LINK_FAILED, "%s could not start linking.", n->pf->title);
	}
}

/* K <crc>: the palette is held (pens); K need <chat> <id>: it is not, send it again and ask again (twice at most) */
static void on_k(ECN *n, char **f, int nf)
{
	if (!has(nf, 2) || !n->pens)
		return;
	if (!strcmp(f[1], "need")) {
		int i;
		n->pal_state = PAL_NONE;
		for (i = 0; has(nf, 4) && i < PW_N; i++)
			if (n->w[i].st == W_SENT && !strcmp(n->w[i].chat, f[2]) && !strcmp(n->w[i].msg, f[3])) {
				if (++n->w[i].tries > 2) {
					n->w[i].st = W_FAIL;
					gw_copy(n->w[i].why, (int)sizeof n->w[i].why, PENS_WHY);
					dlog(n, "pictures: the Gateway lost the palette again");
				} else
					n->w[i].st = W_WANT;
				break;
			}
	} else if (strlen(f[1]) == 8 && n->pal_state == PAL_SENT) {
		memcpy(n->palcrc, f[1], 9);
		n->pal_state = PAL_OK;
	}
}

static void on_ok(ECN *n, char **f, int nf)
{
	n->max_text = has(nf, 4) && gw_num(f[3]) > 0 && gw_num(f[3]) < 2000 ? gw_num(f[3]) : 2000;
	n->max_put = has(nf, 5) && gw_num(f[4]) > 0 && gw_num(f[4]) < PUT_MAX ? gw_num(f[4]) : PUT_MAX;
	n->max_photo = has(nf, 6) && gw_num(f[5]) > 0 && gw_num(f[5]) < PHOTO_MAX ? gw_num(f[5]) : PHOTO_MAX;
	/* OK 1.0 <line> <text> <put> <photo> <qr seconds> <icon> <extras>: the pictures' limit is the 7th number (0 or absent: none);
	   an earlier stand-in put the extras (net=...) 7th and the limit after them, so a number in the 8th place counts too */
	{
		long ic = 0;
		if (has(nf, 8) && f[7][0] >= '0' && f[7][0] <= '9')
			ic = gw_num(f[7]);
		else if (has(nf, 9) && f[8][0] >= '0' && f[8][0] <= '9')
			ic = gw_num(f[8]);
		n->max_icon = ic > 0 ? (ic < 24576L ? ic : 24576L) : 0;
	}
	n->state = S_LIVE;
	n->backoff = 0;
	n->first_fail_said = 0;
	n->ever_live = 1;
	n->last_rx = n->h->ms();
	dlog(n, "authenticated, limits %ld/%ld/%ld", n->max_text, n->max_put, n->max_photo);
	status(n, SAY_ONLINE, "Online");
}

static int ct_equal(const char *a, const char *b)
{
	int d = 0, i;
	if (strlen(a) != 64 || strlen(b) != 64)
		return 0;
	for (i = 0; i < 64; i++)
		d |= a[i] ^ b[i];
	return d == 0;
}

static void on_c(ECN *n, char **f, int nf)
{
	char want[65], mine[65];
	if (n->state != S_HELLO || !has(nf, 5) || strlen(f[3]) != 32) {
		drop(n, "handshake", 1);
		return;
	}
	gw_proof(n->secret, "gw1", n->pf->name, n->cnonce, f[3], want);
	if (!ct_equal(want, f[4])) {
		/* not the Gateway that knows our secret: say nothing more to it */
		dlog(n, "the Gateway's proof did not match");
		drop(n, "proof", 0);
		ask_secret(n, "The Gateway does not know that secret");
		return;
	}
	memcpy(n->gnonce, f[3], 33);
	gw_proof(n->secret, "at1", n->pf->name, n->gnonce, n->cnonce, mine);
	tx_line(n, "AUTH", mine, (const char *)0);
	n->state = S_AUTH;
	n->t_deadline = n->h->ms() + 10000UL;
	memset(mine, 0, sizeof mine);
	memset(want, 0, sizeof want);
}

static void on_line(ECN *n, char *line)
{
	char *f[GW_FIELDS];
	int nf = gw_split(line, f, GW_FIELDS), i;
	const char *v = f[0];
	n->nlines++;
	n->last_rx = n->h->ms();
	for (i = 1; i < nf; i++)
		gw_unesc(f[i]);
	if (n->state == S_HELLO) {
		if (!strcmp(v, "C"))
			on_c(n, f, nf);
		else if (!strcmp(v, "X"))
			on_x(n, f, nf);
		return;
	}
	if (n->state == S_AUTH) {
		if (!strcmp(v, "OK"))
			on_ok(n, f, nf);
		else if (!strcmp(v, "X"))
			on_x(n, f, nf);
		return;
	}
	if (v[1])
		return;			/* (a verb of more than a letter is a later version's) */
	switch (v[0]) {
	case 'M':
		on_message(n, f, nf);
		break;
	case 'I':
		on_row(n, f, nf);
		break;
	case 'L':
		if (has(nf, 2))
			n->total = gw_num(f[1]);
		break;
	case 'G':
		if (has(nf, 5)) {
			QE *e = qpush(n);
			if (e) {
				e->ev.type = ECN_EV_PAGE;
				gw_copy(e->ev.msg.chat, ECN_ID, f[1]);
				e->ev.ask = f[2][0] == 'O' ? ECN_PAGE_OLDER : f[2][0] == 'W' ? ECN_PAGE_NEWER : ECN_PAGE_NEWEST;
				e->ev.seconds = (int)gw_num(f[3]);
				e->ev.code = (int)gw_num(f[4]);
			}
		}
		break;
	case 'D':
	case 'R':
	case 'Q':
		if (has(nf, 2)) {
			QE *e = qpush(n);
			if (e) {
				e->ev.type = v[0] == 'D' ? ECN_EV_DELETED : v[0] == 'R' ? ECN_EV_READ : ECN_EV_GONE;
				gw_copy(e->ev.msg.chat, ECN_ID, f[1]);
				if (v[0] != 'Q' && has(nf, 3))
					gw_copy(e->ev.msg.id, ECN_ID, f[2]);
			}
		}
		break;
	case 'P':
		on_photo_header(n, f, nf);
		break;
	case 'K':
		on_k(n, f, nf);
		break;
	case 'N':
		on_icon_header(n, f, nf);
		break;
	case 'A':
		on_a(n, f, nf);
		break;
	case 'S':
		if (has(nf, 2))
			status(n, SAY_NONE, f[1]);
		break;
	case 'H':
		if (has(nf, 4)) {
			if (!strcmp(f[1], "offline") && gw_num(f[2]) > 0)
				status(n, SAY_NONE, f[3]);
			else if (!strcmp(f[1], "degraded"))
				{
				char b[80];
				snprintf(b, sizeof b, "Offline: %s is not reachable from the Gateway", n->pf->title);
				status(n, SAY_OFFLINE, b);
			}
			else
				status(n, SAY_ONLINE, "Online");
		}
		break;
	case 'Z':
		if (has(nf, 2)) {
			long s = gw_num(f[1]);
			if (s > 3600)
				s = 3600;
			n->have_pause = 1;
			n->pause_until = n->h->ms() + (unsigned long)s * 1000UL;
			{
				QE *e = qpush(n);
				if (e) {
					e->ev.type = ECN_EV_WAIT;
					e->ev.seconds = (int)s;
					gw_copy(e->ev.text, (int)sizeof e->ev.text, has(nf, 3) ? f[2] : "");
				}
			}
		}
		break;
	case 'X':
		on_x(n, f, nf);
		break;
	default:
		break;			/* 'p' and what is not known */
	}
}

/* ---- the slices ---- */

static int photo_queued(ECN *n)
{
	int i;
	for (i = 0; i < n->qn; i++)
		if (n->q[(n->qhead + i) % QN].ev.data)
			return 1;
	return 0;
}

/* the lines in rx, while the core has taken what the last ones made */
static void parse(ECN *n)
{
	while (n->fd >= 0 && n->qn < QN - 3 && !photo_queued(n)) {
		char *nl;
		int len;
		if (n->blk.on) {
			long used;
			if (!n->rxn)
				return;
			used = block_feed(n, (const unsigned char *)n->rx, n->rxn);
			memmove(n->rx, n->rx + used, (size_t)(n->rxn - used));
			n->rxn -= (int)used;
			continue;
		}
		if (n->skipping) {
			nl = memchr(n->rx, '\n', (size_t)n->rxn);
			if (!nl) {
				n->rxn = 0;
				return;
			}
			len = (int)(nl - n->rx) + 1;
			memmove(n->rx, n->rx + len, (size_t)(n->rxn - len));
			n->rxn -= len;
			n->skipping = 0;
			continue;
		}
		nl = memchr(n->rx, '\n', (size_t)(n->rxn < GW_LINE ? n->rxn : GW_LINE));
		if (!nl) {
			if (n->rxn >= GW_LINE) {	/* a line too long: dropped as far as its LF */
				n->nskipped++;
				n->skipping = 1;
				memmove(n->rx, n->rx + GW_LINE, (size_t)(n->rxn - GW_LINE));
				n->rxn -= GW_LINE;
				dlog(n, "a line over %d bytes skipped (%lu so far)", GW_LINE, n->nskipped);
			}
			return;
		}
		*nl = 0;
		len = (int)(nl - n->rx) + 1;
		on_line(n, n->rx);
		if (n->fd < 0)
			return;
		memmove(n->rx, n->rx + len, (size_t)(n->rxn - len));
		n->rxn -= len;
	}
}

static void pump_in(ECN *n, unsigned ms)
{
	unsigned long t0 = n->h->ms();
	int rounds = 0;
	for (;;) {
		long r;
		parse(n);
		if (n->fd < 0 || n->qn >= QN - 3 || photo_queued(n))
			return;
		if (n->rxn >= RXN)
			return;
		r = n->h->read(n->fd, n->rx + n->rxn, RXN - n->rxn);
		if (r < 0) {
			drop(n, "closed", 1);
			return;
		}
		if (r == 0)
			return;
		n->rxn += (int)r;
		n->last_rx = n->h->ms();
		if (++rounds > 40 || n->h->ms() - t0 >= ms)
			break;
	}
	parse(n);
}

static void pump_out(ECN *n)
{
	int guard = 0;
	/* a picture's bytes from its file, into the room there is */
	while (n->put.on && n->txn + CHUNK + 2 <= TXN && guard++ < 4) {
		long k = n->put.size - n->put.pos, r;
		if (k > CHUNK)
			k = CHUNK;
		r = n->h->file_read ? n->h->file_read(n->put.path, n->put.pos, n->tx + n->txn, k) : -1;
		if (r <= 0) {
			say(n, ECN_EV_ERROR, "The picture could not be read.", 0);
			n->snd.on = 0;
			drop(n, "file", 1);	/* the Gateway has a half block: it is dropped with the link */
			return;
		}
		n->txn += (int)r;
		n->put.pos += r;
		if (n->put.pos >= n->put.size) {
			n->tx[n->txn++] = '\n';
			n->put.on = 0;
			n->snd.t0 = n->h->ms();	/* the Gateway answers after the whole picture: time it from here */
		}
	}
	while (n->txn > 0) {
		long w = n->h->write(n->fd, n->tx, n->txn);
		if (w < 0) {
			drop(n, "write", 1);
			return;
		}
		if (w == 0)
			break;
		memmove(n->tx, n->tx + w, (size_t)(n->txn - w));
		n->txn -= (int)w;
	}
}

/* a sum of the colors (rotate and xor: no multiply on a 68000) */
static unsigned long pal_sum(const unsigned char *p, int len)
{
	unsigned long s = 0x811c9dc5UL;
	while (len-- > 0)
		s = ((s << 5) | (s >> 27)) ^ *p++;
	return s;
}

/* a picture is waiting for the palette's answer or for its turn */
static int pic_wanted(const ECN *n)
{
	int i;
	for (i = 0; i < PW_N; i++)
		if (n->w[i].st == W_WANT)
			return 1;
	return 0;
}

/* picture=pens: the screen's pens to the Gateway (PAL <n> <hex>): once the link is ready, after K need, and when a picture is asked for
   and the host's pens are not the ones last sent (a palette the user set; protocol 8.3). The host gives them, the line is
   written straight into the output (the colors are read into its far end, which is free: nothing else waits there).
   A change in their number (a new resolution) is a new HELLO */
static void pal_run(ECN *n)
{
	int k, i;
	char *o;
	unsigned long sum;
	if (n->pal_state == PAL_SENT || n->txn != 0 || n->put.on)
		return;
	if (n->pal_state == PAL_OK && !pic_wanted(n))
		return;
	k = n->h->palette ? n->h->palette((unsigned char *)n->tx + TXN - 768, 256) : 0;
	if (k != n->pens_n) {		/* the screen changed (a new resolution): a new HELLO says so */
		dlog(n, "pictures: the screen's pens changed, connecting again");
		drop(n, "palette", 1);
		n->retry_at = n->h->ms();
		n->backoff = 0;
		return;
	}
	sum = pal_sum((const unsigned char *)(n->tx + TXN - 768), 3 * k);
	if (n->pal_state == PAL_OK) {
		if (sum == n->palsum)
			return;
		dlog(n, "pictures: the screen's colors changed, sending the pens again");
	}
	n->palsum = sum;
	o = n->tx;
	memcpy(o, "PAL\t", 4);
	o += 4;
	i = snprintf(o, 8, "%d", k);
	o += i;
	*o++ = '\t';
	gw_hex((const unsigned char *)(n->tx + TXN - 768), 3 * k, o);
	n->txn = (int)(o - n->tx) + 6 * k;
	n->tx[n->txn++] = '\n';
	n->last_tx = n->h->ms();
	n->pal_state = PAL_SENT;
}

static void pic_run(ECN *n)
{
	int i, out = 0;
	if (n->ic.st == W_WANT && n->max_icon > 0 && !tx_line(n, "ICON", n->ic.chat, "64x64", "24576", (const char *)0))
		n->ic.st = W_SENT;
	for (i = 0; i < PW_N; i++)
		out += n->w[i].st == W_SENT;
	for (i = 0; i < PW_N && out < PIC_OUT; i++) {
		char lim[24], wh[16], opts[24];
		long cap;
		int w, h;
		if (n->w[i].st != W_WANT)
			continue;
		if (n->pens) {
			long bits = n->pens_n == 2 ? 1 : n->pens_n == 4 ? 2 : n->pens_n == 16 ? 4 : 8;
			if (n->nopens) {
				n->w[i].st = W_FAIL;
				gw_copy(n->w[i].why, (int)sizeof n->w[i].why, PENS_WHY);
				continue;
			}
			if (n->pal_state != PAL_OK)
				return;		/* the Gateway answers K, then these go */
			w = n->w[i].big ? n->maxw : n->maxw < 240 ? n->maxw : 240;
			h = n->w[i].big ? n->maxh : n->maxh < 320 ? n->maxh : 320;
			cap = ((w * bits + 7) / 8) * h + 64;
			if (cap > n->max_photo || cap > PHOTO_MAX)
				cap = n->max_photo < PHOTO_MAX ? n->max_photo : PHOTO_MAX;
			snprintf(opts, sizeof opts, "pens=%d;pal=%s", n->pens_n, n->palcrc);
		} else {
			w = n->w[i].big ? n->maxw : n->maxw < 320 ? n->maxw : 320;
			h = n->w[i].big ? n->maxh : n->maxh < 240 ? n->maxh : 240;
			cap = n->w[i].big ? (n->max_photo < PHOTO_MAX ? n->max_photo : PHOTO_MAX) :
			      (n->max_photo < SMALL_MAX ? n->max_photo : SMALL_MAX);
			opts[0] = 0;
		}
		snprintf(lim, sizeof lim, "%ld", cap);
		snprintf(wh, sizeof wh, "%dx%d", w, h);
		if (n->pens ? tx_line(n, "PIC", n->w[i].chat, n->w[i].msg, n->w[i].big ? "1" : "0", wh, lim, opts, (const char *)0) :
			      tx_line(n, "PIC", n->w[i].chat, n->w[i].msg, n->w[i].big ? "1" : "0", wh, lim, (const char *)0))
			return;
		n->w[i].st = W_SENT;
		out++;
	}
}

static void timers(ECN *n, unsigned long now)
{
	if ((n->state == S_HELLO || n->state == S_AUTH) && after(now, n->t_deadline)) {
		drop(n, "no answer to the handshake", 1);
		return;
	}
	if (n->state != S_LIVE)
		return;
	if (after(now, n->last_rx + n->dead_ms)) {
		drop(n, "silent", 1);
		return;
	}
	if (after(now, n->last_tx + n->ping_ms) && n->txn == 0 && !n->put.on)
		tx_line(n, "PING", (const char *)0);
	if (n->snd.on && after(now, n->snd.t0 + n->send_ms) && !n->put.on) {
		n->snd.on = 0;
		say(n, ECN_EV_ERROR, "The Gateway did not confirm the message. It may or may not have been sent.", 504);
	}
	if (n->have_pause && after(now, n->pause_until))
		n->have_pause = 0;
}

void gw_step(ECN *n, unsigned ms)
{
	unsigned long now = n->h->ms();
	switch (n->state) {
	case S_WAIT:
		if (after(now, n->retry_at))
			connect_now(n);
		break;
	case S_HELLO:
	case S_AUTH:
	case S_LIVE:
		pump_in(n, ms);
		if (n->fd >= 0 && n->state == S_LIVE && n->pens && n->link == L_READY && !n->have_pause)
			pal_run(n);		/* not before the account is linked: the Gateway answers a PAL then with X 409 */
		if (n->fd >= 0 && n->state == S_LIVE && !n->have_pause)
			pic_run(n);
		if (n->fd >= 0)
			pump_out(n);
		if (n->fd >= 0)
			timers(n, now);
		break;
	default:
		break;
	}
}

int gw_poll(ECN *n, ECN_EVENT *ev)
{
	int i;
	if (n->pfree) {			/* the photo given last time is the core's no more */
		free(n->pbuf);
		n->pbuf = 0;
		n->pfree = 0;
	}
	if (n->qn) {
		n->out = n->q[n->qhead];
		n->qhead = (n->qhead + 1) % QN;
		n->qn--;
		if (n->out.ev.type == ECN_EV_MESSAGE) {
			n->out.ev.msg.text = n->out.text;
			n->out.ev.msg.what = n->out.what;
		}
		if ((n->out.ev.type == ECN_EV_PHOTO || n->out.ev.type == ECN_EV_ICON) && n->out.ev.data) {
			n->pbuf = (unsigned char *)n->out.ev.data;
			n->pfree = 1;
		}
		*ev = n->out.ev;
		return 1;
	}
	if (n->ic.st == W_FAIL) {
		memset(ev, 0, sizeof *ev);
		ev->type = ECN_EV_ICON;
		ev->code = ECN_ICON_CHAT;
		gw_copy(ev->msg.chat, ECN_ID, n->ic.chat);
		gw_copy(ev->text, (int)sizeof ev->text, n->ic.why[0] ? n->ic.why : "No picture");
		n->ic.st = W_FREE;
		return 1;
	}
	for (i = 0; i < PW_N; i++)
		if (n->w[i].st == W_FAIL) {
			memset(ev, 0, sizeof *ev);
			ev->type = ECN_EV_PHOTO;
			ev->code = n->w[i].big;
			gw_copy(ev->msg.chat, ECN_ID, n->w[i].chat);
			gw_copy(ev->msg.id, ECN_ID, n->w[i].msg);
			gw_copy(ev->text, (int)sizeof ev->text, n->w[i].why[0] ? n->w[i].why : "The picture is not available");
			n->w[i].st = W_FREE;
			return 1;
		}
	return 0;
}

/* ---- the calls ---- */

ECN *gw_create(const ECN_HOST *host, const GW_PROFILE *pf)
{
	ECN *n = calloc(1, sizeof *n);
	const char *s;
	if (!n)
		return 0;
	n->h = host;
	n->pf = pf;
	n->fd = -1;
	n->rnd = host->ms();
	n->max_text = 2000, n->max_put = PUT_MAX, n->max_photo = PHOTO_MAX;
	n->maxw = 640, n->maxh = 400;
	{
		int w = 0, h = 0;
		if (host->setting && host->setting("maxpic") && gw_wxh(host->setting("maxpic"), &w, &h) && w >= 32 && h >= 32 &&
		    w <= 4096 && h <= 4096)
			n->maxw = w, n->maxh = h;
	}
	n->ping_ms = 20000UL, n->dead_ms = 45000UL, n->backoff0 = 1000UL, n->send_ms = 30000UL;
	/* the rigs' (and nobody else's) shorter times */
	s = host->setting ? host->setting("ping_ms") : 0;
	if (s && gw_num(s) > 0)
		n->ping_ms = (unsigned long)gw_num(s);
	s = host->setting ? host->setting("dead_ms") : 0;
	if (s && gw_num(s) > 0)
		n->dead_ms = (unsigned long)gw_num(s);
	s = host->setting ? host->setting("backoff_ms") : 0;
	if (s && gw_num(s) > 0)
		n->backoff0 = (unsigned long)gw_num(s);
	s = host->setting ? host->setting("send_ms") : 0;
	if (s && gw_num(s) > 0)
		n->send_ms = (unsigned long)gw_num(s);
	return n;
}

void gw_destroy(ECN *n)
{
	int i;
	if (!n)
		return;
	if (n->fd >= 0 && n->h->close)
		n->h->close(n->fd);
	free_blk(n);
	free(n->pbuf);
	for (i = 0; i < n->qn; i++)
		free((void *)n->q[(n->qhead + i) % QN].ev.data);
	memset(n->secret, 0, sizeof n->secret);
	memset(n->cnonce, 0, sizeof n->cnonce);
	free(n);
}

static void go(ECN *n)
{
	n->state = S_WAIT;
	n->retry_at = n->h->ms();
}

static int load_kept(ECN *n, const char *name, char *dst, int cap)
{
	long len = 0;
	char *t = n->h->load ? n->h->load(name, &len) : 0;
	int ok = 0;
	if (t && len > 0 && len < cap) {
		memcpy(dst, t, (size_t)len);
		dst[len] = 0;
		ok = 1;
	}
	if (t) {
		memset(t, 0, (size_t)len > 0 ? (size_t)len : 0);
		free(t);
	}
	return ok;
}

int gw_start(ECN *n)
{
	const char *srv = n->h->setting ? n->h->setting("server") : 0;
	char kept[64];
	if (n->state == S_LIVE || n->state == S_WAIT || n->state == S_HELLO || n->state == S_AUTH) {
		/* started again after an unlink: the Gateway is asked for a link */
		if (n->state == S_LIVE && n->link != L_READY && n->link != L_QR)
			tx_line(n, "LINK", (const char *)0);
		return ECN_OK;
	}
	kept[0] = 0;
	if (srv && srv[0])
		gw_addr(srv, n->addr, (int)sizeof n->addr, &n->port, 8880);
	else if (load_kept(n, n->pf->server_file, kept, (int)sizeof kept))
		gw_addr(kept, n->addr, (int)sizeof n->addr, &n->port, 8880);
	if (!n->addr[0]) {
		n->state = S_NEEDADDR;
		ask(n, ECN_ASK_SERVER, "The Gateway's address, like 192.168.1.x");
		return ECN_OK;
	}
	if (!n->secret[0]) {
		char s[64];
		if (!(load_kept(n, n->pf->secret_file, s, (int)sizeof s) && gw_secret(s, n->secret))) {
			memset(s, 0, sizeof s);
			ask_secret(n, "The Gateway's pairing secret");
			return ECN_OK;
		}
		memset(s, 0, sizeof s);
	}
	status(n, SAY_CONNECTING, "Connecting...");
	go(n);
	return ECN_OK;
}

int gw_sign_in(ECN *n, int what, const char *text)
{
	if (what == ECN_ASK_TOKEN) {
		char s[17];
		/* in any other state than the question's own, a new secret asked for by the user (Settings > Signal):
		   kept, and the link made again with it; a bad one is asked for again, the link as it was */
		int own = n->state == S_NEEDSECRET;
		if (n->state == S_FATAL)
			return ECN_E_STATE;
		if (!gw_secret(text, s)) {
			if (own)
				ask_secret(n, "That is not a pairing secret: 16 letters and digits");
			else
				ask(n, ECN_ASK_TOKEN, "That is not a pairing secret: 16 letters and digits");
			return ECN_OK;
		}
		memcpy(n->secret, s, 17);
		n->h->save(n->pf->secret_file, s, 16);
		memset(s, 0, sizeof s);
		n->backoff = 0;
		if (own) {
			status(n, SAY_CONNECTING, "Connecting...");
			go(n);
		} else if (n->state == S_HELLO || n->state == S_AUTH || n->state == S_LIVE) {
			drop(n, "new secret", 1);	/* the old link was made with the old one */
			status(n, SAY_CONNECTING, "Connecting...");
		} else if (n->state == S_WAIT) {
			n->retry_at = n->h->ms();
		}
		return ECN_OK;
	}
	if (what == ECN_ASK_SERVER) {
		int k = (int)strlen(text), i;
		if (n->state != S_NEEDADDR)
			return ECN_E_STATE;
		while (k && text[k - 1] == ' ')
			k--;
		while (*text == ' ')
			text++, k--;
		for (i = 0; i < k; i++)
			if ((unsigned char)text[i] <= ' ' || (unsigned char)text[i] >= 127)
				break;
		if (k < 1 || k > 60 || i < k) {
			ask(n, ECN_ASK_SERVER, "That is not an address");
			return ECN_OK;
		}
		{
			char a[64];
			memcpy(a, text, (size_t)k);
			a[k] = 0;
			gw_addr(a, n->addr, (int)sizeof n->addr, &n->port, 8880);
			n->h->save(n->pf->server_file, a, k);
		}
		n->state = S_IDLE;
		return gw_start(n);
	}
	if (what == ECN_ASK_QR) {	/* "sign in": a link to a phone */
		if (n->state != S_LIVE || n->link == L_READY)
			return ECN_E_STATE;
		if (n->link == L_QR)
			return ECN_OK;
		if (tx_line(n, "LINK", (const char *)0))
			return ECN_E_NOTYET;
		return ECN_OK;
	}
	return ECN_E_NOTSUP;
}

int gw_sign_out(ECN *n)
{
	if (n->state == S_LIVE)
		tx_line(n, "SIGNOUT", (const char *)0);
	n->open_chat[0] = 0;
	n->listed_once = 0;
	return ECN_OK;
}

static int ready(ECN *n)
{
	if (n->state == S_LIVE && n->link == L_READY)
		return 1;
	return 0;
}

int gw_list(ECN *n, int offset, int count)
{
	char o[12], c[12];
	unsigned long now = n->h->ms();
	if (!ready(n))
		return n->state == S_IDLE || n->state == S_FATAL ? ECN_E_STATE : ECN_E_NOTYET;
	if (offset > 0 && n->listed_once && offset >= n->total)
		return ECN_E_END;
	if (n->listed_once && !after(now, n->last_list + 2000UL))
		return ECN_E_NOTYET;
	if (count < 1 || count > 50)
		count = 50;
	snprintf(o, sizeof o, "%d", offset < 0 ? 0 : offset);
	snprintf(c, sizeof c, "%d", count);
	if (tx_line(n, "LIST", o, c, (const char *)0))
		return ECN_E_NOTYET;
	n->listed_once = 1;
	n->last_list = now;
	return ECN_OK;
}

int gw_open(ECN *n, const char *chat, const char *before, int count)
{
	char c[12];
	if (!ready(n))
		return ECN_E_NOTYET;
	if (!ok_id(chat) || (before && before[0] && !digits(before)))
		return ECN_E_NOTSUP;
	if (count < 1 || count > 30)
		count = 30;
	snprintf(c, sizeof c, "%d", count);
	if (tx_line(n, "OPEN", chat, before && before[0] ? before : "0", c, (const char *)0))
		return ECN_E_NOTYET;
	gw_copy(n->open_chat, ECN_ID, chat);
	return ECN_OK;
}

int gw_open_newer(ECN *n, const char *chat, const char *after_id, int count)
{
	char c[12];
	if (!ready(n))
		return ECN_E_NOTYET;
	if (!ok_id(chat) || !digits(after_id))
		return ECN_E_NOTSUP;
	if (count < 1 || count > 30)
		count = 30;
	snprintf(c, sizeof c, "%d", count);
	return tx_line(n, "NEXT", chat, after_id, c, (const char *)0) ? ECN_E_NOTYET : ECN_OK;
}

int gw_mark_read(ECN *n, const char *chat, const char *upto)
{
	if (!ready(n))
		return ECN_E_NOTYET;
	if (!ok_id(chat) || !digits(upto))
		return ECN_E_NOTSUP;
	return tx_line(n, "READ", chat, upto, (const char *)0) ? ECN_E_NOTYET : ECN_OK;
}

static void new_tag(ECN *n)
{
	snprintf(n->snd.tag, TAGN, "s%lu", ++n->seq % 10000000UL);
}

int gw_send_text(ECN *n, const char *chat, const char *reply_to, const char *utf8)
{
	size_t len = strlen(utf8);
	char rep[24];
	if (!ready(n))
		return ECN_E_NOTYET;
	if (!ok_id(chat) || (reply_to && reply_to[0] && !digits(reply_to)))
		return ECN_E_NOTSUP;
	if (len == 0 || len > (size_t)n->max_text)
		return ECN_E_NOTSUP;
	if (n->snd.on || n->put.on || n->have_pause)
		return ECN_E_NOTYET;
	snprintf(rep, sizeof rep, "%s", reply_to && reply_to[0] ? reply_to : "0");
	new_tag(n);
	if (tx_line(n, "SEND", chat, rep, n->snd.tag, utf8, (const char *)0))
		return ECN_E_NOTYET;
	n->snd.on = 1;
	n->snd.t0 = n->h->ms();
	return ECN_OK;
}

int gw_get_photo(ECN *n, const char *chat, const char *msg, int big)
{
	int i, f = -1;
	if (!ok_id(chat) || !digits(msg))
		return ECN_E_NOTSUP;
	for (i = 0; i < PW_N; i++) {
		if (n->w[i].st == W_FREE && f < 0)
			f = i;
		if ((n->w[i].st == W_WANT || n->w[i].st == W_SENT) && !strcmp(n->w[i].chat, chat) && !strcmp(n->w[i].msg, msg) &&
		    n->w[i].big == (big != 0))
			return ECN_OK;
	}
	if (f < 0)
		return ECN_E_NOTYET;
	gw_copy(n->w[f].chat, ECN_ID, chat);
	gw_copy(n->w[f].msg, ECN_ID, msg);
	n->w[f].big = big != 0;
	n->w[f].tries = 0;
	n->w[f].st = W_WANT;
	n->w[f].why[0] = 0;
	return ECN_OK;
}

int gw_send_photo(ECN *n, const char *chat, const char *path, const char *caption)
{
	long size;
	char name[41], cap[1001], bytes[24], rep[2] = "0";
	const char *b = path, *p;
	int k = 0;
	if (!ready(n))
		return ECN_E_NOTYET;
	if (!n->h->file_size || !n->h->file_read || !ok_id(chat) || strlen(path) >= sizeof n->put.path)
		return ECN_E_NOTSUP;
	size = n->h->file_size(path);
	if (size <= 0 || size > n->max_put)
		return ECN_E_NOTSUP;
	if (n->snd.on || n->put.on || n->have_pause)
		return ECN_E_NOTYET;
	for (p = path; *p; p++)
		if (*p == '/' || *p == '\\' || *p == ':')
			b = p + 1;
	for (; *b && k < 40; b++)
		name[k++] = (*b >= '0' && *b <= '9') || (*b >= 'a' && *b <= 'z') || (*b >= 'A' && *b <= 'Z') || *b == '.' ||
			    *b == '-' || *b == '_' ? *b : '_';
	name[k] = 0;
	if (!k)
		strcpy(name, "photo.jpg");
	gw_copy(cap, (int)sizeof cap, caption ? caption : "");
	snprintf(bytes, sizeof bytes, "%ld", size);
	new_tag(n);
	if (tx_line(n, "PUT", chat, rep, n->snd.tag, name, cap, bytes, (const char *)0))
		return ECN_E_NOTYET;
	n->snd.on = 1;
	n->snd.t0 = n->h->ms();
	n->put.on = 1;
	n->put.pos = 0;
	n->put.size = size;
	strcpy(n->put.path, path);
	return ECN_OK;
}

void gw_stop(ECN *n)
{
	int i;
	if (n->put.on) {		/* half a block cannot be taken back: the link goes, and comes again */
		n->snd.on = 0;
		drop(n, "stopped", 1);
		n->retry_at = n->h->ms();
		n->backoff = 0;
		return;
	}
	for (i = 0; i < PW_N; i++)
		n->w[i].st = W_FREE;
	if (n->state == S_LIVE)
		tx_line(n, "STOP", (const char *)0);
}

/* a chat's small picture (ECN_ICON_CHAT): ICON to the Gateway, one at a time; ECN_EV_ICON follows */
int gw_get_icon(ECN *n, int what, const char *chat)
{
	if (what != ECN_ICON_CHAT || !ok_id(chat))
		return ECN_E_NOTSUP;
	if (!ready(n))
		return ECN_E_STATE;
	if (n->max_icon <= 0)
		return ECN_E_NOTSUP;
	if (n->ic.st != W_FREE)
		return !strcmp(n->ic.chat, chat) && n->ic.st != W_FAIL ? ECN_OK : ECN_E_NOTYET;
	gw_copy(n->ic.chat, ECN_ID, chat);
	n->ic.why[0] = 0;
	n->ic.st = W_WANT;
	return ECN_OK;
}

void *gw_take_data(ECN *n, const ECN_EVENT *ev)
{
	if (!ev || ev->type != ECN_EV_PHOTO || !ev->data || ev->data != n->pbuf)
		return 0;
	n->pfree = 0;
	{
		void *p = n->pbuf;
		n->pbuf = 0;
		return p;
	}
}

void gw_free_data(void *data)
{
	free(data);
}
