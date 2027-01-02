/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * tg_net.c - Telegram as one of EChat's networks (src/net/net.h): MTProto 2.0
 * on the Atari (mtp.c, tl.c), the Direct connection.
 *
 * Everything runs in slices from step(): the transport (tg_link.c) moves what
 * it can, the key exchange (mtp_key_step) does one piece, pq's factoring as
 * many steps as fit in the slice's time. The auth key is made once per data
 * center and kept (the host's save, encrypted: G 7.2), so later starts go
 * straight to the encrypted session.
 *
 * After the key: MTProto's service messages (containers, rpc_result,
 * bad_server_salt, bad_msg_notification, new_session_created, msgs_ack,
 * pong, future_salts), the acks we owe, and on the HTTP transport the long
 * poll (http_wait). The session is checked with get_future_salts and a ping
 * before "Online". Signing in (phase 1a, step 6) needs the api_id, which
 * comes from the host's settings; without it EChat says so.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../net.h"
#include "mtp.h"
#include "tl.h"
#include "tl_gen.h"
#include "mtp_crypto.h"
#include "tg_link.h"
#include "tg_chats.h"
#include "tg_srp.h"
#include "tg_thumb.h"
#include "inflate.h"

#define TL_MSG_CONTAINER 0x73f1f8dcUL
#define TL_RPC_RESULT 0xf35c6d01UL

enum { S_IDLE, S_CONNECT, S_KEY, S_ONLINE, S_FAILED };

#define QLEN 128		/* a chat list's rows at a time, and room besides */
#define REQS 8
#define ACKS 64
#define JOBS 4			/* big answers waiting to be read in slices */
#define HOMEFILE "TGHOME"		/* the account's data center, a byte */

/* a request sent and not answered: kept to send again (bad_server_salt,
   bad_msg_notification 16/17, a reconnect), resealed with the new salt,
   msg_id and seq_no */
typedef struct {
	uint64_t id;
	uint64_t cid;			/* the container it went in (with acknowledgments), else id */
	int kind;
	size_t n;
	unsigned char body[256];
	unsigned char *big;		/* a body of more than 256 bytes (a file's part): malloc'd, else NULL */
	uint64_t random_id;		/* R_SEND: the message's (SENT) */
} REQ;

static const unsigned char *req_body(const REQ *r)
{
	return r->big ? r->big : r->body;
}

static void req_free(REQ *r)
{
	free(r->big);
	r->big = 0;
}

/* a message sent and not yet confirmed: its text for the confirmation */
typedef struct {
	uint64_t random_id;
	char kind;
	uint64_t peer;
	uint32_t reply_to;
	char *text;
} SENT;
#define SENTS 8

/* a photo the chat has shown, kept so that get_photo can fetch it: its
   message, its file (TG_PHOTO's, the reference copied) */
typedef struct {
	char kind;
	uint64_t peer;
	uint32_t msg;
	uint64_t id, hash;
	unsigned char ref[TG_FREF];
	unsigned char reflen, dc;
	char type[2];
	int w[2], h[2];
	uint32_t bytes[2];
	char icon;			/* a profile photo (get_icon): peer's photo id in id, its location has no file reference */
} PHOTO;
#define PHOTOS 64
#define WANTS 8			/* photos asked for and waiting their turn */
#define PART (64 * 1024L)		/* upload.getFile's part (DESIGN 3.5) */
#define PHOTO_MAX (4 * 1024 * 1024L)	/* nothing bigger is taken */
#define HPAGES 8
#define ADS 4
enum { R_NONE, R_SALTS, R_PING, R_SENDCODE, R_SIGNIN, R_SIGNUP, R_QR, R_PASSWORD, R_CHECKPW, R_STATE, R_DIFF, R_DIALOGS, R_HISTORY, R_SEND, R_READ, R_FILE, R_EXPORT, R_IMPORT, R_SETCHAT, R_REFETCH, R_LOGOUT, R_UPLOAD, R_ADS, R_ADSEEN, R_CHATOP, R_RESOLVE, R_SEARCH, R_OTHER };
enum { RS_NONE, RS_NAME, RS_INVITE, RS_JOIN, RS_JOIN_CH };	/* RS_JOIN: importChatInvite asked, the invite checked again after */
enum { DL_HOME, DL_WAIT, DL_FILE };	/* where a photo's parts are asked for: home, the file connection (once up) */

/* a connection to one DC: the account's home, or the one photos kept at
   another DC come through (DESIGN 3.5) */
typedef struct {
	MTP m;
	TG_LINK l;
	MTP_KEYJOB job;
	int state, linked;
	/* HTTP, at home: the long poll's own link, so that a call goes at once
	   instead of waiting behind it (one request at a time on each link) */
	TG_LINK lp;
	int lp_linked, to_poll;
	TG_LINK *rx_l;			/* the link whose head packet m.rx is opening */
	unsigned char *rx_pkt;		/* that packet */
	int rx_ready;			/* opened and checked: rx_body handled the next turn */
	unsigned char *rx_body;
	size_t rx_blen;
	char server[48];
	unsigned long budget;		/* pq's steps in one slice, fitted to the slice's time */
	unsigned long t_key;
	REQ req[REQS];
	uint64_t ack[ACKS];
	int nack;
	int got_salts, got_pong;
	unsigned long t_start;		/* ms this connection's try began (the log) */
	int inited;			/* initConnection went with a call this session */
	int authed;			/* the file connection: the account's authorization imported */
	int seal_waited;		/* the sealing waited a turn (rx_spent): not two */
	unsigned long used;		/* the file connection: its last answer, for closing it when idle */
} CONN;

struct ECN {
	const ECN_HOST *h;
	CONN home, file;
	int kind;			/* the transport, both connections' */
	int rx_sliced;			/* this turn opened a slice of a big packet */
	int rx_spent;			/* this turn's reading took its time: what is to be sealed waits */
	int said_online;
	int resend_code;
	unsigned char qr_mig[256];	/* a QR token to import at the account's DC, once there */
	size_t qr_miglen;
	/* the account's update state (updates.State), kept, so that after a gap
	   updates.getDifference gives what came meanwhile */
	int32_t pts, qts, date, seq;
	int have_state, state_dirty;
	int state_due;			/* to be saved now, in a turn of its own (the host's save encrypts) */
	unsigned long state_saved;		/* moved to the number's DC: the code asked for again there */
	int qr_on;			/* signing in by a QR code: the token asked again when it ends */
	unsigned long qr_next;
	int signed_in;			/* the key is an account's (kept with it) */
	char phone[24], code_hash[80];
	/* two-step verification: the account's SRP parameters, then the job */
	TG_SRP *srp;
	int srp_on, srp_shown;
	unsigned long srp_budget;
	uint64_t srp_id;
	unsigned char srp_salt1[64], srp_salt2[64], srp_p[256], srp_b[256];
	size_t srp_l1, srp_l2, srp_blen;
	unsigned srp_g;
	int srp_have;
	TG_PEERS peers;
	ECN_EVENT q[QLEN];
	char *qtext[QLEN];		/* a message event's text, kept until its slot is used again */
	unsigned char *qthumb[QLEN];	/* and its photo's blurred thumbnail */
	int qhead, qn;
	int qlast;			/* the slot of the event poll() gave last (take_data) */
	SENT sent[SENTS];
	/* photos: those seen (a ring), those asked for, the one coming */
	PHOTO ph[PHOTOS];
	int ph_next;
	struct { char kind; uint64_t peer; uint32_t msg; int big; char icon; } want[WANTS];
	int nwant;
	PHOTO dl;
	int dl_on, dl_big, dl_conn;
	int dl_refetched;		/* the photo's message asked for again once (FILE_REFERENCE_EXPIRED) */
	int exporting;			/* auth.exportAuthorization asked for, for the file connection */
	int list_count;			/* the chat list's first page, asked again after a chat's setting changed */
	/* the chat list's pages: one asked at a time (list_on, since list_at;
	   list_more: the page after the last, of list_cnt rows), the next one's
	   offset (list_off: the last page's), the pages read since the start,
	   the dialogs they held, and the end reached */
	int list_on, list_more, list_cnt, list_again, list_pages, list_end;
	/* the pages of chats' messages on their way (tg_open, tg_open_newer):
	   the chat, which way, the count asked for; a request's random_id
	   names its slot (+1), the job reading its answer takes it (job_tag),
	   and ECN_EV_PAGE says when it has come whole */
	struct { char kind; uint64_t peer; int dir, cnt; } hp[HPAGES];
	int hp_next, job_tag;
	/* a channel's sponsored messages (terms 3.3): asked for once a
	   channel is opened, one call at a time (ad_on, for ad_chat); each
	   given out kept by its random_id (ad[], a ring), told once when seen */
	int ad_on, ad_next, ad_count;
	char ad_chat[ECN_ID];
	/* a chat left or its history deleted (tg_leave, tg_delete_chat): one at a time; op_what
	   OP_..., the chat, whether the history goes for the other side too */
	int op_what, op_revoke;
	char op_chat[ECN_ID];
	/* a link followed (tg_resolve, tg_join): one call at a time; rs_what RS_..., the message the
	   link names, the invite's token */
	int rs_what;
	uint32_t rs_msg;
	char rs_hash[64];
	/* the search asked last (tg_search): its serial, the request's tag; an older answer is dropped */
	uint64_t sr_serial;
	struct { int id, viewed; uint32_t rlen; unsigned char rid[64]; } ad[ADS];
	unsigned long list_at;
	long list_got;
	TG_PAGE list_off;
	unsigned long wait_until;	/* FLOOD_WAIT: no sign-in call before this (ms; 0 none) */
	/* a photo being sent: read from its file a part at a time, each part
	   saved (upload.saveFilePart), then messages.sendMedia */
	int up_on;
	char up_path[256], up_chat[ECN_ID];
	char *up_caption;
	long up_size;
	int up_part, up_parts;
	uint64_t up_id;
	int wait_ask;			/* the sign-in step asked again when the wait is over */
	/* a lost connection, tried again with backoff (1, 2, 4 ... 60 s; DESIGN 3.6) */
	unsigned long retry_at, backoff;
	int retrying;
	unsigned char *dl_buf;
	long dl_len, dl_max;
	/* big answers (the chat list, a chat's history) read in slices, in
	   the order they came (tg_chats.h's TG_JOB) */
	TG_JOB *job[JOBS];
	uint8_t *jz[JOBS];		/* a job's answer still packed (gzip_packed): unpacked first */
	size_t jzlen[JOBS];
	int njob;
	/* the first job's answer being unpacked, a piece at a time */
	INFLATE *uz;
	const uint8_t *uz_in;
	size_t uz_pos, uz_len;
	uint8_t *uz_out;
	size_t uz_n, uz_max;
};

static const char *setting(const ECN *n, const char *name)
{
	const char *v = n->h->setting ? n->h->setting(name) : 0;
	return v ? v : "";
}

static void push(ECN *n, const ECN_EVENT *ev)
{
	if (n->qn < QLEN) {
		int k = (n->qhead + n->qn) % QLEN;
		free(n->qtext[k]);
		n->qtext[k] = 0;
		free(n->qthumb[k]);
		n->qthumb[k] = 0;
		n->q[k] = *ev;
		n->qn++;
	}
}

static void event_text(ECN *n, int type, const char *text)
{
	ECN_EVENT ev;
	memset(&ev, 0, sizeof ev);
	ev.type = type;
	snprintf(ev.text, sizeof ev.text, "%s", text);
	push(n, &ev);
}

static void status(ECN *n, const char *text)
{
	event_text(n, ECN_EV_STATUS, text);
}

/* the connection failed: closed, and tried again after a pause that
   doubles each time (1 s to 60 s) until it is back; the alert comes once,
   not at every try */
static void say(ECN *n, const char *s);

static void failed(ECN *n, const char *why)
{
	char t[160];
	int switched = 0;
	n->home.state = S_FAILED;
	if (n->home.linked) {
		tg_link_close(&n->home.l);
		n->home.l.err = 0;
	}
	if (n->home.lp_linked) {
		tg_link_close(&n->home.lp);
		n->home.lp.err = 0;
	}
	/* TCP on port 443 answered by something that isn't Telegram (a
	   router's or a provider's filter, which speaks TLS there): Telegram's
	   HTTP transport on port 80 from now on, as TRANSPORT=http would have
	   it, until EChat quits. A server with its own port (a stand-in) keeps it */
	if (n->kind == LINK_TCP && n->home.linked && n->home.l.not_tg && !strchr(n->home.server, ':')) {
		n->kind = LINK_HTTP;
		n->home.l.kind = LINK_HTTP;
		n->home.l.port = 80;
		n->home.l.not_tg = 0;
		say(n, "TCP on port 443 brought what isn't Telegram's: HTTP on port 80 from now on");
		switched = 1;		/* no alert: what it would say is being dealt with */
	}
	n->backoff = n->backoff ? (n->backoff * 2 > 60000UL ? 60000UL : n->backoff * 2) : 1000UL;
	n->retry_at = n->h->ms() + n->backoff;
	if (!n->retrying && !switched) {
		snprintf(t, sizeof t, "Telegram: %s.", why);
		event_text(n, ECN_EV_ERROR, t);
	}
	if (!switched)		/* (an HTTP line that fails too still says why) */
		n->retrying = 1;
	snprintf(t, sizeof t, "the line failed: %s; again in %lu s", why, n->backoff / 1000UL);
	say(n, t);
	snprintf(t, sizeof t, "Offline: trying again in %lu s", n->backoff / 1000UL);
	status(n, t);
}

static void say(ECN *n, const char *s)
{
	if (n->h->log)
		n->h->log(s);
}

/* ---------------- the kept key ---------------- */

static void put64(unsigned char *p, uint64_t v)
{
	int i;
	for (i = 0; i < 8; i++)
		p[i] = (unsigned char)(v >> (8 * i));
}

static uint64_t get64(const unsigned char *p)
{
	uint64_t v = 0;
	int i;
	for (i = 7; i >= 0; i--)
		v = v << 8 | p[i];
	return v;
}

#define KEYLEN (4 + 2 + 8 + 8 + 256 + 1)

/* each DC's key in a file of its own: TGKEY1 ... TGKEY5 */
static const char *key_file(int dc)
{
	static char name[8];
	snprintf(name, sizeof name, "TGKEY%d", dc);
	return name;
}

/* Telegram's data centers (help.getConfig's list later): the test ones and the main ones */
static const char *const dc_test[4] = { 0, "149.154.175.10", "149.154.167.40", "149.154.175.117" };
static const char *const dc_main[6] = { 0, "149.154.175.53", "149.154.167.50", "149.154.175.100",
					"149.154.167.91", "91.108.56.130" };

/* the address for a DC: the "server" setting's, where set (a stand-in plays every DC), else the table's */
static void dc_address(ECN *n, CONN *c, int dc)
{
	const char *v = setting(n, "server");
	if (v[0])
		snprintf(c->server, sizeof c->server, "%s", v);
	else
		snprintf(c->server, sizeof c->server, "%s", c->m.test ? dc_test[dc >= 1 && dc <= 3 ? dc : 2] :
			 dc_main[dc >= 1 && dc <= 5 ? dc : 2]);
}

/* "TGK2", the DC, test or not, the key's id, the salt, the key, signed in
   or not (the file connection's: the account's authorization imported) */
static void key_save(ECN *n, CONN *c)
{
	unsigned char b[KEYLEN];
	memcpy(b, "TGK2", 4);
	b[4] = (unsigned char)c->m.dc;
	b[5] = (unsigned char)c->m.test;
	put64(b + 6, c->m.auth_key_id);
	put64(b + 14, c->m.salt);
	memcpy(b + 22, c->m.auth_key, 256);
	b[278] = (unsigned char)(c == &n->home ? n->signed_in : c->authed);
	if (n->h->save)
		n->h->save(key_file(c->m.dc), b, sizeof b);
	memset(b, 0, sizeof b);
}

static void key_load(ECN *n, CONN *c)
{
	long len = 0;
	unsigned char *b = n->h->load ? (unsigned char *)n->h->load(key_file(c->m.dc), &len) : 0;
	if (!b && c->m.dc == 2 && c == &n->home && n->h->load)	/* before keys were kept per DC */
		b = (unsigned char *)n->h->load("TGKEY", &len);
	if (b && len == KEYLEN && !memcmp(b, "TGK2", 4) && b[4] == c->m.dc && b[5] == c->m.test) {
		c->m.auth_key_id = get64(b + 6);
		c->m.salt = get64(b + 14);
		memcpy(c->m.auth_key, b + 22, 256);
		c->m.have_key = 1;
		if (c == &n->home)
			n->signed_in = b[278] == 1;
		else
			c->authed = b[278] == 1;
	}
	if (b) {
		memset(b, 0, (size_t)len);
		free(b);
	}
}

/* ---------------- sending ---------------- */

static int t_send(void *ctx, const void *d, size_t len)
{
	CONN *c = ctx;
	return tg_link_send(c->to_poll ? &c->lp : &c->l, d, len);
}

static const ECN_HOST *now_host;
static int64_t t_now(void)
{
	return now_host->now();
}

/* one message sent: sealed (mtp_seal: a big one in slices, from the
   connection's turns, and only then given to the link; its ids and seq_no
   are taken now). On HTTP the acknowledgments waiting go with it, in a
   container: a POST of acknowledgments alone is held by Telegram as a long
   poll (25 s), and what follows on that link would wait behind it. *id is
   the message's id, *cid (may be NULL) the container's, which is what
   bad_server_salt names */
static int send_msg(CONN *c, const unsigned char *b, size_t len, int content, uint64_t *id, uint64_t *cid)
{
	unsigned char *buf;
	uint64_t ida, idm, idc;
	size_t an = 12 + (size_t)c->nack * 8;	/* msgs_ack's body */
	TLW w;
	int i, r;
	/* the long poll (to_poll: its own link, chosen as it is given to the
	   link) is small, and sealed at once */
	int (*seal)(MTP *, const void *, size_t, int, uint64_t *) = c->to_poll ? mtp_send : mtp_seal;
	if (c->l.kind != LINK_HTTP || !c->nack || len > MTP_MAXPACKET - 4096 - an || !(buf = malloc(len + an + 40))) {
		r = seal(&c->m, b, len, content, &idm);
		if (!r && id)
			*id = idm;
		if (!r && cid)
			*cid = idm;
		return r;
	}
	tlw_init(&w, buf, len + an + 40);
	tlw_int(&w, (uint32_t)TL_MSG_CONTAINER);
	tlw_int(&w, 2);
	ida = mtp_msg_id(&c->m);
	tlw_long(&w, ida);
	tlw_int(&w, c->m.content_sent * 2);
	tlw_int(&w, (uint32_t)an);
	tlw_int(&w, (uint32_t)TL_msgs_ack);
	tlw_int(&w, 0x1cb5c415UL);
	tlw_int(&w, (uint32_t)c->nack);
	for (i = 0; i < c->nack; i++)
		tlw_long(&w, c->ack[i]);
	idm = mtp_msg_id(&c->m);
	tlw_long(&w, idm);
	tlw_int(&w, content ? c->m.content_sent++ * 2 + 1 : c->m.content_sent * 2);
	tlw_int(&w, (uint32_t)len);
	tlw_raw(&w, b, len);
	r = w.err ? -1 : seal(&c->m, buf, tlw_len(&w), 0, &idc);
	free(buf);
	if (r)
		return r;
	c->nack = 0;
	if (id)
		*id = idm;
	if (cid)
		*cid = idc;
	return 0;
}

static REQ *last_req;			/* the request send_req last used */

/* a request sent and kept to send again. own: b is malloc'd and handed
   over (a big body is kept as it is, a small one copied and b freed), so
   that a file's part of 32 KB isn't copied again */
static int send_req_own(CONN *c, int kind, const unsigned char *b, size_t len, unsigned char *own)
{
	REQ *r = 0;
	const unsigned char *body;
	int i;
	/* a free slot; the service checks take their own kind's again (one of each at a time) */
	for (i = 0; i < REQS && !r; i++)
		if (c->req[i].kind == R_NONE || ((kind == R_SALTS || kind == R_PING) && c->req[i].kind == kind))
			r = &c->req[i];
	if (!r)
		r = &c->req[0];		/* all waiting: the oldest slot's answer is forgotten */
	req_free(r);
	r->kind = kind;
	r->random_id = 0;
	/* kept to send again: a big body (a file's part) in memory of its own;
	   without the memory, not sent again */
	r->n = len;
	if (len > sizeof r->body) {
		if (own)
			r->big = own;
		else if ((r->big = malloc(len)) == 0)
			r->n = 0;
		else
			memcpy(r->big, b, len);
	} else {
		memcpy(r->body, b, len);
		free(own);
	}
	body = !own ? b : len > sizeof r->body ? own : r->body;
	last_req = r;
	return send_msg(c, body, len, 1, &r->id, &r->cid);
}

static int send_req(CONN *c, int kind, const unsigned char *b, size_t len)
{
	return send_req_own(c, kind, b, len, 0);
}

/* a request the server refused for its salt or time (bad named either the
   request or the container it went in): sealed again with a new msg_id */
static void send_again(CONN *c, uint64_t bad)
{
	int i;
	for (i = 0; i < REQS; i++)
		if (c->req[i].kind != R_NONE && (c->req[i].id == bad || c->req[i].cid == bad) && c->req[i].n)
			send_msg(c, req_body(&c->req[i]), c->req[i].n, 1, &c->req[i].id, &c->req[i].cid);
}

