/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * dc_net.c - Discord as one of EChat's networks (src/net/net.h), with a bot account or, as the setting "account" says
 * ("user"), the person's own (DESIGN decision 15, decided 23 Dec 2026; the own account is prepared against the
 * stand-in only: what is known of Discord's side of it is marked [K], from memory, not verified): the chat
 * list (with what the bot may write in, dc_perm.c), the history, new messages, replies, sending text and photos,
 * photos shown. The gateway's packed form (compress=zlib-stream) is dc_zlib.c's.
 *
 * The Gateway (a WebSocket, common's ws.c over conn.c, TLS through TLS.OVL) carries the events; REST (dc_rest.c,
 * on http.c) fetches a channel's history. In slices from step(): HELLO, the heartbeat (the first after the
 * interval times a random fraction, an ACK to every one or the link is called dead), IDENTIFY with the intents
 * GUILDS, GUILD_MESSAGES, DIRECT_MESSAGES and MESSAGE_CONTENT, READY, GUILD_CREATE (its channels become chat rows),
 * MESSAGE_CREATE (the open chat's, else an unread count), and on a lost link RESUME with the session kept, a
 * back-off of 1 s doubling to 1 minute, and an IDENTIFY never within 5 s of the last. A gateway message is read
 * (unpacked, when compressed) into one fixed 128 KB buffer; a bigger one (a large server's GUILD_CREATE) is skipped
 * and counted. What blocks, as common's conn.c and http.c do (their waits give the machine its turn): opening the
 * connection with its TLS handshake, and a REST call.
 *
 * The own account differs in: the bare token as Authorization, an IDENTIFY with the client capabilities and no
 * intents [K], a READY that carries the direct messages (private_channels), the servers (guilds) and the read state
 * [K], rows by what the table holds (direct messages first, then the servers with the newest messages: a status
 * line says what did not fit), no permission maths (the first 403 on a send turns a row read only), a REST gap of a
 * second, and nothing sent unasked: no typing sign, no acknowledgement of reading, no subscription, no presence
 * but "invisible".
 *
 * Ids stay text (snowflakes). Nothing is logged but counts, codes and states: never a message, a name, a token or
 * an id. The token is asked for as ECN_ASK_TOKEN and kept by the host (encrypted), under DCTOKEN.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "dc.h"
#include "ws.h"

#define GWBUF (128 * 1024L)
#define ZIN (32 * 1024L)	/* the compressed message buffer: a 128 KB event packs to 10-30 KB */
#define U_GWBUF (256 * 1024L)	/* the own account's: its READY carries every server (a big one is not read: see ready_skipped) */
#define U_ZIN (64 * 1024L)
#define MAXCH 256		/* channels kept (text channels and direct messages) */
#define U_DM 64			/* of them the direct messages and group chats an own account may take first */
#define U_PER_GUILD 40		/* rows of one server an own account takes (the first ones in Discord's order) */
#define U_SCAN 512		/* servers looked at to find the newest ones */
#define U_RS 4000		/* read state entries looked at */
#define U_CAPS 16365		/* [K] the client capabilities the usual client sends (16381) without DEDUPE_USER_OBJECTS (16): a
				   direct message's recipients stay inline */
#define U_GAP 1000		/* ms between two REST calls of an own account */
#define U_PERMIN 30		/* and at most this many a minute */
#define U_IDENT_TRIES 3		/* an own account's IDENTIFYs answered "invalid session" in a row before EChat stops asking */
#define MAXGD 24
#define MAXCAT 96
#define QN 6			/* events waiting for poll() (a message makes up to 3) */
#define HIST_MAX 50		/* a history page: its JSON is some 1.5 KB a message */
#define HIST_BODY (160 * 1024L)
#define INTENTS 37377		/* GUILDS 1, GUILD_MESSAGES 1<<9, DIRECT_MESSAGES 1<<12, MESSAGE_CONTENT 1<<15 */
#define DM 255			/* a channel's guild: none */
#define TOKFILE "DCTOKEN"	/* a bot's token */
#define UTOKFILE "DCUTOKEN"	/* an own account's: the two are kept apart, so that changing the account kind loses neither */
#define CHECK_MSG "Discord wants a check (code, captcha or unusual login) EChat can't do. Do it on discord.com, then sign in again."
#define MSG_CHARS 2000		/* Discord's limit for a bot's message, in characters (not bytes) */
#define SEEN_N 96		/* ids of the messages given to the core in the open chat, to know which quotes it can show itself */
#define SENT_N 8		/* ids of our own sent messages, to drop the gateway's echo of them */
#define PW_N 4			/* photos wanted and waiting (the newest wishes are kept) */
#define PHOTO_MAX (2 * 1024 * 1024L)	/* the most of a picture fetched (the media proxy's JPEG is some 50-300 KB) */
#define SEND_MAX (8 * 1024 * 1024L)	/* the most of a photo sent: it is held whole for the upload */
#define SEND_CHUNK (32 * 1024L)	/* read from the file a turn */
#define SEND_TRIES 5		/* a send answered 429 is asked again this many times */

enum { S_IDLE, S_NEEDTOKEN, S_WAIT, S_CONNECT, S_HS, S_LIVE, S_FAILED };

typedef struct { char id[DC_SNOW]; char name[40]; DC_GP gp; unsigned char refresh; char icon[36]; } GUILD;
typedef struct { char id[DC_SNOW]; char name[32]; unsigned char guild; } CAT;
typedef struct {
	char id[DC_SNOW];
	char name[44];		/* a channel's; a direct message's other side */
	char parent[DC_SNOW];	/* its category's id */
	char preview[ECN_NAME];
	int64_t time;
	int unread;
	unsigned char guild;	/* GUILD index, DM */
	unsigned char used, dirty, gone;
	unsigned char nowrite;	/* a 403 on a send: the bot may not post here (the row turns read only) */
	unsigned char noperm;	/* the guild's roles and the channel's overwrites say it may not (dc_perm.c) */
	char last[DC_SNOW];	/* its newest message's id as READY gave it (an own account: unread against the read state) */
	char uid[DC_SNOW];	/* a direct message: the other side's user id and avatar hash (a picture) */
	char avatar[36];
} CHAN;
typedef struct { ECN_EVENT ev; char text[DC_TEXT]; } QE;

struct ECN {
	const ECN_HOST *h;
	int state;
	int user;		/* the person's own account (setting account=user): else a bot */
	long gwcap, zcap;	/* the buffers' sizes */
	const char *tokfile;
	char token[104];
	DC_REST rest;
	char gw_host[64], gw_def[64];	/* the gateway's address, and the default one's (for a new session) */
	unsigned short gw_port, gw_def_port;
	int gw_tls, gw_def_tls;
	CONN *c;
	WS ws;
	char *gwbuf;
	/* compress=zlib-stream: the packed messages (ws reads into zin), the stream's decoder, and whether it is used
	   (zoff: not any more, after a message it could not take) */
	unsigned char *zin;
	long zlen;
	DCZ *z;
	int zon, zoff;
	/* the session */
	char session[64], my_id[DC_SNOW];
	long seq;
	int have_seq, can_resume, ready_seen, got_hello, ident_kind;
	unsigned long hb_ms, hb_due, retry_at, ident_at, last_ident, backoff;
	int hb_ack, have_ident;
	int resume_fail;	/* RESUMEs in a row the gateway refused as resumable (INVALID_SESSION true) */
	int refill;		/* a session began anew: the open chat's newest messages are asked for again */
	unsigned long rnd;
	unsigned long skipped, nevents;
	/* an own account */
	int got_ready;		/* READY (or its fallback) came on this connection */
	int fresh_ident;	/* an IDENTIFY (not a RESUME) was sent on this connection and nothing answered yet */
	int inval_run;		/* IDENTIFYs in a row answered "invalid session" */
	int boot;		/* READY was too big: the REST fallback's next call (1 the user, 2 the direct messages) */
	int nag;		/* the check alert was shown (once a session) */
	int shown_limit;	/* the "showing N of M" line was said for this READY */
	int drop_gd, drop_ch;	/* servers and chats READY brought that the tables could not hold */
	/* what the core sees */
	GUILD gd[MAXGD];
	CAT cat[MAXCAT];
	CHAN ch[MAXCH];
	int ngd, ncat, nch;
	char open_chat[DC_SNOW];
	QE q[QN];
	int qhead, qn;
	char tmp[DC_TEXT];
	/* a history page asked for, and one on its way out */
	struct { int on; char chat[DC_SNOW], before[DC_SNOW]; int count, dir; } hist;
	SBUF hbody;
	long hoff[HIST_MAX];
	int hn, hnext, hdir, hcount;
	char hchat[DC_SNOW];
	QE out;			/* the event poll() last gave: its text lives here */
	/* a guild's permissions fetched again (a role or the bot's own roles changed): which guild, which call */
	struct { int on, gi, phase; } pr;
	DC_GP pgp;		/* what the refresh builds */
	/* a message to send (one at a time), and the ids of the last ones sent */
	struct {
		int on, tries;
		char chat[DC_SNOW], reply[DC_SNOW];
		char *json;		/* the body (a text's JSON, or a photo's multipart) */
		long len;		/* its length once whole */
		char ctype[72];		/* "" : JSON */
		/* a photo: read from the file into the body a chunk a turn */
		char path[200];
		long hl, fsize, fpos;
	} snd;
	/* photos asked for (get_photo), and the one fetched, held until the core has had it */
	struct { int n, phase; struct { char chat[DC_SNOW], msg[DC_SNOW]; int big; } w[PW_N]; } ph;
	/* a small picture asked for (get_icon): one at a time, fetched from the CDN without the token */
	struct { int on, what; char id[DC_SNOW]; } ic;
	DC_PHOTO pinfo;
	SBUF pbody;
	int pfree;
	char sent[SENT_N][DC_SNOW];
	int sent_i;
	char seen[SEEN_N][DC_SNOW];
	int seen_i, seen_n;
};

static int seen_has(void *u, const char *id)
{
	ECN *n = u;
	int i;
	for (i = 0; i < n->seen_n; i++)
		if (!strcmp(n->seen[i], id))
			return 1;
	return 0;
}

static void seen_add(ECN *n, const char *id)
{
	if (!id[0] || seen_has(n, id))
		return;
	dc_copy(n->seen[n->seen_i], DC_SNOW, id);
	n->seen_i = (n->seen_i + 1) % SEEN_N;
	if (n->seen_n < SEEN_N)
		n->seen_n++;
}

static void snd_free(ECN *n);
static void pbody_free(ECN *n);
static void photo_run(ECN *n);
static void pbody_free(ECN *n);
static void photo_run(ECN *n);
static void icon_run(ECN *n);
static void send_run(ECN *n);

static void dlog(ECN *n, const char *fmt, ...)
{
	char b[120];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	if (n->h->log)
		n->h->log(b);
}

static int after(unsigned long now, unsigned long t)
{
	return (long)(now - t) >= 0;
}

static unsigned long rnd(ECN *n)
{
	n->rnd ^= n->rnd << 13;
	n->rnd ^= n->rnd >> 17;
	n->rnd ^= n->rnd << 5;
	return n->rnd;
}

/* ---- the events waiting ---- */

static QE *qpush(ECN *n)
{
	QE *e;
	if (n->qn >= QN)
		return 0;
	e = &n->q[(n->qhead + n->qn++) % QN];
	memset(&e->ev, 0, sizeof e->ev);
	return e;
}

static void say(ECN *n, int type, const char *text)
{
	QE *e = qpush(n);
	if (!e)
		return;
	e->ev.type = type;
	dc_copy(e->ev.text, (int)sizeof e->ev.text, text);
}

static void status(ECN *n, const char *text)
{
	say(n, ECN_EV_STATUS, text);
}

static void ask_token(ECN *n, const char *hint)
{
	QE *e = qpush(n);
	n->state = S_NEEDTOKEN;
	if (!e)
		return;
	e->ev.type = ECN_EV_SIGNIN;
	e->ev.ask = ECN_ASK_TOKEN;
	dc_copy(e->ev.hint, (int)sizeof e->ev.hint, hint);
}

/* ---- the tables ---- */

static CHAN *find_ch(ECN *n, const char *id)
{
	int i;
	for (i = 0; i < MAXCH; i++)
		if (n->ch[i].used && !n->ch[i].gone && !strcmp(n->ch[i].id, id))
			return &n->ch[i];
	return 0;
}

static CHAN *new_ch(ECN *n, const char *id)
{
	int i;
	for (i = 0; i < MAXCH; i++)
		if (!n->ch[i].used) {
			memset(&n->ch[i], 0, sizeof n->ch[i]);
			n->ch[i].used = 1;
			n->ch[i].dirty = 1;
			dc_copy(n->ch[i].id, (int)sizeof n->ch[i].id, id);
			n->nch++;
			return &n->ch[i];
		}
	return 0;
}

static int find_gd(ECN *n, const char *id)
{
	int i;
	for (i = 0; i < n->ngd; i++)
		if (!strcmp(n->gd[i].id, id))
			return i;
	return -1;
}

/* a snowflake's time, Unix seconds, from decimal digits with 32-bit arithmetic: its id >> 22 is milliseconds since
   2015-01-01 (a long division by 2^22 digit by digit, then the last three digits dropped: seconds) */
static int64_t snow_time(const char *id)
{
	char q[24];
	unsigned long rem = 0, v = 0;
	int k = 0, i, len = (int)strlen(id);
	if (len < 8 || len > 20)
		return 0;
	for (i = 0; i < len; i++) {
		unsigned long cur;
		if (id[i] < '0' || id[i] > '9')
			return 0;
		cur = rem * 10 + (unsigned long)(id[i] - '0');
		if (k || (cur >> 22))
			q[k++] = (char)('0' + (cur >> 22));
		rem = cur & 0x3fffff;
	}
	if (k <= 3 || k > 13)
		return 0;
	for (i = 0; i < k - 3; i++)
		v = v * 10 + (unsigned long)(q[i] - '0');
	return (int64_t)v + 1420070400L;
}

/* a channel object (a guild's, or CHANNEL_CREATE's) at j: a category goes to cat[], a text channel to ch[] */
static void take_channel(ECN *n, JS *j, int guild)
{
	char key[24], id[DC_SNOW], name[48], parent[DC_SNOW], last[DC_SNOW], gid[DC_SNOW];
	int type = -1, ow_known = 0, can = 1;
	CHAN *c;
	id[0] = name[0] = parent[0] = last[0] = gid[0] = 0;
	if (js_peek(j) != '{') {
		js_skip(j);
		return;
	}
	if (guild < 0) {		/* (a channel event: its guild first, as the overwrites need its roles) */
		JS pre = *j;
		js_obj(&pre);
		while (js_key(&pre, key, sizeof key)) {
			if (!strcmp(key, "guild_id")) {
				js_str(&pre, gid, sizeof gid);
				break;
			}
			js_skip(&pre);
		}
		guild = gid[0] ? find_gd(n, gid) : -1;
	}
	js_obj(j);
	while (js_key(j, key, sizeof key)) {
		if (!strcmp(key, "id"))
			js_str(j, id, sizeof id);
		else if (!strcmp(key, "type"))
			type = (int)js_num(j, 0);
		else if (!strcmp(key, "name"))
			js_str(j, name, sizeof name);
		else if (!strcmp(key, "parent_id"))
			js_str(j, parent, sizeof parent);
		else if (!strcmp(key, "last_message_id"))
			js_str(j, last, sizeof last);
		else if (!strcmp(key, "guild_id"))
			js_str(j, gid, sizeof gid);
		else if (!strcmp(key, "permission_overwrites") && guild >= 0 && n->gd[guild].gp.known) {
			can = dc_can_send(&n->gd[guild].gp, dc_overwrites(j, &n->gd[guild].gp, n->my_id));
			ow_known = 1;
		} else
			js_skip(j);
	}
	if (j->bad || !id[0])
		return;
	if (guild < 0 && gid[0])
		guild = find_gd(n, gid);
	if (type == 4) {
		int i;
		if (guild < 0)
			return;
		for (i = 0; i < n->ncat && strcmp(n->cat[i].id, id); i++)
			;
		if (i == n->ncat) {
			if (n->ncat >= MAXCAT)
				return;
			n->ncat++;
		}
		dc_copy(n->cat[i].id, (int)sizeof n->cat[i].id, id);
		dc_copy(n->cat[i].name, (int)sizeof n->cat[i].name, name);
		dc_cut8(n->cat[i].name, sizeof n->cat[i].name);
		n->cat[i].guild = (unsigned char)guild;
		return;
	}
	if ((type != 0 && type != 5) || guild < 0)
		return;
	c = find_ch(n, id);
	if (!c) {
		if (n->user && guild >= 0) {	/* an own account: a server may take so many rows, that several show */
			int i, k = 0;
			for (i = 0; i < MAXCH; i++)
				k += n->ch[i].used && n->ch[i].guild == guild;
			if (k >= U_PER_GUILD) {
				n->drop_ch++;
				return;
			}
		}
		c = new_ch(n, id);
	}
	if (!c) {
		n->drop_ch++;
		return;
	}
	dc_copy(c->last, (int)sizeof c->last, last);
	dc_copy(c->name, (int)sizeof c->name, name);
	dc_cut8(c->name, sizeof c->name);
	dc_copy(c->parent, (int)sizeof c->parent, parent);
	c->guild = (unsigned char)guild;
	if (!c->time)
		c->time = snow_time(last);
	if (guild >= 0 && n->gd[guild].gp.known) {
		/* the roles and the overwrites say (a channel without overwrites: the guild's base alone); a 403 learned
		   before is forgotten when they say yes now */
		if (!ow_known)
			can = dc_can_send(&n->gd[guild].gp, n->gd[guild].gp.base);
		c->noperm = !can;
		if (can)
			c->nowrite = 0;
	}
	c->dirty = 1;
}

static void guild_create(ECN *n, JS *d)
{
	JS j = *d;
	char key[24], id[DC_SNOW], name[40], pname[40], icon[36];
	int g, hasch = 0;
	id[0] = name[0] = pname[0] = icon[0] = 0;
	if (js_peek(&j) != '{')
		return;
	js_obj(&j);
	while (js_key(&j, key, sizeof key)) {
		if (!strcmp(key, "id"))
			js_str(&j, id, sizeof id);
		else if (!strcmp(key, "name"))
			js_str(&j, name, sizeof name);
		else if (!strcmp(key, "icon"))
			js_str(&j, icon, sizeof icon);
		else if (!strcmp(key, "properties") && js_peek(&j) == '{') {	/* [K] an own account's READY may keep the name here */
			char k2[16];
			js_obj(&j);
			while (js_key(&j, k2, sizeof k2)) {
				if (!strcmp(k2, "name"))
					js_str(&j, pname, sizeof pname);
				else
					js_skip(&j);
			}
		} else
			js_skip(&j);
	}
	if (j.bad || !id[0])
		return;
	if (!name[0])
		dc_copy(name, (int)sizeof name, pname);
	g = find_gd(n, id);
	if (g < 0) {
		if (n->ngd >= MAXGD) {
			dlog(n, "a server dropped: the table is full");
			n->drop_gd++;
			return;
		}
		g = n->ngd++;
		dc_copy(n->gd[g].id, (int)sizeof n->gd[g].id, id);
	}
	dc_copy(n->gd[g].name, (int)sizeof n->gd[g].name, name);
	dc_cut8(n->gd[g].name, sizeof n->gd[g].name);
	dc_copy(n->gd[g].icon, (int)sizeof n->gd[g].icon, icon);
	n->gd[g].refresh = 0;
	if (n->user) {		/* an own account: no permission maths and no calls for them: a 403 on a send says */
		memset(&n->gd[g].gp, 0, sizeof n->gd[g].gp);
	} else {
		dc_guild_perms(d, n->my_id, &n->gd[g].gp);	/* (before the channels: their overwrites need it) */
		dlog(n, "guild permissions %s", n->gd[g].gp.known ? (n->gd[g].gp.all ? "known, all" : "known") : "not known");
		if (!n->gd[g].gp.known && n->gd[g].gp.gid[0])
			n->gd[g].refresh = 1;	/* (the event did not carry the bot's member: asked for) */
	}
	/* its channels (second pass: the order of a guild's keys is not promised) */
	j = *d;
	js_obj(&j);
	while (js_key(&j, key, sizeof key)) {
		if (!strcmp(key, "channels") && js_peek(&j) == '[') {
			js_arr(&j);
			while (js_item(&j)) {
				take_channel(n, &j, g);
				hasch++;
			}
		} else
			js_skip(&j);
	}
	dlog(n, "guild: %d channels", hasch);
}

/* the chat row of ch[i], as the core is shown it */
static void make_row(ECN *n, CHAN *c, ECN_CHAT *r)
{
	memset(r, 0, sizeof *r);
	dc_copy(r->id, (int)sizeof r->id, c->id);
	r->time = c->time;
	r->unread = c->unread;
	dc_copy(r->preview, (int)sizeof r->preview, c->preview);
	/* writable unless the guild's roles and the channel's overwrites say no, or Discord said 403 for it (no
	   input line then) */
	r->flags = c->nowrite || c->noperm ? ECN_CHAT_READONLY : 0;
	if (c->guild == DM) {
		dc_copy(r->title, (int)sizeof r->title, c->name[0] ? c->name : "Direct message");
		dc_copy(r->icon, (int)sizeof r->icon, c->avatar);	/* the other side's avatar: a hash is its version */
	} else {
		int i;
		r->flags |= ECN_CHAT_GROUP;
		dc_copy(r->gid, (int)sizeof r->gid, n->gd[c->guild].id);
		dc_copy(r->gicon, (int)sizeof r->gicon, n->gd[c->guild].icon);
		snprintf(r->title, sizeof r->title, "%s #%s", n->gd[c->guild].name, c->name);
		dc_cut8(r->title, sizeof r->title);
		dc_copy(r->guild, (int)sizeof r->guild, n->gd[c->guild].name);
		for (i = 0; i < n->ncat; i++)
			if (c->parent[0] && !strcmp(n->cat[i].id, c->parent) && n->cat[i].guild == c->guild) {
				dc_copy(r->category, (int)sizeof r->category, n->cat[i].name);
				break;
			}
	}
}

/* ---- the gateway ---- */

static void gw_send(ECN *n, const char *json)
{
	if (n->c && n->ws.state == WS_S_OPEN)
		ws_send(&n->ws, WS_TEXT, json, (long)strlen(json));
}

static void emit_online(ECN *n);

static void gw_drop(ECN *n)
{
	if (n->c) {
		conn_close(n->c);
		n->c = 0;
	}
	n->got_hello = 0;
	n->ident_kind = 0;
	n->got_ready = n->fresh_ident = 0;
	dcz_free(n->z);
	n->z = 0;
	n->zlen = 0;
}

/* An own account's REST answer that means more than a failure (a bot's never does): 1 when it was dealt with.
   401: Discord no longer takes the token (it was reset, or the account was changed): ask for it again. A refusal
   that names a check (40002 "verify your account", a captcha) [K]: one alert, what to do; EChat can't do the check */
static int refused(ECN *n, int st, const SBUF *b)
{
	if (!n->user)
		return 0;
	if (st == 401) {
		gw_drop(n);
		n->token[0] = 0;
		memset(n->rest.auth, 0, sizeof n->rest.auth);
		n->h->save(n->tokfile, "-", 1);
		dlog(n, "rest: 401, the token is not taken");
		ask_token(n, "Discord did not accept that token");
		return 1;
	}
	if ((st == 403 || st == 400) && b && b->s && (strstr(b->s, "captcha") || strstr(b->s, "40002") || strstr(b->s, "verify"))) {
		dlog(n, "rest: %d, a check is asked for", st);
		if (!n->nag) {
			n->nag = 1;
			say(n, ECN_EV_ERROR, CHECK_MSG);
		} else
			status(n, "Discord wants a check EChat can't do: do it on discord.com");
		return 1;
	}
	return 0;
}

/* An own account's READY too big for the buffer was skipped (the first message after the IDENTIFY: HELLO is small):
   go on without it. Its id and its direct messages come by REST (boot_run), the servers are not shown, and there is no
   session to resume. Not a failure: one status line says so */
static void ready_skipped(ECN *n)
{
	QE *e;
	if (!n->user || n->got_ready || !n->fresh_ident)
		return;
	n->got_ready = 1;
	n->fresh_ident = 0;
	n->inval_run = 0;
	n->session[0] = n->my_id[0] = 0;
	n->can_resume = 0;
	n->resume_fail = 0;
	n->boot = 1;
	n->gw_host[0] = 0;
	dc_copy(n->gw_host, (int)sizeof n->gw_host, n->gw_def);
	n->gw_port = n->gw_def_port;
	n->gw_tls = n->gw_def_tls;
	if (n->ready_seen && n->open_chat[0])
		n->refill = 1;
	if (!n->ready_seen) {
		n->ready_seen = 1;
		if ((e = qpush(n)) != 0) {
			e->ev.type = ECN_EV_SIGNIN;
			e->ev.ask = ECN_ASK_NONE;
		}
	}
	emit_online(n);
	status(n, "Online: too much data for servers: direct messages only");
	dlog(n, "ready too big: direct messages by REST");
}

/* the link is lost: back off, then connect again (resume where the session allows) */
static void reconnect(ECN *n, int resume, const char *why)
{
	unsigned long now = n->h->ms();
	gw_drop(n);
	if (!resume)
		n->can_resume = 0;
	n->backoff = n->backoff ? (n->backoff < 30000 ? n->backoff * 2 : 60000) : 1000;
	n->retry_at = now + n->backoff + (rnd(n) % 500);
	n->state = S_WAIT;
	dlog(n, "link lost: %s; again in %lu ms, resume %d", why, n->backoff, n->can_resume);
	status(n, "Reconnecting...");
}

static void open_gateway(ECN *n)
{
	char err[160], host[80], path[64];
	CONN *c;
	if (n->can_resume && n->session[0]) {
		/* resume_gateway_url: as READY gave it (set in gw_host) */
	} else {
		dc_copy(n->gw_host, (int)sizeof n->gw_host, n->gw_def);
		n->gw_port = n->gw_def_port;
		n->gw_tls = n->gw_def_tls;
	}
	n->state = S_CONNECT;
	err[0] = 0;
	c = conn_open("DISCORD", n->gw_host, n->gw_port, 4096, n->gw_tls ? SEC_TLS : SEC_PLAIN, err, sizeof err);
	if (!c) {
		dlog(n, "gateway connect failed: %.80s", err);
		reconnect(n, n->can_resume, "connect");
		return;
	}
	c->timeout_ms = 20000;
	n->c = c;
	if (n->zon && !n->zoff && n->zin && (n->z = dcz_new()) != 0)
		ws_init(&n->ws, (char *)n->zin, n->zcap, WS_SKIP_BIG);
	else
		ws_init(&n->ws, n->gwbuf, n->gwcap, WS_SKIP_BIG);
	n->zlen = 0;
	if (n->gw_port && !((n->gw_tls && n->gw_port == 443) || (!n->gw_tls && n->gw_port == 80)))
		snprintf(host, sizeof host, "%s:%u", n->gw_host, n->gw_port);
	else
		dc_copy(host, (int)sizeof host, n->gw_host);
	snprintf(path, sizeof path, n->z ? "/?v=10&encoding=json&compress=zlib-stream" : "/?v=10&encoding=json");
	if (!ws_start(&n->ws, c, host, path, 0)) {
		dlog(n, "gateway upgrade failed");
		reconnect(n, n->can_resume, "upgrade");
		return;
	}
	n->state = S_HS;
}

static void send_heartbeat(ECN *n)
{
	char b[48];
	if (n->have_seq)
		snprintf(b, sizeof b, "{\"op\":1,\"d\":%ld}", n->seq);
	else
		snprintf(b, sizeof b, "{\"op\":1,\"d\":null}");
	gw_send(n, b);
}

/* IDENTIFY or RESUME, once its time has come (an IDENTIFY not within 5 s of the last: Discord's limit) */
static void send_ident(ECN *n)
{
	char b[520];
	int k;
	if (n->ident_kind == 2) {
		k = snprintf(b, sizeof b, "{\"op\":6,\"d\":{\"token\":");
		k = js_put(b, k, sizeof b, n->token);
		if (k > 0)
			k += snprintf(b + k, sizeof b - (size_t)k, ",\"session_id\":\"%s\",\"seq\":%ld}}", n->session, n->seq);
	} else {
		k = snprintf(b, sizeof b, "{\"op\":2,\"d\":{\"token\":");
		k = js_put(b, k, sizeof b, n->token);
		if (k > 0 && n->user)	/* [K] a client's IDENTIFY: capabilities, properties, no intents; seen as invisible (no
					   "online" shown to anyone) */
			k += snprintf(b + k, sizeof b - (size_t)k,
				      ",\"capabilities\":%d,\"properties\":{\"os\":\"Atari TOS\",\"browser\":\"EChat\",\"device\":\"EChat\"},"
				      "\"presence\":{\"status\":\"invisible\",\"since\":0,\"activities\":[],\"afk\":false}}}", U_CAPS);
		else if (k > 0)
			k += snprintf(b + k, sizeof b - (size_t)k,
				      ",\"intents\":%d,\"properties\":{\"os\":\"atari\",\"browser\":\"echat\",\"device\":\"echat\"}}}", INTENTS);
		n->last_ident = n->h->ms();
		n->have_ident = 1;
		n->fresh_ident = 1;
	}
	if (k > 0)
		gw_send(n, b);
	memset(b, 0, sizeof b);	/* (the token sat in it) */
	dlog(n, "sent %s", n->ident_kind == 2 ? "resume" : "identify");
	n->ident_kind = 0;
}

static void emit_online(ECN *n)
{
	n->backoff = 0;
	status(n, "Online");
}

/* from_rest: our own send's answer (the message is shown from it, its id remembered); else the gateway's:
   what we sent already shows, so its echo is dropped */
static void on_message_create(ECN *n, JS *d, int update, int from_rest)
{
	ECN_MSG m;
	DC_MX x;
	CHAN *c;
	char *text = n->tmp;
	QE *e;
	int counted = 0;
	if (!dc_message_q(d, &m, text, DC_TEXT, n->my_id, &x, seen_has, n))
		return;
	if (update && !(m.flags & ECN_MSG_EDITED))
		return;			/* (an embed resolved, a pin: nothing to show) */
	if (!update && !from_rest && (m.flags & ECN_MSG_OUT)) {
		int i;
		for (i = 0; i < SENT_N; i++)
			if (n->sent[i][0] && !strcmp(n->sent[i], m.id))
				return;	/* (the echo of what we sent: shown already) */
	}
	if (!update && from_rest) {
		dc_copy(n->sent[n->sent_i], DC_SNOW, m.id);
		n->sent_i = (n->sent_i + 1) % SENT_N;
	}
	c = find_ch(n, m.chat);
	if (!c && !x.guild[0] && m.chat[0]) {
		c = new_ch(n, m.chat);	/* a direct message: its row appears with its first message */
		if (c) {
			c->guild = DM;
			if (!(m.flags & ECN_MSG_OUT)) {
				dc_copy(c->name, (int)sizeof c->name, m.sender);
				dc_copy(c->uid, (int)sizeof c->uid, x.author);
				dc_copy(c->avatar, (int)sizeof c->avatar, x.avatar);
			}
			dc_cut8(c->name, sizeof c->name);
		}
	} else if (c && c->guild == DM && !(m.flags & ECN_MSG_OUT) && x.author[0] && strcmp(c->avatar, x.avatar) &&
		   (!c->uid[0] || !strcmp(c->uid, x.author))) {
		dc_copy(c->uid, (int)sizeof c->uid, x.author);	/* their new picture */
		dc_copy(c->avatar, (int)sizeof c->avatar, x.avatar);
		c->dirty = 1;
	}
	if (!c)
		return;
	if (!update && n->user && m.id[0]) {
		/* a CHANNEL_UNREAD_UPDATE may have counted this message already (c->last is its id then) */
		counted = c->last[0] && dc_snow_cmp(m.id, c->last) <= 0 && !from_rest;
		if (!c->last[0] || dc_snow_cmp(m.id, c->last) > 0)
			dc_copy(c->last, (int)sizeof c->last, m.id);
	}
	if (!update) {
		char *nl;
		c->time = m.time ? m.time : c->time;
		dc_copy(c->preview, (int)sizeof c->preview, text);
		if ((nl = strchr(c->preview, '\n')) != 0)
			*nl = 0;
		dc_cut8(c->preview, sizeof c->preview);
		c->dirty = 1;
	}
	n->nevents++;
	if (!strcmp(m.chat, n->open_chat)) {
		e = qpush(n);
		if (!e)
			return;
		seen_add(n, m.id);
		e->ev.type = ECN_EV_MESSAGE;
		e->ev.msg = m;
		memcpy(e->text, text, strlen(text) + 1);
		e->ev.msg.text = e->text;
	} else if (!update && !(m.flags & ECN_MSG_OUT) && !counted) {
		c->unread++;
	}
}

/* [K] an own account's CHANNEL_UNREAD_UPDATE: {guild_id, channel_unread_updates: [{id, last_message_id}]}: a server's
   channels with a newer message (its text does not come): the row's time, and one more unread */
static void on_unread_update(ECN *n, JS *d)
{
	char key[32];
	if (!n->user || js_peek(d) != '{')
		return;
	js_obj(d);
	while (js_key(d, key, sizeof key)) {
		if (!strcmp(key, "channel_unread_updates") && js_peek(d) == '[') {
			js_arr(d);
			while (js_item(d)) {
				char k2[24], id[DC_SNOW], last[DC_SNOW];
				CHAN *c;
				id[0] = last[0] = 0;
				if (js_peek(d) != '{') {
					js_skip(d);
					continue;
				}
				js_obj(d);
				while (js_key(d, k2, sizeof k2)) {
					if (!strcmp(k2, "id"))
						js_str(d, id, sizeof id);
					else if (!strcmp(k2, "last_message_id"))
						js_str(d, last, sizeof last);
					else
						js_skip(d);
				}
				c = id[0] && last[0] ? find_ch(n, id) : 0;
				if (c && (!c->last[0] || dc_snow_cmp(last, c->last) > 0)) {
					dc_copy(c->last, (int)sizeof c->last, last);
					if (snow_time(last))
						c->time = snow_time(last);
					if (strcmp(c->id, n->open_chat))
						c->unread++;
					c->dirty = 1;
				}
			}
		} else
			js_skip(d);
	}
}

static void on_message_delete(ECN *n, JS *d)
{
	char key[24], id[DC_SNOW], ch[DC_SNOW];
	QE *e;
	id[0] = ch[0] = 0;
	if (js_peek(d) != '{')
		return;
	js_obj(d);
	while (js_key(d, key, sizeof key)) {
		if (!strcmp(key, "id"))
			js_str(d, id, sizeof id);
		else if (!strcmp(key, "channel_id"))
			js_str(d, ch, sizeof ch);
		else
			js_skip(d);
	}
	if (!id[0] || strcmp(ch, n->open_chat) || !(e = qpush(n)))
		return;
	e->ev.type = ECN_EV_DELETED;
	dc_copy(e->ev.msg.chat, (int)sizeof e->ev.msg.chat, ch);
	dc_copy(e->ev.msg.id, (int)sizeof e->ev.msg.id, id);
}


/* ---- an own account's READY: the direct messages, the servers, the read state [K] ---- */

typedef struct { const char *p; long t; int done; } PICK;

/* the objects of the array at arr: where each starts and its time (a direct message's last_message_id, a server's
   newest channel message), up to max kept; *total: how many there were (a server that is only an id does not count) */
static int scan_array(const JS *arr, int servers, PICK *pk, int max, int *total)
{
	JS j = *arr;
	int n = 0;
	*total = 0;
	if (js_peek(&j) != '[')
		return 0;
	js_arr(&j);
	while (js_item(&j)) {
		JS o;
		char key[24], last[DC_SNOW];
		const char *start;
		long t = 0;
		int hasch = 0;
		js_peek(&j);
		start = j.p;
		o = j;
		last[0] = 0;
		if (js_peek(&o) == '{') {
			js_obj(&o);
			while (js_key(&o, key, sizeof key)) {
				if (!servers && !strcmp(key, "last_message_id"))
					js_str(&o, last, sizeof last);
				else if (servers && !strcmp(key, "channels") && js_peek(&o) == '[') {
					js_arr(&o);
					hasch = 1;
					while (js_item(&o)) {
						JS c = o;
						char k2[24], l2[DC_SNOW];
						long t2;
						l2[0] = 0;
						if (js_peek(&c) == '{') {
							js_obj(&c);
							while (js_key(&c, k2, sizeof k2)) {
								if (!strcmp(k2, "last_message_id"))
									js_str(&c, l2, sizeof l2);
								else
									js_skip(&c);
							}
						}
						t2 = (long)snow_time(l2);
						if (t2 > t)
							t = t2;
						js_skip(&o);
					}
				} else
					js_skip(&o);
			}
		}
		if (!servers)
			t = (long)snow_time(last);
		js_skip(&j);
		if (j.bad)
			break;
		if (servers && !hasch)
			continue;
		(*total)++;
		if (n < max) {
			pk[n].p = start;
			pk[n].t = t;
			pk[n].done = 0;
			n++;
		}
	}
	return n;
}

/* the newest one of pk[0..n) not taken yet (marked taken), -1 when none is left */
static int pick_top(PICK *pk, int n)
{
	int i, best = -1;
	for (i = 0; i < n; i++)
		if (!pk[i].done && (best < 0 || pk[i].t > pk[best].t))
			best = i;
	if (best >= 0)
		pk[best].done = 1;
	return best;
}

/* one private channel at o: a direct message (type 1) or a group chat (3): a row */
static void user_dm(ECN *n, JS *o)
{
	char key[24], id[DC_SNOW], last[DC_SNOW], gname[44], who[44];
	int type = 0;
	CHAN *c;
	id[0] = last[0] = gname[0] = who[0] = 0;
	if (js_peek(o) != '{') {
		js_skip(o);
		return;
	}
	js_obj(o);
	while (js_key(o, key, sizeof key)) {
		if (!strcmp(key, "id"))
			js_str(o, id, sizeof id);
		else if (!strcmp(key, "type"))
			type = (int)js_num(o, 0);
		else if (!strcmp(key, "last_message_id"))
			js_str(o, last, sizeof last);
		else if (!strcmp(key, "name"))
			js_str(o, gname, sizeof gname);
		else if (!strcmp(key, "recipients") && js_peek(o) == '[') {
			js_arr(o);
			while (js_item(o)) {
				char nm[ECN_NAME];
				nm[0] = 0;
				dc_user_name(o, nm, sizeof nm);
				if (nm[0] && strlen(who) + strlen(nm) + 3 < sizeof who) {
					if (who[0])
						strcat(who, ", ");
					strcat(who, nm);
				}
			}
		} else
			js_skip(o);
	}
	if (o->bad || !id[0] || (type != 1 && type != 3))
		return;
	c = find_ch(n, id);
	if (!c)
		c = new_ch(n, id);
	if (!c) {
		n->drop_ch++;
		return;
	}
	c->guild = DM;
	dc_copy(c->name, (int)sizeof c->name, type == 3 && gname[0] ? gname : who);
	dc_cut8(c->name, sizeof c->name);
	dc_copy(c->last, (int)sizeof c->last, last);
	if (!c->time)
		c->time = snow_time(last);
	c->dirty = 1;
}

/* the private_channels array at arr (e: the end of the buffer): the newest U_DM of them become rows */
static void user_dms(ECN *n, const JS *arr, PICK *pk)
{
	int total, k, i, got = scan_array(arr, 0, pk, U_SCAN, &total);
	for (k = 0; k < U_DM && (i = pick_top(pk, got)) >= 0; k++) {
		JS o;
		js_init(&o, pk[i].p, arr->e - pk[i].p);
		user_dm(n, &o);
	}
	n->drop_ch += total - k > 0 ? total - k : 0;
	dlog(n, "ready: %d direct chats of %d taken", k, total);
}

/* the guilds array: the servers with the newest messages, as many as the table has room for */
static void user_servers(ECN *n, const JS *arr, PICK *pk)
{
	int total, k, i, got = scan_array(arr, 1, pk, U_SCAN, &total), room = MAXGD - n->ngd;
	for (k = 0; k < room && (i = pick_top(pk, got)) >= 0; k++) {
		JS o;
		js_init(&o, pk[i].p, arr->e - pk[i].p);
		guild_create(n, &o);
	}
	n->drop_gd += total - k > 0 ? total - k : 0;
	dlog(n, "ready: %d servers of %d taken", k, total);
}

/* the read state ({"entries": [...]} or an array of them): a row with a newer message than its entry's, or with
   mentions, is unread (Discord gives no count of messages: one, or the mentions) */
static void user_readstate(ECN *n, const JS *rs)
{
	JS j = *rs, a = *rs;
	char key[24];
	int seen = 0, unread = 0;
	if (js_peek(&j) == '{') {		/* [K] with VERSIONED_READ_STATES */
		js_obj(&j);
		a.bad = 1;
		while (js_key(&j, key, sizeof key)) {
			if (!strcmp(key, "entries") && js_peek(&j) == '[') {
				a = j;
				js_skip(&j);
			} else
				js_skip(&j);
		}
	}
	if (a.bad || js_peek(&a) != '[')
		return;
	js_arr(&a);
	while (js_item(&a) && seen < U_RS) {
		char k2[24], id[DC_SNOW], lastread[DC_SNOW];
		long mentions = 0;
		CHAN *c;
		id[0] = lastread[0] = 0;
		seen++;
		if (js_peek(&a) != '{') {
			js_skip(&a);
			continue;
		}
		js_obj(&a);
		while (js_key(&a, k2, sizeof k2)) {
			if (!strcmp(k2, "id"))
				js_str(&a, id, sizeof id);
			else if (!strcmp(k2, "last_message_id"))
				js_str(&a, lastread, sizeof lastread);
			else if (!strcmp(k2, "mention_count"))
				mentions = js_num(&a, 0);
			else
				js_skip(&a);
		}
		c = id[0] ? find_ch(n, id) : 0;
		if (c) {
			int u = c->last[0] && (!lastread[0] || dc_snow_cmp(c->last, lastread) > 0) ? 1 : 0;
			if (mentions > u)
				u = mentions > 99 ? 99 : (int)mentions;
			if (u != c->unread) {
				c->unread = u;
				c->dirty = 1;
			}
			unread += u != 0;
		}
	}
	dlog(n, "ready: read state, %d entries, %d chats unread", seen, unread);
}

/* the whole of an own account's READY, once its session and user are read */
static void user_ready(ECN *n, const JS *pc, const JS *gl, const JS *rs)
{
	PICK *pk = malloc(U_SCAN * sizeof *pk);
	n->drop_gd = n->drop_ch = 0;
	if (!pk) {
		dlog(n, "ready: no memory for the scan");
		return;
	}
	if (pc->p)
		user_dms(n, pc, pk);
	if (gl->p)
		user_servers(n, gl, pk);
	if (rs->p)
		user_readstate(n, rs);
	free(pk);
}

static void on_ready(ECN *n, JS *d)
{
	char key[24], url[96];
	QE *e;
	JS pc, gl, rs;			/* an own account: where its direct messages, servers and read state are */
	memset(&pc, 0, sizeof pc);
	memset(&gl, 0, sizeof gl);
	memset(&rs, 0, sizeof rs);
	url[0] = 0;
	n->session[0] = n->my_id[0] = 0;
	if (js_peek(d) != '{')
		return;
	js_obj(d);
	while (js_key(d, key, sizeof key)) {
		if (n->user && !strcmp(key, "private_channels") && js_peek(d) == '[') {
			pc = *d;
			js_skip(d);
		} else if (n->user && !strcmp(key, "guilds") && js_peek(d) == '[') {
			gl = *d;
			js_skip(d);
		} else if (n->user && !strcmp(key, "read_state")) {
			js_peek(d);
			rs = *d;
			js_skip(d);
		} else if (!strcmp(key, "session_id"))
			js_str(d, n->session, sizeof n->session);
		else if (!strcmp(key, "resume_gateway_url"))
			js_str(d, url, sizeof url);
		else if (!strcmp(key, "user") && js_peek(d) == '{') {
			js_obj(d);
			while (js_key(d, key, sizeof key)) {
				if (!strcmp(key, "id"))
					js_str(d, n->my_id, sizeof n->my_id);
				else
					js_skip(d);
			}
		} else
			js_skip(d);
	}
	/* the address a session resumes at: "wss://host" or "ws://host:port" */
	n->gw_host[0] = 0;
	if (url[0]) {
		const char *p = url, *e2;
		int tls = 0;
		if (!strncmp(p, "wss://", 6))
			p += 6, tls = 1;
		else if (!strncmp(p, "ws://", 5))
			p += 5;
		e2 = p;
		while (*e2 && *e2 != '/' && *e2 != ':')
			e2++;
		if (e2 > p && e2 - p < (long)sizeof n->gw_host) {
			memcpy(n->gw_host, p, (size_t)(e2 - p));
			n->gw_host[e2 - p] = 0;
			n->gw_port = *e2 == ':' ? (unsigned short)atoi(e2 + 1) : (tls ? 443 : 80);
			n->gw_tls = tls;
		}
	}
	if (!n->gw_host[0]) {
		dc_copy(n->gw_host, (int)sizeof n->gw_host, n->gw_def);
		n->gw_port = n->gw_def_port;
		n->gw_tls = n->gw_def_tls;
	}
	n->can_resume = n->session[0] != 0;
	n->resume_fail = 0;
	n->got_ready = 1;
	n->inval_run = 0;
	n->boot = 0;
	if (n->user)
		user_ready(n, &pc, &gl, &rs);
	if (n->ready_seen && n->open_chat[0])
		n->refill = 1;		/* a session anew after one lost: what came meanwhile is asked for again */
	if (!n->ready_seen) {
		n->ready_seen = 1;
		if ((e = qpush(n)) != 0) {
			e->ev.type = ECN_EV_SIGNIN;
			e->ev.ask = ECN_ASK_NONE;
		}
	}
	emit_online(n);
	if (n->user && (n->drop_gd || n->drop_ch)) {	/* the tables are small: say what did not fit */
		char m[64];
		if (n->drop_gd)
			snprintf(m, sizeof m, "Online: %d servers and %d chats don't fit and are left out", n->drop_gd, n->drop_ch);
		else
			snprintf(m, sizeof m, "Online: %d chats don't fit and are left out", n->drop_ch);
		status(n, m);
		dlog(n, "left out: %d servers, %d chats", n->drop_gd, n->drop_ch);
	}
	dlog(n, "ready");
}

/* a role of a guild changed (GUILD_ROLE_UPDATE's role, GUILD_ROLE_DELETE's role_id): if it is @everyone's or one of
   the bot's, the guild's permissions are fetched again */
static void role_event(ECN *n, JS *d)
{
	char key[16], gid[DC_SNOW], rid[DC_SNOW];
	int g, i, mine = 0;
	gid[0] = rid[0] = 0;
	if (js_peek(d) != '{')
		return;
	js_obj(d);
	while (js_key(d, key, sizeof key)) {
		if (!strcmp(key, "guild_id"))
			js_str(d, gid, sizeof gid);
		else if (!strcmp(key, "role_id"))
			js_str(d, rid, sizeof rid);
		else if (!strcmp(key, "role") && js_peek(d) == '{') {
			char k2[8];
			js_obj(d);
			while (js_key(d, k2, sizeof k2)) {
				if (!strcmp(k2, "id"))
					js_str(d, rid, sizeof rid);
				else
					js_skip(d);
			}
		} else
			js_skip(d);
	}
	if ((g = find_gd(n, gid)) < 0 || !rid[0])
		return;
	if (!n->gd[g].gp.known || !strcmp(rid, gid))
		mine = 1;
	for (i = 0; i < n->gd[g].gp.nroles; i++)
		mine |= n->gd[g].gp.role[i] == dc_low32(rid);
	if (mine)
		n->gd[g].refresh = 1;
}

/* the bot's own member changed (its roles): the permissions are fetched again */
static void member_event(ECN *n, JS *d)
{
	char key[16], gid[DC_SNOW];
	JS j = *d;
	DC_GP tmp;
	int g;
	gid[0] = 0;
	memset(&tmp, 0, sizeof tmp);
	if (js_peek(&j) != '{' || !dc_member_roles(&j, n->my_id, &tmp))
		return;
	j = *d;
	js_obj(&j);
	while (js_key(&j, key, sizeof key)) {
		if (!strcmp(key, "guild_id"))
			js_str(&j, gid, sizeof gid);
		else
			js_skip(&j);
	}
	if ((g = find_gd(n, gid)) >= 0)
		n->gd[g].refresh = 1;
}

static void dispatch(ECN *n, const char *t, JS *d)
{
	if (!strcmp(t, "READY"))
		on_ready(n, d);
	else if (!strcmp(t, "RESUMED")) {
		n->resume_fail = 0;
		n->got_ready = 1;
		n->inval_run = 0;
		emit_online(n);
	}
	else if (!strcmp(t, "GUILD_CREATE"))
		guild_create(n, d);
	else if (!strcmp(t, "CHANNEL_CREATE") || !strcmp(t, "CHANNEL_UPDATE")) {
		take_channel(n, d, -1);
	} else if (!strcmp(t, "CHANNEL_DELETE")) {
		char key[24], id[DC_SNOW];
		CHAN *c;
		id[0] = 0;
		if (js_peek(d) == '{') {
			js_obj(d);
			while (js_key(d, key, sizeof key)) {
				if (!strcmp(key, "id"))
					js_str(d, id, sizeof id);
				else
					js_skip(d);
			}
		}
		if ((c = find_ch(n, id)) != 0)
			c->gone = 1;
	} else if (!strcmp(t, "GUILD_DELETE")) {
		char key[24], id[DC_SNOW];
		int g, i, unavailable = 0;
		id[0] = 0;
		if (js_peek(d) == '{') {
			js_obj(d);
			while (js_key(d, key, sizeof key)) {
				if (!strcmp(key, "id"))
					js_str(d, id, sizeof id);
				else if (!strcmp(key, "unavailable"))
					unavailable = js_bool(d);
				else
					js_skip(d);
			}
		}
		g = unavailable ? -1 : find_gd(n, id);	/* (an outage: the server comes back) */
		for (i = 0; g >= 0 && i < MAXCH; i++)
			if (n->ch[i].used && n->ch[i].guild == g)
				n->ch[i].gone = 1;
	} else if (!strcmp(t, "GUILD_ROLE_UPDATE") || !strcmp(t, "GUILD_ROLE_DELETE"))
		role_event(n, d);
	else if (!strcmp(t, "GUILD_MEMBER_UPDATE"))
		member_event(n, d);
	else if (!strcmp(t, "MESSAGE_CREATE"))
		on_message_create(n, d, 0, 0);
	else if (!strcmp(t, "MESSAGE_UPDATE"))
		on_message_create(n, d, 1, 0);
	else if (!strcmp(t, "MESSAGE_DELETE"))
		on_message_delete(n, d);
	else if (!strcmp(t, "CHANNEL_UNREAD_UPDATE"))
		on_unread_update(n, d);
}

/* one gateway message (JSON) at buf */
static void gw_message(ECN *n, char *buf, long blen)
{
	JS j, d;
	char key[24], t[40];
	int op = -1;
	long s = -1;
	const char *ds = 0;
	t[0] = 0;
	js_init(&j, buf, blen);
	if (js_peek(&j) != '{')
		return;
	js_obj(&j);
	while (js_key(&j, key, sizeof key)) {
		if (!strcmp(key, "op"))
			op = (int)js_num(&j, 0);
		else if (!strcmp(key, "s")) {
			if (js_peek(&j) == '"' || js_peek(&j) == 'n')
				js_skip(&j);
			else
				s = js_num(&j, 0);
		} else if (!strcmp(key, "t"))
			js_str(&j, t, sizeof t);
		else if (!strcmp(key, "d")) {
			js_peek(&j);
			ds = j.p;
			js_skip(&j);
		} else
			js_skip(&j);
	}
	if (j.bad)
		return;
	if (ds)
		js_init(&d, ds, buf + blen - ds);
	else
		js_init(&d, "null", 4);
	switch (op) {
	case 0:
		if (s >= 0) {
			n->seq = s;
			n->have_seq = 1;
		}
		dispatch(n, t, &d);
		break;
	case 1:			/* the gateway asks for a heartbeat now */
		send_heartbeat(n);
		break;
	case 7:			/* RECONNECT */
		ws_close(&n->ws, 4000, "reconnect");
		reconnect(n, 1, "asked to reconnect");
		break;
	case 9: {		/* INVALID_SESSION: d says whether it can be resumed */
		int r = js_bool(&d);
		if (n->user && ++n->inval_run >= U_IDENT_TRIES) {
			/* [K] an account that needs a check (verification, a captcha, an unusual login) is not given a session:
			   asking again every few seconds would only look like abuse. Stop, and say what to do */
			gw_drop(n);
			n->state = S_FAILED;
			dlog(n, "invalid session %d times: stopped", n->inval_run);
			say(n, ECN_EV_ERROR, CHECK_MSG);
			return;
		}
		if (r && n->session[0] && n->have_seq && ++n->resume_fail < 3)
			n->can_resume = 1;
		else {			/* not resumable (or refused as resumable three times in a row): a new session */
			n->can_resume = 0;
			n->session[0] = 0;
			n->have_seq = 0;
			n->resume_fail = 0;
		}
		n->ident_kind = n->can_resume ? 2 : 1;
		n->ident_at = n->h->ms() + 1000 + rnd(n) % 4000;	/* Discord: wait 1 to 5 s */
		if (n->ident_kind == 1 && n->have_ident && !after(n->ident_at, n->last_ident + 5000))
			n->ident_at = n->last_ident + 5000;	/* and an IDENTIFY not within 5 s of the last */
		dlog(n, "invalid session, resumable %d", n->can_resume);
		break;
	}
	case 10: {		/* HELLO */
		long iv = 41250;
		unsigned long now = n->h->ms();
		js_obj(&d);
		while (js_key(&d, key, sizeof key)) {
			if (!strcmp(key, "heartbeat_interval"))
				iv = js_num(&d, 0);
			else
				js_skip(&d);
		}
		if (iv < 200)
			iv = 200;
		n->hb_ms = (unsigned long)iv;
		n->hb_due = now + (unsigned long)iv / 1024 * (rnd(n) & 1023);	/* the first after interval * jitter */
		n->hb_ack = 1;
		n->got_hello = 1;
		n->ident_kind = n->can_resume && n->have_seq ? 2 : 1;
		n->ident_at = now;
		if (n->ident_kind == 1 && n->have_ident && !after(now, n->last_ident + 5000))
			n->ident_at = n->last_ident + 5000;
		dlog(n, "hello, heartbeat %ld ms", iv);
		break;
	}
	case 11:
		n->hb_ack = 1;
		break;
	default:
		break;
	}
}

static void gw_closed(ECN *n, int code)
{
	dlog(n, "gateway closed, code %d", code);
	switch (code) {
	case 4004:		/* authentication failed */
		gw_drop(n);
		n->token[0] = 0;
		n->h->save(n->tokfile, "-", 1);
		ask_token(n, "Discord did not accept that token");
		return;
	case 4010: case 4011: case 4012: case 4013: case 4014:
		gw_drop(n);
		n->state = S_FAILED;
		if (n->user)		/* [K] no intents here: a refusal means Discord changed what a client sends */
			say(n, ECN_EV_ERROR, "Discord refused EChat's connection for this account. Its client protocol may have changed.");
		else if (code == 4014)	/* disallowed intents: MESSAGE_CONTENT is not on in the developer portal */
			say(n, ECN_EV_ERROR, "Discord needs Message Content Intent turned on for this bot (developer portal, Bot page).");
		else
			say(n, ECN_EV_ERROR, "Discord refused this bot's connection (sharding or intents are not set up as EChat needs).");
		return;
	case 4007: case 4009:	/* a bad sequence, a timed-out session: a new one */
		reconnect(n, 0, "session lost");
		return;
	case 4002: case 4003: case 4005:	/* our mistake (a payload, an order of calls): start the session over */
	case 1000: case 1001:	/* Discord closes a session it ends with these: it can't be resumed */
		reconnect(n, 0, "closed for good");
		return;
	case 4008:		/* rate limited: slower */
		reconnect(n, 1, "rate limited");
		if (n->backoff < 5000)
			n->backoff = 5000, n->retry_at = n->h->ms() + 5000;
		return;
	default:		/* 4000, 4001, and a link that just dropped (1006): resume */
		reconnect(n, 1, "closed");
	}
}

/* the packed stream is of no use any more: connect again without compression (a lost event that nobody knows
   the sequence number of can't be resumed past: resume 0 starts a session anew) */
static void z_fail(ECN *n, int resume, const char *why)
{
	n->zoff = 1;
	ws_close(&n->ws, 4000, "zlib");
	reconnect(n, resume, why);
}

/* a message of the zlib stream in the ws buffer: whole when it ends in 00 00 ff ff, else the next message of
   the socket is read after it (it goes on in the same buffer). 1: the link was dropped */
static int z_message(ECN *n)
{
	long len = n->zlen + n->ws.len, total = 0;
	int r;
	if (n->ws.type != WS_BINARY) {
		z_fail(n, 1, "not a packed message");
		return 1;
	}
	if (len < 4 || memcmp(n->zin + len - 4, "\0\0\xff\xff", 4)) {
		n->zlen = len;
		n->ws.buf = (char *)n->zin + len;
		n->ws.cap = n->zcap - len;
		if (n->ws.cap < 2) {
			z_fail(n, 0, "a packed message too big for its buffer");
			return 1;
		}
		return 0;
	}
	n->zlen = 0;
	n->ws.buf = (char *)n->zin;
	n->ws.cap = n->zcap;
	r = dcz_inflate(n->z, n->zin, len, n->gwbuf, n->gwcap - 1, &total);
	if (r == DCZ_BAD) {
		z_fail(n, 1, "damaged zlib stream");
		return 1;
	}
	if (r == DCZ_BIG) {
		n->skipped++;
		dlog(n, "an event too big for the buffer skipped (%ld bytes)", total);
		ready_skipped(n);
		return 0;
	}
	n->gwbuf[total] = 0;
	gw_message(n, n->gwbuf, total);
	return 0;
}

static void pump(ECN *n, unsigned ms)
{
	unsigned long t0 = n->h->ms(), now;
	int spin = 0;
	for (;;) {
		int r;
		if (n->qn > QN - 3)
			break;		/* the core takes its events first: the buffer is reused by the next read */
		r = ws_poll(&n->ws);
		now = n->h->ms();
		if (r == WS_OPENED) {
			n->state = S_LIVE;
		} else if (r == WS_MESSAGE) {
			if (n->z) {
				if (z_message(n))
					return;
			} else
				gw_message(n, n->ws.buf, n->ws.len);
			if (!n->c)	/* (RECONNECT: the link was dropped by the message) */
				return;
		} else if (r == WS_SKIPPED) {
			if (n->z) {	/* a packed message lost: the stream can't go on */
				z_fail(n, 0, "a packed message too big for its buffer");
				return;
			}
			n->skipped++;
			dlog(n, "an event too big for the buffer skipped (%lu bytes)", n->ws.skipped);
			ready_skipped(n);
		} else if (r == WS_CLOSED) {
			gw_closed(n, n->ws.close_code);
			return;
		} else if (r == WS_ERROR) {
			dlog(n, "gateway error: %.60s", n->ws.err);
			reconnect(n, 1, "error");
			return;
		} else
			break;
		if (now - t0 >= ms || ++spin > 32)
			break;
	}
}

static void timers(ECN *n)
{
	unsigned long now = n->h->ms();
	if (n->state != S_LIVE || !n->got_hello)
		return;
	if (n->ident_kind && after(now, n->ident_at))
		send_ident(n);
	if (n->hb_ms && after(now, n->hb_due)) {
		if (!n->hb_ack) {	/* no ACK for the last one: a dead link (Discord's rule) */
			ws_close(&n->ws, 4000, "no ack");
			reconnect(n, 1, "no heartbeat ack");
			return;
		}
		n->hb_ack = 0;
		send_heartbeat(n);
		n->hb_due += n->hb_ms;
	}
}

/* ---- a history page ---- */

static int hist_run(ECN *n)
{
	char path[160], err[160];
	long wait = 0;
	int st, k, count;
	unsigned long now = n->h->ms();
	JS j;
	if (!n->hist.on)
		return 0;
	if (n->hn || n->hbody.s)
		return 0;		/* the last page is still being given out */
	count = n->hist.count;
	k = snprintf(path, sizeof path, "/channels/%s/messages?limit=%d", n->hist.chat, count);
	if (n->hist.before[0])
		snprintf(path + k, sizeof path - (size_t)k, "&before=%s", n->hist.before);
	sb_init(&n->hbody);
	err[0] = 0;
	st = dc_rest_get(&n->rest, now, path, &n->hbody, HIST_BODY, &wait, err, sizeof err);
	if (st == DC_REST_DEFER) {
		sb_free(&n->hbody);
		memset(&n->hbody, 0, sizeof n->hbody);
		return 0;
	}
	n->hist.on = 0;
	if (st == 429) {
		QE *e = qpush(n);
		dlog(n, "rate limited, %ld ms", wait);
		if (e) {
			e->ev.type = ECN_EV_WAIT;
			e->ev.seconds = (int)((wait + 999) / 1000);
		}
		n->hist.on = 1;		/* asked again once it is over */
		sb_free(&n->hbody);
		memset(&n->hbody, 0, sizeof n->hbody);
		return 1;
	}
	if (st != 200 && refused(n, st, &n->hbody)) {
		sb_free(&n->hbody);
		memset(&n->hbody, 0, sizeof n->hbody);
		return 1;
	}
	if (st != 200) {
		char m[160];
		if (!st)
			snprintf(m, sizeof m, "Can't reach Discord for the messages");
		else if (st == 403)
			snprintf(m, sizeof m, n->user ? "You may not read this channel" : "The bot may not read this channel");
		else
			snprintf(m, sizeof m, "Discord answered %d to the messages", st);
		dlog(n, "history failed: %d", st);
		say(n, ECN_EV_ERROR, m);
		sb_free(&n->hbody);
		memset(&n->hbody, 0, sizeof n->hbody);
		return 1;
	}
	/* the page's messages, oldest first: their places first (the page comes newest first) */
	js_init(&j, n->hbody.s ? n->hbody.s : "", n->hbody.len);
	n->hn = 0;
	if (js_peek(&j) == '[') {
		js_arr(&j);
		while (js_item(&j) && n->hn < HIST_MAX) {
			js_peek(&j);
			n->hoff[n->hn++] = (long)(j.p - n->hbody.s);
			js_skip(&j);
		}
	}
	if (j.bad && !n->hn) {
		dlog(n, "history page unreadable (%ld bytes)", n->hbody.len);
		say(n, ECN_EV_ERROR, "Discord's answer could not be read");
		sb_free(&n->hbody);
		memset(&n->hbody, 0, sizeof n->hbody);
		return 1;
	}
	n->hnext = n->hn - 1;
	n->hdir = n->hist.dir;
	n->hcount = count;
	dc_copy(n->hchat, (int)sizeof n->hchat, n->hist.chat);
	if (!n->hn) {		/* an empty page: only its end */
		n->hnext = -1;
	}
	n->hn = n->hn ? n->hn : -1;	/* -1: the end event still to come */
	return 1;
}

/* ---- a guild's permissions fetched again: the bot's member, the roles, the channels (one call a turn) ---- */

static void perm_run(ECN *n)
{
	char path[96], err[160];
	long wait = 0;
	int st;
	SBUF b;
	GUILD *g;
	JS j;
	if (!n->pr.on) {
		int i;
		for (i = 0; i < n->ngd && !n->gd[i].refresh; i++)
			;
		if (i == n->ngd)
			return;
		n->pr.on = 1;
		n->pr.gi = i;
		n->pr.phase = 0;
		n->pgp = n->gd[i].gp;
		n->pgp.nroles = n->pgp.have_member = n->pgp.have_roles = n->pgp.known = n->pgp.all = 0;
		if (n->pgp.owner)
			n->pgp.have_member = n->pgp.have_roles = 1, n->pgp.base = 0xffffffffu;
	}
	g = &n->gd[n->pr.gi];
	if (n->pr.phase == 0 && n->pgp.owner)
		n->pr.phase = 2;
	snprintf(path, sizeof path, n->pr.phase == 0 ? "/guilds/%s/members/%s" : n->pr.phase == 1 ? "/guilds/%s/roles" : "/guilds/%s/channels",
		 g->id, n->my_id);
	sb_init(&b);
	err[0] = 0;
	st = dc_rest_get(&n->rest, n->h->ms(), path, &b, HIST_BODY, &wait, err, sizeof err);
	if (st == DC_REST_DEFER || st == 429) {
		sb_free(&b);
		return;			/* (asked again next turn: the rate limit holds it) */
	}
	js_init(&j, b.s ? b.s : "", b.len);
	if (st != 200) {
		dlog(n, "permissions: answer %d", st);
		g->refresh = 0;
		n->pr.on = 0;
	} else if (n->pr.phase == 0) {
		if (!dc_member_roles(&j, n->my_id, &n->pgp)) {
			dlog(n, "permissions: no member answer");
			g->refresh = 0;
			n->pr.on = 0;
		} else
			n->pr.phase = 1;
	} else if (n->pr.phase == 1) {
		dc_roles_base(&j, &n->pgp);
		dc_guild_done(&n->pgp);
		if (!n->pgp.known) {
			dlog(n, "permissions: no roles answer");
			g->refresh = 0;
			n->pr.on = 0;
		} else
			n->pr.phase = 2;
	} else {
		dc_guild_done(&n->pgp);
		g->gp = n->pgp;
		if (js_peek(&j) == '[') {
			js_arr(&j);
			while (js_item(&j))
				take_channel(n, &j, n->pr.gi);
		}
		dlog(n, "permissions fetched again: %s", g->gp.all ? "all" : "known");
		g->refresh = 0;
		n->pr.on = 0;
	}
	sb_free(&b);
}

/* an own account whose READY was too big: its id, then its direct messages, a call a turn (n->boot says which) */
static void boot_run(ECN *n)
{
	char err[160];
	long wait = 0;
	int st;
	SBUF b;
	JS j;
	sb_init(&b);
	err[0] = 0;
	st = dc_rest_get(&n->rest, n->h->ms(), n->boot == 1 ? "/users/@me" : "/users/@me/channels", &b, HIST_BODY, &wait, err,
			 sizeof err);
	if (st == DC_REST_DEFER || st == 429) {
		sb_free(&b);
		return;
	}
	if (st != 200) {
		if (!refused(n, st, &b))
			dlog(n, "boot: answer %d", st);
		n->boot = 0;
		sb_free(&b);
		return;
	}
	js_init(&j, b.s ? b.s : "", b.len);
	if (n->boot == 1) {
		char key[24];
		if (js_peek(&j) == '{') {
			js_obj(&j);
			while (js_key(&j, key, sizeof key)) {
				if (!strcmp(key, "id"))
					js_str(&j, n->my_id, sizeof n->my_id);
				else
					js_skip(&j);
			}
		}
		n->boot = 2;
	} else {
		int k = 0;
		if (js_peek(&j) == '[') {
			js_arr(&j);
			while (js_item(&j) && k < U_DM) {
				user_dm(n, &j);
				k++;
			}
		}
		dlog(n, "boot: %d direct chats", k);
		n->boot = 0;
	}
	sb_free(&b);
}

/* ---- the calls ---- */

static ECN *dc_create(const ECN_HOST *host)
{
	ECN *n = calloc(1, sizeof *n);
	const char *acc;
	if (!n)
		return 0;
	acc = host->setting ? host->setting("account") : 0;
	n->user = acc && !strcmp(acc, "user");
	n->tokfile = n->user ? UTOKFILE : TOKFILE;
	n->gwcap = n->user ? U_GWBUF : GWBUF;
	n->zcap = n->user ? U_ZIN : ZIN;
	n->gwbuf = malloc((size_t)n->gwcap);
	if (!n->gwbuf) {
		free(n);
		return 0;
	}
	n->zin = malloc((size_t)n->zcap);	/* (no memory for it: no compression) */
	n->h = host;
	n->rnd = host->ms() * 2654435761UL + 12345;
	if (!n->rnd)
		n->rnd = 1;
	n->hist.on = 0;
	return n;
}

static void dc_destroy(ECN *n)
{
	if (!n)
		return;
	gw_drop(n);
	snd_free(n);
	pbody_free(n);
	sb_free(&n->hbody);
	memset(n->token, 0, sizeof n->token);
	memset(n->rest.auth, 0, sizeof n->rest.auth);
	free(n->gwbuf);
	free(n->zin);
	free(n);
}

/* "host" or "host:port" */
static void split_addr(const char *s, char *host, int hn, unsigned short *port, unsigned short dflt)
{
	const char *c = strchr(s, ':');
	int k = c ? (int)(c - s) : (int)strlen(s);
	if (k >= hn)
		k = hn - 1;
	memcpy(host, s, (size_t)k);
	host[k] = 0;
	*port = c && atoi(c + 1) > 0 ? (unsigned short)atoi(c + 1) : dflt;
}

static void use_token(ECN *n, const char *tok)
{
	dc_copy(n->token, (int)sizeof n->token, tok);
	if (n->user)		/* an own account: the bare token, no "Bot " */
		snprintf(n->rest.auth, sizeof n->rest.auth, "%s", tok);
	else
		snprintf(n->rest.auth, sizeof n->rest.auth, "Bot %s", tok);
}

static void configure(ECN *n)
{
	const char *srv = n->h->setting ? n->h->setting("server") : 0;
	n->rest.user = n->user;
	n->rest.min_gap = n->user ? U_GAP : 100;
	n->rest.per_min = n->user ? U_PERMIN : 0;
	if (srv && srv[0]) {
		/* a stand-in (the rigs'): REST and the gateway on one address, plain, or over TLS with
		   SERVER_TLS=1 (the rig that checks the root certificates: tests/hatari/window) */
		const char *st = n->h->setting("server_tls");
		int tls = st && st[0] == '1';
		split_addr(srv, n->rest.host, sizeof n->rest.host, &n->rest.port, tls ? 443 : 80);
		n->rest.tls = tls;
		dc_copy(n->gw_def, (int)sizeof n->gw_def, n->rest.host);
		n->gw_def_port = n->rest.port;
		n->gw_def_tls = tls;
	} else {
		snprintf(n->rest.host, sizeof n->rest.host, "discord.com");
		n->rest.port = 443;
		n->rest.tls = 1;
		snprintf(n->gw_def, sizeof n->gw_def, "gateway.discord.gg");
		n->gw_def_port = 443;
		n->gw_def_tls = 1;
	}
	n->gw_tls = n->gw_def_tls;
	{
		const char *z = n->h->setting ? n->h->setting("compress") : 0;
		n->zon = !(z && z[0] == '0');	/* on, unless the setting says 0 */
	}
}

static int dc_start(ECN *n)
{
	long len = 0;
	char *t;
	configure(n);
	t = n->h->load ? n->h->load(n->tokfile, &len) : 0;
	if (t && len > 1 && len < (long)sizeof n->token) {
		char tok[104];
		memcpy(tok, t, (size_t)len);
		tok[len] = 0;
		use_token(n, tok);
		memset(tok, 0, sizeof tok);
	}
	if (t) {
		memset(t, 0, (size_t)len);
		free(t);
	}
	if (!n->token[0]) {
		ask_token(n, "");
		return ECN_OK;
	}
	status(n, "Connecting...");
	n->state = S_CONNECT;
	return ECN_OK;
}

static void dc_step(ECN *n, unsigned ms)
{
	unsigned long now = n->h->ms();
	switch (n->state) {
	case S_WAIT:
		if (after(now, n->retry_at))
			open_gateway(n);
		break;
	case S_CONNECT:
		if (!n->c)
			open_gateway(n);
		break;
	case S_HS:
	case S_LIVE:
		pump(n, ms);
		timers(n);
		break;
	default:
		break;
	}
	if (n->refill && n->state == S_LIVE && n->open_chat[0] && !n->hist.on && !n->hn && !n->hbody.s) {
		n->refill = 0;
		n->hist.on = 1;		/* the open chat's newest page again: the core takes a message it has as a change */
		dc_copy(n->hist.chat, (int)sizeof n->hist.chat, n->open_chat);
		n->hist.before[0] = 0;
		n->hist.count = 30;
		n->hist.dir = ECN_PAGE_NEWEST;
		dlog(n, "a new session: the open chat's messages asked for again");
	}
	if (n->snd.on && n->token[0] && n->qn < QN - 2)
		send_run(n);
	else if (n->hist.on && n->token[0] && n->qn < QN - 1)
		hist_run(n);
	else if (n->state == S_LIVE && n->token[0] && n->ph.n && !n->pbody.s)
		photo_run(n);
	else if (n->state == S_LIVE && n->token[0] && n->boot)
		boot_run(n);
	else if (n->state == S_LIVE && n->token[0] && n->ic.on && !n->pbody.s && n->qn < QN - 2)
		icon_run(n);
	else if (n->state == S_LIVE && n->token[0] && n->my_id[0] && !n->user)
		perm_run(n);
}

static int dc_poll(ECN *n, ECN_EVENT *ev)
{
	int i;
	if (n->pfree)			/* the photo given last time is the core's no more */
		pbody_free(n);
	if (n->qn) {
		n->out = n->q[n->qhead];
		n->qhead = (n->qhead + 1) % QN;
		n->qn--;
		if (n->out.ev.type == ECN_EV_MESSAGE)
			n->out.ev.msg.text = n->out.text;
		if ((n->out.ev.type == ECN_EV_PHOTO || n->out.ev.type == ECN_EV_ICON) && n->out.ev.data)
			n->pfree = 1;
		*ev = n->out.ev;
		return 1;
	}
	/* a history page on its way out, oldest message first, then its end */
	if (n->hn) {
		memset(ev, 0, sizeof *ev);
		if (n->hnext >= 0 && n->hbody.s) {
			JS j;
			ECN_MSG *m = &ev->msg;
			long off = n->hoff[n->hnext--];
			js_init(&j, n->hbody.s + off, n->hbody.len - off);
			if (dc_message_q(&j, m, n->out.text, DC_TEXT, n->my_id, 0, seen_has, n) && !strcmp(m->chat, n->hchat)) {
				seen_add(n, m->id);
				ev->type = ECN_EV_MESSAGE;
				return 1;
			}
			memset(ev, 0, sizeof *ev);
			return dc_poll(n, ev);		/* (one that could not be read: the next) */
		}
		ev->type = ECN_EV_PAGE;
		dc_copy(ev->msg.chat, (int)sizeof ev->msg.chat, n->hchat);
		ev->ask = n->hdir;
		ev->code = n->hn > 0 ? n->hn : 0;
		ev->seconds = n->hcount;
		sb_free(&n->hbody);
		memset(&n->hbody, 0, sizeof n->hbody);
		n->hn = 0;
		return 1;
	}
	/* chat rows that changed: direct messages first, then the servers' */
	for (i = 0; i < 2 * MAXCH; i++) {
		CHAN *c = &n->ch[i % MAXCH];
		if (!c->used || (!c->dirty && !c->gone) || (i < MAXCH) != (c->guild == DM))
			continue;
		memset(ev, 0, sizeof *ev);
		if (c->gone) {
			ev->type = ECN_EV_GONE;
			dc_copy(ev->msg.chat, (int)sizeof ev->msg.chat, c->id);
			memset(c, 0, sizeof *c);
			n->nch--;
			return 1;
		}
		c->dirty = 0;
		ev->type = ECN_EV_CHAT;
		make_row(n, c, &ev->chat);
		return 1;
	}
	return 0;
}

static int dc_sign_in(ECN *n, int ask, const char *text)
{
	const char *p = text;
	size_t len, i;
	if (ask != ECN_ASK_TOKEN)
		return ECN_E_NOTSUP;
	if (n->state != S_NEEDTOKEN)
		return ECN_E_STATE;
	while (*p == ' ')
		p++;
	if (!strncmp(p, "Bot ", 4))
		p += 4;
	if (n->user && *p == '"')	/* a token copied with its quotes */
		p++;
	len = strlen(p);
	while (len && (p[len - 1] == ' ' || (n->user && p[len - 1] == '"')))
		len--;
	if (n->user && memchr(p, '@', len)) {	/* an e-mail address: a login by password, which asks for a code or a check EChat can't answer */
		ask_token(n, "A password won't do: EChat needs the token");
		return ECN_OK;
	}
	if (len < (n->user ? 12U : 8U) || len >= sizeof n->token) {
		ask_token(n, n->user ? "That does not look like an account token" : "That does not look like a bot token");
		return ECN_OK;
	}
	for (i = 0; i < len; i++)
		if ((unsigned char)p[i] <= ' ' || (unsigned char)p[i] >= 127) {
			ask_token(n, n->user ? "That does not look like an account token" : "That does not look like a bot token");
			return ECN_OK;
		}
	{
		char tok[104];
		memcpy(tok, p, len);
		tok[len] = 0;
		use_token(n, tok);
		n->h->save(n->tokfile, tok, (long)len);
		memset(tok, 0, sizeof tok);
	}
	n->can_resume = 0;
	n->session[0] = 0;
	n->backoff = 0;
	n->inval_run = n->nag = 0;
	status(n, "Connecting...");
	n->state = S_CONNECT;
	return ECN_OK;
}

static int dc_sign_out(ECN *n)
{
	gw_drop(n);
	snd_free(n);
	memset(n->token, 0, sizeof n->token);
	memset(n->rest.auth, 0, sizeof n->rest.auth);
	n->h->save(n->tokfile, "-", 1);
	n->session[0] = n->my_id[0] = 0;
	n->can_resume = n->have_seq = n->ready_seen = 0;
	n->boot = n->inval_run = n->nag = 0;
	n->state = S_IDLE;
	return ECN_OK;
}

static int dc_list(ECN *n, int offset, int count)
{
	int i;
	(void)count;
	if (offset > 0)
		return ECN_E_END;
	for (i = 0; i < MAXCH; i++)
		if (n->ch[i].used)
			n->ch[i].dirty = 1;
	return ECN_OK;
}

static int dc_open(ECN *n, const char *chat, const char *before, int count)
{
	CHAN *c = find_ch(n, chat);
	if (!c)
		return ECN_E_STATE;
	if (strlen(chat) >= DC_SNOW || (before && strlen(before) >= DC_SNOW))
		return ECN_E_STATE;
	if (!before || !before[0])		/* a chat opened (its newest page): the core starts over with it */
		n->seen_n = n->seen_i = 0;
	if (strcmp(n->open_chat, chat)) {		/* another chat: what was on its way out is dropped */
		n->seen_n = n->seen_i = 0;
		sb_free(&n->hbody);
		memset(&n->hbody, 0, sizeof n->hbody);
		n->hn = 0;
	}
	dc_copy(n->open_chat, (int)sizeof n->open_chat, chat);
	if (c->unread) {
		c->unread = 0;
		c->dirty = 1;
	}
	if (count < 1 || count > HIST_MAX)
		count = count < 1 ? 30 : HIST_MAX;
	n->hist.on = 1;
	dc_copy(n->hist.chat, (int)sizeof n->hist.chat, chat);
	dc_copy(n->hist.before, (int)sizeof n->hist.before, before ? before : "");
	n->hist.count = count;
	n->hist.dir = before && before[0] ? ECN_PAGE_OLDER : ECN_PAGE_NEWEST;
	return ECN_OK;
}

static int dc_mark_read(ECN *n, const char *chat, const char *upto)
{
	CHAN *c = find_ch(n, chat);
	(void)upto;
	if (c && c->unread) {		/* (a bot has no read state at Discord: ours alone) */
		c->unread = 0;
		c->dirty = 1;
	}
	return ECN_OK;
}

/* ---- sending ---- */

static int all_digits(const char *s)
{
	int i;
	for (i = 0; s[i]; i++)
		if (s[i] < '0' || s[i] > '9')
			return 0;
	return i > 0 && i < DC_SNOW;
}

static void snd_free(ECN *n)
{
	free(n->snd.json);
	memset(&n->snd, 0, sizeof n->snd);
}

static void pbody_free(ECN *n)
{
	sb_free(&n->pbody);
	memset(&n->pbody, 0, sizeof n->pbody);
	n->pfree = 0;
}

/* the send waits for step(): the POST is made there, with the rate limits */
static int dc_send_text(ECN *n, const char *chat, const char *reply_to, const char *utf8)
{
	static const char tail[] = "\"fail_if_not_exists\":false}";
	const char *p;
	char *js;
	long chars = 0, cap;
	int k, blank = 1;
	CHAN *c;
	if (n->state != S_LIVE || !n->token[0])
		return ECN_E_STATE;
	if (n->snd.on)
		return ECN_E_NOTYET;	/* the last one is still on its way: the text stays in the field */
	c = find_ch(n, chat);
	if (!c || !all_digits(chat) || !utf8)
		return ECN_E_STATE;
	if (c->nowrite || c->noperm) {
		status(n, n->user ? "Discord: you may not post in this channel" : "Discord: the bot may not post in this channel");
		return ECN_E_NOTSUP;
	}
	for (p = utf8; *p; p++) {
		chars += ((unsigned char)*p & 0xC0) != 0x80;
		if ((unsigned char)*p > ' ')
			blank = 0;
	}
	if (blank)
		return ECN_E_STATE;
	if (chars > MSG_CHARS) {	/* never cut silently: it stays in the field, the words say how much */
		char m[96];
		snprintf(m, sizeof m, "Too long for Discord: %ld characters, 2000 at most", chars);
		status(n, m);
		return ECN_E_NOTSUP;
	}
	cap = (long)strlen(utf8) * 6 + 160;
	js = malloc((size_t)cap);
	if (!js)
		return ECN_E_MEMORY;
	k = snprintf(js, (size_t)cap, "{\"allowed_mentions\":{\"parse\":[]},\"content\":");
	k = js_put8(js, k, (int)cap, utf8);
	if (k < 0) {
		free(js);
		return ECN_E_MEMORY;
	}
	if (reply_to && reply_to[0] && all_digits(reply_to)) {
		k += snprintf(js + k, (size_t)(cap - k), ",\"message_reference\":{\"message_id\":\"%s\",%s", reply_to, tail);
		dc_copy(n->snd.reply, (int)sizeof n->snd.reply, reply_to);
	}
	if (k + 2 >= cap) {
		free(js);
		return ECN_E_MEMORY;
	}
	js[k++] = '}';
	js[k] = 0;
	n->snd.json = js;
	n->snd.len = k;
	n->snd.ctype[0] = 0;
	n->snd.fsize = n->snd.fpos = 0;
	n->snd.on = 1;
	n->snd.tries = 0;
	dc_copy(n->snd.chat, (int)sizeof n->snd.chat, chat);
	return ECN_OK;
}

static void send_run(ECN *n)
{
	char path[64], err[160], m[100];
	long wait = 0;
	int st;
	SBUF b;
	CHAN *c;
	if (n->snd.fpos < n->snd.fsize) {	/* a photo: the next chunk of its file into the body */
		long want = n->snd.fsize - n->snd.fpos, got;
		if (want > SEND_CHUNK)
			want = SEND_CHUNK;
		got = n->h->file_read(n->snd.path, n->snd.fpos, n->snd.json + n->snd.hl + n->snd.fpos, want);
		if (got <= 0) {
			dlog(n, "photo: the file could not be read");
			status(n, "Discord: the photo could not be read from the disk");
			snd_free(n);
			return;
		}
		n->snd.fpos += got;
		if (n->snd.fpos == n->snd.fsize) {	/* whole: the multipart's end after it */
			const char *end = n->snd.ctype + strlen("multipart/form-data; boundary=");
			n->snd.len = n->snd.hl + n->snd.fsize +
				     snprintf(n->snd.json + n->snd.hl + n->snd.fsize, 80, "\r\n--%s--\r\n", end);
		}
		return;
	}
	sb_init(&b);
	err[0] = 0;
	snprintf(path, sizeof path, "/channels/%s/messages", n->snd.chat);
	st = dc_rest_post_bin(&n->rest, n->h->ms(), path, n->snd.json, n->snd.len, n->snd.ctype[0] ? n->snd.ctype : 0, &b, HIST_BODY,
			      &wait, err, sizeof err);
	if (st == DC_REST_DEFER) {
		sb_free(&b);
		return;
	}
	if (st == 429) {
		dlog(n, "send rate limited, %ld ms", wait);
		sb_free(&b);
		if (++n->snd.tries >= SEND_TRIES) {
			status(n, "Discord is rate limiting: the message was not sent");
			snd_free(n);
			return;
		}
		{
			QE *e = qpush(n);
			if (e) {
				e->ev.type = ECN_EV_WAIT;
				e->ev.seconds = (int)((wait + 999) / 1000);
				dc_copy(e->ev.text, (int)sizeof e->ev.text, "Discord asks to wait a moment");
			}
		}
		return;			/* kept: asked again once next_ok has passed */
	}
	if (st == 200 || st == 201) {
		JS j;
		js_init(&j, b.s ? b.s : "", b.len);
		on_message_create(n, &j, 0, 1);
		dlog(n, "sent");
	} else if (!st) {
		dlog(n, "send failed: no answer");
		say(n, ECN_EV_ERROR, "Can't reach Discord: the message was not sent");
	} else if (refused(n, st, &b)) {
		dlog(n, "send refused: %d (a check or the token)", st);
	} else if (st == 403) {
		dlog(n, "send refused: 403");
		c = find_ch(n, n->snd.chat);
		if (c) {
			c->nowrite = 1;
			c->dirty = 1;
		}
		status(n, n->user ? "Discord: you may not post in this channel" : "Discord: the bot may not post in this channel");
	} else if (st == 413) {
		dlog(n, "send refused: 413");
		status(n, "Discord: that is too big to send");
	} else {
		dlog(n, "send refused: %d", st);
		snprintf(m, sizeof m, "Discord answered %d: the message was not sent", st);
		status(n, m);
	}
	sb_free(&b);
	snd_free(n);
}

/* ---- photos: fetched through the media proxy as a small JPEG, else as they are; sent as a multipart upload ---- */

static int digits_ok(const char *s)
{
	return s && all_digits(s);
}

/* a url the adapter may fetch without a token: Discord's CDN and media proxy, or (a stand-in) the stand-in itself */
static int url_ok(ECN *n, const char *u)
{
	static const char *const ok[] = { "discordapp.com", "discordapp.net", "discord.com", "discordapp.com", 0 };
	const char *h, *e;
	size_t hl;
	int i;
	if (!n->rest.tls) {
		size_t k = strlen(n->rest.host);
		return !strncmp(u, "http://", 7) && !strncmp(u + 7, n->rest.host, k) && (u[7 + k] == ':' || u[7 + k] == '/');
	}
	if (strncmp(u, "https://", 8))
		return 0;
	h = u + 8;
	for (e = h; *e && *e != '/' && *e != ':' && *e != '?' && *e != '@'; e++)
		;
	if (*e == '@' || e == h)
		return 0;
	hl = (size_t)(e - h);
	for (i = 0; ok[i]; i++) {
		size_t k = strlen(ok[i]);
		if (hl == k && !strncmp(h, ok[i], k))
			return 1;
		if (hl > k + 1 && h[hl - k - 1] == '.' && !strncmp(h + hl - k, ok[i], k))
			return 1;
	}
	return 0;
}

static int is_image_bytes(const char *s, long n)
{
	const unsigned char *u = (const unsigned char *)s;
	if (n < 12 || !s)
		return 0;
	return (u[0] == 0xff && u[1] == 0xd8 && u[2] == 0xff) || !memcmp(u, "\x89PNG", 4) || !memcmp(u, "GIF8", 4) ||
	       (!memcmp(u, "RIFF", 4) && !memcmp(u + 8, "WEBP", 4));
}

static void photo_done(ECN *n, const char *why)
{
	QE *e = qpush(n);
	if (e) {
		e->ev.type = ECN_EV_PHOTO;
		dc_copy(e->ev.msg.chat, (int)sizeof e->ev.msg.chat, n->ph.w[0].chat);
		dc_copy(e->ev.msg.id, (int)sizeof e->ev.msg.id, n->ph.w[0].msg);
		e->ev.code = n->ph.w[0].big;
		if (why) {
			dc_copy(e->ev.text, (int)sizeof e->ev.text, why);
		} else {
			e->ev.msg.photo_w = n->pinfo.w;
			e->ev.msg.photo_h = n->pinfo.h;
			e->ev.data = (const unsigned char *)n->pbody.s;
			e->ev.len = n->pbody.len;
		}
	}
	if (why || !e)
		pbody_free(n);
	memmove(&n->ph.w[0], &n->ph.w[1], (size_t)(PW_N - 1) * sizeof n->ph.w[0]);
	n->ph.n--;
	n->ph.phase = 0;
}

/* one call a turn: the message (for a fresh url: Discord's expire), then the picture */
static void photo_run(ECN *n)
{
	char url[640], err[160];
	long wait = 0;
	int st;
	if (!n->ph.n || n->pbody.s || n->qn > QN - 2)
		return;
	if (n->ph.phase == 0) {
		char path[96];
		SBUF b;
		JS j;
		sb_init(&b);
		err[0] = 0;
		snprintf(path, sizeof path, "/channels/%s/messages/%s", n->ph.w[0].chat, n->ph.w[0].msg);
		st = dc_rest_get(&n->rest, n->h->ms(), path, &b, 64 * 1024L, &wait, err, sizeof err);
		if (st == DC_REST_DEFER || st == 429) {
			sb_free(&b);
			return;
		}
		js_init(&j, b.s ? b.s : "", b.len);
		if (st != 200 || !dc_photo(&j, &n->pinfo) || !n->pinfo.found) {
			dlog(n, "photo: the message gave %d%s", st, st == 200 ? ", no picture" : "");
			sb_free(&b);
			photo_done(n, st == 200 ? "That message has no picture" : "The photo's message could not be fetched");
			return;
		}
		sb_free(&b);
		n->ph.phase = 1;
		return;
	}
	/* phase 1: the media proxy's JPEG at the size shown; phase 2: the original, if it is a picture the window shows
	   and not too big */
	{
		DC_PHOTO *p = &n->pinfo;
		int phase = n->ph.phase, big = n->ph.w[0].big;
		const char *src = phase == 1 ? p->proxy : p->url;
		long mw = big ? 1600 : 640, mh = big ? 1200 : 480, tw = p->w, th = p->h;
		if (phase == 1 && (!p->proxy[0] || !url_ok(n, p->proxy)))
			src = 0;
		if (phase == 2 && (!url_ok(n, p->url) || p->size > PHOTO_MAX || !dc_is_image(p->type, "x.jpg") ||
				   strstr(p->type, "webp")))
			src = 0;
		if (!src) {
			if (phase == 1) {
				n->ph.phase = 2;
				return;
			}
			photo_done(n, p->size > PHOTO_MAX ? "The photo is too big to fetch" : "The photo could not be fetched");
			return;
		}
		if (phase == 1) {
			long k;
			if (tw > mw)
				th = th * mw / tw, tw = mw;
			if (th > mh)
				tw = tw * mh / th, th = mh;
			if (tw < 1)
				tw = 1;
			if (th < 1)
				th = 1;
			k = snprintf(url, sizeof url, "%s", src);
			if (k > 0 && k < (long)sizeof url - 60) {
				if (!strchr(url, '?'))
					url[k++] = '?';
				else if (url[k - 1] != '&')
					url[k++] = '&';
				snprintf(url + k, sizeof url - (size_t)k, "format=jpeg&width=%ld&height=%ld", tw, th);
			} else
				url[0] = 0;
		} else
			snprintf(url, sizeof url, "%s", src);
		if (!url[0]) {
			n->ph.phase = phase == 1 ? 2 : 3;
			if (phase == 2)
				photo_done(n, "The photo could not be fetched");
			return;
		}
		pbody_free(n);
		sb_init(&n->pbody);
		err[0] = 0;
		st = dc_rest_fetch(&n->rest, url, &n->pbody, PHOTO_MAX, err, sizeof err);
		memset(url, 0, sizeof url);
		if (st == 200 && is_image_bytes(n->pbody.s, n->pbody.len)) {
			dlog(n, "photo: %ld bytes, %s", n->pbody.len, phase == 1 ? "from the proxy" : "as it was");
			photo_done(n, 0);
			return;
		}
		dlog(n, "photo: %s gave %d", phase == 1 ? "the proxy" : "the original", st);
		pbody_free(n);
		if (phase == 1)
			n->ph.phase = 2;
		else
			photo_done(n, "The photo could not be fetched");
	}
}

static int dc_get_photo(ECN *n, const char *chat, const char *msg, int big)
{
	int i;
	if (n->state != S_LIVE || !n->token[0])
		return ECN_E_STATE;
	if (!digits_ok(chat) || !digits_ok(msg))
		return ECN_E_STATE;
	for (i = 0; i < n->ph.n; i++)
		if (!strcmp(n->ph.w[i].msg, msg) && n->ph.w[i].big == (big != 0))
			return ECN_OK;		/* (asked already) */
	if (n->ph.n == PW_N) {			/* the newest wishes are kept */
		memmove(&n->ph.w[0], &n->ph.w[1], (size_t)(PW_N - 1) * sizeof n->ph.w[0]);
		n->ph.n--;
		n->ph.phase = 0;
	}
	dc_copy(n->ph.w[n->ph.n].chat, DC_SNOW, chat);
	dc_copy(n->ph.w[n->ph.n].msg, DC_SNOW, msg);
	n->ph.w[n->ph.n].big = big != 0;
	n->ph.n++;
	return ECN_OK;
}

/* the picture's address on Discord's CDN (the stand-in's host in the rigs), for a direct message's avatar or a
   guild's icon, 32 pixels, as a JPEG; 0 when there is none to fetch */
static int icon_url(ECN *n, char *url, int cap, char *ver)
{
	char base[96];
	const char *hash, *kind, *who;
	int i;
	if (n->ic.what == ECN_ICON_SERVER) {
		for (i = 0; i < n->ngd && strcmp(n->gd[i].id, n->ic.id); i++)
			;
		if (i == n->ngd || !n->gd[i].icon[0])
			return 0;
		hash = n->gd[i].icon;
		kind = "icons";
		who = n->gd[i].id;
	} else {
		CHAN *c = find_ch(n, n->ic.id);
		if (!c || c->guild != DM || !c->avatar[0] || !c->uid[0])
			return 0;
		hash = c->avatar;
		kind = "avatars";
		who = c->uid;
	}
	if (!digits_ok(who))
		return 0;
	for (i = 0; hash[i]; i++)
		if (!((hash[i] >= '0' && hash[i] <= '9') || (hash[i] >= 'a' && hash[i] <= 'z') || (hash[i] >= 'A' && hash[i] <= 'Z') || hash[i] == '_'))
			return 0;
	if (n->rest.tls)
		snprintf(base, sizeof base, "https://cdn.discordapp.com");
	else
		snprintf(base, sizeof base, "http://%s:%u", n->rest.host, n->rest.port);
	snprintf(url, (size_t)cap, "%s/%s/%s/%s.jpg?size=32", base, kind, who, hash);
	dc_copy(ver, 40, hash);
	return 1;
}

/* one fetch a turn (the CDN has no rate limit bucket of its own; the core spaces the requests, 1.5 s apart) */
static void icon_run(ECN *n)
{
	char url[200], err[160], ver[40];
	int st = 0, have;
	QE *e;
	have = icon_url(n, url, sizeof url, ver);
	if (have && !url_ok(n, url))
		have = 0;
	pbody_free(n);
	sb_init(&n->pbody);
	err[0] = 0;
	if (have)
		st = dc_rest_fetch(&n->rest, url, &n->pbody, 32 * 1024L, err, sizeof err);
	memset(url, 0, sizeof url);
	e = qpush(n);
	if (e) {
		e->ev.type = ECN_EV_ICON;
		e->ev.code = n->ic.what;
		dc_copy(e->ev.msg.chat, (int)sizeof e->ev.msg.chat, n->ic.id);
		dc_copy(e->ev.hint, (int)sizeof e->ev.hint, ver);
		if (have && st == 200 && is_image_bytes(n->pbody.s, n->pbody.len)) {
			e->ev.data = (const unsigned char *)n->pbody.s;
			e->ev.len = n->pbody.len;
			dlog(n, "icon: %ld bytes", n->pbody.len);
		} else {
			dc_copy(e->ev.text, (int)sizeof e->ev.text, have ? "The picture could not be fetched" : "No picture");
			dlog(n, "icon: gave %d", st);
			pbody_free(n);
		}
	} else
		pbody_free(n);
	n->ic.on = 0;
}

static int dc_get_icon(ECN *n, int what, const char *id)
{
	if (n->state != S_LIVE || !n->token[0])
		return ECN_E_STATE;
	if (what != ECN_ICON_CHAT && what != ECN_ICON_SERVER)
		return ECN_E_NOTSUP;
	if (!digits_ok(id))
		return ECN_E_STATE;
	if (n->ic.on)
		return !strcmp(n->ic.id, id) && n->ic.what == what ? ECN_OK : ECN_E_NOTYET;
	n->ic.on = 1;
	n->ic.what = what;
	dc_copy(n->ic.id, DC_SNOW, id);
	return ECN_OK;
}

static void *dc_take_data(ECN *n, const ECN_EVENT *ev)
{
	if (!ev || ev->type != ECN_EV_PHOTO || !ev->data || ev->data != (const unsigned char *)n->pbody.s)
		return 0;
	n->pfree = 0;
	return sb_steal(&n->pbody);		/* (malloc's: free_data frees it) */
}

static void dc_free_data(void *data)
{
	free(data);
}

/* a file name for a multipart header: its last part, in characters that need no quoting */
static void upload_name(const char *path, char *out, int n)
{
	const char *b = path, *p;
	int k = 0;
	for (p = path; *p; p++)
		if (*p == '\\' || *p == '/' || *p == ':')
			b = p + 1;
	for (; *b && k < n - 1 && k < 60; b++)
		out[k++] = (*b >= '0' && *b <= '9') || (*b >= 'a' && *b <= 'z') || (*b >= 'A' && *b <= 'Z') || *b == '.' || *b == '-' ||
			   *b == '_' ? *b : '_';
	out[k] = 0;
	if (!k)
		snprintf(out, (size_t)n, "photo");
}

/* name ends in ext (lower case), whatever the case of its letters */
static int ext_is(const char *name, const char *ext)
{
	size_t a = strlen(name), b = strlen(ext), i;
	if (a < b)
		return 0;
	for (i = 0; i < b; i++)
		if ((name[a - b + i] | 0x20) != ext[i])
			return 0;
	return 1;
}

static const char *upload_mime(const char *name)
{
	if (ext_is(name, ".png"))
		return "image/png";
	if (ext_is(name, ".jpg") || ext_is(name, ".jpeg"))
		return "image/jpeg";
	if (ext_is(name, ".gif"))
		return "image/gif";
	if (ext_is(name, ".webp"))
		return "image/webp";
	return "application/octet-stream";
}

/* a photo from a file with a caption: the multipart body is made whole in memory (its file read a chunk a turn by
   step), then one POST */
static int dc_send_photo(ECN *n, const char *chat, const char *path, const char *caption)
{
	static const char *const boundary = "EChat7d1c0f3a9b";
	char name[64], head1[160];
	const char *p;
	char *body;
	long size, chars = 0, cap, k;
	CHAN *c;
	if (n->state != S_LIVE || !n->token[0])
		return ECN_E_STATE;
	if (n->snd.on)
		return ECN_E_NOTYET;
	c = find_ch(n, chat);
	if (!c || !all_digits(chat) || !path || !n->h->file_size || !n->h->file_read)
		return ECN_E_STATE;
	if (c->nowrite || c->noperm) {
		status(n, n->user ? "Discord: you may not post in this channel" : "Discord: the bot may not post in this channel");
		return ECN_E_NOTSUP;
	}
	if (!caption)
		caption = "";
	for (p = caption; *p; p++)
		chars += ((unsigned char)*p & 0xC0) != 0x80;
	if (chars > MSG_CHARS) {
		char m[96];
		snprintf(m, sizeof m, "Too long for Discord: %ld characters, 2000 at most", chars);
		status(n, m);
		return ECN_E_NOTSUP;
	}
	size = n->h->file_size(path);
	if (size <= 0) {
		status(n, "Discord: the photo could not be read from the disk");
		return ECN_E_STATE;
	}
	if (size > SEND_MAX) {
		char m[96];
		snprintf(m, sizeof m, "Too big for EChat's Discord: %ld KB, %ld KB at most", (size + 1023) / 1024, SEND_MAX / 1024);
		status(n, m);
		return ECN_E_NOTSUP;
	}
	upload_name(path, name, (int)sizeof name);
	cap = (long)strlen(caption) * 6 + 700 + size + 100;
	body = malloc((size_t)cap);
	if (!body)
		return ECN_E_MEMORY;
	snprintf(head1, sizeof head1, "--%s\r\nContent-Disposition: form-data; name=\"payload_json\"\r\nContent-Type: application/json\r\n\r\n",
		 boundary);
	k = (long)strlen(head1);
	memcpy(body, head1, (size_t)k);
	k += snprintf(body + k, (size_t)(cap - k), "{\"allowed_mentions\":{\"parse\":[]},\"attachments\":[{\"id\":0,\"filename\":\"%s\"}],\"content\":", name);
	k = js_put8(body, (int)k, (int)(cap - 400), caption);
	if (k < 0) {
		free(body);
		return ECN_E_MEMORY;
	}
	k += snprintf(body + k, (size_t)(cap - k),
		      "}\r\n--%s\r\nContent-Disposition: form-data; name=\"files[0]\"; filename=\"%s\"\r\nContent-Type: %s\r\n\r\n",
		      boundary, name, upload_mime(name));
	snd_free(n);
	n->snd.json = body;
	n->snd.hl = k;
	n->snd.fsize = size;
	n->snd.fpos = 0;
	n->snd.len = 0;
	snprintf(n->snd.ctype, sizeof n->snd.ctype, "multipart/form-data; boundary=%s", boundary);
	dc_copy(n->snd.path, (int)sizeof n->snd.path, path);
	dc_copy(n->snd.chat, (int)sizeof n->snd.chat, chat);
	n->snd.on = 1;
	n->snd.tries = 0;
	return ECN_OK;
}

static void dc_stop(ECN *n)
{
	n->hist.on = 0;
	n->ph.n = n->ph.phase = 0;
}

const ECN_NET ecn_discord = {
	"discord", "Discord",
	"An unofficial client that uses Discord's bot API.",
	ECN_CAP_DIRECT | ECN_CAP_GROUPS | ECN_CAP_PHOTOS | ECN_CAP_SEND_PHOTOS | ECN_CAP_REPLY | ECN_CAP_ACCOUNTS,
	dc_create, dc_destroy, dc_start, dc_step, dc_poll, dc_sign_in, dc_sign_out,
	dc_list, dc_open, dc_mark_read, dc_send_text, dc_get_photo, dc_send_photo, dc_stop,
	0,			/* set_chat */
	0,			/* key_file: the token is the one secret, asked as ECN_ASK_TOKEN */
	dc_take_data, dc_free_data,
	0, 0, 0, 0, 0, 0, 0,	/* open_newer, ad, leave, delete_chat, resolve, join, search */
	dc_get_icon
};
