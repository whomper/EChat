/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * dc.h - Discord (a bot account) as one of EChat's networks: what dc_net.c,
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
} DC_MX;

/* one message object (a gateway MESSAGE_CREATE's d, an element of a history page) read at j: into *m (its
   text, built in text[tcap]: the content, then a "[re Name: ...]" line first for a reply, "[file]" for each
   attachment, "[embed: title]", "[sticker]", and "[thumbs 2]" for reactions). my_id: the bot's, for
   ECN_MSG_OUT. 1 when it is a message, 0 when not an object (j->bad) */
int dc_message(JS *j, ECN_MSG *m, char *text, int tcap, const char *my_id, DC_MX *x);

/* UTF-8 cut at n bytes (with its NUL) at a character boundary */
void dc_cut8(char *s, int n);
/* s copied into d (n bytes, always ended), cut at a character boundary */
void dc_copy(char *d, int n, const char *s);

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
	char auth[112];		/* "Bot <token>": the one place the token sits besides its file */
	unsigned long next_ok;	/* ms: no request before it (a bucket that ran out, a 429's retry_after) */
	unsigned long last;	/* ms: the last request began */
	int have_last;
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

#endif