/* a new session, the requests still waiting sent again in it */
static void session_again(CONN *c)
{
	int i;
	mtp_new_session(&c->m);
	c->nack = 0;
	for (i = 0; i < REQS; i++)
		if (c->req[i].kind != R_NONE && c->req[i].n)
			send_msg(c, req_body(&c->req[i]), c->req[i].n, 1, &c->req[i].id, &c->req[i].cid);
}

static REQ *answered(CONN *c, uint64_t id)
{
	int i;
	for (i = 0; i < REQS; i++)
		if (c->req[i].kind != R_NONE && c->req[i].id == id)
			return &c->req[i];
	return 0;
}

static void check_session(CONN *c)
{
	unsigned char b[16];
	TLW w;
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_get_future_salts);
	tlw_int(&w, 4);
	send_req(c, R_SALTS, b, tlw_len(&w));
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_ping_delay_disconnect);
	tlw_long(&w, 0x41455241ULL);		/* "AERA" */
	tlw_int(&w, 75);
	send_req(c, R_PING, b, tlw_len(&w));
}

static void send_acks(CONN *c)
{
	unsigned char b[16 + ACKS * 8];
	TLW w;
	int i;
	if (!c->nack)
		return;
	if (c->l.kind == LINK_HTTP && c->nack < ACKS - 8)
		return;		/* on HTTP they go with the next message (send_msg) */
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_msgs_ack);
	tlw_int(&w, 0x1cb5c415UL);
	tlw_int(&w, (uint32_t)c->nack);
	for (i = 0; i < c->nack; i++)
		tlw_long(&w, c->ack[i]);
	mtp_send(&c->m, b, tlw_len(&w), 0, 0);
	c->nack = 0;
}

/* the long poll on the HTTP transport: the server answers when it has something */
static void http_wait(CONN *c)
{
	unsigned char b[16];
	TLW w;
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_http_wait);
	tlw_int(&w, 0);
	tlw_int(&w, 0);
	/* max_wait: on its own link (home) the poll may wait long, as nothing
	   queues behind it; on a connection with one link a call queued behind it
	   waits at most this long */
	tlw_int(&w, c->lp_linked ? 25000 : 5000);
	c->to_poll = c->lp_linked;
	send_msg(c, b, tlw_len(&w), 0, 0, 0);
	c->to_poll = 0;
}

/* ---------------- signing in ---------------- */

static void ask(ECN *n, int what, const char *hint)
{
	ECN_EVENT ev;
	memset(&ev, 0, sizeof ev);
	ev.type = ECN_EV_SIGNIN;
	ev.ask = what;
	snprintf(ev.hint, sizeof ev.hint, "%s", hint ? hint : "");
	push(n, &ev);
	{	/* the sign-in's step, never what was typed or the hint's words */
		static const char *const what_s[] = { "signed in", "the phone number", "the code", "the password",
						      "a QR code shown", "a user name", "a server",
						      "a new account's name" };
		static int said = -1;
		char t[60];
		if (what != said && what >= 0 && what < (int)(sizeof what_s / sizeof what_s[0])) {
			snprintf(t, sizeof t, what ? "sign-in: asking for %s" : "sign-in: %s", what_s[what]);
			say(n, t);
		}
		said = what;
	}
}

/* what goes before an API call on a connection: the first of a session
   goes inside invokeWithLayer(initConnection) (at most CONN_HEAD bytes) */
#define CONN_HEAD 256
static void conn_head(ECN *n, CONN *c, TLW *w)
{
	const char *v;
	if (c->inited)
		return;
	tlw_int(w, (uint32_t)TL_invokeWithLayer);
	tlw_int(w, TL_LAYER);
	tlw_int(w, (uint32_t)TL_initConnection);
	tlw_int(w, 0);				/* flags: no proxy, no params */
	tlw_int(w, (uint32_t)atol(setting(n, "api_id")));
	v = setting(n, "device");
	tlw_string(w, v[0] ? v : "Atari");
	v = setting(n, "system");
	tlw_string(w, v[0] ? v : "TOS");
	v = setting(n, "app_version");
	tlw_string(w, v[0] ? v : "EChat");
	tlw_string(w, "en");			/* system_lang_code */
	tlw_string(w, "");			/* lang_pack */
	tlw_string(w, "en");			/* lang_code */
}

/* an API call on a connection */
static int conn_call(ECN *n, CONN *c, int kind, const unsigned char *q, size_t qn)
{
	unsigned char *b = malloc(qn + CONN_HEAD);
	TLW w;
	if (!b)
		return -1;
	tlw_init(&w, b, qn + CONN_HEAD);
	conn_head(n, c, &w);
	tlw_raw(&w, q, qn);
	if (w.err) {
		free(b);
		return -1;
	}
	return send_req_own(c, kind, b, tlw_len(&w), b);
}

/* an API call on the account's home DC */
static int api_call(ECN *n, int kind, const unsigned char *q, size_t qn)
{
	return conn_call(n, &n->home, kind, q, qn);
}

static void send_code(ECN *n)
{
	unsigned char b[200];
	TLW w;
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_auth_sendCode);
	tlw_string(&w, n->phone);
	tlw_int(&w, (uint32_t)atol(setting(n, "api_id")));
	tlw_string(&w, setting(n, "api_hash"));
	tlw_int(&w, (uint32_t)TL_codeSettings);
	tlw_int(&w, 0);					/* no flash calls, no tokens */
	api_call(n, R_SENDCODE, b, tlw_len(&w));
}

static void get_difference(ECN *n);
static void get_state(ECN *n);

static void catch_up(ECN *n)
{
	if (n->have_state)
		get_difference(n);
	else
		get_state(n);
}

static void list_reset(ECN *n);

static void signed_in(ECN *n, const char *name)
{
	n->signed_in = 1;
	list_reset(n);
	key_save(n, &n->home);
	catch_up(n);
	status(n, "Signed in");
	ask(n, ECN_ASK_NONE, name);
}

/* ---------------- two-step verification (DESIGN 3.4) ---------------- */

static void get_password(ECN *n)
{
	unsigned char b[8];
	TLW w;
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_account_getPassword);
	api_call(n, R_PASSWORD, b, tlw_len(&w));
}

/* a bytes field read into buf (at most max): its length, or -1 */
static long take_bytes(TLR *r, unsigned char *buf, size_t max)
{
	uint32_t len;
	const uint8_t *d = tlr_bytes(r, &len);
	if (!d || len > max)
		return -1;
	memcpy(buf, d, len);
	return (long)len;
}

/* account.password: the algorithm's salts, g and p, srp_B and srp_id, the hint; the password asked for */
static void password_params(ECN *n, TLR *r)
{
	TLOBJ o, a;
	char hint[ECN_NAME];
	long l;
	hint[0] = 0;
	n->srp_have = 0;
	if (tl_open(&o, r, TLT_account_Password) || !tl_field(&o, TLF_account_password_current_algo))
		goto bad;
	if (tl_open(&a, r, TLT_PasswordKdfAlgo) ||
	    a.ctor != TLC_passwordKdfAlgoSHA256SHA256PBKDF2HMACSHA512iter100000SHA256ModPow) {
		event_text(n, ECN_EV_ERROR, "Telegram: this account's password uses a method EChat doesn't know.");
		return;
	}
	tl_field(&a, TLF_passwordKdfAlgoSHA256SHA256PBKDF2HMACSHA512iter100000SHA256ModPow_salt1);
	l = take_bytes(r, n->srp_salt1, sizeof n->srp_salt1);
	tl_took(&a);
	if (l < 0)
		goto bad;
	n->srp_l1 = (size_t)l;
	l = take_bytes(r, n->srp_salt2, sizeof n->srp_salt2);
	tl_took(&a);
	if (l < 0)
		goto bad;
	n->srp_l2 = (size_t)l;
	n->srp_g = tlr_int(r);
	tl_took(&a);
	l = take_bytes(r, n->srp_p, sizeof n->srp_p);
	tl_took(&a);
	if (l != 256)
		goto bad;
	tl_took(&o);
	tl_field(&o, TLF_account_password_srp_B);
	l = take_bytes(r, n->srp_b, sizeof n->srp_b);
	tl_took(&o);
	if (l <= 0)
		goto bad;
	n->srp_blen = (size_t)l;
	tl_field(&o, TLF_account_password_srp_id);
	n->srp_id = tlr_long(r);
	tl_took(&o);
	if (tl_field(&o, TLF_account_password_hint)) {
		tlr_string(r, hint, sizeof hint);
		tl_took(&o);
	}
	if (r->err)
		goto bad;
	n->srp_have = 1;
	ask(n, ECN_ASK_PASSWORD, hint);
	return;
bad:
	event_text(n, ECN_EV_ERROR, "Telegram: an answer EChat can't read.");
}

/* the password's proof, a slice at a time; then auth.checkPassword */
static void srp_slices(ECN *n, unsigned ms)
{
	unsigned long t0 = n->h->ms(), t1, took;
	int r, pm;
	char t[160];
	for (;;) {
		t1 = n->h->ms();
		r = tg_srp_step(n->srp, n->srp_budget);
		took = n->h->ms() - t1;
		if (n->srp->state == 1 && r == 0) {	/* PBKDF2's iterations fitted to the slice */
			if (took < ms / 2 && n->srp_budget < 20000)
				n->srp_budget *= 2;
			else if (took > ms && n->srp_budget > 10)
				n->srp_budget /= 2;
		}
		if (r != 0 || n->h->ms() - t0 >= ms)
			break;
	}
	pm = tg_srp_permille(n->srp);
	if (r == 0 && pm / 10 != n->srp_shown) {
		n->srp_shown = pm / 10;
		snprintf(t, sizeof t, "Checking your password... %d%%", n->srp_shown);
		status(n, t);
	}
	if (r < 0) {
		snprintf(t, sizeof t, "Telegram: the password couldn't be checked (%s).", n->srp->why);
		n->srp_on = 0;
		tg_srp_wipe(n->srp);
		event_text(n, ECN_EV_ERROR, t);
		get_password(n);		/* fresh parameters, the password asked again */
	} else if (r == 1) {
		unsigned char b[600];
		TLW w;
		n->srp_on = 0;
		tlw_init(&w, b, sizeof b);
		tlw_int(&w, (uint32_t)TL_auth_checkPassword);
		tlw_int(&w, (uint32_t)TL_inputCheckPasswordSRP);
		tlw_long(&w, n->srp_id);
		tlw_bytes(&w, n->srp->A, 256);
		tlw_bytes(&w, n->srp->M1, 32);
		tg_srp_wipe(n->srp);
		n->srp_have = 0;		/* srp_B is good for one try */
		api_call(n, R_CHECKPW, b, tlw_len(&w));
		status(n, "Checking your password...");
	}
}

/* auth.sentCode, or auth.authorization (signed in, or a new account's name wanted) */
static void qr_token(ECN *n, TLR *r);

static void sign_in_answer(ECN *n, int kind, uint32_t id, TLR *r)
{
	TLOBJ o;
	if (kind == R_QR) {
		qr_token(n, r);
		return;
	}
	if (kind == R_PASSWORD) {
		password_params(n, r);
		return;
	}
	if (kind == R_SENDCODE && id == (uint32_t)TL_auth_sentCode) {
		char hint[ECN_NAME];
		TLR t;
		uint32_t how;
		long digits = 0;
		if (tl_open(&o, r, TLT_auth_SentCode) || !tl_field(&o, TLF_auth_sentCode_type)) {
			event_text(n, ECN_EV_ERROR, "Telegram: an answer EChat can't read.");
			return;
		}
		t = *r;
		how = tlr_int(&t);
		if (how == 0x3dbb5986UL || how == 0xc000bba2UL || how == 0x5353e5a7UL)
			digits = (long)tlr_int(&t);	/* the app's, an SMS's or a call's length */
		if (!tl_field(&o, TLF_auth_sentCode_phone_code_hash)) {
			event_text(n, ECN_EV_ERROR, "Telegram: an answer EChat can't read.");
			return;
		}
		tlr_string(r, n->code_hash, sizeof n->code_hash);
		snprintf(hint, sizeof hint, "%s%s%ld", how == 0x3dbb5986UL ? "in Telegram on another device" :
			 how == 0xc000bba2UL ? "by SMS" : how == 0x5353e5a7UL ? "by a call" : "elsewhere",
			 digits ? ", digits: " : "", digits);
		if (!digits)
			hint[strlen(hint) - 1] = 0;
		ask(n, ECN_ASK_CODE, hint);
		return;
	}
	if ((kind == R_SIGNIN || kind == R_SIGNUP) && id == (uint32_t)TL_auth_authorizationSignUpRequired) {
		ask(n, ECN_ASK_NAME, "");
		return;
	}
	if ((kind == R_SIGNIN || kind == R_SIGNUP || kind == R_CHECKPW) && id == (uint32_t)TL_auth_authorization) {
		char name[ECN_NAME];
		TLOBJ u;
		name[0] = 0;
		if (!tl_open(&o, r, TLT_auth_Authorization) && tl_field(&o, TLF_auth_authorization_user) &&
		    !tl_open(&u, r, TLT_User) && tl_field(&u, TLF_user_first_name))
			tlr_string(r, name, sizeof name);
		memset(n->code_hash, 0, sizeof n->code_hash);
		signed_in(n, name);
		return;
	}
	event_text(n, ECN_EV_ERROR, "Telegram: an answer to signing in that EChat doesn't know.");
}

/* QR sign-in (DESIGN 5.4): auth.exportLoginToken's token shown as a QR code
   ("tg://login?token=" and the token in base64url), asked again when it
   ends or when Telegram says it was scanned (updateLoginToken) */
static void qr_export(ECN *n)
{
	unsigned char b[96];
	TLW w;
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_auth_exportLoginToken);
	tlw_int(&w, (uint32_t)atol(setting(n, "api_id")));
	tlw_string(&w, setting(n, "api_hash"));
	tlw_int(&w, 0x1cb5c415UL);		/* except_ids: none */
	tlw_int(&w, 0);
	n->qr_next = n->h->ms() + 30000UL;	/* at the latest; the token's own end sets it */
	api_call(n, R_QR, b, tlw_len(&w));
}

static void migrate(ECN *n, int dc);

static void qr_token(ECN *n, TLR *r)
{
	static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
	TLOBJ o;
	if (tl_open(&o, r, TLT_auth_LoginToken)) {
		event_text(n, ECN_EV_ERROR, "Telegram: an answer EChat can't read.");
		return;
	}
	if (o.ctor == TLC_auth_loginToken) {
		ECN_EVENT ev;
		const uint8_t *t;
		uint32_t tl, i, k = 0, expires;
		int64_t left;
		char *out;
		tl_field(&o, TLF_auth_loginToken_expires);
		expires = tlr_int(r);
		tl_took(&o);
		tl_field(&o, TLF_auth_loginToken_token);
		t = tlr_bytes(r, &tl);
		tl_took(&o);
		if (!t || r->err) {
			event_text(n, ECN_EV_ERROR, "Telegram: an answer EChat can't read.");
			return;
		}
		memset(&ev, 0, sizeof ev);
		ev.type = ECN_EV_SIGNIN;
		ev.ask = ECN_ASK_QR;
		out = ev.text;
		k = (uint32_t)snprintf(out, sizeof ev.text, "tg://login?token=");
		for (i = 0; i < tl && k + 4 < sizeof ev.text; i += 3) {	/* base64url, no padding */
			uint32_t v = (uint32_t)t[i] << 16 | (i + 1 < tl ? (uint32_t)t[i + 1] << 8 : 0) |
				     (i + 2 < tl ? t[i + 2] : 0);
			out[k++] = b64[v >> 18 & 63];
			out[k++] = b64[v >> 12 & 63];
			if (i + 1 < tl)
				out[k++] = b64[v >> 6 & 63];
			if (i + 2 < tl)
				out[k++] = b64[v & 63];
		}
		out[k] = 0;
		left = (int64_t)expires - (n->h->now() + n->home.m.time_offset);
		if (left < 5)
			left = 5;
		if (left > 30)
			left = 30;
		n->qr_next = n->h->ms() + (unsigned long)left * 1000UL;
		ev.seconds = (int)left;
		snprintf(ev.hint, sizeof ev.hint, "Settings > Devices > Link Desktop Device.");
		push(n, &ev);
	} else if (o.ctor == TLC_auth_loginTokenSuccess) {
		tl_field(&o, TLF_auth_loginTokenSuccess_authorization);
		uint32_t aid;
		n->qr_on = 0;
		aid = tlr_int(r);
		r->p -= 4;
		sign_in_answer(n, R_SIGNIN, aid, r);
	} else if (o.ctor == TLC_auth_loginTokenMigrateTo) {
		/* the account is at another DC: moved there, the token imported (auth.importLoginToken) */
		const uint8_t *t;
		uint32_t tl;
		int dc;
		tl_field(&o, TLF_auth_loginTokenMigrateTo_dc_id);
		dc = (int)tlr_int(r);
		tl_took(&o);
		tl_field(&o, TLF_auth_loginTokenMigrateTo_token);
		t = tlr_bytes(r, &tl);
		tl_took(&o);
		n->qr_on = 0;
		if (!t || r->err || tl > sizeof n->qr_mig || dc < 1 || dc > 5 || dc == n->home.m.dc) {
			event_text(n, ECN_EV_ERROR, "Telegram: an answer EChat can't read.");
			ask(n, ECN_ASK_PHONE, "");
			return;
		}
		memcpy(n->qr_mig, t, tl);
		n->qr_miglen = tl;
		migrate(n, dc);
		n->resend_code = 0;
	} else {
		n->qr_on = 0;
		event_text(n, ECN_EV_ERROR, "Telegram: an answer to signing in that EChat doesn't know.");
		ask(n, ECN_ASK_PHONE, "");
	}
}

/* at the account's DC after a QR code's move: the token imported there */
static void qr_import(ECN *n)
{
	unsigned char b[300];
	TLW w;
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_auth_importLoginToken);
	tlw_bytes(&w, n->qr_mig, n->qr_miglen);
	memset(n->qr_mig, 0, sizeof n->qr_mig);
	n->qr_miglen = 0;
	if (!w.err)
		api_call(n, R_QR, b, tlw_len(&w));
}

/* the number belongs to another DC: that DC's key (kept, or made now), a
   new connection, and the code asked for there; the account's DC is kept */
static void migrate(ECN *n, int dc)
{
	char t[80];
	unsigned char b = (unsigned char)dc;
	snprintf(t, sizeof t, "the number is at DC %d: moving there", dc);
	say(n, t);
	if (n->home.linked) {
		tg_link_free(&n->home.l);
		n->home.linked = 0;
	}
	if (n->home.lp_linked) {
		tg_link_free(&n->home.lp);
		n->home.lp_linked = 0;
	}
	memset(n->home.m.auth_key, 0, sizeof n->home.m.auth_key);
	n->home.m.have_key = 0;
	n->home.m.dc = dc;
	n->signed_in = 0;
	n->home.inited = 0;
	memset(n->home.req, 0, sizeof n->home.req);
	n->home.nack = 0;
	key_load(n, &n->home);
	dc_address(n, &n->home, dc);
	if (n->h->save)
		n->h->save(HOMEFILE, &b, 1);
	n->resend_code = 1;
	n->home.state = S_CONNECT;
	snprintf(t, sizeof t, "Moving to Telegram's data center %d...", dc);
	status(n, t);
}

static void sign_in_error(ECN *n, int kind, int code, const char *msg)
{
	char t[160];
	if (!strncmp(msg, "FLOOD_WAIT_", 11)) {
		ECN_EVENT ev;
		memset(&ev, 0, sizeof ev);
		ev.type = ECN_EV_WAIT;
		ev.seconds = atoi(msg + 11);
		snprintf(ev.text, sizeof ev.text, "Telegram asks for a pause: %d s", ev.seconds);
		push(n, &ev);
		if (ev.seconds > 300) {
			snprintf(t, sizeof t, "Telegram asks for a pause of %d minutes before signing in again.",
				 (ev.seconds + 59) / 60);
			event_text(n, ECN_EV_ERROR, t);
		}
		n->wait_until = n->h->ms() + (unsigned long)(ev.seconds > 0 ? ev.seconds : 1) * 1000UL;
		if (!n->wait_until)
			n->wait_until = 1;
		/* the step is asked again once the pause is over (tg_step) */
		n->wait_ask = kind == R_SENDCODE ? ECN_ASK_PHONE : kind == R_CHECKPW ? ECN_ASK_PASSWORD : ECN_ASK_CODE;
		return;
	}
	if (!strcmp(msg, "SESSION_PASSWORD_NEEDED")) {	/* two-step verification: the account's parameters */
		n->qr_on = 0;
		get_password(n);
		return;
	}
	if (kind == R_CHECKPW || kind == R_PASSWORD) {
		snprintf(t, sizeof t, "Telegram: %s.", !strcmp(msg, "PASSWORD_HASH_INVALID") ? "that password isn't right" :
			 !strcmp(msg, "SRP_ID_INVALID") ? "the check took too long: please type the password again" : msg);
		event_text(n, ECN_EV_ERROR, t);
		get_password(n);		/* the password asked again, with fresh parameters */
		return;
	}
	if ((!strncmp(msg, "PHONE_MIGRATE_", 14) || !strncmp(msg, "NETWORK_MIGRATE_", 16) ||
	     !strncmp(msg, "USER_MIGRATE_", 13)) && kind == R_SENDCODE) {
		int dc = atoi(strrchr(msg, '_') + 1);
		if (dc >= 1 && dc <= 5 && dc != n->home.m.dc) {
			migrate(n, dc);
			return;
		}
	}
	snprintf(t, sizeof t, "Telegram: %s.",
		 !strcmp(msg, "PHONE_NUMBER_INVALID") ? "that phone number isn't valid" :
		 !strcmp(msg, "PHONE_CODE_INVALID") ? "that code isn't right" :
		 !strcmp(msg, "PHONE_CODE_EXPIRED") ? "the code has expired: ask for a new one" :
		 !strcmp(msg, "PHONE_NUMBER_BANNED") ? "that phone number is banned" :
		 !strcmp(msg, "FIRSTNAME_INVALID") ? "that name isn't accepted" :
		 !strcmp(msg, "API_ID_INVALID") ? "this EChat's api_id isn't accepted" : msg);
	event_text(n, ECN_EV_ERROR, t);
	(void)code;
	if (kind == R_QR)
		n->qr_on = 0;
	ask(n, kind == R_SENDCODE || kind == R_QR || !strcmp(msg, "PHONE_CODE_EXPIRED") ? ECN_ASK_PHONE :
	    kind == R_SIGNUP ? ECN_ASK_NAME : ECN_ASK_CODE, "");
}

