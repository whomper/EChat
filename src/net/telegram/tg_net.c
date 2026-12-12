/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * tg_net.c - Telegram as one of EChat's networks (src/net/net.h): MTProto 2.0
 * on the Atari (mtp.c, tl.c), the Direct connection.
 *
 * Everything runs in slices from step(): the transport (tg_link.c) moves what
 * it can, the key exchange (mtp_key_step) does one piece, pq's factoring as
 * many steps as fit in the slice's time. The auth key is made once per data
 * centre and kept (the host's save, encrypted: G 7.2), so later starts go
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
#include "tg_link.h"
#include "tg_chats.h"
#include "inflate.h"

#define TL_MSG_CONTAINER 0x73f1f8dcUL
#define TL_RPC_RESULT 0xf35c6d01UL

enum { S_IDLE, S_CONNECT, S_KEY, S_ONLINE, S_FAILED };

#define QLEN 128		/* a chat list's rows at a time, and room besides */
#define REQS 8
#define ACKS 64
#define KEYFILE "TGKEY"

/* a request sent and not answered: kept to send again (bad_server_salt) */
typedef struct {
	uint64_t id;
	int kind;
	size_t n;
	unsigned char body[256];
} REQ;
enum { R_NONE, R_SALTS, R_PING, R_SENDCODE, R_SIGNIN, R_SIGNUP, R_DIALOGS, R_OTHER };

struct ECN {
	const ECN_HOST *h;
	MTP m;
	TG_LINK l;
	MTP_KEYJOB job;
	int state, kind, linked;
	char server[48];
	unsigned long budget;		/* pq's steps in one slice, fitted to the slice's time */
	unsigned long t_key;
	REQ req[REQS];
	uint64_t ack[ACKS];
	int nack;
	int got_salts, got_pong, said_online;
	int inited;			/* initConnection went with a call this session */
	int signed_in;			/* the key is an account's (kept with it) */
	char phone[24], code_hash[80];
	TG_PEERS peers;
	ECN_EVENT q[QLEN];
	int qhead, qn;
};

static const char *setting(const ECN *n, const char *name)
{
	const char *v = n->h->setting ? n->h->setting(name) : 0;
	return v ? v : "";
}

static void push(ECN *n, const ECN_EVENT *ev)
{
	if (n->qn < QLEN) {
		n->q[(n->qhead + n->qn) % QLEN] = *ev;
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

static void failed(ECN *n, const char *why)
{
	char t[160];
	snprintf(t, sizeof t, "Telegram: %s.", why);
	n->state = S_FAILED;
	if (n->linked)
		tg_link_close(&n->l);
	event_text(n, ECN_EV_ERROR, t);
	status(n, "Offline");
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

/* "TGK2", the DC, test or not, the key's id, the salt, the key, signed in or not */
static void key_save(ECN *n)
{
	unsigned char b[KEYLEN];
	memcpy(b, "TGK2", 4);
	b[4] = (unsigned char)n->m.dc;
	b[5] = (unsigned char)n->m.test;
	put64(b + 6, n->m.auth_key_id);
	put64(b + 14, n->m.salt);
	memcpy(b + 22, n->m.auth_key, 256);
	b[278] = (unsigned char)n->signed_in;
	if (n->h->save)
		n->h->save(KEYFILE, b, sizeof b);
	memset(b, 0, sizeof b);
}

static void key_load(ECN *n)
{
	long len = 0;
	unsigned char *b = n->h->load ? (unsigned char *)n->h->load(KEYFILE, &len) : 0;
	if (b && len == KEYLEN && !memcmp(b, "TGK2", 4) && b[4] == n->m.dc && b[5] == n->m.test) {
		n->m.auth_key_id = get64(b + 6);
		n->m.salt = get64(b + 14);
		memcpy(n->m.auth_key, b + 22, 256);
		n->m.have_key = 1;
		n->signed_in = b[278] == 1;
	}
	if (b) {
		memset(b, 0, (size_t)len);
		free(b);
	}
}

/* ---------------- sending ---------------- */

static int t_send(void *c, const void *d, size_t len)
{
	ECN *n = c;
	return tg_link_send(&n->l, d, len);
}

static const ECN_HOST *now_host;
static int64_t t_now(void)
{
	return now_host->now();
}

static int send_req(ECN *n, int kind, const unsigned char *b, size_t len)
{
	REQ *r = 0;
	int i;
	for (i = 0; i < REQS && !r; i++)
		if (n->req[i].kind == R_NONE || n->req[i].kind == kind)
			r = &n->req[i];
	if (!r)
		r = &n->req[0];
	r->kind = kind;
	r->n = len <= sizeof r->body ? len : 0;	/* too big to keep: not sent again */
	memcpy(r->body, b, r->n);
	return mtp_send(&n->m, b, len, 1, &r->id);
}

static void send_again(ECN *n, uint64_t bad)
{
	int i;
	for (i = 0; i < REQS; i++)
		if (n->req[i].kind != R_NONE && n->req[i].id == bad && n->req[i].n)
			mtp_send(&n->m, n->req[i].body, n->req[i].n, 1, &n->req[i].id);
}

static REQ *answered(ECN *n, uint64_t id)
{
	int i;
	for (i = 0; i < REQS; i++)
		if (n->req[i].kind != R_NONE && n->req[i].id == id)
			return &n->req[i];
	return 0;
}

static void check_session(ECN *n)
{
	unsigned char b[16];
	TLW w;
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_get_future_salts);
	tlw_int(&w, 4);
	send_req(n, R_SALTS, b, tlw_len(&w));
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_ping_delay_disconnect);
	tlw_long(&w, 0x41455241ULL);		/* "AERA" */
	tlw_int(&w, 75);
	send_req(n, R_PING, b, tlw_len(&w));
}

static void send_acks(ECN *n)
{
	unsigned char b[16 + ACKS * 8];
	TLW w;
	int i;
	if (!n->nack)
		return;
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_msgs_ack);
	tlw_int(&w, 0x1cb5c415UL);
	tlw_int(&w, (uint32_t)n->nack);
	for (i = 0; i < n->nack; i++)
		tlw_long(&w, n->ack[i]);
	mtp_send(&n->m, b, tlw_len(&w), 0, 0);
	n->nack = 0;
}

/* the long poll on the HTTP transport: the server answers when it has something */
static void http_wait(ECN *n)
{
	unsigned char b[16];
	TLW w;
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_http_wait);
	tlw_int(&w, 0);
	tlw_int(&w, 0);
	tlw_int(&w, 25000);
	mtp_send(&n->m, b, tlw_len(&w), 0, 0);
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
}

