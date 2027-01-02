/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * dc.h - Discord (a bot account, or the user's own: DESIGN decision 15) as one of EChat's networks: what dc_net.c,
 * dc_msg.c and dc_rest.c share. Ids are Discord's snowflakes, kept as text
 * (no 64-bit numbers anywhere: a 68000 has none). Nothing here logs a
 * message, a name, a token or an id.
 */
#ifndef DC_H
#define DC_H

#include <stdint.h>
#include "../net.h"
#include "json.h"
#include "util.h"

#define DC_SNOW 24		/* a snowflake as text: up to 20 digits */
#define DC_TEXT 2048		/* one message's text as shown (Discord's own limit is 2000 characters,
				   4000 with Nitro: longer ends in "...") */

/* ---- dc_msg.c: Discord's JSON as net.h's rows and messages ---- */

/* an ISO 8601 time ("2026-01-01T00:00:00.123000+00:00") as Unix seconds; 0 when it isn't one */
int64_t dc_time(const char *iso);

/* what dc_message gives besides the ECN_MSG */
typedef struct {
	char guild[DC_SNOW];	/* "" in a direct message */
	char author[DC_SNOW];
	int bot;		/* the author is a bot */
	int type;		/* Discord's message type: 0 and 19 (a reply) are messages, the rest service lines */
	char reply[DC_SNOW];	/* the message it answers (message_reference), "" none */
	char avatar[36];	/* the author's avatar hash, "" none (a picture's version) */
} DC_MX;

/* one message object (a gateway MESSAGE_CREATE's d, an element of a history page) read at j: into *m (its
   text, built in text[tcap]: the content, then a "[re Name: ...]" line first for a reply, "[file]" for each
   attachment, "[embed: title]", "[sticker]", and "[thumbs 2]" for reactions). my_id: the bot's, for
   ECN_MSG_OUT. 1 when it is a message, 0 when not an object (j->bad) */
int dc_message(JS *j, ECN_MSG *m, char *text, int tcap, const char *my_id, DC_MX *x);

/* dc_message with the reply as ECN_MSG.reply_to (the id of the message it answers) and, where known(ku, id) says the
   core has that message (it shows it as the quote itself), without the "[re Name: ...]" line; known 0: the line
   always, as dc_message gives it */
int dc_message_q(JS *j, ECN_MSG *m, char *text, int tcap, const char *my_id, DC_MX *x,
		 int (*known)(void *u, const char *id), void *ku);

/* the first picture of a message (its attachments), for fetching it */
typedef struct {
	int found, w, h;
	long size;		/* bytes of the original */
	char type[24];		/* its content type */
	char url[448];		/* the CDN's: the original */
	char proxy[448];	/* the media proxy's: it resizes and converts (?format=jpeg&width=&height=) */
} DC_PHOTO;
/* a message object at j: its first picture */
int dc_photo(JS *j, DC_PHOTO *p);
/* a content type or a file name that is a picture the window shows */
int dc_is_image(const char *content_type, const char *filename);

/* a user object at j (a DM's recipient, an author): its name, global_name first, else username (cut to nn bytes) */
void dc_user_name(JS *j, char *name, int nn);
/* two snowflakes as numbers: -1, 0, 1 (the longer is the bigger; the same length by its digits) */
int dc_snow_cmp(const char *a, const char *b);

/* UTF-8 cut at n bytes (with its NUL) at a character boundary */
void dc_cut8(char *s, int n);
/* s copied into d (n bytes, always ended), cut at a character boundary */
void dc_copy(char *d, int n, const char *s);

/* ---- dc_perm.c: may the bot send in a channel? ---- */

#define DC_P_ADMIN 0x00000008u
#define DC_P_VIEW 0x00000400u		/* VIEW_CHANNEL */
#define DC_P_SEND 0x00000800u		/* SEND_MESSAGES */
#define DC_MAXROLES 24			/* the bot's roles kept for a guild (as 32-bit values: see dc_perm.c) */
typedef struct {
	char gid[DC_SNOW];		/* the guild's id (also @everyone's role id) */
	uint32_t base;			/* the bot's permissions in the guild, from its roles (low 32 bits) */
	uint32_t role[DC_MAXROLES];	/* its roles' ids, as dc_low32 */
	unsigned char nroles, have_member, have_roles, owner, all, known;
	/* known: its roles and the guild's are known, so a channel's answer is worth giving; all: the owner, or an
	   administrator: every channel */
} DC_GP;
uint32_t dc_low32(const char *decimal);		/* a decimal string's value modulo 2^32 */
/* a guild object (GUILD_CREATE's d) at d: its id, owner, the bot's own member (my_id: the bot's id) and the roles */
void dc_guild_perms(const JS *d, const char *my_id, DC_GP *g);
/* a member object at j (a guild's members[] item, a member answer, GUILD_MEMBER_UPDATE's d): when it is the bot's, its
   roles go into g; 1 then */