/* ---------------- photos (DESIGN 3.5) ---------------- */

static void file_close(ECN *n);
static void photo_failed(ECN *n, const char *why);

/* the file connection to a DC: opened (its key, if kept, loaded); one at a time */
static void file_open(ECN *n, int dc)
{
	CONN *c = &n->file;
	char t[48];
	if (c->state != S_IDLE && c->m.dc == dc)
		return;
	file_close(n);
	mtp_init(&c->m, dc, n->home.m.test);
#ifdef TG_STANDIN
	c->m.standin = n->home.m.standin;
#endif
	c->m.send = t_send;
	c->m.ctx = c;
	c->m.now = t_now;
	c->m.log = n->h->log;
	c->budget = 200;
	c->authed = 0;
	dc_address(n, c, dc);
	key_load(n, c);
	c->used = n->h->ms();
	c->state = S_CONNECT;
	snprintf(t, sizeof t, "a file connection to DC %d", dc);
	say(n, t);
}

/* auth.exportedAuthorization (home's answer): taken to the file connection */
static void file_import(ECN *n, TLR *r)
{
	TLOBJ o;
	unsigned char *b;
	const uint8_t *d;
	uint32_t len;
	uint64_t id;
	TLW w;
	if (tl_open(&o, r, -1) || o.ctor != TLC_auth_exportedAuthorization) {
		n->exporting = 0;
		photo_failed(n, "an answer EChat can't read");
		return;
	}
	tl_field(&o, TLF_auth_exportedAuthorization_id);
	id = tlr_long(r);
	tl_took(&o);
	tl_field(&o, TLF_auth_exportedAuthorization_bytes);
	d = tlr_bytes(r, &len);
	tl_took(&o);
	if (tl_close(&o) || !d || len > 4096 || n->file.state != S_ONLINE) {
		n->exporting = 0;
		photo_failed(n, "an answer EChat can't read");
		return;
	}
	b = malloc((size_t)len + 32);
	if (!b) {
		n->exporting = 0;
		photo_failed(n, "there isn't the memory to ask for the photo");
		return;
	}
	tlw_init(&w, b, (size_t)len + 32);
	tlw_int(&w, (uint32_t)TL_auth_importAuthorization);
	tlw_long(&w, id);
	tlw_bytes(&w, d, len);
	if (w.err || conn_call(n, &n->file, R_IMPORT, b, tlw_len(&w))) {
		n->exporting = 0;
		photo_failed(n, "there isn't the memory to ask for the photo");
	}
	memset(b, 0, (size_t)len + 32);
	free(b);
}

/* auth.authorization on the file connection: its key is the account's there, kept so */
static void file_imported(ECN *n)
{
	n->exporting = 0;
	n->file.authed = 1;
	key_save(n, &n->file);
	say(n, "the file connection is authorized");
}

static PHOTO *photo_find(ECN *n, char kind, uint64_t peer, uint32_t msg)
{
	int i;
	for (i = 0; i < PHOTOS; i++)
		if (n->ph[i].id && n->ph[i].msg == msg && n->ph[i].peer == peer && n->ph[i].kind == kind)
			return &n->ph[i];
	return 0;
}

/* a photo message seen: its file kept (the same message again: its entry
   brought up to date, as the file reference may be new) */
static void photo_seen(ECN *n, const TG_MSG *m)
{
	PHOTO *p = photo_find(n, m->kind, m->peer, m->id);
	if (!p) {
		p = &n->ph[n->ph_next];
		n->ph_next = (n->ph_next + 1) % PHOTOS;
	}
	memset(p, 0, sizeof *p);
	p->kind = m->kind;
	p->peer = m->peer;
	p->msg = m->id;
	p->id = m->ph.id;
	p->hash = m->ph.hash;
	p->reflen = (unsigned char)m->ph.reflen;
	memcpy(p->ref, m->ph.ref, m->ph.reflen);
	p->dc = (unsigned char)m->ph.dc;
	memcpy(p->type, m->ph.type, 2);
	memcpy(p->w, m->ph.w, sizeof p->w);
	memcpy(p->h, m->ph.h, sizeof p->h);
	memcpy(p->bytes, m->ph.bytes, sizeof p->bytes);
}

/* the photo event: its bytes kept with the queue's slot until it is used
   again (buf 0: it couldn't be fetched, and why) */
static void photo_event(ECN *n, const PHOTO *p, int big, unsigned char *buf, long len, const char *why)
{
	ECN_EVENT ev;
	int k;
	if (n->qn >= QLEN) {
		free(buf);
		return;
	}
	memset(&ev, 0, sizeof ev);
	if (p->icon) {			/* a profile photo: ECN_EV_ICON, its id (the version) as text */
		char t[ECN_ID];
		ev.type = ECN_EV_ICON;
		ev.code = ECN_ICON_CHAT;
		tg_chat_id(p->kind == 'b' ? 's' : p->kind, p->peer, ev.msg.chat);
		tg_chat_id('#', p->id, t);
		snprintf(ev.hint, sizeof ev.hint, "%s", t + 1);
		ev.data = buf;
		ev.len = buf ? len : 0;
		if (!buf)
			snprintf(ev.text, sizeof ev.text, "Telegram: %s.", why);
		k = (n->qhead + n->qn) % QLEN;
		push(n, &ev);
		n->qtext[k] = (char *)buf;
		return;
	}
	ev.type = ECN_EV_PHOTO;
	tg_chat_id(p->kind, p->peer, ev.msg.chat);
	snprintf(ev.msg.id, sizeof ev.msg.id, "%lu", (unsigned long)p->msg);
	ev.msg.kind = ECN_KIND_PHOTO;
	ev.msg.photo_w = p->w[big];
	ev.msg.photo_h = p->h[big];
	ev.code = big;
	ev.data = buf;
	ev.len = buf ? len : 0;
	if (!buf)
		snprintf(ev.text, sizeof ev.text, "Telegram: %s.", why);
	k = (n->qhead + n->qn) % QLEN;
	push(n, &ev);
	n->qtext[k] = (char *)buf;
}

static void file_open(ECN *n, int dc);

static int input_peer(ECN *n, TLW *w, const char *chat, char *kind, uint64_t *id);

static void photo_part(ECN *n)
{
	unsigned char b[200];
	TLW w;
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_upload_getFile);
	tlw_int(&w, 0);					/* flags: not precise, not via the CDN */
	if (n->dl.icon) {			/* a profile photo: its peer and photo id, the small size (no file reference) */
		char cid[ECN_ID], k;
		uint64_t pid;
		tg_chat_id(n->dl.kind == 'b' ? 's' : n->dl.kind, n->dl.peer, cid);
		tlw_int(&w, (uint32_t)TL_inputPeerPhotoFileLocation);
		tlw_int(&w, 0);				/* flags: not the big one */
		if (input_peer(n, &w, cid, &k, &pid)) {
			photo_failed(n, "that picture's person is not known");
			return;
		}
		tlw_long(&w, n->dl.id);
	} else {
		tlw_int(&w, (uint32_t)TL_inputPhotoFileLocation);
		tlw_long(&w, n->dl.id);
		tlw_long(&w, n->dl.hash);
		tlw_bytes(&w, n->dl.ref, n->dl.reflen);
		tlw_bytes(&w, &n->dl.type[n->dl_big], 1);
	}
	tlw_long(&w, (uint64_t)n->dl_len);		/* offset */
	tlw_int(&w, (uint32_t)PART);			/* limit */
	if (w.err || conn_call(n, n->dl_conn == DL_FILE ? &n->file : &n->home, R_FILE, b, tlw_len(&w)))
		photo_failed(n, "there isn't the memory to ask for the photo");
}

/* the photo's parts asked for: at home, or through the file connection
   to its DC (file_step asks once it is up and authorized) */
static void photo_start(ECN *n)
{
	if (!n->dl.dc || n->dl.dc == n->home.m.dc) {
		n->dl_conn = DL_HOME;
		photo_part(n);
	} else {
		n->dl_conn = DL_WAIT;
		file_open(n, n->dl.dc);
	}
}

/* the next photo asked for, when none is coming */
static void photo_next(ECN *n)
{
	while (!n->dl_on && n->nwant) {
		PHOTO *p, ip;
		int big, at = 0;
		while (at < n->nwant - 1 && n->want[at].icon)	/* the chat's photos first: a picture never delays one */
			at++;
		if (n->want[at].icon)
			at = 0;
		big = n->want[at].big;
		if (n->want[at].icon) {
			TG_PEER *pe = tg_peer(&n->peers, n->want[at].kind, n->want[at].peer);
			memset(&ip, 0, sizeof ip);
			if (pe && pe->photo) {
				ip.kind = n->want[at].kind;
				ip.peer = n->want[at].peer;
				ip.id = pe->photo;
				ip.dc = pe->pdc;
				ip.icon = 1;
				p = &ip;
			} else
				p = 0;
		} else
			p = photo_find(n, n->want[at].kind, n->want[at].peer, n->want[at].msg);
		n->nwant--;
		memmove(n->want + at, n->want + at + 1, sizeof n->want[0] * (size_t)(n->nwant - at));
		if (!p)
			continue;			/* gone from the ring meanwhile: asked again when shown */
		n->dl = *p;
		n->dl_big = big;
		if (!n->dl.type[big])
			n->dl_big = big = 0;
		n->dl_max = n->dl.bytes[big] ? (long)n->dl.bytes[big] : PART;
		if (n->dl_max > PHOTO_MAX) {
			photo_event(n, p, big, 0, 0, "that photo is too big for EChat");
			continue;
		}
		n->dl_buf = malloc((size_t)n->dl_max);
		if (!n->dl_buf) {
			photo_event(n, p, big, 0, 0, "there isn't the memory for that photo");
			continue;
		}
		n->dl_len = 0;
		n->dl_on = 1;
		n->dl_refetched = 0;
		photo_start(n);
	}
}

static void photo_failed(ECN *n, const char *why)
{
	free(n->dl_buf);
	n->dl_buf = 0;
	n->dl_on = 0;
	photo_event(n, &n->dl, n->dl_big, 0, 0, why);
	photo_next(n);
}

static int input_peer(ECN *n, TLW *w, const char *chat, char *kind, uint64_t *id);

/* a file reference expired: the photo's message asked for again (its photo
   comes with a fresh reference), messages.getMessages or, in a supergroup,
   channels.getMessages */
static int photo_refetch(ECN *n)
{
	unsigned char b[96];
	TLW w;
	n->dl_refetched = 1;
	tlw_init(&w, b, sizeof b);
	if (n->dl.kind == 's') {
		TG_PEER *p = tg_peer(&n->peers, 's', n->dl.peer);
		if (!p)
			return -1;
		tlw_int(&w, (uint32_t)TL_channels_getMessages);
		tlw_int(&w, (uint32_t)TL_inputChannel);
		tlw_long(&w, n->dl.peer);
		tlw_long(&w, p->hash);
	} else {
		tlw_int(&w, (uint32_t)TL_messages_getMessages);
	}
	tlw_int(&w, 0x1cb5c415UL);
	tlw_int(&w, 1);
	tlw_int(&w, (uint32_t)TL_inputMessageID);
	tlw_int(&w, n->dl.msg);
	return w.err || api_call(n, R_REFETCH, b, tlw_len(&w)) ? -1 : 0;
}

/* each message of the answer: its photo's entry brought up to date */
static void refetched_one(void *u, const TG_MSG *m)
{
	if (m->photo == 1)
		photo_seen((ECN *)u, m);
}

/* messages.Messages for a refetch: the photo starts over, from home or its DC */
static void photo_refetched(ECN *n, TLR *r)
{
	PHOTO *p;
	if (!n->dl_on)
		return;
	if (tg_read_history(&n->peers, r, refetched_one, n) < 0 ||
	    !(p = photo_find(n, n->dl.kind, n->dl.peer, n->dl.msg)) || p->id != n->dl.id) {
		photo_failed(n, "that photo has to be asked for again");
		return;
	}
	n->dl = *p;
	n->dl_len = 0;
	photo_start(n);
}

/* upload.getFile refused: at another DC (FILE_MIGRATE_X), taken there from
   the start; an authorization the file connection's DC no longer knows,
   brought again; anything else ends the photo */
static void photo_error(ECN *n, int code, const char *msg)
{
	if (!n->dl_on)
		return;
	if (!strncmp(msg, "FILE_MIGRATE_", 13)) {
		int dc = atoi(msg + 13);
		if (dc >= 1 && dc <= 5 && dc != n->dl.dc) {
			n->dl.dc = (unsigned char)dc;
			n->dl_len = 0;
			photo_start(n);
			return;
		}
	}
	if (code == 401 && n->dl_conn == DL_FILE && n->file.authed) {
		n->file.authed = 0;
		key_save(n, &n->file);
		n->dl_len = 0;
		n->dl_conn = DL_WAIT;
		return;
	}
	if (!strncmp(msg, "FILE_REFERENCE_", 15) && !n->dl.icon && !n->dl_refetched && photo_refetch(n) == 0)
		return;			/* the message asked for again; the photo starts over with its new reference */
	photo_failed(n, !strncmp(msg, "FILE_REFERENCE_", 15) ? "that photo has to be asked for again" : msg);
}

/* upload.file: the part taken; the photo whole when a part comes short */
static void photo_answer(ECN *n, TLR *r)
{
	TLOBJ o;
	const uint8_t *d = 0;
	uint32_t len = 0;
	if (!n->dl_on)
		return;
	if (tl_open(&o, r, TLT_upload_File) || o.ctor != TLC_upload_file) {
		/* upload.fileCdnRedirect: a big group's photo from Telegram's CDN (DESIGN 3.5), not yet */
		photo_failed(n, o.ctor == TLC_upload_fileCdnRedirect ? "photos from Telegram's CDN come in a later EChat" :
			     "the photo came in a way EChat can't take");
		return;
	}
	tl_field(&o, TLF_upload_file_bytes);
	d = tlr_bytes(r, &len);
	tl_took(&o);
	if (tl_close(&o) || !d) {
		photo_failed(n, "a photo EChat can't read");
		return;
	}
	if (n->dl_len + (long)len > n->dl_max) {	/* bigger than it said: room made, within the bound */
		long m = n->dl_len + (long)len + PART;
		unsigned char *b2 = m <= PHOTO_MAX ? realloc(n->dl_buf, (size_t)m) : 0;
		if (!b2) {
			photo_failed(n, "that photo is too big for EChat");
			return;
		}
		n->dl_buf = b2;
		n->dl_max = m;
	}
	if (n->dl.icon && len >= PART) {		/* a profile picture is one part: this is no small one */
		photo_failed(n, "that picture is too big");
		return;
	}
	memcpy(n->dl_buf + n->dl_len, d, len);
	n->dl_len += (long)len;
	if ((long)len < PART || n->dl_len >= PHOTO_MAX) {
		unsigned char *b = n->dl_buf;
		n->dl_buf = 0;
		n->dl_on = 0;
		photo_event(n, &n->dl, n->dl_big, b, n->dl_len, "");
		photo_next(n);
	} else {
		photo_part(n);
	}
}

/* a message as net.h's event: the sender's name from the peers, the text kept with the slot */
static void emit_msg(void *u, const TG_MSG *m)
{
	ECN *n = u;
	ECN_EVENT ev;
	int k;
	char *t;
	unsigned char *thumb = 0;
	if (n->qn >= QLEN)
		return;
	memset(&ev, 0, sizeof ev);
	ev.type = ECN_EV_MESSAGE;
	tg_chat_id(m->kind, m->peer, ev.msg.chat);
	tg_chat_id('#', m->id, ev.msg.id);
	memmove(ev.msg.id, ev.msg.id + 1, strlen(ev.msg.id));	/* the number alone */
	if (m->reply_to) {
		tg_chat_id('#', m->reply_to, ev.msg.reply_to);
		memmove(ev.msg.reply_to, ev.msg.reply_to + 1, strlen(ev.msg.reply_to));
	}
	if (!m->out && m->from_kind == 'u') {
		TG_PEER *p = tg_peer(&n->peers, 'u', m->from);
		snprintf(ev.msg.sender, sizeof ev.msg.sender, "%s", p ? p->name : "?");
	}
	ev.msg.time = m->date;
	ev.msg.flags = (m->out ? ECN_MSG_OUT : 0) | (m->service ? ECN_MSG_SERVICE : 0);
	ev.msg.kind = m->service || m->what ? ECN_KIND_OTHER : m->photo ? ECN_KIND_PHOTO : ECN_KIND_TEXT;
	ev.msg.what = m->service ? "A change to the chat" : m->what ? m->what : "";
	if (m->photo == 1) {
		ev.msg.photo_w = m->ph.w[0];
		ev.msg.photo_h = m->ph.h[0];
		photo_seen(n, m);
		if (m->ph.strip) {
			size_t tl = 0;
			thumb = tg_thumb_jpeg(m->ph.strip, m->ph.striplen, &tl);
			ev.msg.thumb = thumb;
			ev.msg.thumb_len = thumb ? (long)tl : 0;
		}
	}
	t = malloc((size_t)m->tlen + 1);
	if (t) {
		memcpy(t, m->text ? m->text : "", m->tlen);
		t[m->tlen] = 0;
	}
	ev.msg.text = t ? t : "";
	k = (n->qhead + n->qn) % QLEN;
	push(n, &ev);
	n->qtext[k] = t;
	n->qthumb[k] = thumb;
}

static SENT *sent_find(ECN *n, uint64_t random_id)
{
	int i;
	for (i = 0; i < SENTS; i++)
		if (n->sent[i].text && n->sent[i].random_id == random_id)
			return &n->sent[i];
	return 0;
}

static void sent_drop(SENT *s)
{
	free(s->text);
	memset(s, 0, sizeof *s);
}

/* a sent message confirmed by its id and time alone (updateShortSentMessage) */
static void sent_confirmed(ECN *n, SENT *s, uint32_t id, int64_t date)
{
	TG_MSG m;
	memset(&m, 0, sizeof m);
	m.kind = s->kind;
	m.peer = s->peer;
	m.id = id;
	m.reply_to = s->reply_to;
	m.out = 1;
	m.date = date;
	m.text = s->text;
	m.tlen = (uint32_t)strlen(s->text);
	emit_msg(n, &m);
	sent_drop(s);
}

/* one Update: a new message, a sent one's id */
#define STATEFILE "TGSTATE"

static void put32(unsigned char *p, int32_t v)
{
	p[0] = (unsigned char)v;
	p[1] = (unsigned char)(v >> 8);
	p[2] = (unsigned char)(v >> 16);
	p[3] = (unsigned char)(v >> 24);
}

