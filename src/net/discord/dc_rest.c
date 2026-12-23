/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * dc_rest.c - Discord's REST API on common's http.c: "Authorization: Bot" (the user's own account: the bare token),
 * the User-Agent Discord asks for a bot, and
 * its rate limits kept simply: one request at a time on the kept connection, at least 100 ms apart (an account of
 * a person: 1 s apart, and 30 a minute at most), a 429's
 * retry_after honoured (no request goes before it), and a bucket that says it has nothing left holds the next
 * request for a second (http.c gives no X-RateLimit-Reset-After, so the wait is a guess on the safe side).
 * A request blocks for its answer as http.c's calls do (its waits give the machine its turn: pf_idle).
 */
#include <stdio.h>
#include <string.h>
#include "dc.h"
#include "http.h"

/* The form Discord requires: "DiscordBot (url, version)". It is 50 characters; http_user_agent held 47 until
   patches/0003 made it 64 (the build stops below if the hub's common/ is not patched yet). */
#define DC_UA "DiscordBot (https://github.com/whomper/EChat, 0.7)"
typedef char dc_ua_fits[sizeof DC_UA <= sizeof http_user_agent ? 1 : -1];
/* the user's own account is no bot: its User-Agent says what EChat is, plainly */
#define DC_UA_USER "EChat/0.8 (https://github.com/whomper/EChat)"
typedef char dc_uau_fits[sizeof DC_UA_USER <= sizeof http_user_agent ? 1 : -1];

static int after(unsigned long now, unsigned long t)
{
	return (long)(now - t) >= 0;
}

static int request(DC_REST *r, unsigned long now, const char *path, const char *post, long post_len, const char *ctype,
		   SBUF *body, long max, long *wait_ms, char *err, int errlen)
{
	HTTPREQ q;
	HTTPRESP rs;
	char url[320];
	int n;
	if (!after(now, r->next_ok)) {
		*wait_ms = (long)(r->next_ok - now);
		return DC_REST_DEFER;
	}
	{
		unsigned long gap = r->min_gap ? r->min_gap : 100;
		if (r->have_last && now - r->last < gap) {
			*wait_ms = (long)(gap - (now - r->last));
			return DC_REST_DEFER;
		}
	}
	if (r->per_min) {		/* an account of a person: no more than so many a minute */
		if (!r->win_n || now - r->win_t0 >= 60000UL) {
			r->win_t0 = now;
			r->win_n = 0;
		}
		if (r->win_n >= r->per_min) {
			*wait_ms = (long)(60000UL - (now - r->win_t0)) + 1;
			return DC_REST_DEFER;
		}
		r->win_n++;
	}
	r->have_last = 1;
	r->last = now;
	n = snprintf(url, sizeof url, "%s://%s", r->tls ? "https" : "http", r->host);
	if (r->port && !((r->tls && r->port == 443) || (!r->tls && r->port == 80)))
		n += snprintf(url + n, sizeof url - (size_t)n, ":%u", r->port);
	snprintf(url + n, sizeof url - (size_t)n, "/api/v10%s", path);
	memset(&q, 0, sizeof q);
	q.url = url;
	q.auth = r->auth;
	q.auth_host = r->host;
	q.timeout_ms = 20000;
	q.post = post;
	q.post_len = post_len;		/* (0 for a text: its length, as http.c has it) */
	q.ctype = ctype;
	snprintf(http_user_agent, sizeof http_user_agent, "%s", r->user ? DC_UA_USER : DC_UA);
	if (!http_request(&q, body, max, &rs, err, errlen))
		return 0;
	if (rs.status == 429) {
		long ms = 1000;
		JS j;
		char key[24];
		js_init(&j, body->s ? body->s : "", body->len);
		if (js_peek(&j) == '{') {
			js_obj(&j);
			while (js_key(&j, key, sizeof key)) {
				if (!strcmp(key, "retry_after"))
					ms = js_num_ms(&j);
				else
					js_skip(&j);
			}
		}
		if (ms < 100)
			ms = 100;
		if (ms > 600000L)
			ms = 600000L;	/* (ten minutes: a ban's, no use waiting in a loop) */
		r->next_ok = now + (unsigned long)ms;
		*wait_ms = ms;
	} else if (rs.rate_left == 0) {
		r->next_ok = now + 1000;
	}
	return rs.status;
}

int dc_rest_get(DC_REST *r, unsigned long now, const char *path, SBUF *body, long max, long *wait_ms,
		char *err, int errlen)
{
	return request(r, now, path, 0, 0, 0, body, max, wait_ms, err, errlen);
}

int dc_rest_post(DC_REST *r, unsigned long now, const char *path, const char *json, SBUF *body, long max,
		 long *wait_ms, char *err, int errlen)
{
	return request(r, now, path, json, 0, 0, body, max, wait_ms, err, errlen);
}

int dc_rest_post_bin(DC_REST *r, unsigned long now, const char *path, const char *data, long len, const char *ctype,
		     SBUF *body, long max, long *wait_ms, char *err, int errlen)
{
	return request(r, now, path, data, len, ctype, body, max, wait_ms, err, errlen);
}

int dc_rest_fetch(DC_REST *r, const char *url, SBUF *body, long max, char *err, int errlen)
{
	HTTPREQ q;
	HTTPRESP rs;
	memset(&q, 0, sizeof q);
	q.url = url;
	q.flags = HTTP_ANY;
	q.auth = 0;			/* the token goes to the API only, never to a CDN */
	q.timeout_ms = 30000;
	snprintf(http_user_agent, sizeof http_user_agent, "%s", r->user ? DC_UA_USER : DC_UA);
	if (!http_request(&q, body, max, &rs, err, errlen))
		return 0;
	return rs.status;
}