int dc_member_roles(JS *j, const char *my_id, DC_GP *g);
/* a roles array at j into g->base (g->role: the bot's roles, g->gid set); then dc_guild_done */
void dc_roles_base(JS *j, DC_GP *g);
void dc_guild_done(DC_GP *g);
/* a permission_overwrites array at j: the bot's permissions in that channel (g->base as the start) */
uint32_t dc_overwrites(JS *j, const DC_GP *g, const char *my_id);
int dc_can_send(const DC_GP *g, uint32_t perms);

/* ---- dc_zlib.c: the Gateway's compress=zlib-stream ---- */

typedef struct DCZ DCZ;
#define DCZ_OK 0
#define DCZ_BIG 1		/* decoded, but more than the buffer holds: its first cap bytes are there, *total says how many */
#define DCZ_BAD (-1)		/* damaged: this stream is of no more use */
DCZ *dcz_new(void);		/* about 35 KB */
void dcz_free(DCZ *z);
/* one gateway message (it ends in the 00 00 ff ff of Z_SYNC_FLUSH, which the caller has checked) unpacked into
   out[cap]; *total: the bytes it unpacked to. The window stays for the next message of the stream. A message
   that is too big is still decoded, so that the stream stays in step, and gives DCZ_BIG */
int dcz_inflate(DCZ *z, const unsigned char *in, long n, char *out, long cap, long *total);

/* ---- dc_rest.c: the REST calls, one at a time, Discord's rate limits ---- */

typedef struct {
	char host[64];		/* where: "discord.com", or a stand-in's "127.0.0.1" */
	unsigned short port;
	int tls;		/* https: (the real one) or plain http: (a stand-in) */
	char auth[112];		/* "Bot <token>" (a bot) or the bare token (the user's own account): the one place the token
				   sits besides its file */
	unsigned long next_ok;	/* ms: no request before it (a bucket that ran out, a 429's retry_after) */
	unsigned long last;	/* ms: the last request began */
	int have_last;
	/* the user's own account (decided 23 Dec 2026): slower, and its own User-Agent */
	int user;
	unsigned long min_gap;	/* ms between two requests: 100 for a bot, 1000 for an account */
	unsigned per_min;	/* at most this many requests in any minute (0: no limit) */
	unsigned long win_t0;	/* the minute being counted began */
	unsigned win_n;		/* requests in it */
} DC_REST;

/* a request's end */
#define DC_REST_DEFER (-1)	/* not yet: *wait_ms says how long */
/* GET path (from "/api/v10", with its query) into body (max bytes at most, appended). Result: the HTTP status;
   0 when no answer came (err says why); DC_REST_DEFER when the rate limit says wait (nothing sent).
   A 429 sets next_ok from its retry_after and gives 429 with *wait_ms; an answer saying no requests are
   left in its bucket (X-RateLimit-Remaining: 0) holds the next one for a second */
int dc_rest_get(DC_REST *r, unsigned long now, const char *path, SBUF *body, long max, long *wait_ms,
		char *err, int errlen);
/* POST path with a JSON body (the same rules and answers as dc_rest_get; a 429 on a POST is not repeated here:
   the caller keeps the message and asks again after *wait_ms) */
int dc_rest_post(DC_REST *r, unsigned long now, const char *path, const char *json, SBUF *body, long max,
		 long *wait_ms, char *err, int errlen);

/* POST path with a body of len bytes as it is (NULs too) and its content type (a multipart upload: its boundary in it) */
int dc_rest_post_bin(DC_REST *r, unsigned long now, const char *path, const char *data, long len, const char *ctype,
		     SBUF *body, long max, long *wait_ms, char *err, int errlen);
/* GET an absolute url (a CDN's, which Discord's own answers name), with no Authorization: the HTTP status, 0 when
   none came. Not rate limited, and the caller has checked the address is Discord's */
int dc_rest_fetch(DC_REST *r, const char *url, SBUF *body, long max, char *err, int errlen);

#endif