static int32_t get32(const unsigned char *p)
{
	return (int32_t)(p[0] | p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
}

/* written at most every 30 s (the disk is slow), and when the account ends */
static void state_save(ECN *n, int now)
{
	unsigned char b[20];
	if (!n->have_state || !n->state_dirty)
		return;
	if (!now && n->h->ms() - n->state_saved < 30000UL)
		return;
	memcpy(b, "TGS1", 4);
	put32(b + 4, n->pts);
	put32(b + 8, n->qts);
	put32(b + 12, n->date);
	put32(b + 16, n->seq);
	if (n->h->save)
		n->h->save(STATEFILE, b, sizeof b);
	n->state_dirty = 0;
	n->state_saved = n->h->ms();
}

static void state_load(ECN *n)
{
	long len = 0;
	unsigned char *b = n->h->load ? (unsigned char *)n->h->load(STATEFILE, &len) : 0;
	if (b && len == 20 && !memcmp(b, "TGS1", 4)) {
		n->pts = get32(b + 4);
		n->qts = get32(b + 8);
		n->date = get32(b + 12);
		n->seq = get32(b + 16);
		n->have_state = 1;
	}
	free(b);
}

/* a newer pts from an update: kept (the gap check comes with getDifference's own) */
static void pts_seen(ECN *n, int32_t pts)
{
	if (n->have_state && pts > n->pts) {
		n->pts = pts;
		n->state_dirty = 1;
	}
}

/* updates.State: pts, qts, date, seq */
static void read_state(ECN *n, TLR *r)
{
	TLOBJ o;
	if (tl_open(&o, r, TLT_updates_State) || o.ctor != TLC_updates_state)
		return;
	tl_field(&o, TLF_updates_state_pts);
	n->pts = (int32_t)tlr_int(r);
	n->qts = (int32_t)tlr_int(r);
	n->date = (int32_t)tlr_int(r);
	n->seq = (int32_t)tlr_int(r);
	o.next = TLF_updates_state_unread_count;
	tl_close(&o);
	n->have_state = !r->err;
	n->state_dirty = 1;
}

static void get_difference(ECN *n)
{
	unsigned char b[32];
	TLW w;
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_updates_getDifference);
	tlw_int(&w, 0);				/* flags: no limits */
	tlw_int(&w, (uint32_t)n->pts);
	tlw_int(&w, (uint32_t)n->date);
	tlw_int(&w, (uint32_t)n->qts);
	api_call(n, R_DIFF, b, tlw_len(&w));
}

static void get_state(ECN *n)
{
	unsigned char b[8];
	TLW w;
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_updates_getState);
	api_call(n, R_STATE, b, tlw_len(&w));
}

static void update_one(ECN *n, TLR *r);

/* updates.Difference: what came while EChat was away, as messages and updates */
static void read_difference(ECN *n, TLR *r)
{
	TLOBJ o;
	TLR msgs, ups;
	uint32_t i, count;
	int slice;
	if (tl_open(&o, r, TLT_updates_Difference))
		return;
	if (o.ctor == TLC_updates_differenceEmpty) {
		tl_field(&o, TLF_updates_differenceEmpty_date);
		n->date = (int32_t)tlr_int(r);
		n->seq = (int32_t)tlr_int(r);
		n->state_dirty = 1;
		return;
	}
	if (o.ctor == TLC_updates_differenceTooLong) {	/* too much: the chat list and history are asked afresh */
		tl_field(&o, TLF_updates_differenceTooLong_pts);
		n->pts = (int32_t)tlr_int(r);
		n->state_dirty = 1;
		return;
	}
	slice = o.ctor == TLC_updates_differenceSlice;
	tl_field(&o, TLF_updates_difference_new_messages);	/* the same places in both */
	msgs = *r;
	tl_field(&o, TLF_updates_difference_other_updates);
	ups = *r;
	tl_field(&o, TLF_updates_difference_chats);
	if (tg_read_chats(&n->peers, r))
		return;
	tl_took(&o);
	tl_field(&o, TLF_updates_difference_users);
	if (tg_read_users(&n->peers, r))
		return;
	tl_took(&o);
	tl_field(&o, TLF_updates_difference_state);
	read_state(n, r);
	if (tlr_int(&msgs) == 0x1cb5c415UL) {
		count = tlr_int(&msgs);
		for (i = 0; i < count && !msgs.err; i++) {
			TG_MSG m;
			int k = tg_read_message(&msgs, &m);
			if (k < 0)
				break;
			if (k)
				emit_msg(n, &m);
		}
	}
	if (tlr_int(&ups) == 0x1cb5c415UL) {
		count = tlr_int(&ups);
		for (i = 0; i < count && !ups.err; i++)
			update_one(n, &ups);
	}
	if (slice)
		get_difference(n);		/* more to come */
	else
		n->state_due = 1;		/* saved in a turn of its own (tg_step) */
}

static void update_one(ECN *n, TLR *r)
{
	TLOBJ o;
	if (tl_open(&o, r, TLT_Update))
		return;
	if (o.ctor == TLC_updateNewMessage || o.ctor == TLC_updateNewChannelMessage) {
		TG_MSG m;
		tl_field(&o, 0);
		if (tg_read_message(r, &m) == 1) {
			SENT *s;
			int i;
			if (m.out)		/* one of ours: its pending copy goes */
				for (i = 0; i < SENTS; i++) {
					s = &n->sent[i];
					if (s->text && s->peer == m.peer && m.tlen == strlen(s->text) &&
					    !memcmp(s->text, m.text, m.tlen)) {
						sent_drop(s);
						break;
					}
				}
			emit_msg(n, &m);
		}
		tl_took(&o);
		if (o.ctor == TLC_updateNewMessage && tl_field(&o, TLF_updateNewMessage_pts)) {
			pts_seen(n, (int32_t)tlr_int(r));
			tl_took(&o);
		}
	} else if (o.ctor == TLC_updateLoginToken) {
		if (n->qr_on)		/* scanned: asked again, the answer is the authorization */
			qr_export(n);
	} else if (o.ctor == TLC_updateMessageID) {
		tl_field(&o, TLF_updateMessageID_id);
		tlr_int(r);
		tl_took(&o);
	}
	tl_close(&o);
}

/* Updates, pushed or a call's answer; sent: the request's SENT for updateShortSentMessage */
static void updates(ECN *n, TLR *r, SENT *sent)
{
	TLOBJ o;
	TG_MSG m;
	uint32_t i, count, ulen;
	if (tl_open(&o, r, TLT_Updates))
		return;
	memset(&m, 0, sizeof m);
	switch (o.ctor) {
	case TLC_updateShortMessage:
	case TLC_updateShortChatMessage: {
		int chat = o.ctor == TLC_updateShortChatMessage;
		m.out = tl_field(&o, chat ? TLF_updateShortChatMessage_out : TLF_updateShortMessage_out);
		tl_field(&o, chat ? TLF_updateShortChatMessage_id : TLF_updateShortMessage_id);
		m.id = tlr_int(r);
		tl_took(&o);
		if (chat) {
			tl_field(&o, TLF_updateShortChatMessage_from_id);
			m.from = tlr_long(r);
			m.from_kind = 'u';
			tl_took(&o);
			tl_field(&o, TLF_updateShortChatMessage_chat_id);
			m.peer = tlr_long(r);
			m.kind = 'g';
			tl_took(&o);
		} else {
			tl_field(&o, TLF_updateShortMessage_user_id);
			m.peer = tlr_long(r);
			m.kind = 'u';
			m.from = m.peer;
			m.from_kind = m.out ? 0 : 'u';
			tl_took(&o);
		}
		tl_field(&o, chat ? TLF_updateShortChatMessage_message : TLF_updateShortMessage_message);
		m.text = (const char *)tlr_bytes(r, &ulen);
		m.tlen = m.text ? ulen : 0;
		tl_took(&o);
		tl_field(&o, chat ? TLF_updateShortChatMessage_pts : TLF_updateShortMessage_pts);
		pts_seen(n, (int32_t)tlr_int(r));
		tl_took(&o);
		tl_field(&o, chat ? TLF_updateShortChatMessage_date : TLF_updateShortMessage_date);
		m.date = (int32_t)tlr_int(r);
		tl_took(&o);
		if (!r->err)
			emit_msg(n, &m);
		break;
	}
	case TLC_updateShort:
		tl_field(&o, TLF_updateShort_update);
		update_one(n, r);
		tl_took(&o);
		break;
	case TLC_updates:
	case TLC_updatesCombined: {
		TLR ups;
		int comb = o.ctor == TLC_updatesCombined;
		tl_field(&o, comb ? TLF_updatesCombined_updates : TLF_updates_updates);
		ups = *r;
		tl_field(&o, comb ? TLF_updatesCombined_users : TLF_updates_users);
		if (tg_read_users(&n->peers, r))
			return;
		tl_took(&o);
		tl_field(&o, comb ? TLF_updatesCombined_chats : TLF_updates_chats);
		if (tg_read_chats(&n->peers, r))
			return;
		tl_took(&o);
		if (tlr_int(&ups) != 0x1cb5c415UL)
			return;
		count = tlr_int(&ups);
		for (i = 0; i < count && !ups.err; i++)
			update_one(n, &ups);
		break;
	}
	case TLC_updateShortSentMessage:
		tl_field(&o, TLF_updateShortSentMessage_id);
		m.id = tlr_int(r);
		tl_took(&o);
		tl_field(&o, TLF_updateShortSentMessage_pts);
		pts_seen(n, (int32_t)tlr_int(r));
		tl_took(&o);
		tl_field(&o, TLF_updateShortSentMessage_date);
		m.date = (int32_t)tlr_int(r);
		tl_took(&o);
		if (sent && !r->err)
			sent_confirmed(n, sent, m.id, m.date);
		break;
	default:		/* updatesTooLong and the rest: the difference comes in a later step */
		break;
	}
	tl_close(&o);
}

static void list_done(ECN *n);
static void page_done(ECN *n, int tag, int rows);
static void ads_answer(ECN *n, TLR *r);
static void ads_ask(ECN *n, const char *chat);

static void emit_chat(void *u, const ECN_CHAT *c)
{
	ECN *n = u;
	ECN_EVENT ev;
	memset(&ev, 0, sizeof ev);
	ev.type = ECN_EV_CHAT;
	ev.chat = *c;
	push(n, &ev);
}

/* ---------------- big answers, read in slices ---------------- */

static void job_error(ECN *n, int what)
{
	if (what == TG_JOB_DIFF)
		say(n, "a difference EChat can't read");	/* (as before: the next one catches up) */
	else
		event_text(n, ECN_EV_ERROR, what == TG_JOB_DIALOGS ? "Telegram: a chat list EChat can't read."
							      : "Telegram: messages EChat can't read.");
}

static void diff_state(void *u, TLR *r)
{
	read_state(u, r);
}

static void diff_update(void *u, TLR *r)
{
	update_one(u, r);
}

/* a difference read whole: more asked for (a slice), or the state saved */
static void diff_done(ECN *n, const TG_JOB *j)
{
	if (j->o.ctor == TLC_updates_differenceSlice)
		get_difference(n);		/* more to come */
	else
		n->state_due = 1;		/* saved in a turn of its own (tg_step) */
}

/* an empty or too long difference: nothing to read in slices */
static void diff_small(ECN *n, TG_JOB *j)
{
	TLR *r = &j->r;
	if (j->o.ctor == TLC_updates_differenceEmpty) {
		tl_field(&j->o, TLF_updates_differenceEmpty_date);
		n->date = (int32_t)tlr_int(r);
		n->seq = (int32_t)tlr_int(r);
		n->state_dirty = 1;
	} else if (j->o.ctor == TLC_updates_differenceTooLong) {	/* too much: the chat list and history are asked afresh */
		tl_field(&j->o, TLF_updates_differenceTooLong_pts);
		n->pts = (int32_t)tlr_int(r);
		n->state_dirty = 1;
	}
}

/* a job begun on its bytes: 1 with items to read in slices; 0 or -1 (the
   job then done with) when there are none or they don't fit */
static int job_start(ECN *n, TG_JOB *j, int what, const uint8_t *data, size_t len, uint8_t *own)
{
	int k;
	if (what == TG_JOB_DIALOGS)
		n->peers.now = n->h->now() + n->home.m.time_offset;
	k = tg_job_begin(j, what, data, len, own);
	j->state = diff_state;
	j->update = diff_update;
	if (k < 0)
		job_error(n, what);
	else if (!k && what == TG_JOB_DIFF && !j->err)
		diff_small(n, j);
	return k;
}

/* the chat list, a chat's history or a difference: queued to be read in
   slices (job_slices), its bytes taken (own, malloc'd, or copied from
   data); read whole at once only when the queue is full or there is no
   memory */
static void job_add(ECN *n, int what, const uint8_t *data, size_t len, uint8_t *own)
{
	TG_JOB *j = n->njob < JOBS ? malloc(sizeof *j) : 0;
	int tag = n->job_tag, k = 0;
	if (j && !own && (own = malloc(len ? len : 1)) != 0) {
		memcpy(own, data, len);
		data = own;
	}
	if (!j || !own) {
		TLR r;
		free(j);
		tlr_init(&r, data, len);
		if (what == TG_JOB_DIALOGS)
			n->peers.now = n->h->now() + n->home.m.time_offset;
		if (what == TG_JOB_DIFF)
			read_difference(n, &r);
		else if ((k = what == TG_JOB_DIALOGS ? tg_read_dialogs(&n->peers, &r, emit_chat, n)
						     : tg_read_history(&n->peers, &r, emit_msg, n)) < 0)
			job_error(n, what);
		if (what == TG_JOB_DIALOGS)
			list_done(n);
		else if (what == TG_JOB_HISTORY)
			page_done(n, tag, k);
		free(own);
		return;
	}
	if ((k = job_start(n, j, what, data, len, own)) <= 0) {
		if (what == TG_JOB_DIALOGS)
			list_done(n);
		else if (what == TG_JOB_HISTORY)
			page_done(n, tag, k < 0 ? -1 : 0);
		tg_job_free(j);
		free(j);
		return;
	}
	j->tag = tag;
	n->job[n->njob++] = j;
}

/* a packed answer (gzip_packed) queued: unpacked in a turn of its own
   (job_slices), then read like the rest; at once when the queue is full */
static void job_add_packed(ECN *n, int what, const uint8_t *z, size_t len)
{
	TG_JOB *j = n->njob < JOBS ? calloc(1, sizeof *j) : 0;
	uint8_t *copy = j ? malloc(len ? len : 1) : 0;
	if (!copy) {
		SBUF b;
		free(j);
		sb_init(&b);
		if (inflate_gzip(z, (long)len, &b, MTP_MAXPACKET * 4L) == 1 && b.len >= 4) {
			job_add(n, what, (uint8_t *)b.s, (size_t)b.len, (uint8_t *)b.s);
		} else {
			event_text(n, ECN_EV_ERROR, "Telegram: a packed answer EChat can't unpack.");
			if (what == TG_JOB_DIALOGS)
				list_done(n);
			else if (what == TG_JOB_HISTORY)
				page_done(n, n->job_tag, -1);
		}
		return;
	}
	memcpy(copy, z, len);
	j->what = what;
	j->tag = n->job_tag;
	j->phase = TG_JOB_DONE;
	n->jz[n->njob] = copy;
	n->jzlen[n->njob] = len;
	n->job[n->njob++] = j;
}

static void unpack_end(ECN *n)
{
	if (n->uz)
		inflate_close(n->uz);
	free(n->uz_out);
	n->uz = 0;
	n->uz_out = 0;
	n->uz_n = n->uz_max = 0;
}

/* the first job in the queue done with: the rest move up */
static void job_drop(ECN *n)
{
	if (n->job[0]->what == TG_JOB_DIALOGS)
		list_done(n);
	else if (n->job[0]->what == TG_JOB_HISTORY)
		page_done(n, n->job[0]->tag, n->job[0]->err ? -1 : n->job[0]->rows);
	unpack_end(n);
	tg_job_free(n->job[0]);
	free(n->job[0]);
	free(n->jz[0]);
	n->njob--;
	memmove(n->job, n->job + 1, sizeof *n->job * (size_t)n->njob);
	memmove(n->jz, n->jz + 1, sizeof *n->jz * (size_t)n->njob);
	memmove(n->jzlen, n->jzlen + 1, sizeof *n->jzlen * (size_t)n->njob);
	n->jz[n->njob] = 0;
}

/* gzip's wrapper (RFC 1952) taken off: where the DEFLATE data is and the
   unpacked size the trailer gives; 0, or -1 */
static int gzip_raw(const uint8_t *in, size_t n, const uint8_t **raw, size_t *rawlen, unsigned long *isize)
{
	const uint8_t *p = in, *end = in + n;
	int flg;
	if (n < 18 || p[0] != 0x1f || p[1] != 0x8b || p[2] != 8)
		return -1;
	flg = p[3];
	p += 10;
	if (flg & 4) {				/* FEXTRA */
		if (end - p < 2)
			return -1;
		p += 2 + (p[0] | (p[1] << 8));
	}
	if (flg & 8)				/* FNAME */
		while (p < end && *p++)
			;
	if (flg & 16)				/* FCOMMENT */
		while (p < end && *p++)
			;
	if (flg & 2)				/* FHCRC */
		p += 2;
	if (p >= end || end - p < 8)
		return -1;
	*raw = p;
	*rawlen = (size_t)(end - p - 8);
	*isize = end[-4] | (unsigned long)end[-3] << 8 | (unsigned long)end[-2] << 16 | (unsigned long)end[-1] << 24;
	return 0;
}

static int unpack_get(void *u, unsigned char *buf, long want)
{
	ECN *n = u;
	size_t k = n->uz_len - n->uz_pos;
	if (k > (size_t)want)
		k = (size_t)want;
	memcpy(buf, n->uz_in + n->uz_pos, k);
	n->uz_pos += k;
	return (int)k;
}

#define UNPACK_PIECE 512L		/* unpacked between looks at the clock */

/* the first job's answer unpacked, a piece at a time for at most about ms
   (common's inflate_read), and once whole, the job begun */
static void job_unpack(ECN *n, unsigned ms)
{
	TG_JOB *j = n->job[0];
	unsigned long t0 = n->h->ms();
	int what = j->what;
	if (!n->uz) {
		unsigned long isize;
		if (gzip_raw(n->jz[0], n->jzlen[0], &n->uz_in, &n->uz_len, &isize) || isize < 4 ||
		    isize > MTP_MAXPACKET * 4UL || isize / 1032 > n->jzlen[0] ||
		    (n->uz_out = malloc((size_t)isize)) == 0 || (n->uz = inflate_open(unpack_get, n)) == 0)
			goto bad;
		n->uz_pos = n->uz_n = 0;
		n->uz_max = (size_t)isize;
	}
	for (;;) {
		long want = (long)(n->uz_max - n->uz_n), got;
		unsigned char more;
		if (!want) {		/* all the trailer said: the data must end here */
			if (inflate_read(n->uz, &more, 1) != 0)
				goto bad;
			break;
		}
		got = inflate_read(n->uz, n->uz_out + n->uz_n, want < UNPACK_PIECE ? want : UNPACK_PIECE);
		if (got <= 0)
			goto bad;	/* damaged, or shorter than the trailer said */
		n->uz_n += (size_t)got;
		if (n->h->ms() - t0 >= ms)
			return;
	}
	/* whole: the job takes the bytes */
	{
		uint8_t *own = n->uz_out;
		size_t len = n->uz_n;
		n->uz_out = 0;
		unpack_end(n);
		free(n->jz[0]);
		n->jz[0] = 0;
		int tag = j->tag, k;
		k = job_start(n, j, what, own, len, own);
		j->tag = tag;
		if (k <= 0)
			job_drop(n);
	}
	return;
bad:
	event_text(n, ECN_EV_ERROR, "Telegram: a packed answer EChat can't unpack.");
	j->err = 1;
	job_drop(n);
}

/* the queued answers read, an item at a time: unpacked and read for at
   most about half of ms (the host's own work on what is given out comes
   in the same turn), and once an answer is read whole, its rows (or
   messages) given out for at most about ms, starting in a turn of their
   own: the host puts its window in order and draws it once a turn, so
   as many go together as the slice allows. Only while the event queue
   has room. */
static void job_slices(ECN *n, unsigned ms)
{
	unsigned long t0 = n->h->ms();
	unsigned read_ms = ms / 2;
	while (n->njob) {
		TG_JOB *j = n->job[0];
		int k, was = j->phase;
		if (n->jz[0]) {
			job_unpack(n, read_ms);
			return;		/* the reading begins in a turn of its own */
		}
		if (n->qn >= QLEN - 1)
			return;		/* the host polls them first */
		k = tg_job_step(j, &n->peers, emit_chat, emit_msg, n);
		if (k <= 0) {
			if (k < 0)
				job_error(n, j->what);
			else if (j->what == TG_JOB_DIFF)
				diff_done(n, j);
			job_drop(n);
			return;		/* the next answer in a turn of its own */
		}
		if (was != TG_JOB_EMIT && (j->phase == TG_JOB_EMIT || n->h->ms() - t0 >= read_ms))
			return;		/* the giving out starts a turn of its own */
		if (was == TG_JOB_EMIT && n->h->ms() - t0 >= ms)
			return;
	}
}

static void jobs_free(ECN *n)
{
	while (n->njob)
		job_drop(n);
}

/* ---------------- what comes ---------------- */

static int tg_list(ECN *n, int off, int cnt);
static void list_first(ECN *n);
static void chatop_answer(ECN *n, TLR *r);
static void chatop_error(ECN *n, const char *msg);
static void resolve_answer(ECN *n, TLR *r);
static void resolve_error(ECN *n, const char *msg);
static void resolve_joined(ECN *n);
static void search_answer(ECN *n, TLR *r, uint64_t serial);
static void signed_out(ECN *n);
static void up_end(ECN *n, const char *why);
static void up_next(ECN *n);
static void tg_stop(ECN *n);
static void handle(ECN *n, CONN *c, TLR *r, uint64_t msg_id, uint32_t seq, int depth);

static void handle_body(ECN *n, CONN *c, const unsigned char *d, size_t len, uint64_t msg_id, uint32_t seq, int depth)
{
	TLR r;
	if (!len)
		return;		/* (the session before this one's: let go, mtp_open_step) */
	tlr_init(&r, d, len);
	handle(n, c, &r, msg_id, seq, depth);
}