/* an API call: the first of a session goes inside invokeWithLayer(initConnection) */
static int api_call(ECN *n, int kind, const unsigned char *q, size_t qn)
{
	unsigned char b[256];
	const char *v;
	TLW w;
	tlw_init(&w, b, sizeof b);
	if (!n->inited) {
		tlw_int(&w, (uint32_t)TL_invokeWithLayer);
		tlw_int(&w, TL_LAYER);
		tlw_int(&w, (uint32_t)TL_initConnection);
		tlw_int(&w, 0);				/* flags: no proxy, no params */
		tlw_int(&w, (uint32_t)atol(setting(n, "api_id")));
		v = setting(n, "device");
		tlw_string(&w, v[0] ? v : "Atari");
		v = setting(n, "system");
		tlw_string(&w, v[0] ? v : "TOS");
		v = setting(n, "app_version");
		tlw_string(&w, v[0] ? v : "EChat");
		tlw_string(&w, "en");			/* system_lang_code */
		tlw_string(&w, "");			/* lang_pack */
		tlw_string(&w, "en");			/* lang_code */
	}
	tlw_raw(&w, q, qn);
	if (w.err)
		return -1;
	return send_req(n, kind, b, tlw_len(&w));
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

static void signed_in(ECN *n, const char *name)
{
	n->signed_in = 1;
	key_save(n);
	status(n, "Signed in");
	ask(n, ECN_ASK_NONE, name);
}

/* auth.sentCode, or auth.authorization (signed in, or a new account's name wanted) */
static void sign_in_answer(ECN *n, int kind, uint32_t id, TLR *r)
{
	TLOBJ o;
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
	if ((kind == R_SIGNIN || kind == R_SIGNUP) && id == (uint32_t)TL_auth_authorization) {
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

static void sign_in_error(ECN *n, int kind, int code, const char *msg)
{
	char t[160];
	if (!strncmp(msg, "FLOOD_WAIT_", 11)) {
		ECN_EVENT ev;
		memset(&ev, 0, sizeof ev);
		ev.type = ECN_EV_WAIT;
		ev.seconds = atoi(msg + 11);
		snprintf(ev.text, sizeof ev.text, "Telegram asks EChat to wait %d seconds.", ev.seconds);
		push(n, &ev);
		ask(n, kind == R_SENDCODE ? ECN_ASK_PHONE : ECN_ASK_CODE, "");
		return;
	}
	if (!strcmp(msg, "SESSION_PASSWORD_NEEDED")) {
		event_text(n, ECN_EV_ERROR, "Telegram: this account has two-step verification, which EChat can't "
					    "do yet.");
		return;
	}
	if (!strncmp(msg, "PHONE_MIGRATE_", 14) || !strncmp(msg, "NETWORK_MIGRATE_", 16) ||
	    !strncmp(msg, "USER_MIGRATE_", 13)) {
		snprintf(t, sizeof t, "Telegram: this number belongs to data centre %s, which EChat can't reach "
				      "yet.", strrchr(msg, '_') + 1);
		event_text(n, ECN_EV_ERROR, t);
		return;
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
	ask(n, kind == R_SENDCODE || !strcmp(msg, "PHONE_CODE_EXPIRED") ? ECN_ASK_PHONE :
	    kind == R_SIGNUP ? ECN_ASK_NAME : ECN_ASK_CODE, "");
}

static void emit_chat(void *u, const ECN_CHAT *c)
{
	ECN *n = u;
	ECN_EVENT ev;
	memset(&ev, 0, sizeof ev);
	ev.type = ECN_EV_CHAT;
	ev.chat = *c;
	push(n, &ev);
}

/* ---------------- what comes ---------------- */

static void handle(ECN *n, TLR *r, uint64_t msg_id, uint32_t seq, int depth);

static void handle_body(ECN *n, const unsigned char *d, size_t len, uint64_t msg_id, uint32_t seq, int depth)
{
	TLR r;
	tlr_init(&r, d, len);
	handle(n, &r, msg_id, seq, depth);
}

static void handle(ECN *n, TLR *r, uint64_t msg_id, uint32_t seq, int depth)
{
	uint32_t id = tlr_int(r);
	REQ *q;
	if ((seq & 1) && n->nack < ACKS)
		n->ack[n->nack++] = msg_id;
	if (id == TL_MSG_CONTAINER && depth == 0) {
		uint32_t i, count = tlr_int(r);
		for (i = 0; i < count && !r->err && i < 1024; i++) {
			uint64_t mid = tlr_long(r);
			uint32_t sq = tlr_int(r), len = tlr_int(r);
			if (r->err || len > (uint32_t)(r->end - r->p) || len % 4) {
				say(n, "a container item that doesn't fit");
				return;
			}
			handle_body(n, r->p, len, mid, sq, depth + 1);
			r->p += len;
		}
		return;
	}
	switch (id) {
	case TL_RPC_RESULT: {
		uint32_t inner;
		q = answered(n, tlr_long(r));
		inner = tlr_int(r);
		if (!q)
			break;
		if (inner == (uint32_t)TL_gzip_packed) {	/* a big answer comes packed: unpacked, then read */
			SBUF b;
			uint32_t len;
			const uint8_t *z = tlr_bytes(r, &len);
			int kind = q->kind;
			sb_init(&b);
			if (z && inflate_gzip(z, (long)len, &b, MTP_MAXPACKET * 4L) == 1 && b.len >= 4) {
				TLR u;
				uint32_t id2;
				tlr_init(&u, b.s, (size_t)b.len);
				id2 = tlr_int(&u);
				u.p -= 4;		/* the readers take the object from its id */
				q->kind = R_NONE;
				n->inited = 1;
				if (kind == R_DIALOGS) {
					if (tg_read_dialogs(&n->peers, &u, emit_chat, n) < 0)
						event_text(n, ECN_EV_ERROR, "Telegram: a chat list EChat can't read.");
				} else if (kind >= R_SENDCODE && kind <= R_SIGNUP) {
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
				n->inited = 1;		/* answered: initConnection went through */
			if (inner == (uint32_t)TL_rpc_error) {
				char t[120], msg[80];
				uint32_t code = tlr_int(r);
				tlr_string(r, msg, sizeof msg);
				snprintf(t, sizeof t, "rpc_error %lu %s", (unsigned long)code, msg);
				say(n, t);
				if (kind >= R_SENDCODE)
					sign_in_error(n, kind, (int)code, msg);
			} else if (kind == R_SALTS && inner == (uint32_t)TL_future_salts) {
				n->got_salts = 1;
			} else if (kind == R_SENDCODE || kind == R_SIGNIN || kind == R_SIGNUP) {
				r->p -= 4;
				sign_in_answer(n, kind, inner, r);
			} else if (kind == R_DIALOGS) {
				r->p -= 4;
				if (tg_read_dialogs(&n->peers, r, emit_chat, n) < 0)
					event_text(n, ECN_EV_ERROR, "Telegram: a chat list EChat can't read.");
			}
		}
		break;
	}
	case TL_future_salts:			/* it comes bare too, not in an rpc_result */
		if ((q = answered(n, tlr_long(r))) != 0) {
			q->kind = R_NONE;
			n->got_salts = 1;
		}
		break;
	case TL_pong:
		if ((q = answered(n, tlr_long(r))) != 0) {
			q->kind = R_NONE;
			n->got_pong = 1;
		}
		break;
	case TL_bad_server_salt: {
		uint64_t bad = tlr_long(r);
		tlr_int(r);
		tlr_int(r);
		n->m.salt = tlr_long(r);
		if (!r->err)
			send_again(n, bad);
		break;
	}
	case TL_bad_msg_notification: {
		uint64_t bad = tlr_long(r);
		uint32_t code;
		tlr_int(r);
		code = tlr_int(r);
		if (code == 16 || code == 17) {		/* our clock: the server's, from its msg_id */
			n->m.time_offset = (int64_t)(msg_id >> 32) - n->h->now();
			send_again(n, bad);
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
		n->m.salt = tlr_long(r);
		break;
	default:
		break;
	}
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
	mtp_init(&n->m, 2, v[0] == '1');
#ifdef TG_STANDIN
	n->m.standin = setting(n, "standin")[0] == '1';
#endif
	n->m.send = t_send;
	n->m.ctx = n;
	n->m.now = t_now;
	n->m.log = host->log;
	n->kind = !strcmp(setting(n, "transport"), "http") ? LINK_HTTP : LINK_TCP;
	v = setting(n, "server");
	/* DC 2: the test DC's address, or the main one's (help.getConfig's list later) */
	snprintf(n->server, sizeof n->server, "%s", v[0] ? v : n->m.test ? "149.154.167.40" : "149.154.167.50");
	n->budget = 200;
	if (tg_peers_init(&n->peers, 400)) {
		free(n);
		return 0;
	}
	key_load(n);
	return n;
}

static void tg_destroy(ECN *n)
{
	if (!n)
		return;
	if (n->linked)
		tg_link_free(&n->l);
	tg_peers_free(&n->peers);
	memset(&n->m, 0, sizeof n->m);
	memset(&n->job, 0, sizeof n->job);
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

static void online(ECN *n)
{
	n->state = S_ONLINE;
	n->got_salts = n->got_pong = n->said_online = 0;
	n->inited = 0;
	check_session(n);
}

/* the key exchange's slices, for at most about ms */
static void key_slices(ECN *n, unsigned ms)
{
	unsigned long t0 = n->h->ms();
	for (;;) {
		unsigned char *p = 0;
		size_t len = 0;
		unsigned long t1, took;
		int r;
		if (mtp_key_waits(&n->job) && !tg_link_packet(&n->l, &p, &len))
			return;
		t1 = n->h->ms();
		r = mtp_key_step(&n->m, &n->job, p, len, n->budget);
		took = n->h->ms() - t1;
		/* the factoring's steps fitted to the slice */
		if (!p && r == MTP_K_MORE) {
			if (took < ms / 2 && n->budget < 1000000)
				n->budget *= 2;
			else if (took > ms && n->budget > 50)
				n->budget /= 2;
		}
		if (p)
			tg_link_drop(&n->l);
		if (r < 0) {
			failed(n, n->m.err);
			return;
		}
		if (r == MTP_K_DONE) {
			char t[80];
			snprintf(t, sizeof t, "the key took %lu ms", n->h->ms() - n->t_key);
			say(n, t);
			key_save(n);
			online(n);
			return;
		}
		if (n->h->ms() - t0 >= ms)
			return;
	}
}

static void session_slices(ECN *n)
{
	unsigned char *p, *body;
	size_t len, blen;
	while (tg_link_packet(&n->l, &p, &len)) {
		if (mtp_open(&n->m, p, len, &body, &blen)) {
			tg_link_drop(&n->l);
			failed(n, n->m.err);
			return;
		}
		handle_body(n, body, blen, n->m.in_msg_id, n->m.in_seq, 0);
		tg_link_drop(&n->l);
	}
	send_acks(n);
	if (n->got_salts && n->got_pong && !n->said_online) {
		n->said_online = 1;
		status(n, "Online");
		if (!setting(n, "api_id")[0]) {
			event_text(n, ECN_EV_ERROR,
				   "Telegram: this EChat has no api_id yet, so it can't sign in. The connection works.");
		} else if (n->signed_in) {
			status(n, "Signed in");
			ask(n, ECN_ASK_NONE, "");
		} else {
			ask(n, ECN_ASK_PHONE, "");
		}
	}
	if (n->kind == LINK_HTTP && tg_link_idle(&n->l))
		http_wait(n);
}

static void tg_step(ECN *n, unsigned ms)
{
	now_host = n->h;
	if (n->state == S_CONNECT) {
		if (!n->linked) {
			if (tg_link_init(&n->l, n->h, n->kind, n->server)) {
				failed(n, "there isn't the memory for the connection");
				return;
			}
			n->linked = 1;
		}
		if (n->m.have_key) {
			mtp_new_session(&n->m);
			online(n);
		} else {
			n->t_key = n->h->ms();
			if (mtp_key_begin(&n->m, &n->job, MTP_DH_EXP_BITS)) {
				failed(n, n->m.err);
				return;
			}
			n->state = S_KEY;
			status(n, "Making this Atari's key with Telegram (once)...");
		}
	}
	if (n->state != S_KEY && n->state != S_ONLINE)
		return;
	if (tg_link_step(&n->l)) {
		/* a kept key Telegram no longer knows (-404): a new one */
		if (n->l.err == -404 && n->state == S_ONLINE) {
			say(n, "the kept key was refused: a new one");
			n->m.have_key = 0;
			n->l.err = 0;
			tg_link_close(&n->l);
			n->state = S_CONNECT;
			return;
		}
		failed(n, n->l.why);
		return;
	}
	if (n->state == S_KEY)
		key_slices(n, ms ? ms : 20);
	else
		session_slices(n);
	if ((n->state == S_KEY || n->state == S_ONLINE) && tg_link_step(&n->l))
		failed(n, n->l.why);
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

/* phase 1a, step 6 */
/* the answer to an ECN_EV_SIGNIN: the phone number, the code, a new account's name */
static int tg_sign_in(ECN *n, int what, const char *text)
{
	unsigned char b[256];
	TLW w;
	if (n->state != S_ONLINE || !n->said_online)
		return ECN_E_STATE;
	tlw_init(&w, b, sizeof b);
	switch (what) {
	case ECN_ASK_PHONE: {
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
static int tg_sign_out(ECN *n) { (void)n; return ECN_E_NOTYET; }
/* the chat list: its rows come as ECN_EV_CHAT, newest first (offset: later) */
static int tg_list(ECN *n, int off, int cnt)
{
	unsigned char b[64];
	TLW w;
	if (n->state != S_ONLINE || !n->signed_in)
		return ECN_E_STATE;
	if (cnt <= 0 || cnt > 100)
		cnt = 100;
	(void)off;
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_messages_getDialogs);
	tlw_int(&w, 0);				/* flags */
	tlw_int(&w, 0);				/* offset_date */
	tlw_int(&w, 0);				/* offset_id */
	tlw_int(&w, (uint32_t)TL_inputPeerEmpty);
	tlw_int(&w, (uint32_t)cnt);
	tlw_long(&w, 0);			/* hash */
	return api_call(n, R_DIALOGS, b, tlw_len(&w)) ? ECN_E_MEMORY : ECN_OK;
}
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