static void handle(ECN *n, CONN *c, TLR *r, uint64_t msg_id, uint32_t seq, int depth)
{
	uint32_t id = tlr_int(r);
	REQ *q = 0;
	if ((seq & 1) && c->nack < ACKS)
		c->ack[c->nack++] = msg_id;
	if (id == TL_MSG_CONTAINER && depth == 0) {
		uint32_t i, count = tlr_int(r);
		for (i = 0; i < count && !r->err && i < 1024; i++) {
			uint64_t mid = tlr_long(r);
			uint32_t sq = tlr_int(r), len = tlr_int(r);
			if (r->err || len > (uint32_t)(r->end - r->p) || len % 4) {
				say(n, "a container item that doesn't fit");
				return;
			}
			handle_body(n, c, r->p, len, mid, sq, depth + 1);
			r->p += len;
		}
		return;
	}
	switch (id) {
	case TL_RPC_RESULT: {
		uint32_t inner;
		q = answered(c, tlr_long(r));
		inner = tlr_int(r);
		if (!q)
			break;
		if (inner == (uint32_t)TL_gzip_packed) {	/* a big answer comes packed: unpacked, then read */
			SBUF b;
			uint32_t len;
			const uint8_t *z = tlr_bytes(r, &len);
			int kind = q->kind;
			if (z && (kind == R_DIALOGS || kind == R_HISTORY || kind == R_DIFF)) {
				/* unpacked in turns of their own, then read in slices */
				q->kind = R_NONE;
				c->inited = 1;
				n->job_tag = kind == R_HISTORY ? (int)q->random_id : 0;
				job_add_packed(n, kind == R_DIALOGS ? TG_JOB_DIALOGS : kind == R_HISTORY ? TG_JOB_HISTORY
								  : TG_JOB_DIFF, z, len);
				n->job_tag = 0;
				break;
			}
			sb_init(&b);
			if (z && inflate_gzip(z, (long)len, &b, MTP_MAXPACKET * 4L) == 1 && b.len >= 4) {
				TLR u;
				uint32_t id2;
				tlr_init(&u, b.s, (size_t)b.len);
				id2 = tlr_int(&u);
				u.p -= 4;		/* the readers take the object from its id */
				q->kind = R_NONE;
				c->inited = 1;
				if (kind == R_SEND) {
					updates(n, &u, sent_find(n, q->random_id));
				} else if (kind == R_FILE) {
					photo_answer(n, &u);
				} else if (kind == R_EXPORT) {
					file_import(n, &u);
				} else if (kind == R_IMPORT) {
					file_imported(n);
				} else if (kind == R_REFETCH) {
					photo_refetched(n, &u);
				} else if (kind == R_ADS) {
					ads_answer(n, &u);
				} else if (kind == R_SEARCH) {
					search_answer(n, &u, q->random_id);
				} else if (kind == R_RESOLVE) {
					if (n->rs_what == RS_JOIN || n->rs_what == RS_JOIN_CH)
						resolve_joined(n);
					else
						resolve_answer(n, &u);
				} else if (kind >= R_SENDCODE && kind <= R_CHECKPW) {
					sign_in_answer(n, kind, id2, &u);
				}
			} else {
				q->kind = R_NONE;
				event_text(n, ECN_EV_ERROR, "Telegram: a packed answer EChat can't unpack.");
			}
			sb_free(&b);
			break;
		}
		{
			int kind = q->kind;
			q->kind = R_NONE;
			if (kind >= R_SENDCODE)
				c->inited = 1;		/* answered: initConnection went through */
			if (inner == (uint32_t)TL_rpc_error) {
				char t[160], msg[80];
				uint32_t code = tlr_int(r);
				tlr_string(r, msg, sizeof msg);
				snprintf(t, sizeof t, "rpc_error %lu %s", (unsigned long)code, msg);
				say(n, t);
				if (kind == R_DIALOGS)
					n->list_on = 0;		/* (the next page may be asked again) */
				if (kind == R_HISTORY)
					page_done(n, (int)q->random_id, -1);
				if (kind == R_ADS)
					n->ad_on = 0;	/* (none shown: asked again at the next opening) */
				else if (kind == R_ADSEEN)
					;		/* (a view or a click not taken: logged above, nothing more) */
				else if (kind == R_FILE)
					photo_error(n, (int)code, msg);
				else if (kind == R_REFETCH)
					photo_failed(n, "that photo has to be asked for again");
				else if (kind == R_LOGOUT)
					signed_out(n);		/* the keys go all the same */
				else if (kind == R_UPLOAD && n->up_on)
					up_end(n, msg);
				else if (kind == R_SETCHAT) {
					snprintf(t, sizeof t, "Telegram: that chat's setting couldn't be changed (%s).", msg);
					event_text(n, ECN_EV_ERROR, t);
				} else if (kind == R_CHATOP)
					chatop_error(n, msg);
				else if (kind == R_RESOLVE)
					resolve_error(n, msg);
				else if (kind == R_SEARCH) {
					ECN_EVENT ev;
					memset(&ev, 0, sizeof ev);
					ev.type = ECN_EV_FOUND_END;	/* (nothing found: the search is over) */
					if ((uint64_t)q->random_id == n->sr_serial)
						push(n, &ev);
				}
				else if (kind == R_EXPORT || kind == R_IMPORT) {
					n->exporting = 0;
					photo_failed(n, msg);
				} else if (kind >= R_SENDCODE)
					sign_in_error(n, kind, (int)code, msg);
			} else if (kind == R_SALTS && inner == (uint32_t)TL_future_salts) {
				c->got_salts = 1;
			} else if (kind >= R_SENDCODE && kind <= R_CHECKPW) {
				r->p -= 4;
				sign_in_answer(n, kind, inner, r);
			} else if (kind == R_DIALOGS || kind == R_HISTORY) {
				r->p -= 4;		/* copied: the packet goes once handled */
				n->job_tag = kind == R_HISTORY ? (int)q->random_id : 0;
				job_add(n, kind == R_DIALOGS ? TG_JOB_DIALOGS : TG_JOB_HISTORY, r->p,
					(size_t)(r->end - r->p), 0);
				n->job_tag = 0;
				r->p = r->end;
			} else if (kind == R_STATE) {
				r->p -= 4;
				read_state(n, r);
				n->state_due = 1;	/* saved in a turn of its own (tg_step) */
			} else if (kind == R_DIFF) {
				r->p -= 4;		/* copied: the packet goes once handled */
				job_add(n, TG_JOB_DIFF, r->p, (size_t)(r->end - r->p), 0);
				r->p = r->end;
			} else if (kind == R_SEND) {
				r->p -= 4;
				updates(n, r, sent_find(n, q->random_id));
			} else if (kind == R_FILE) {
				r->p -= 4;
				photo_answer(n, r);
			} else if (kind == R_EXPORT) {
				r->p -= 4;
				file_import(n, r);
			} else if (kind == R_IMPORT) {
				file_imported(n);
			} else if (kind == R_SETCHAT) {
				list_first(n);		/* the rows again, changed */
			} else if (kind == R_CHATOP) {
				r->p -= 4;
				chatop_answer(n, r);
			} else if (kind == R_SEARCH) {
				r->p -= 4;
				search_answer(n, r, q->random_id);
			} else if (kind == R_RESOLVE) {
				r->p -= 4;
				if (n->rs_what == RS_JOIN || n->rs_what == RS_JOIN_CH)
					resolve_joined(n);
				else
					resolve_answer(n, r);
			} else if (kind == R_REFETCH) {
				r->p -= 4;
				photo_refetched(n, r);
			} else if (kind == R_ADS) {
				r->p -= 4;
				ads_answer(n, r);
			} else if (kind == R_LOGOUT) {
				signed_out(n);
			} else if (kind == R_UPLOAD) {
				if (n->up_on)
					up_next(n);	/* the part saved: the next one, or the message */
			}
		}
		break;
	}
	case TL_future_salts:			/* it comes bare too, not in an rpc_result */
		if ((q = answered(c, tlr_long(r))) != 0) {
			q->kind = R_NONE;
			c->got_salts = 1;
		}
		break;
	case TL_pong:
		if ((q = answered(c, tlr_long(r))) != 0) {
			q->kind = R_NONE;
			c->got_pong = 1;
		}
		break;
	case TL_bad_server_salt: {
		uint64_t bad = tlr_long(r);
		tlr_int(r);
		tlr_int(r);
		c->m.salt = tlr_long(r);
		if (!r->err)
			send_again(c, bad);
		break;
	}
	case TL_bad_msg_notification: {
		tlr_long(r);		/* the message refused: all that waits goes again (session_again) */
		uint32_t code;
		tlr_int(r);
		code = tlr_int(r);
		if (code == 16 || code == 17 || code == 32 || code == 33) {
			/* our clock (16, 17: the server's, from its msg_id), or the
			   messages' count (32, 33) after messages refused so: a new
			   session, and what waits sent again in it. (Sent again in
			   the old one, their count had gone on past the refused
			   ones', 33 for each, for good: EChat 0.3 on an Atari whose
			   clock was behind) */
			char t[80];
			if (code == 16 || code == 17) {
				int64_t was = c->m.time_offset;
				mtp_set_offset(&c->m, (int64_t)(msg_id >> 32) - n->h->now());
				snprintf(t, sizeof t, "our clock is off by %ld s: Telegram's taken, a new session",
					 (long)-c->m.time_offset);
				if (c->m.time_offset != was)
					say(n, t);
			} else {
				snprintf(t, sizeof t, "bad_msg_notification %lu: a new session", (unsigned long)code);
				say(n, t);
			}
			session_again(c);
		} else {
			char t[60];
			snprintf(t, sizeof t, "bad_msg_notification %lu", (unsigned long)code);
			say(n, t);
		}
		break;
	}
	case TL_new_session_created:
		tlr_long(r);
		tlr_long(r);
		c->m.salt = tlr_long(r);
		break;
	default:
		if (c == &n->home && tl_ctor_index(id) >= 0 && tl_ctors[tl_ctor_index(id)].type == TLT_Updates) {
			r->p -= 4;		/* pushed: a new message and the like */
			updates(n, r, 0);
		}
		break;
	}
	if (q && q->kind == R_NONE)
		req_free(q);		/* answered: its copy goes (unless the slot went to a new call meanwhile) */
}

/* ---------------- the network's calls ---------------- */

static ECN *tg_create(const ECN_HOST *host)
{
	ECN *n = calloc(1, sizeof *n);
	const char *v;
	if (!n)
		return 0;
	n->h = host;
	now_host = host;
	v = setting(n, "test");
	mtp_init(&n->home.m, 2, v[0] == '1');
	{	/* the account's DC, where it was moved to; else 2 */
		long len = 0;
		unsigned char *b = host->load ? (unsigned char *)host->load(HOMEFILE, &len) : 0;
		if (b && len == 1 && b[0] >= 1 && b[0] <= 5)
			n->home.m.dc = b[0];
		free(b);
	}
#ifdef TG_STANDIN
	n->home.m.standin = setting(n, "standin")[0] == '1';
#endif
	n->home.m.send = t_send;
	n->home.m.ctx = &n->home;
	n->home.m.now = t_now;
	n->home.m.log = host->log;
	n->kind = !strcmp(setting(n, "transport"), "http") ? LINK_HTTP : LINK_TCP;
	dc_address(n, &n->home, n->home.m.dc);
	n->home.budget = 200;
	if (tg_peers_init(&n->peers, 800)) {
		free(n);
		return 0;
	}
	key_load(n, &n->home);
	state_load(n);
	return n;
}

static void tg_destroy(ECN *n)
{
	if (!n)
		return;
	state_save(n, 1);
	if (n->home.linked)
		tg_link_free(&n->home.l);
	if (n->home.lp_linked)
		tg_link_free(&n->home.lp);
	file_close(n);
	memset(&n->file.m, 0, sizeof n->file.m);
	mtp_seal_cancel(&n->home.m);
	jobs_free(n);
	mtp_pool_wipe();
	tg_peers_free(&n->peers);
	if (n->srp) {
		tg_srp_wipe(n->srp);
		free(n->srp);
	}
	{
		int i;
		for (i = 0; i < QLEN; i++) {
			free(n->qtext[i]);
			free(n->qthumb[i]);
		}
		for (i = 0; i < SENTS; i++)
			free(n->sent[i].text);
		for (i = 0; i < REQS; i++)
			req_free(&n->home.req[i]);
		free(n->dl_buf);
		free(n->up_caption);
	}
	memset(&n->home.m, 0, sizeof n->home.m);
	memset(&n->home.job, 0, sizeof n->home.job);
	free(n);
}

static int tg_start(ECN *n)
{
	if (n->home.state != S_IDLE && n->home.state != S_FAILED)
		return ECN_E_STATE;
	n->home.state = S_CONNECT;
	status(n, "Connecting to Telegram...");
	return ECN_OK;
}

static void conn_online(CONN *c)
{
	mtp_open_cancel(&c->m);		/* a packet half opened on the link before */
	mtp_seal_cancel(&c->m);		/* and messages half sealed for it (the calls among them go again) */
	c->rx_ready = 0;
	c->state = S_ONLINE;
	c->got_salts = c->got_pong = 0;
	c->inited = 0;
	check_session(c);
}

static void online(ECN *n)
{
	int i;
	n->said_online = 0;
	conn_online(&n->home);
	if (n->retrying)		/* back after a loss: the calls that waited go again */
		for (i = 0; i < REQS; i++)
			if (n->home.req[i].kind != R_NONE && n->home.req[i].kind != R_SALTS &&
			    n->home.req[i].kind != R_PING && n->home.req[i].n)
				send_msg(&n->home, req_body(&n->home.req[i]), n->home.req[i].n, 1, &n->home.req[i].id,
					 &n->home.req[i].cid);
}

/* the file connection closed: its buffers freed, its key kept */
static void file_close(ECN *n)
{
	CONN *c = &n->file;
	int i;
	if (c->linked)
		tg_link_free(&c->l);
	c->linked = 0;
	c->state = S_IDLE;
	mtp_seal_cancel(&c->m);
	for (i = 0; i < REQS; i++)
		req_free(&c->req[i]);
	memset(c->req, 0, sizeof c->req);
	c->nack = 0;
	memset(&c->job, 0, sizeof c->job);
}

/* the file connection failed: closed, and the photo coming through it with it */
static void file_failed(ECN *n, const char *why)
{
	char t[160];
	snprintf(t, sizeof t, "the file connection: %s", why ? why : "?");
	say(n, t);
	file_close(n);
	if (n->dl_on)
		photo_failed(n, "the photo's data center can't be reached");
}

static void conn_failed(ECN *n, CONN *c, const char *why)
{
	if (c == &n->home)
		failed(n, why);
	else
		file_failed(n, why);
}

/* a connection's key exchange in slices, for at most about ms */
static void key_slices(ECN *n, CONN *c, unsigned ms)
{
	unsigned long t0 = n->h->ms();
	for (;;) {
		unsigned char *p = 0;
		size_t len = 0;
		unsigned long t1, took;
		int r;
		if (mtp_key_waits(&c->job) && !tg_link_packet(&c->l, &p, &len))
			return;
		t1 = n->h->ms();
		r = mtp_key_step(&c->m, &c->job, p, len, c->budget);
		took = n->h->ms() - t1;
		/* the factoring's steps fitted to the slice */
		if (!p && r == MTP_K_MORE) {
			if (took < ms / 2 && c->budget < 1000000)
				c->budget *= 2;
			else if (took > ms && c->budget > 50)
				c->budget /= 2;
		}
		if (p)
			tg_link_drop(&c->l);
		if (r < 0) {
			conn_failed(n, c, c->m.err);
			return;
		}
		if (r == MTP_K_DONE) {
			char t[80];
			snprintf(t, sizeof t, "DC %d's key took %lu ms", c->m.dc, n->h->ms() - c->t_key);
			say(n, t);
			c->authed = 0;		/* a new key: no authorization yet */
			key_save(n, c);
			if (c == &n->home)
				online(n);
			else
				conn_online(c);
			return;
		}
		if (n->h->ms() - t0 >= ms)
			return;
	}
}

/* a received packet's decryption and msg_key hash, in slices of this many
   bytes (TLS.OVL's AES-IGE about 18 us a byte on a Falcon, its SHA-256
   about 20: some 20 ms a slice), so that a 64 KB file part is many short
   turns instead of seconds in one. A packet of more than one slice is
   handled in the turn after its last slice, and so is one whose opening
   took half the turn's time (an update of a slice, its key's schedule
   with it: 21 ms, then unpacked and read, 50 ms together on a Falcon) */
#define RX_SLICE 512

/* the packet being opened (or opened, its body waiting for the next turn)
   is still at the head of its link */
static int rx_head(CONN *c)
{
	unsigned char *p;
	size_t len;
	return (c->rx_l == &c->l || (c->lp_linked && c->rx_l == &c->lp)) && tg_link_packet(c->rx_l, &p, &len) &&
	       p == c->rx_pkt;
}

/* a connection's packets read and handled, a big one a slice a turn, within
   about ms; 0, or -1 when it failed */
static int conn_read(ECN *n, CONN *c, unsigned ms)
{
	unsigned char *p, *body;
	size_t len, blen;
	unsigned long t0 = n->h->ms();
	TG_LINK *l;
	int r, big;
	for (;;) {
		if (c->state != S_ONLINE)
			break;
		if ((c->m.rx.on || c->rx_ready) && !rx_head(c)) {
			mtp_open_cancel(&c->m);
			c->rx_ready = 0;
		}
		if (c->rx_ready) {	/* opened and checked at the end of the turn before: handled now */
			c->rx_ready = 0;
			handle_body(n, c, c->rx_body, c->rx_blen, c->m.in_msg_id, c->m.in_seq, 0);
			tg_link_drop(c->rx_l);
			if (n->h->ms() - t0 >= ms / 2)
				break;
			continue;
		}
		if (!c->m.rx.on) {
			if (n->h->ms() - t0 >= ms / 2)
				break;
			if (!tg_link_packet(&c->l, &p, &len)) {	/* the call link's, then the poll's */
				if (!c->lp_linked || !tg_link_packet(&c->lp, &p, &len))
					break;
				l = &c->lp;
			} else {
				l = &c->l;
			}
			c->rx_l = l;
			c->rx_pkt = p;
			if (mtp_open_begin(&c->m, p, len)) {
				tg_link_drop(l);
				conn_failed(n, c, c->m.err);
				return -1;
			}
		}
		l = c->rx_l;
		big = c->m.rx.len > RX_SLICE;
		r = mtp_open_step(&c->m, RX_SLICE, &body, &blen);
		if (r < 0) {
			tg_link_drop(l);
			conn_failed(n, c, c->m.err);
			return -1;
		}
		if (r == 1 && !big && n->h->ms() - t0 >= ms / 2)
			big = 1;		/* (its opening took the turn: as a big one's) */
		if (big)
			n->rx_sliced = 1;	/* this turn's time is the packet's */
		if (r == 1 && big) {		/* its last slice: what it says, the next turn */
			c->rx_ready = 1;
			c->rx_body = body;
			c->rx_blen = blen;
			break;
		}
		if (r == 0) {
			if (n->h->ms() - t0 >= ms / 2)
				break;
			continue;
		}
		handle_body(n, c, body, blen, c->m.in_msg_id, c->m.in_seq, 0);
		tg_link_drop(l);
	}
	/* the acknowledgments sealed (TLS.OVL's hash and cipher, some 10 ms
	   on a Falcon) in a turn that hasn't gone on a packet already, unless
	   they pile up */
	if (n->h->ms() - t0 >= ms / 2)
		n->rx_spent = 1;
	if (!n->rx_spent || c->nack >= ACKS / 2)
		send_acks(c);
	return 0;
}

/* the messages being sealed (a file's part: msg_key's SHA-256, then its
   AES-IGE), in slices of this many bytes, about 10 ms each on a Falcon
   (TLS.OVL's SHA-256 about 20 us a byte, its AES-IGE about 18): as a rule
   one a turn (more only while a quarter of the turn hasn't gone: a faster
   machine), and one only in a turn that has opened a slice of a packet that
   came. A message goes to the link at its last slice, and from there
   LINK_WRITE bytes a step (tg_link.c) */
#define TX_SLICE 512

static void seal_slices(ECN *n, CONN *c, unsigned ms)
{
	unsigned long t0 = n->h->ms();
	int busy = n->rx_sliced, r;
	n->rx_sliced = 1;		/* this turn's time is the message's */
	do
		r = mtp_seal_step(&c->m, TX_SLICE);
	while (r > 0 && !busy && n->h->ms() - t0 < ms / 4);
	if (r < 0)
		conn_failed(n, c, c->m.err);
}

static void session_slices(ECN *n, unsigned ms)
{
	if (conn_read(n, &n->home, ms))
		return;
	state_save(n, 0);
	if (n->home.got_salts && n->home.got_pong && !n->said_online) {
		int back = n->retrying;		/* back after a lost line: not a new sign-in */
		char t[80];
		snprintf(t, sizeof t, "online: salts and pong came, %lu ms after the try began",
			 n->h->ms() - n->home.t_start);
		say(n, t);
		n->said_online = 1;
		n->retrying = 0;
		n->backoff = 0;
		if (back && n->signed_in) {
			status(n, "Signed in");
			catch_up(n);		/* what came meanwhile: getDifference */
			goto said;
		}
		status(n, "Online");
		if (!setting(n, "api_id")[0]) {
			event_text(n, ECN_EV_ERROR,
				   "Telegram: signing in needs your own API ID and API hash: get them at "
				   "my.telegram.org > API development tools and type them in Settings > Telegram.");
		} else if (n->signed_in) {
			status(n, "Signed in");
			ask(n, ECN_ASK_NONE, "");
			catch_up(n);
		} else if (n->qr_miglen) {
			qr_import(n);
		} else if (n->resend_code && n->phone[0]) {
			n->resend_code = 0;	/* moved: the code asked for here, the number as given */
			send_code(n);
		} else {
			ask(n, ECN_ASK_PHONE, "");
		}
	}
said:
	if (n->srp_on)
		srp_slices(n, 20);
	if (n->qr_on && !n->signed_in && (long)(n->h->ms() - n->qr_next) >= 0)
		qr_export(n);		/* the token's end: a new one, a new code on the screen */
	if (n->kind == LINK_HTTP && n->home.lp_linked && tg_link_idle(&n->home.lp))
		http_wait(&n->home);
}

/* a kept key Telegram no longer knows (-404): a new one */
static void key_refused(ECN *n, CONN *c)
{
	say(n, "the kept key was refused: a new one");
	c->m.have_key = 0;
	c->authed = 0;
	c->l.err = c->lp.err = 0;
	tg_link_close(&c->l);
	if (c->lp_linked)
		tg_link_close(&c->lp);
	c->state = S_CONNECT;
}

/* a connection's turn: connected, its key made or taken, its packets
   read; 0, or -1 when it isn't up (yet) */
static int conn_step(ECN *n, CONN *c, unsigned ms)
{
	int home = c == &n->home;
	if (c->state == S_CONNECT) {
		char t[120];
		snprintf(t, sizeof t, "%s connection to DC %d (%s) over %s, %s", home ? "the" : "a file",
			 c->m.dc, c->m.test ? "test" : "Telegram's own", n->kind == LINK_HTTP ? "HTTP, port 80" : "TCP",
			 c->m.have_key ? "with the kept key" : "a new key to make");
		say(n, t);
		c->t_start = n->h->ms();
		if (!c->linked) {
			if (tg_link_init(&c->l, n->h, n->kind, c->server)) {
				conn_failed(n, c, "there isn't the memory for the connection");
				return -1;
			}
			c->linked = 1;
		}
		if (c->m.have_key) {
			mtp_new_session(&c->m);
			if (home)
				online(n);
			else
				conn_online(c);
		} else {
			c->t_key = n->h->ms();
			if (mtp_key_begin(&c->m, &c->job, MTP_DH_EXP_BITS)) {
				conn_failed(n, c, c->m.err);
				return -1;
			}
			c->state = S_KEY;
			if (home)
				status(n, "Making this Atari's key with Telegram (once)...");
		}
	}
	if (c->state != S_KEY && c->state != S_ONLINE)
		return -1;
	if (home && n->kind == LINK_HTTP && c->state == S_ONLINE) {
		if (!c->lp_linked) {
			if (tg_link_init(&c->lp, n->h, n->kind, c->server)) {
				conn_failed(n, c, "there isn't the memory for the connection");
				return -1;
			}
			c->lp_linked = 1;
		}
		if (tg_link_step(&c->lp)) {
			if (c->lp.err == -404) {
				key_refused(n, c);
				return -1;
			}
			conn_failed(n, c, c->lp.why);
			return -1;
		}
	}
	{
		/* an answer due: the key exchange's step, or a call not yet
		   answered (tg_link's timeout; an ack has none) */
		int i, due = c->state == S_KEY ? 2 : 0;
		for (i = 0; i < REQS && !due; i++)
			due = c->req[i].kind != R_NONE;
		tg_link_expect(&c->l, due);
	}
	if (tg_link_step(&c->l)) {
		if (c->l.err == -404 && c->state == S_ONLINE) {
			key_refused(n, c);
			return -1;
		}
		conn_failed(n, c, c->l.why);
		return -1;
	}
	if (c->l.probe_due) {
		/* a long silence while an answer is due (tg_link_step): a ping,
		   which a live server answers at once */
		unsigned char b[16];
		TLW w;
		c->l.probe_due = 0;
		tlw_init(&w, b, sizeof b);
		tlw_int(&w, (uint32_t)TL_ping_delay_disconnect);
		tlw_long(&w, 0x41455241ULL);		/* "AERA" */
		tlw_int(&w, 75);
		send_req(c, R_PING, b, tlw_len(&w));
	}
	if (c->state == S_KEY)
		key_slices(n, c, ms ? ms : 20);
	else if (home)
		session_slices(n, ms ? ms : 20);
	else if (conn_read(n, c, ms ? ms : 20))
		return -1;
	/* a message's sealing (a file's part: 10 ms a slice) not in a turn
	   whose reading took its time already (an answer handled, the next
	   part made), unless it waited the turn before */
	if (c->state == S_ONLINE && c->m.ntx) {
		if (n->rx_spent && !c->seal_waited)
			c->seal_waited = 1;
		else {
			c->seal_waited = 0;
			seal_slices(n, c, ms ? ms : 20);
		}
	}
	if ((c->state == S_KEY || c->state == S_ONLINE) && tg_link_step(&c->l)) {
		conn_failed(n, c, c->l.why);
		return -1;
	}
	return c->state == S_ONLINE ? 0 : -1;
}

/* the file connection's turn: up, the account's authorization brought from
   home (auth.exportAuthorization there, auth.importAuthorization here, once
   and kept with the key), the photo's parts asked for; closed after 60 s
   with nothing to fetch */
static void file_step(ECN *n, unsigned ms)
{
	CONN *c = &n->file;
	int i, waiting = 0;
	if (c->state == S_IDLE)
		return;
	if (conn_step(n, c, ms))
		return;
	for (i = 0; i < REQS; i++)
		waiting |= c->req[i].kind != R_NONE && c->req[i].kind != R_SALTS && c->req[i].kind != R_PING;
	if (n->dl_on && n->dl_conn == DL_WAIT && c->got_salts && c->m.dc == n->dl.dc) {
		if (c->authed) {
			n->dl_conn = DL_FILE;
			photo_part(n);
		} else if (!n->exporting) {
			unsigned char b[16];
			TLW w;
			tlw_init(&w, b, sizeof b);
			tlw_int(&w, (uint32_t)TL_auth_exportAuthorization);
			tlw_int(&w, (uint32_t)c->m.dc);
			n->exporting = 1;
			if (api_call(n, R_EXPORT, b, tlw_len(&w)))
				photo_failed(n, "there isn't the memory to ask for the photo");
		}
	}
	if (n->dl_on || waiting)
		c->used = n->h->ms();
	else if (n->h->ms() - c->used > 60000UL) {
		say(n, "the file connection closed: idle");
		file_close(n);
		return;
	}
	/* the poll only while nothing that came is still being read, nor being
	   sealed to go: an answer being opened in slices may be the one awaited,
	   and a call being sealed would queue behind the poll */
	if (n->kind == LINK_HTTP && waiting && tg_link_idle(&c->l) && !c->m.rx.on && !c->rx_ready && !c->m.ntx)
		http_wait(c);
}

static void tg_step(ECN *n, unsigned ms)
{
	now_host = n->h;
	/* turns of their own, which do nothing else: the random pool filled
	   (one call to TLS.OVL), then the big answers read a slice at a time */
	if (mtp_pool_low() && n->home.state != S_IDLE) {
		mtp_pool_fill();
		return;
	}
	if (n->state_due) {
		n->state_due = 0;
		state_save(n, 1);
		return;
	}
	if (n->njob) {
		job_slices(n, ms ? ms : 20);
		return;
	}
	if (n->home.state == S_FAILED && n->retry_at && (long)(n->h->ms() - n->retry_at) >= 0) {
		n->retry_at = 0;
		n->home.state = S_CONNECT;
		status(n, "Connecting to Telegram...");
	}
	if (n->wait_ask && (long)(n->h->ms() - n->wait_until) >= 0) {
		int a = n->wait_ask;		/* the wait is over: the step asked again */
		n->wait_ask = 0;
		n->wait_until = 0;
		ask(n, a, "");
	}
	n->rx_sliced = n->rx_spent = 0;
	if (conn_step(n, &n->home, ms))
		return;
	if (n->rx_sliced)
		return;		/* the turn went on a slice of home's packet: the file connection's next */
	file_step(n, ms);
}

static int tg_poll(ECN *n, ECN_EVENT *ev)
{
	if (!n->qn)
		return 0;
	*ev = n->q[n->qhead];
	n->qlast = n->qhead;
	n->qhead = (n->qhead + 1) % QLEN;
	n->qn--;
	return 1;
}

/* the photo event poll() just gave: its bytes (malloc'd, kept with the
   queue's slot until it is used again) handed over to the core, which
   frees them with tg_free_data */
static void *tg_take_data(ECN *n, const ECN_EVENT *ev)
{
	char *d = n->qtext[n->qlast];
	if (ev->type != ECN_EV_PHOTO || !ev->data || (const unsigned char *)d != ev->data)
		return 0;
	n->qtext[n->qlast] = 0;
	return d;
}

static void tg_free_data(void *data)
{
	free(data);
}

/* phase 1a, step 6 */
/* the answer to an ECN_EV_SIGNIN: the phone number, the code, a new account's name */
static int tg_sign_in(ECN *n, int what, const char *text)
{
	unsigned char b[256];
	TLW w;
	if (n->home.state != S_ONLINE || !n->said_online)
		return ECN_E_STATE;
	if (n->wait_until) {			/* nothing sent again before the pause is over (DESIGN 3.6) */
		long left = (long)(n->wait_until - n->h->ms());
		if (left > 0) {
			ECN_EVENT ev;
			memset(&ev, 0, sizeof ev);
			ev.type = ECN_EV_WAIT;
			ev.seconds = (int)((left + 999) / 1000);
			snprintf(ev.text, sizeof ev.text, "Telegram asks for a pause: %d s", ev.seconds);
			push(n, &ev);
			return ECN_E_NOTYET;
		}
		n->wait_until = 0;
	}
	tlw_init(&w, b, sizeof b);
	switch (what) {
	case ECN_ASK_PASSWORD:			/* two-step verification's password */
		if (!n->srp_have || n->srp_on)
			return ECN_E_STATE;
		if (!n->srp && !(n->srp = malloc(sizeof *n->srp)))
			return ECN_E_MEMORY;
		if (tg_srp_begin(n->srp, text, n->srp_salt1, n->srp_l1, n->srp_salt2, n->srp_l2, n->srp_g, n->srp_p, 256,
				 n->srp_b, n->srp_blen)) {
			char t[160];
			snprintf(t, sizeof t, "Telegram: the password couldn't be checked (%s).", n->srp->why);
			event_text(n, ECN_EV_ERROR, t);
			return ECN_E_STATE;
		}
		n->srp_on = 1;
		n->srp_shown = -1;
		n->srp_budget = 20;
		return ECN_OK;
	case ECN_ASK_QR:			/* a QR code instead of the number and code */
		n->qr_on = 1;
		qr_export(n);
		return ECN_OK;
	case ECN_ASK_PHONE: {
		n->qr_on = 0;
		int i, k = 0;
		for (i = 0; text[i] && k < (int)sizeof n->phone - 1; i++)	/* digits only: "+44 7700 900123" */
			if (text[i] >= '0' && text[i] <= '9')
				n->phone[k++] = text[i];
		n->phone[k] = 0;
		if (k < 5)
			return ECN_E_STATE;
		send_code(n);
		return ECN_OK;
	}
	case ECN_ASK_CODE:
		if (!text[0]) {			/* "send it again": a new sendCode */
			send_code(n);
			return ECN_OK;
		}
		tlw_int(&w, (uint32_t)TL_auth_signIn);
		tlw_int(&w, 1);				/* flags: phone_code there */
		tlw_string(&w, n->phone);
		tlw_string(&w, n->code_hash);
		tlw_string(&w, text);
		return api_call(n, R_SIGNIN, b, tlw_len(&w)) ? ECN_E_MEMORY : ECN_OK;
	case ECN_ASK_NAME: {
		char first[ECN_NAME], *sp;
		snprintf(first, sizeof first, "%s", text);
		sp = strchr(first, ' ');
		if (sp)
			*sp++ = 0;
		tlw_int(&w, (uint32_t)TL_auth_signUp);
		tlw_int(&w, 0);
		tlw_string(&w, n->phone);
		tlw_string(&w, n->code_hash);
		tlw_string(&w, first);
		tlw_string(&w, sp ? sp : "");
		return api_call(n, R_SIGNUP, b, tlw_len(&w)) ? ECN_E_MEMORY : ECN_OK;
	}
	}
	return ECN_E_NOTSUP;
}
/* signed out: the account's state wiped (its keys stay, signed in no more,
   at home and at the file connection's DC), and the number asked for */
static void signed_out(ECN *n)
{
	n->signed_in = 0;
	jobs_free(n);
	list_reset(n);
	n->have_state = 0;
	n->pts = n->qts = n->date = n->seq = 0;
	if (n->h->save) {
		n->h->save(STATEFILE, "", 0);
	}
	key_save(n, &n->home);
	tg_stop(n);
	file_close(n);
	if (n->file.m.have_key && n->file.authed) {
		n->file.authed = 0;
		key_save(n, &n->file);
	}
	n->file.authed = 0;
	memset(n->phone, 0, sizeof n->phone);
	memset(n->code_hash, 0, sizeof n->code_hash);
	status(n, "Signed out");
	ask(n, ECN_ASK_PHONE, "");
}

/* Sign out (auth.logOut): Telegram ends this session for good */
static int tg_sign_out(ECN *n)
{
	unsigned char b[8];
	TLW w;
	if (n->home.state != S_ONLINE || !n->signed_in)
		return ECN_E_STATE;
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_auth_logOut);
	return api_call(n, R_LOGOUT, b, tlw_len(&w)) ? ECN_E_MEMORY : ECN_OK;
}
/* the chat list: its rows come as ECN_EV_CHAT, newest first. offset 0:
   the first page (pinned chats first); offset > 0: the page after the last
   one read, from that page's last dialog that isn't pinned (Telegram's
   rules for messages.getDialogs), until Telegram has no more. One page is
   asked at a time. */
static void list_reset(ECN *n)
{
	n->list_on = n->list_more = n->list_again = n->list_pages = n->list_end = 0;
	n->list_got = 0;
	memset(&n->list_off, 0, sizeof n->list_off);
	n->peers.page.ready = 0;
}

#define LIST_WAIT 60000UL		/* a page not come in this long: asked for no more */

static int list_ask(ECN *n, int more, int cnt)
{
	unsigned char b[64];
	TLW w;
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_messages_getDialogs);
	tlw_int(&w, 0);				/* flags */
	if (more) {
		const TG_PAGE *o = &n->list_off;
		tlw_int(&w, (uint32_t)o->date);
		tlw_int(&w, o->id);
		if (o->kind == 'g') {
			tlw_int(&w, (uint32_t)TL_inputPeerChat);
			tlw_long(&w, o->peer);
		} else {
			tlw_int(&w, (uint32_t)(o->kind == 'u' ? TL_inputPeerUser : TL_inputPeerChannel));
			tlw_long(&w, o->peer);
			tlw_long(&w, o->hash);
		}
	} else {
		tlw_int(&w, 0);			/* offset_date */
		tlw_int(&w, 0);			/* offset_id */
		tlw_int(&w, (uint32_t)TL_inputPeerEmpty);
	}
	tlw_int(&w, (uint32_t)cnt);
	tlw_long(&w, 0);			/* hash */
	if (w.err || api_call(n, R_DIALOGS, b, tlw_len(&w)))
		return ECN_E_MEMORY;
	n->list_on = 1;
	n->list_more = more;
	n->list_cnt = cnt;
	n->list_at = n->h->ms();
	return ECN_OK;
}

static int tg_list(ECN *n, int off, int cnt)
{
	if (n->home.state != S_ONLINE || !n->signed_in)
		return ECN_E_STATE;
	if (cnt <= 0 || cnt > 100)
		cnt = 100;
	if (n->list_on && n->h->ms() - n->list_at < LIST_WAIT) {
		if (off > 0)
			return ECN_E_NOTYET;
		n->list_count = cnt;
		n->list_again = 1;		/* the first page once this one has come */
		return ECN_OK;
	}
	if (off <= 0) {
		n->list_count = cnt;
		return list_ask(n, 0, cnt);
	}
	if (n->list_end)
		return ECN_E_END;
	if (!n->list_pages || !n->list_off.have)
		return ECN_E_NOTYET;		/* the first page first */
	return list_ask(n, 1, cnt);
}

/* the first page again (a chat's setting changed): its rows come changed */
static void list_first(ECN *n)
{
	tg_list(n, 0, n->list_count ? n->list_count : 50);
}

/* a chat-list answer read (or refused, or not to be read): where the next
   page starts, and whether it is the end. The first page asked again
   after later pages were read (a setting's change) moves nothing */
static void list_done(ECN *n)
{
	TG_PAGE *pg = &n->peers.page;
	int more = n->list_more;
	if (!n->list_on)
		return;
	n->list_on = 0;
	if (pg->ready && (more || n->list_pages <= 1)) {
		if (!more)
			n->list_got = 0;
		n->list_got += pg->dialogs;
		n->list_pages = more ? n->list_pages + 1 : 1;
		if (pg->have)
			n->list_off = *pg;
		/* the end: the whole list came (messages.dialogs), a page with
		   fewer dialogs than asked for or none, or a slice's count reached */
		n->list_end = !pg->slice || pg->dialogs < n->list_cnt || !pg->dialogs ||
			      n->list_got >= pg->count || !pg->have;
	}
	pg->ready = 0;
	if (n->list_again) {
		n->list_again = 0;
		list_first(n);
	}
}

/* an InputPeer for a chat's id: 0, or -1 when EChat doesn't know the peer */
static int input_peer(ECN *n, TLW *w, const char *chat, char *kind, uint64_t *id)
{
	TG_PEER *p;
	if (tg_chat_parse(chat, kind, id))
		return -1;
	p = tg_peer(&n->peers, *kind, *id);
	if (*kind == 'g') {
		tlw_int(w, (uint32_t)TL_inputPeerChat);
		tlw_long(w, *id);
		return 0;
	}
	if (!p)
		return -1;
	tlw_int(w, (uint32_t)(*kind == 'u' ? TL_inputPeerUser : TL_inputPeerChannel));
	tlw_long(w, *id);
	tlw_long(w, p->hash);
	return 0;
}

/* a page of a chat's messages asked for (messages.getHistory, newest
   first): count of them before the message offset_id (0: the newest), or
   with add_offset -count those from it on, the oldest first of them; the
   request names its slot in n->hp, for ECN_EV_PAGE */
static int history(ECN *n, const char *chat, int dir, uint32_t offset_id, int cnt)
{
	unsigned char b[96];
	char kind;
	uint64_t id;
	int k;
	TLW w;
	if (n->home.state != S_ONLINE || !n->signed_in)
		return ECN_E_STATE;
	if (cnt <= 0 || cnt > 100)
		cnt = 50;
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_messages_getHistory);
	if (input_peer(n, &w, chat, &kind, &id))
		return ECN_E_STATE;
	tlw_int(&w, offset_id);
	tlw_int(&w, 0);				/* offset_date */
	tlw_int(&w, (uint32_t)(dir == ECN_PAGE_NEWER ? -cnt : 0));	/* add_offset */
	tlw_int(&w, (uint32_t)cnt);
	tlw_int(&w, 0);				/* max_id */
	tlw_int(&w, 0);				/* min_id */
	tlw_long(&w, 0);			/* hash */
	if (api_call(n, R_HISTORY, b, tlw_len(&w)))
		return ECN_E_MEMORY;
	k = n->hp_next;
	n->hp_next = (k + 1) % HPAGES;		/* (a slot whose answer never came is taken again) */
	n->hp[k].kind = kind;
	n->hp[k].peer = id;
	n->hp[k].dir = dir;
	n->hp[k].cnt = cnt;
	last_req->random_id = (uint64_t)(k + 1);
	return ECN_OK;
}

/* a chat's messages, newest first: count of them before the message `before` ("" the newest) */
static int tg_open(ECN *n, const char *chat, const char *before, int cnt)
{
	int older = before && before[0];
	int k = history(n, chat, older ? ECN_PAGE_OLDER : ECN_PAGE_NEWEST, older ? (uint32_t)atol(before) : 0, cnt);
	if (k == ECN_OK && !older)
		ads_ask(n, chat);
	return k;
}

/* ---------------- a channel's sponsored messages (Telegram's terms 3.3) ---------------- */

/* a broadcast channel opened: its sponsored messages asked for, once,
   one call at a time */
static void ads_ask(ECN *n, const char *chat)
{
	unsigned char b[64];
	char kind;
	uint64_t id;
	TG_PEER *p;
	TLW w;
	if (n->ad_on || tg_chat_parse(chat, &kind, &id) || !(p = tg_peer(&n->peers, kind, id)) || p->kind != 'b')
		return;
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_messages_getSponsoredMessages);
	tlw_int(&w, 0);				/* flags: no msg_id */
	if (input_peer(n, &w, chat, &kind, &id) || w.err || api_call(n, R_ADS, b, tlw_len(&w)))
		return;
	n->ad_on = 1;
	snprintf(n->ad_chat, sizeof n->ad_chat, "%s", chat);
}

/* one string field into the block at *p (0-ended), its start given */
static const char *ad_string(TLR *r, char **p, char *end)
{
	uint32_t len;
	const uint8_t *s = tlr_bytes(r, &len);
	char *at = *p;
	if (!s || r->err)
		len = 0;
	if (len > (uint32_t)(end - at - 1))
		len = (uint32_t)(end - at - 1);
	memcpy(at, s ? (const char *)s : "", len);
	at[len] = 0;
	*p = at + len + 1;
	return at;
}

/* messages.sponsoredMessages: its first message given out (ECN_EV_AD) for
   the channel asked about; sponsoredMessagesEmpty: none */
static void ads_answer(ECN *n, TLR *r)
{
	TLOBJ o, m;
	ECN_EVENT ev;
	char *blk, *p, *end;
	int k;
	uint32_t count, rlen;
	const uint8_t *rid;
	n->ad_on = 0;
	if (tl_open(&o, r, TLT_messages_SponsoredMessages))
		return;
	if (o.ctor != TLC_messages_sponsoredMessages || !tl_field(&o, TLF_messages_sponsoredMessages_messages) ||
	    tlr_int(r) != 0x1cb5c415UL || (count = tlr_int(r)) == 0 || r->err) {
		tl_close(&o);
		return;
	}
	if (tl_open(&m, r, TLT_SponsoredMessage) || m.ctor != TLC_sponsoredMessage || n->qn >= QLEN)
		return;
	blk = malloc(2048);
	if (!blk)
		return;
	p = blk;
	end = blk + 2048;
	memset(&ev, 0, sizeof ev);
	ev.type = ECN_EV_AD;
	snprintf(ev.msg.chat, sizeof ev.msg.chat, "%s", n->ad_chat);
	tl_field(&m, TLF_sponsoredMessage_random_id);
	rid = tlr_bytes(r, &rlen);
	tl_took(&m);
	tl_field(&m, TLF_sponsoredMessage_url);
	ev.ad.url = ad_string(r, &p, end);
	tl_took(&m);
	tl_field(&m, TLF_sponsoredMessage_title);
	ev.ad.title = ad_string(r, &p, end);
	tl_took(&m);
	tl_field(&m, TLF_sponsoredMessage_message);
	ev.ad.text = ad_string(r, &p, end);	/* (its entities, photo and media left out) */
	tl_took(&m);
	tl_field(&m, TLF_sponsoredMessage_button_text);
	ev.ad.button = ad_string(r, &p, end);
	tl_took(&m);
	ev.ad.info = p;
	*p = 0;
	if (tl_field(&m, TLF_sponsoredMessage_sponsor_info)) {
		ad_string(r, &p, end);
		tl_took(&m);
	}
	if (tl_field(&m, TLF_sponsoredMessage_additional_info)) {
		char *at = p;
		ad_string(r, &p, end);
		tl_took(&m);
		if (at > ev.ad.info && at[0])
			at[-1] = '\n';	/* the two together, a line each */
		else if (at[0])
			memmove((char *)ev.ad.info, at, strlen(at) + 1);
	}
	if (r->err || !rid || rlen > sizeof n->ad[0].rid) {
		free(blk);
		return;
	}
	k = n->ad_next;
	n->ad_next = (k + 1) % ADS;
	n->ad[k].id = ++n->ad_count;
	n->ad[k].viewed = 0;
	n->ad[k].rlen = rlen;
	memcpy(n->ad[k].rid, rid, rlen);
	snprintf(ev.msg.id, sizeof ev.msg.id, "%d", n->ad[k].id);
	k = (n->qhead + n->qn) % QLEN;
	push(n, &ev);
	n->qtext[k] = blk;		/* (freed when its slot is used again) */
}

/* a sponsored message shown (once) or clicked: messages.viewSponsoredMessage, clickSponsoredMessage */
static int tg_ad(ECN *n, const char *chat, const char *id, int what)
{
	unsigned char b[96];
	TLW w;
	int i, k = -1;
	(void)chat;
	if (n->home.state != S_ONLINE || !n->signed_in)
		return ECN_E_STATE;
	for (i = 0; i < ADS; i++)
		if (n->ad[i].id && n->ad[i].id == atoi(id))
			k = i;
	if (k < 0)
		return ECN_E_STATE;
	if (what == ECN_AD_VIEW && n->ad[k].viewed)
		return ECN_OK;		/* once */
	tlw_init(&w, b, sizeof b);
	if (what == ECN_AD_VIEW) {
		tlw_int(&w, (uint32_t)TL_messages_viewSponsoredMessage);
	} else {
		tlw_int(&w, (uint32_t)TL_messages_clickSponsoredMessage);
		tlw_int(&w, 0);			/* flags */
	}
	tlw_bytes(&w, n->ad[k].rid, n->ad[k].rlen);
	if (w.err || api_call(n, R_ADSEEN, b, tlw_len(&w)))
		return ECN_E_MEMORY;
	if (what == ECN_AD_VIEW)
		n->ad[k].viewed = 1;
	return ECN_OK;
}

/* a chat's messages after the message `after`: count of them, the oldest of those there are */
static int tg_open_newer(ECN *n, const char *chat, const char *after, int cnt)
{
	if (cnt <= 0 || cnt > 100)
		cnt = 50;
	return history(n, chat, ECN_PAGE_NEWER, (uint32_t)atol(after) + 1, cnt);
}

/* a page of messages read (rows: the messages it held; -1 it failed): said
   (ECN_EV_PAGE) once its messages have been given out */
static void page_done(ECN *n, int tag, int rows)
{
	ECN_EVENT ev;
	if (tag < 1 || tag > HPAGES || !n->hp[tag - 1].cnt)
		return;
	tag--;
	if (rows >= 0) {
		memset(&ev, 0, sizeof ev);
		ev.type = ECN_EV_PAGE;
		tg_chat_id(n->hp[tag].kind, n->hp[tag].peer, ev.msg.chat);
		ev.ask = n->hp[tag].dir;
		ev.code = rows;
		ev.seconds = n->hp[tag].cnt;
		push(n, &ev);
	}
	n->hp[tag].cnt = 0;
}
/* a chat read up to a message: Telegram tells the other side (their check marks) and keeps the unread count */
static int tg_mark_read(ECN *n, const char *chat, const char *upto)
{
	unsigned char b[64];
	char kind;
	uint64_t id;
	TG_PEER *p;
	TLW w;
	if (n->home.state != S_ONLINE || !n->signed_in)
		return ECN_E_STATE;
	if (tg_chat_parse(chat, &kind, &id))
		return ECN_E_STATE;
	tlw_init(&w, b, sizeof b);
	if (kind == 's') {		/* a supergroup: channels.readHistory */
		p = tg_peer(&n->peers, kind, id);
		if (!p)
			return ECN_E_STATE;
		tlw_int(&w, (uint32_t)TL_channels_readHistory);
		tlw_int(&w, (uint32_t)TL_inputChannel);
		tlw_long(&w, id);
		tlw_long(&w, p->hash);
	} else {
		tlw_int(&w, (uint32_t)TL_messages_readHistory);
		if (input_peer(n, &w, chat, &kind, &id))
			return ECN_E_STATE;
	}
	tlw_int(&w, (uint32_t)(upto && upto[0] ? atol(upto) : 0));	/* 0: everything */
	return api_call(n, R_READ, b, tlw_len(&w)) ? ECN_E_MEMORY : ECN_OK;
}
/* the account may write in a chat: all but a broadcast channel it doesn't run */
static int may_post(ECN *n, const char *chat)
{
	char kind;
	uint64_t id;
	TG_PEER *p;
	if (tg_chat_parse(chat, &kind, &id))
		return 1;
	p = tg_peer(&n->peers, kind, id);
	return !p || p->kind != 'b' || p->post;
}

/* a message sent: it comes back as ECN_EV_MESSAGE with its id once Telegram has it */
static int tg_send_text(ECN *n, const char *chat, const char *reply_to, const char *text)
{
	size_t tl = strlen(text);
	unsigned char *b;
	char kind;
	uint64_t id, rid;
	SENT *s = 0;
	TLW w;
	int i, r;
	if (n->home.state != S_ONLINE || !n->signed_in)
		return ECN_E_STATE;
	if (!tl || tl > 4096)
		return ECN_E_STATE;
	if (!may_post(n, chat))
		return ECN_E_NOTSUP;		/* a channel the account doesn't run: nothing sent */
	for (i = 0; i < SENTS && !s; i++)
		if (!n->sent[i].text)
			s = &n->sent[i];
	if (!s)
		return ECN_E_MEMORY;		/* eight already waiting */
	b = malloc(tl + 128);
	if (!b)
		return ECN_E_MEMORY;
	tlw_init(&w, b, tl + 128);
	tlw_int(&w, (uint32_t)TL_messages_sendMessage);
	tlw_int(&w, reply_to && reply_to[0] ? 1 : 0);	/* flags: reply_to */
	if (input_peer(n, &w, chat, &kind, &id)) {
		free(b);
		return ECN_E_STATE;
	}
	if (reply_to && reply_to[0]) {
		tlw_int(&w, (uint32_t)TL_inputReplyToMessage);
		tlw_int(&w, 0);
		tlw_int(&w, (uint32_t)atol(reply_to));
	}
	tlw_string(&w, text);
	mtp_random(&rid, sizeof rid);
	tlw_long(&w, rid);
	s->text = malloc(tl + 1);
	if (!s->text) {
		free(b);
		return ECN_E_MEMORY;
	}
	memcpy(s->text, text, tl + 1);
	s->random_id = rid;
	s->kind = kind;
	s->peer = id;
	s->reply_to = reply_to && reply_to[0] ? (uint32_t)atol(reply_to) : 0;
	r = api_call(n, R_SEND, b, tlw_len(&w));
	free(b);
	if (r) {
		sent_drop(s);
		return ECN_E_MEMORY;
	}
	last_req->random_id = rid;		/* the request knows its message */
	return ECN_OK;
}
/* a photo's bytes: the chat's size, or the viewer's (big); ECN_EV_PHOTO follows */
static int tg_get_photo(ECN *n, const char *chat, const char *msg, int big)
{
	char kind;
	uint64_t peer;
	uint32_t id = (uint32_t)atol(msg ? msg : "");
	int i;
	if (n->home.state != S_ONLINE || !n->signed_in)
		return ECN_E_STATE;
	if (tg_chat_parse(chat, &kind, &peer) || !photo_find(n, kind, peer, id))
		return ECN_E_STATE;
	big = big ? 1 : 0;
	if (n->dl_on && n->dl.msg == id && n->dl.peer == peer && n->dl.kind == kind && n->dl_big == big)
		return ECN_OK;				/* coming */
	for (i = 0; i < n->nwant; i++)
		if (n->want[i].msg == id && n->want[i].peer == peer && n->want[i].kind == kind && n->want[i].big == big)
			return ECN_OK;
	if (n->nwant == WANTS) {			/* the oldest wish goes (a picture's first): the newest is what is on screen */
		int at = 0;
		while (at < n->nwant - 1 && !n->want[at].icon)
			at++;
		if (!n->want[at].icon)
			at = 0;
		n->nwant--;
		memmove(n->want + at, n->want + at + 1, sizeof n->want[0] * (size_t)(n->nwant - at));
	}
	n->want[n->nwant].kind = kind;
	n->want[n->nwant].peer = peer;
	n->want[n->nwant].msg = id;
	n->want[n->nwant].big = big;
	n->want[n->nwant].icon = 0;
	n->nwant++;
	photo_next(n);
	return ECN_OK;
}
/* a profile photo's bytes (ECN_ICON_CHAT): the person's or group's small picture, after the chat's own photos;
   ECN_EV_ICON follows. The location needs the photo id the chat's row carried and the peer's access hash */
static int tg_get_icon(ECN *n, int what, const char *chat)
{
	char kind;
	uint64_t peer;
	TG_PEER *pe;
	int i;
	if (what != ECN_ICON_CHAT)
		return ECN_E_NOTSUP;
	if (n->home.state != S_ONLINE || !n->signed_in)
		return ECN_E_STATE;
	if (tg_chat_parse(chat, &kind, &peer))
		return ECN_E_STATE;
	pe = tg_peer(&n->peers, kind, peer);
	if (!pe || !pe->photo || (kind != 'g' && !pe->hash))
		return ECN_E_NOTSUP;
	if (n->dl_on && n->dl.icon && n->dl.peer == peer && n->dl.kind == pe->kind)
		return ECN_OK;
	for (i = 0; i < n->nwant; i++)
		if (n->want[i].icon && n->want[i].peer == peer && n->want[i].kind == pe->kind)
			return ECN_OK;
	if (n->nwant == WANTS)
		return ECN_E_NOTYET;			/* (photos are waiting: the core asks again) */
	n->want[n->nwant].kind = pe->kind;
	n->want[n->nwant].peer = peer;
	n->want[n->nwant].msg = 0;
	n->want[n->nwant].big = 0;
	n->want[n->nwant].icon = 1;
	n->nwant++;
	photo_next(n);
	return ECN_OK;
}

#define UP_PART (32 * 1024L)		/* upload.saveFilePart's part (DESIGN 3.5) */
#define UP_MAX (10 * 1024 * 1024L)	/* photos over 10 MB are refused */

static void up_end(ECN *n, const char *why)
{
	char t[160];
	if (why) {
		snprintf(t, sizeof t, "Telegram: the photo wasn't sent: %s.", why);
		event_text(n, ECN_EV_ERROR, t);
	}
	free(n->up_caption);
	n->up_caption = 0;
	n->up_on = 0;
	status(n, why ? "Signed in" : "Photo sent");
}

/* the next part from the file, or, all saved, the message with the photo */
static void up_next(ECN *n)
{
	unsigned char *b;
	long k;
	TLW w;
	char t[80];
	if (n->up_part < n->up_parts) {
		/* the call's body made in one buffer, the file's part read into
		   its place (no copy of the 32 KB), and that buffer handed to the
		   request kept to send again (send_req_own) */
		long off = (long)n->up_part * UP_PART, want = n->up_size - off < UP_PART ? n->up_size - off : UP_PART;
		unsigned char *d;
		b = malloc((size_t)want + CONN_HEAD + 32);
		if (!b) {
			up_end(n, "there isn't the memory");
			return;
		}
		tlw_init(&w, b, (size_t)want + CONN_HEAD + 32);
		conn_head(n, &n->home, &w);
		tlw_int(&w, (uint32_t)TL_upload_saveFilePart);
		tlw_long(&w, n->up_id);
		tlw_int(&w, (uint32_t)n->up_part);
		d = tlw_bytes_room(&w, (size_t)want);
		k = d && !w.err ? n->h->file_read(n->up_path, off, d, want) : -1;
		if (k != want) {
			free(b);
			up_end(n, "its file couldn't be read");
			return;
		}
		snprintf(t, sizeof t, "Sending the photo: %ld KB of %ld KB", off / 1024, (n->up_size + 1023) / 1024);
		status(n, t);
		if (send_req_own(&n->home, R_UPLOAD, b, tlw_len(&w), b))
			up_end(n, "there isn't the memory");
		n->up_part++;
		return;
	}
	{	/* messages.sendMedia: the saved file as a photo, the caption, a random id (SENT) */
		size_t cl = strlen(n->up_caption);
		const char *name = strrchr(n->up_path, '\\');
		char kind;
		uint64_t id, rid;
		SENT *s = 0;
		int i, r;
		if (!name)
			name = strrchr(n->up_path, '/');
		name = name ? name + 1 : n->up_path;
		for (i = 0; i < SENTS && !s; i++)
			if (!n->sent[i].text)
				s = &n->sent[i];
		b = malloc(cl + 512);
		if (!s || !b) {
			free(b);
			up_end(n, "there isn't the memory");
			return;
		}
		tlw_init(&w, b, cl + 512);
		tlw_int(&w, (uint32_t)TL_messages_sendMedia);
		tlw_int(&w, 0);				/* flags */
		if (input_peer(n, &w, n->up_chat, &kind, &id)) {
			free(b);
			up_end(n, "the chat isn't known");
			return;
		}
		tlw_int(&w, (uint32_t)TL_inputMediaUploadedPhoto);
		tlw_int(&w, 0);				/* flags */
		tlw_int(&w, (uint32_t)TL_inputFile);
		tlw_long(&w, n->up_id);
		tlw_int(&w, (uint32_t)n->up_parts);
		tlw_string(&w, name);
		tlw_string(&w, "");			/* md5_checksum: optional */
		tlw_string(&w, n->up_caption);
		mtp_random(&rid, sizeof rid);
		tlw_long(&w, rid);
		s->text = n->up_caption;		/* the SENT entry takes the caption */
		n->up_caption = 0;
		s->random_id = rid;
		s->kind = kind;
		s->peer = id;
		s->reply_to = 0;
		r = w.err ? -1 : api_call(n, R_SEND, b, tlw_len(&w));
		free(b);
		if (r) {
			sent_drop(s);
			up_end(n, "there isn't the memory");
			return;
		}
		last_req->random_id = rid;
		up_end(n, 0);
	}
}

/* a photo from a file, with a caption: its parts go one after another */
static int tg_send_photo(ECN *n, const char *chat, const char *path, const char *caption)
{
	long size;
	char kind;
	uint64_t id;
	if (n->home.state != S_ONLINE || !n->signed_in || n->up_on)
		return ECN_E_STATE;
	if (!n->h->file_size || !n->h->file_read || tg_chat_parse(chat, &kind, &id) || !may_post(n, chat))
		return ECN_E_NOTSUP;
	size = n->h->file_size(path);
	if (size <= 0 || size > UP_MAX || strlen(path) >= sizeof n->up_path)
		return ECN_E_STATE;
	n->up_caption = malloc(strlen(caption ? caption : "") + 1);
	if (!n->up_caption)
		return ECN_E_MEMORY;
	strcpy(n->up_caption, caption ? caption : "");
	snprintf(n->up_path, sizeof n->up_path, "%s", path);
	snprintf(n->up_chat, sizeof n->up_chat, "%s", chat);
	n->up_size = size;
	n->up_parts = (int)((size + UP_PART - 1) / UP_PART);
	n->up_part = 0;
	mtp_random(&n->up_id, sizeof n->up_id);
	n->up_on = 1;
	up_next(n);
	return ECN_OK;
}
/* Esc: the photos asked for are dropped, and the one coming */
static void tg_stop(ECN *n)
{
	int i;
	if (n->up_on) {			/* a photo being sent: dropped */
		for (i = 0; i < REQS; i++)
			if (n->home.req[i].kind == R_UPLOAD)
				n->home.req[i].kind = R_NONE;
		up_end(n, "stopped");
	}
	if (n->srp_on) {		/* the password's check stopped: asked again */
		if (n->srp)
			tg_srp_wipe(n->srp);
		n->srp_on = 0;
		ask(n, ECN_ASK_PASSWORD, "");
	}
	n->nwant = 0;
	if (n->dl_on) {
		for (i = 0; i < REQS; i++) {	/* their answers are let go */
			if (n->home.req[i].kind == R_FILE || n->home.req[i].kind == R_EXPORT)
				n->home.req[i].kind = R_NONE;
			if (n->file.req[i].kind == R_FILE || n->file.req[i].kind == R_IMPORT)
				n->file.req[i].kind = R_NONE;
		}
		n->exporting = 0;
		free(n->dl_buf);
		n->dl_buf = 0;
		n->dl_on = 0;
	}
}

/* a chat muted (for good) or not, pinned or not; the list comes again changed */
static int tg_set_chat(ECN *n, const char *chat, int what, int on)
{
	unsigned char b[96];
	char kind;
	uint64_t id;
	TLW w;
	if (n->home.state != S_ONLINE || !n->signed_in)
		return ECN_E_STATE;
	tlw_init(&w, b, sizeof b);
	if (what == ECN_SET_MUTE) {
		tlw_int(&w, (uint32_t)TL_account_updateNotifySettings);
		tlw_int(&w, (uint32_t)TL_inputNotifyPeer);
		if (input_peer(n, &w, chat, &kind, &id))
			return ECN_E_STATE;
		tlw_int(&w, (uint32_t)TL_inputPeerNotifySettings);
		tlw_int(&w, 1 << 2);			/* mute_until there */
		tlw_int(&w, on ? 0x7fffffffUL : 0);
	} else if (what == ECN_SET_PIN) {
		tlw_int(&w, (uint32_t)TL_messages_toggleDialogPin);
		tlw_int(&w, on ? 1 : 0);		/* pinned */
		tlw_int(&w, (uint32_t)TL_inputDialogPeer);
		if (input_peer(n, &w, chat, &kind, &id))
			return ECN_E_STATE;
	} else {
		return ECN_E_NOTSUP;
	}
	return api_call(n, R_SETCHAT, b, tlw_len(&w)) ? ECN_E_MEMORY : ECN_OK;
}

/* ---------------- a chat left, its history deleted ---------------- */

/* what the one call at a time is doing */
enum { OP_NONE, OP_LEAVE, OP_DELETE, OP_LEAVE_FIRST };	/* OP_LEAVE_FIRST: a group left, its history next */

/* the chat's call asked: leaving (a basic group: messages.deleteChatUser with oneself; a
   supergroup or channel: channels.leaveChannel) or deleting its history */
static int chatop_send(ECN *n, int what)
{
	unsigned char b[96];
	char kind;
	uint64_t id;
	TG_PEER *p;
	TLW w;
	if (tg_chat_parse(n->op_chat, &kind, &id))
		return ECN_E_STATE;
	p = tg_peer(&n->peers, kind, id);
	tlw_init(&w, b, sizeof b);
	if (what == OP_LEAVE && kind == 'g') {
		tlw_int(&w, (uint32_t)TL_messages_deleteChatUser);
		tlw_int(&w, 0);				/* flags */
		tlw_long(&w, id);
		tlw_int(&w, (uint32_t)TL_inputUserSelf);
	} else if (what == OP_LEAVE && (kind == 's' || kind == 'b') && p) {
		tlw_int(&w, (uint32_t)TL_channels_leaveChannel);
		tlw_int(&w, (uint32_t)TL_inputChannel);
		tlw_long(&w, id);
		tlw_long(&w, p->hash);
	} else if (what == OP_DELETE && kind != 'u' && kind != 'g') {
		return chatop_send(n, OP_LEAVE);	/* (a channel's history goes with leaving it) */
	} else if (what == OP_DELETE) {
		tlw_int(&w, (uint32_t)TL_messages_deleteHistory);
		tlw_int(&w, n->op_revoke && kind == 'u' ? 1 << 1 : 0);	/* flags: revoke */
		if (input_peer(n, &w, n->op_chat, &kind, &id))
			return ECN_E_STATE;
		tlw_int(&w, 0);				/* max_id: all of it */
	} else {
		return ECN_E_NOTSUP;
	}
	n->op_what = what;
	return w.err || api_call(n, R_CHATOP, b, tlw_len(&w)) ? ECN_E_MEMORY : ECN_OK;
}

static void chatop_gone(ECN *n)
{
	ECN_EVENT ev;
	memset(&ev, 0, sizeof ev);
	ev.type = ECN_EV_GONE;
	snprintf(ev.msg.chat, sizeof ev.msg.chat, "%s", n->op_chat);
	push(n, &ev);
	n->op_what = OP_NONE;
}

/* the call's answer: a group left, its history next; a history deleted, again while Telegram says
   there is more (messages.affectedHistory's offset); else the chat is gone from the list */
static void chatop_answer(ECN *n, TLR *r)
{
	uint32_t id = tlr_int(r);
	if (n->op_what == OP_LEAVE_FIRST) {
		if (chatop_send(n, OP_DELETE) != ECN_OK)
			chatop_gone(n);			/* (the group is left all the same) */
	} else if (n->op_what == OP_DELETE) {
		if (id == (uint32_t)TL_messages_affectedHistory) {
			tlr_int(r);			/* pts */
			tlr_int(r);			/* pts_count */
			if (!r->err && tlr_int(r) > 0 && !r->err && chatop_send(n, OP_DELETE) == ECN_OK)
				return;			/* more of it */
		}
		chatop_gone(n);
	} else if (n->op_what == OP_LEAVE) {
		chatop_gone(n);
	}
}

static void chatop_error(ECN *n, const char *msg)
{
	char t[160];
	int what = n->op_what;
	/* not a member any more is what leaving wants */
	if (!strcmp(msg, "USER_NOT_PARTICIPANT") || !strcmp(msg, "CHAT_ID_INVALID") || !strcmp(msg, "CHANNEL_PRIVATE")) {
		if (what == OP_LEAVE_FIRST && chatop_send(n, OP_DELETE) == ECN_OK)
			return;
		chatop_gone(n);
		return;
	}
	n->op_what = OP_NONE;
	snprintf(t, sizeof t, "Telegram: that chat couldn't be %s (%s).", what == OP_LEAVE ? "left" : "deleted", msg);
	event_text(n, ECN_EV_ERROR, t);
}

/* a group, supergroup or channel left */
static int tg_leave(ECN *n, const char *chat)
{
	char kind;
	uint64_t id;
	if (n->home.state != S_ONLINE || !n->signed_in || n->op_what)
		return ECN_E_STATE;
	if (tg_chat_parse(chat, &kind, &id) || kind == 'u')
		return ECN_E_NOTSUP;
	snprintf(n->op_chat, sizeof n->op_chat, "%s", chat);
	return chatop_send(n, OP_LEAVE);
}

/* a chat's history deleted from the account's list: a one-to-one chat's messages (revoke: the
   other side's too); a basic group left first (its history after); a channel left */
static int tg_delete_chat(ECN *n, const char *chat, int revoke)
{
	char kind;
	uint64_t id;
	int k;
	if (n->home.state != S_ONLINE || !n->signed_in || n->op_what)
		return ECN_E_STATE;
	if (tg_chat_parse(chat, &kind, &id))
		return ECN_E_NOTSUP;
	snprintf(n->op_chat, sizeof n->op_chat, "%s", chat);
	n->op_revoke = revoke;
	k = chatop_send(n, kind == 'g' ? OP_LEAVE : OP_DELETE);
	if (k == ECN_OK && kind == 'g')
		n->op_what = OP_LEAVE_FIRST;	/* (answered by leaving: its history is next) */
	return k;
}

/* ---------------- links: a name resolved, an invite checked and joined ---------------- */

enum { LK_NAME = 1, LK_INVITE, LK_PRIVATE };

static int name_char(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

static int starts_nocase(const char *s, const char *w)
{
	for (; *w; s++, w++)
		if ((*s | 0x20) != *w)
			return 0;
	return 1;
}

/* a link's parts: LK_NAME (out: the user name; msg: the message it names, 0), LK_INVITE (out: the
   invite's token), LK_PRIVATE (t.me/c/<channel>/<message>: cid, msg); -1 for what is not a link to
   a chat. "@name", t.me/name, t.me/name/12, t.me/+token, t.me/joinchat/token, t.me/c/1/12, with
   http:// or https:// and www., a query or a fragment after */
static int link_parse(const char *s, char *out, size_t max, uint32_t *msg, uint64_t *cid)
{
	const char *p = s, *e;
	size_t k;
	*msg = 0;
	*cid = 0;
	while (*p == ' ')
		p++;
	if (*p == '@') {
		p++;
		for (k = 0; name_char(p[k]); k++)
			;
		if (k < 5 || k > 32 || k >= max || (p[k] && p[k] != ' '))
			return -1;
		memcpy(out, p, k);
		out[k] = 0;
		return LK_NAME;
	}
	if (starts_nocase(p, "https://"))
		p += 8;
	else if (starts_nocase(p, "http://"))
		p += 7;
	if (starts_nocase(p, "www."))
		p += 4;
	if (starts_nocase(p, "t.me/"))
		p += 5;
	else if (starts_nocase(p, "telegram.me/"))
		p += 12;
	else if (starts_nocase(p, "telegram.dog/"))
		p += 13;
	else
		return -1;
	if (starts_nocase(p, "s/") && name_char(p[2]))
		p += 2;				/* the web preview's t.me/s/name */
	if (*p == '+' || starts_nocase(p, "joinchat/")) {
		p += *p == '+' ? 1 : 9;
		for (k = 0; name_char(p[k]) || p[k] == '-'; k++)
			;
		if (k < 8 || k >= max)
			return -1;
		memcpy(out, p, k);
		out[k] = 0;
		return LK_INVITE;
	}
	if (p[0] == 'c' && p[1] == '/') {	/* c/<channel>/<message>: the last number is the message */
		uint64_t a = 0, b = 0;
		int nums = 0;
		p += 2;
		while (*p >= '0' && *p <= '9') {
			uint64_t v = 0;
			for (; *p >= '0' && *p <= '9'; p++)
				v = v * 10 + (uint64_t)(*p - '0');
			if (nums == 0)
				a = v;
			else
				b = v;
			nums++;
			if (*p != '/')
				break;
			p++;
		}
		if (!a || nums < 2 || !b)
			return -1;
		*cid = a;
		*msg = (uint32_t)b;
		return LK_PRIVATE;
	}
	for (k = 0; name_char(p[k]); k++)
		;
	if (k < 5 || k > 32 || k >= max)
		return -1;
	memcpy(out, p, k);
	out[k] = 0;
	e = p + k;
	if (*e == '/') {			/* a message: t.me/name/12 (a topic's t.me/name/3/12: the last) */
		uint32_t v = 0;
		e++;
		if (*e < '0' || *e > '9')
			return -1;		/* t.me/addstickers/x, t.me/proxy/...: not a chat */
		while (*e >= '0' && *e <= '9') {
			for (v = 0; *e >= '0' && *e <= '9'; e++)
				v = v * 10 + (uint32_t)(*e - '0');
			if (*e != '/' || e[1] < '0' || e[1] > '9')
				break;
			e++;
		}
		*msg = v;
	} else if (*e && *e != '?' && *e != '#' && *e != ' ') {
		return -1;
	}
	return LK_NAME;
}

/* the chat the table knows, as an ECN_EV_LINK (code ECN_LINK_CHAT) naming the message asked for */
static void link_chat(ECN *n, char kind, uint64_t id)
{
	ECN_EVENT ev;
	memset(&ev, 0, sizeof ev);
	ev.type = ECN_EV_LINK;
	if (tg_peer_row(&n->peers, kind, id, &ev.chat)) {
		ev.code = ECN_LINK_NONE;
		snprintf(ev.text, sizeof ev.text, "That chat isn't one EChat can show.");
	} else {
		ev.code = ECN_LINK_CHAT;
		if (n->rs_msg)
			snprintf(ev.msg.id, sizeof ev.msg.id, "%lu", (unsigned long)n->rs_msg);
	}
	push(n, &ev);
}

static void link_none(ECN *n, const char *why)
{
	ECN_EVENT ev;
	memset(&ev, 0, sizeof ev);
	ev.type = ECN_EV_LINK;
	ev.code = ECN_LINK_NONE;
	snprintf(ev.text, sizeof ev.text, "%s", why);
	push(n, &ev);
}

/* a call whose one string is the name or the token: contacts.resolveUsername, messages.checkChatInvite or
   importChatInvite */
static int resolve_send(ECN *n, int what, const char *arg)
{
	unsigned char b[128];
	TLW w;
	tlw_init(&w, b, sizeof b);
	if (what == RS_NAME) {
		tlw_int(&w, (uint32_t)TL_contacts_resolveUsername);
		tlw_int(&w, 0);				/* flags: no referer */
	} else {
		tlw_int(&w, (uint32_t)(what == RS_JOIN ? TL_messages_importChatInvite : TL_messages_checkChatInvite));
	}
	tlw_string(&w, arg);
	if (w.err || api_call(n, R_RESOLVE, b, tlw_len(&w)))
		return ECN_E_MEMORY;
	n->rs_what = what;
	return ECN_OK;
}

static int tg_resolve(ECN *n, const char *link)
{
	char name[64];
	uint32_t msg;
	uint64_t cid;
	int k;
	if (n->home.state != S_ONLINE || !n->signed_in || n->rs_what)
		return ECN_E_STATE;
	k = link_parse(link, name, sizeof name, &msg, &cid);
	if (k < 0)
		return ECN_E_NOTSUP;
	n->rs_msg = msg;
	if (k == LK_PRIVATE) {			/* a channel the account is in: the table has it */
		if (tg_peer(&n->peers, 's', cid))
			link_chat(n, 's', cid);
		else
			link_none(n, "That chat isn't one of yours.");
		return ECN_OK;
	}
	if (k == LK_INVITE)
		snprintf(n->rs_hash, sizeof n->rs_hash, "%s", name);
	return resolve_send(n, k == LK_INVITE ? RS_INVITE : RS_NAME, name);
}

/* an invite's chat joined: asked for, then checked again (it is then ours: ECN_LINK_CHAT) */
static int tg_join(ECN *n, const char *token)
{
	if (n->home.state != S_ONLINE || !n->signed_in || n->rs_what || strlen(token) >= sizeof n->rs_hash)
		return ECN_E_STATE;
	snprintf(n->rs_hash, sizeof n->rs_hash, "%s", token);
	n->rs_msg = 0;
	if (token[0] == 's' && token[1]) {	/* a public channel or supergroup, by its chat id (found by name or by a link) */
		unsigned char b[64];
		char kind;
		uint64_t id;
		TG_PEER *p;
		TLW w;
		if (tg_chat_parse(token, &kind, &id) || !(p = tg_peer(&n->peers, kind, id)))
			return ECN_E_STATE;
		tlw_init(&w, b, sizeof b);
		tlw_int(&w, (uint32_t)TL_channels_joinChannel);
		tlw_int(&w, 0);				/* flags */
		tlw_int(&w, (uint32_t)TL_inputChannel);
		tlw_long(&w, id);
		tlw_long(&w, p->hash);
		if (w.err || api_call(n, R_RESOLVE, b, tlw_len(&w)))
			return ECN_E_MEMORY;
		n->rs_what = RS_JOIN_CH;
		return ECN_OK;
	}
	return resolve_send(n, RS_JOIN, token);
}

static void resolve_answer(ECN *n, TLR *r)
{
	TLOBJ o;
	char kind = 0;
	uint64_t id = 0;
	int what = n->rs_what;
	n->rs_what = RS_NONE;
	if (what == RS_NAME) {
		if (tl_open(&o, r, TLT_contacts_ResolvedPeer) || o.ctor != TLC_contacts_resolvedPeer)
			return link_none(n, "That link didn't answer.");
		tl_field(&o, TLF_contacts_resolvedPeer_peer);
		if (tg_read_peer(r, &kind, &id))
			return link_none(n, "That link didn't answer.");
		tl_took(&o);
		tl_field(&o, TLF_contacts_resolvedPeer_chats);
		if (tg_read_chats(&n->peers, r))
			return link_none(n, "That link didn't answer.");
		tl_took(&o);
		tl_field(&o, TLF_contacts_resolvedPeer_users);
		if (tg_read_users(&n->peers, r))
			return link_none(n, "That link didn't answer.");
		tl_took(&o);
		tl_close(&o);
		link_chat(n, kind, id);
	} else if (what == RS_INVITE || what == RS_JOIN) {
		if (tl_open(&o, r, TLT_ChatInvite))
			return link_none(n, "That invite didn't answer.");
		if (o.ctor == TLC_chatInviteAlready || o.ctor == TLC_chatInvitePeek) {
			/* ours already (or readable): the chat */
			tl_field(&o, o.ctor == TLC_chatInvitePeek ? TLF_chatInvitePeek_chat : TLF_chatInviteAlready_chat);
			if (tg_read_chat(&n->peers, r))
				return link_none(n, "That invite didn't answer.");
			tl_took(&o);
			kind = n->peers.last_kind;
			id = n->peers.last_id;
			tl_close(&o);
			link_chat(n, kind, id);
		} else {			/* not joined: its preview, to join or not */
			ECN_EVENT ev;
			int broadcast = tl_field(&o, TLF_chatInvite_broadcast);
			int mega = tl_field(&o, TLF_chatInvite_megagroup);
			memset(&ev, 0, sizeof ev);
			ev.type = ECN_EV_LINK;
			ev.code = ECN_LINK_INVITE;
			tl_field(&o, TLF_chatInvite_title);
			tlr_string(r, ev.chat.title, sizeof ev.chat.title);
			tl_took(&o);
			if (tl_field(&o, TLF_chatInvite_about)) {
				tlr_string(r, ev.text, sizeof ev.text);
				tl_took(&o);
			}
			if (tl_field(&o, TLF_chatInvite_participants_count)) {
				ev.seconds = (int)tlr_int(r);
				tl_took(&o);
			}
			if (tl_close(&o))
				return link_none(n, "That invite didn't answer.");
			ev.chat.flags = broadcast ? ECN_CHAT_CHANNEL : ECN_CHAT_GROUP | (mega ? ECN_CHAT_SUPER : 0);
			snprintf(ev.hint, sizeof ev.hint, "%s", n->rs_hash);
			push(n, &ev);
		}
	}
}

/* a join's answer: the invite checked again, which now says the chat is ours; the chat list asked for again */
static void resolve_joined(ECN *n)
{
	if (n->rs_what == RS_JOIN_CH) {		/* a public chat joined: it is ours, the list asked for again */
		char kind;
		uint64_t id;
		n->rs_what = RS_NONE;
		if (!tg_chat_parse(n->rs_hash, &kind, &id))
			link_chat(n, kind, id);
		list_first(n);
		return;
	}
	if (resolve_send(n, RS_INVITE, n->rs_hash) == ECN_OK)
		list_first(n);
	else
		link_none(n, "Joined, but the chat can't be shown now.");
}

static void resolve_error(ECN *n, const char *msg)
{
	int what = n->rs_what;
	char t[160];
	n->rs_what = RS_NONE;
	if ((what == RS_JOIN || what == RS_JOIN_CH) && !strcmp(msg, "USER_ALREADY_PARTICIPANT")) {
		n->rs_what = what;
		resolve_joined(n);
		return;
	}
	if (!strcmp(msg, "USERNAME_NOT_OCCUPIED") || !strcmp(msg, "USERNAME_INVALID"))
		link_none(n, "That name isn't on Telegram.");
	else if (!strcmp(msg, "INVITE_HASH_EXPIRED") || !strcmp(msg, "INVITE_HASH_INVALID") ||
		 !strcmp(msg, "INVITE_HASH_EMPTY"))
		link_none(n, "That invite is no longer good.");
	else if (!strcmp(msg, "CHANNELS_TOO_MUCH"))
		link_none(n, "You are in as many groups and channels as Telegram allows.");
	else if (!strcmp(msg, "INVITE_REQUEST_SENT"))
		link_none(n, "The group's admins let people in: your request is sent.");
	else {
		snprintf(t, sizeof t, "Telegram: that link couldn't be followed (%s).", msg);
		link_none(n, t);
	}
}

/* ---------------- the find dialog: people, groups and channels by name ---------------- */

static int tg_search(ECN *n, const char *q)
{
	unsigned char b[256];
	TLW w;
	if (n->home.state != S_ONLINE || !n->signed_in || strlen(q) < 3 || strlen(q) > 100)
		return ECN_E_STATE;
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_contacts_search);
	tlw_int(&w, 0);					/* flags: no only-broadcasts, no bots */
	tlw_string(&w, q);
	tlw_int(&w, 12);				/* limit */
	if (w.err || api_call(n, R_SEARCH, b, tlw_len(&w)))
		return ECN_E_MEMORY;
	last_req->random_id = ++n->sr_serial;
	return ECN_OK;
}

/* contacts.found: its own chats' results and the others', their chats and users into the table, then
   each as an ECN_EV_FOUND; dropped when a newer search has been asked since */
static void search_answer(ECN *n, TLR *r, uint64_t serial)
{
	TLOBJ o;
	struct { char kind; uint64_t id; int mine; } got[32];
	int ng = 0, pass, i;
	ECN_EVENT ev;
	if (tl_open(&o, r, TLT_contacts_Found) || o.ctor != TLC_contacts_found)
		return;
	for (pass = 0; pass < 2; pass++) {
		uint32_t cnt, k;
		tl_field(&o, pass ? TLF_contacts_found_results : TLF_contacts_found_my_results);
		if (tlr_int(r) != 0x1cb5c415UL)
			return;
		cnt = tlr_int(r);
		for (k = 0; k < cnt && !r->err; k++) {
			char kind;
			uint64_t id;
			if (tg_read_peer(r, &kind, &id))
				return;
			if (ng < 32) {
				got[ng].kind = kind;
				got[ng].id = id;
				got[ng].mine = !pass;
				ng++;
			}
		}
		tl_took(&o);
	}
	tl_field(&o, TLF_contacts_found_chats);
	if (tg_read_chats(&n->peers, r))
		return;
	tl_took(&o);
	tl_field(&o, TLF_contacts_found_users);
	if (tg_read_users(&n->peers, r))
		return;
	tl_took(&o);
	tl_close(&o);
	if (serial != n->sr_serial)
		return;
	for (i = 0; i < ng; i++) {
		memset(&ev, 0, sizeof ev);
		ev.type = ECN_EV_FOUND;
		ev.code = got[i].mine;
		if (!tg_peer_row(&n->peers, got[i].kind, got[i].id, &ev.chat))
			push(n, &ev);
	}
	memset(&ev, 0, sizeof ev);
	ev.type = ECN_EV_FOUND_END;
	push(n, &ev);
}

const ECN_NET ecn_telegram = {
	"telegram", "Telegram",
	"An unofficial client that uses Telegram's API.",
	ECN_CAP_DIRECT | ECN_CAP_GROUPS | ECN_CAP_PHOTOS | ECN_CAP_SEND_PHOTOS |	/* the Gateway comes later */
		ECN_CAP_REPLY | ECN_CAP_READ_RECEIPTS | ECN_CAP_ONLINE,
	tg_create, tg_destroy, tg_start, tg_step, tg_poll, tg_sign_in, tg_sign_out,
	tg_list, tg_open, tg_mark_read, tg_send_text, tg_get_photo, tg_send_photo, tg_stop,
	tg_set_chat,
	"TGAPI",			/* the user's own api_id and api_hash (decision 11) */
	tg_take_data, tg_free_data, tg_open_newer, tg_ad,
	tg_leave, tg_delete_chat,
	tg_resolve, tg_join,
	tg_search,
	tg_get_icon
};
