/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/* tg_link.c - MTProto's transport in slices (tg_link.h) */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tg_link.h"

#define BUFSZ (MTP_MAXPACKET + 1024)
/* how long a line may bring nothing: 60 s (the itest's live harness lowers it) */
unsigned long tg_link_timeout = 60000UL;
#define TIMEOUT_MS tg_link_timeout

static uint32_t le32(const unsigned char *p)
{
	return p[0] | p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put_le32(unsigned char *p, uint32_t v)
{
	p[0] = (unsigned char)v;
	p[1] = (unsigned char)(v >> 8);
	p[2] = (unsigned char)(v >> 16);
	p[3] = (unsigned char)(v >> 24);
}

/* a line into the log (net.h's log: never a message, a code or a key):
   where the link is, then what happened */
static void say(TG_LINK *l, const char *fmt, ...)
{
	char t[200];
	int n;
	va_list ap;
	if (!l->h || !l->h->log)
		return;
	n = snprintf(t, sizeof t, "%s %s:%d: ", l->kind == LINK_HTTP ? "HTTP" : "TCP", l->host, l->port);
	va_start(ap, fmt);
	vsnprintf(t + n, sizeof t - (size_t)n, fmt, ap);
	va_end(ap);
	l->h->log(t);
}

static int fail(TG_LINK *l, const char *why)
{
	snprintf(l->why, sizeof l->why, "%s", why);
	if (l->sock >= 0) {
		say(l, "closed: %s (%lu bytes out, %lu in, %s, open %lu ms)", why, l->n_out, l->n_in,
		    l->got_any ? "answers came" : "nothing came back", l->h->ms() - l->t_open);
		l->h->close(l->sock);
	} else
		say(l, "%s", why);
	l->sock = -1;
	return -1;
}

int tg_link_init(TG_LINK *l, const ECN_HOST *h, int kind, const char *host)
{
	memset(l, 0, sizeof *l);
	l->h = h;
	l->kind = kind;
	l->sock = -1;
	l->port = kind == LINK_HTTP ? 80 : 443;
	l->http_len = -1;
	snprintf(l->host, sizeof l->host, "%s", host);
	{	/* "host:port": a stand-in's (the rigs') */
		char *c = strchr(l->host, ':');
		if (c) {
			*c = 0;
			l->port = atoi(c + 1);
		}
	}
	l->out = malloc(BUFSZ);
	l->in = malloc(BUFSZ);
	if (!l->out || !l->in) {
		tg_link_free(l);
		return -1;
	}
	return 0;
}

void tg_link_close(TG_LINK *l)
{
	if (l->sock >= 0)
		l->h->close(l->sock);
	l->sock = -1;
	l->started = 0;
	l->out_n = l->out_sent = l->req_len = 0;
	l->out_packets = 0;
	l->in_n = 0;
	l->http_busy = 0;
	l->http_head = 0;
	l->http_len = -1;
}

void tg_link_free(TG_LINK *l)
{
	tg_link_close(l);
	free(l->out);
	free(l->in);
	l->out = l->in = 0;
}

int tg_link_send(TG_LINK *l, const void *d, size_t n)
{
	if (n > MTP_MAXPACKET || l->out_packets >= LINK_OUTQ || l->out_n + 4 + n > BUFSZ)
		return -1;
	put_le32(l->out + l->out_n, (uint32_t)n);
	memcpy(l->out + l->out_n + 4, d, n);
	l->out_n += 4 + n;
	l->out_packets++;
	return 0;
}

int tg_link_idle(const TG_LINK *l)
{
	return !l->out_packets && !l->http_busy;
}

int tg_link_packet(TG_LINK *l, unsigned char **p, size_t *n)
{
	uint32_t len;
	if (l->in_n < 4)
		return 0;
	len = le32(l->in);
	if (l->in_n < 4 + (size_t)len)
		return 0;
	*p = l->in + 4;
	*n = len;
	return 1;
}

void tg_link_drop(TG_LINK *l)
{
	size_t k;
	if (l->in_n < 4)
		return;
	k = 4 + le32(l->in);
	if (k > l->in_n)
		return;
	memmove(l->in, l->in + k, l->in_n - k);
	l->in_n -= k;
}

/* the first queued packet gone: the rest moved down */
static void out_pop(TG_LINK *l)
{
	size_t k = 4 + le32(l->out);
	memmove(l->out, l->out + k, l->out_n - k);
	l->out_n -= k;
	l->out_packets--;
}

static int opened(TG_LINK *l)
{
	if (l->sock >= 0)
		return 1;
	l->sock = l->h->open(l->host, l->port);
	if (l->sock < 0)
		return fail(l, "Telegram's data centre doesn't answer"), 0;
	l->started = 0;
	l->t_last = l->t_open = l->t_expect = l->h->ms();
	l->probed = l->probe_due = 0;
	l->n_out = l->n_in = 0;
	l->got_any = 0;
	l->said_len = 0;
	return 1;
}

void tg_link_expect(TG_LINK *l, int on)
{
	if (on && !l->expect) {
		l->t_expect = l->h->ms();
		l->probed = 0;
	}
	l->expect = on;
}

/* bytes given to the socket in one step: STiNG's TCP_send takes about 15 us
   a byte on a Falcon (Hatari's, through FAKESTNG: a 32 KB file part was half
   a second in one write), so a big packet goes out over many turns */
#define LINK_WRITE 512

/* ---------------- TCP "intermediate" ---------------- */

static int tcp_step(TG_LINK *l)
{
	static const unsigned char tag[4] = { 0xee, 0xee, 0xee, 0xee };
	unsigned long now = l->h->ms();
	long k;
	if (l->sock < 0 && !l->out_packets)
		return 0;
	if (!opened(l))
		return -1;
	while (l->started < 4) {
		k = l->h->write(l->sock, tag + l->started, 4 - l->started);
		if (k < 0)
			return fail(l, "the connection closed");
		if (!k)
			break;
		l->started += (int)k;
		l->n_out += (unsigned long)k;
		l->t_last = now;
	}
	/* the queue is the stream itself: [length][packet]...; LINK_WRITE bytes
	   of it a step */
	if (l->started == 4 && l->out_sent < l->out_n) {
		size_t want = l->out_n - l->out_sent;
		k = l->h->write(l->sock, l->out + l->out_sent, (long)(want < LINK_WRITE ? want : LINK_WRITE));
		if (k < 0)
			return fail(l, "the connection closed");
		l->out_sent += (size_t)k;
		l->n_out += (unsigned long)k;
		if (k)
			l->t_last = now;
	}
	while (l->out_packets && l->out_sent >= 4 + le32(l->out)) {
		l->out_sent -= 4 + le32(l->out);
		out_pop(l);
	}
	for (;;) {
		uint32_t len;
		if (l->in_n >= BUFSZ)
			return fail(l, "a packet too big");
		k = l->h->read(l->sock, l->in + l->in_n, (long)(BUFSZ - l->in_n));
		if (k < 0)
			return fail(l, "Telegram closed the connection");
		if (!k)
			break;
		l->in_n += (size_t)k;
		l->n_in += (unsigned long)k;
		if (!l->got_any) {
			l->got_any = 1;
			say(l, "the first answer, %lu ms after the line opened", now - l->t_open);
		}
		l->t_last = now;
		l->t_expect = now;
		l->probed = 0;
		/* the newest packet's length is checked as soon as it is in */
		if (l->in_n >= 4) {
			len = le32(l->in);
			if (len == 4 && l->in_n >= 8) {
				l->err = (int)(int32_t)le32(l->in + 4);
				snprintf(l->why, sizeof l->why, "Telegram's transport error %d", l->err);
				return fail(l, l->why);
			}
			if (len > MTP_MAXPACKET || len < 4 || len % 4) {
				/* not Telegram's, whose packets are whole words: what
				   came instead. A proxy's or a firewall's answer often
				   starts "HTTP/1." in plain text; a filter's on port 443
				   speaks TLS (16 03 or 15 03 ...), whose first bytes read
				   as some 200 KB to come, and the line waited for them
				   saying nothing (EChat 0.3) */
				char t[40], x[40];
				size_t i, k2 = l->in_n < 12 ? l->in_n : 12;
				for (i = 0; i < k2; i++)
					t[i] = l->in[i] >= 32 && l->in[i] < 127 ? (char)l->in[i] : '.';
				t[k2] = 0;
				for (i = 0; i < 8 && i < l->in_n; i++)
					snprintf(x + 3 * i, sizeof x - 3 * i, "%02x ", l->in[i]);
				x[3 * i - 1] = 0;
				say(l, "what came isn't Telegram's: it starts %s (\"%s\")", x, t);
				l->not_tg = 1;
				return fail(l, "what came isn't Telegram's");
			}
			if (!l->said_len) {	/* (a line that stalls after its first answer: on what) */
				l->said_len = 1;
				say(l, "the first packet: %lu bytes, %lu of them in", (unsigned long)len,
				    (unsigned long)(l->in_n - 4 < len ? l->in_n - 4 : len));
			}
		}
	}
	return 0;
}

/* ---------------- HTTP ---------------- */

static long http_num(const char *s, size_t n, const char *name)
{
	size_t nl = strlen(name), i, j;
	for (i = 0; i + nl < n; i++) {
		if (i && s[i - 1] != '\n')
			continue;
		for (j = 0; j < nl; j++) {
			char a = s[i + j], b = name[j];
			if (a >= 'A' && a <= 'Z')
				a += 32;
			if (a != b)
				break;
		}
		if (j == nl) {
			long v = 0;
			for (i += nl; i < n && (s[i] == ' ' || s[i] == ':'); i++)
				;
			for (; i < n && s[i] >= '0' && s[i] <= '9'; i++)
				v = v * 10 + (s[i] - '0');
			return v;
		}
	}
	return -1;
}

static int http_step(TG_LINK *l)
{
	unsigned long now = l->h->ms();
	long k;
	if (!l->http_busy) {
		if (!l->out_packets)
			return 0;
		if (!opened(l))
			return -1;
		/* the first packet's length gives way to the request's header, once */
		if (!l->req_len) {
			char head[200];
			size_t body = le32(l->out);
			int hn = snprintf(head, sizeof head,
					  "POST /api HTTP/1.1\r\nHost: %s\r\nContent-Type: application/octet-stream\r\n"
					  "Content-Length: %lu\r\nConnection: keep-alive\r\n\r\n",
					  l->host, (unsigned long)body);
			if (l->out_n - 4 + (size_t)hn > BUFSZ)
				return fail(l, "no room for the request");
			memmove(l->out + hn, l->out + 4, l->out_n - 4);
			memcpy(l->out, head, (size_t)hn);
			l->out_n += (size_t)hn - 4;
			l->req_len = (size_t)hn + body;
			l->out_sent = 0;
		}
		if (l->out_sent < l->req_len) {		/* LINK_WRITE bytes of the request a step */
			size_t want = l->req_len - l->out_sent;
			k = l->h->write(l->sock, l->out + l->out_sent, (long)(want < LINK_WRITE ? want : LINK_WRITE));
			if (k < 0) {
				/* a kept connection the server closed meanwhile: again on a new one */
				say(l, "the kept connection was closed by the other end: a new one");
				l->h->close(l->sock);
				l->sock = -1;
				if (l->out_sent == 0 && !l->retried) {
					l->retried = 1;
					l->out_sent = 0;
					return 0;
				}
				return fail(l, "the connection closed");
			}
			l->out_sent += (size_t)k;
			l->n_out += (unsigned long)k;
			if (k)
				l->t_last = now;
			if (l->out_sent < l->req_len)
				return 0;
		}
		/* sent: the request leaves the queue */
		memmove(l->out, l->out + l->req_len, l->out_n - l->req_len);
		l->out_n -= l->req_len;
		l->out_packets--;
		l->out_sent = 0;
		l->req_len = 0;
		l->retried = 0;
		l->http_busy = 1;
		l->http_head = 0;
		l->http_len = -1;
		l->t_last = now;
	}
	/* the answer: read after the whole packets already in, its body moved into place */
	for (;;) {
		unsigned char *base = l->in + l->in_n + 4;
		size_t room = BUFSZ - l->in_n - 4, have = l->http_head;
		if (l->http_len >= 0 && have >= (size_t)l->http_len)
			break;
		if (room <= have)
			return fail(l, "an answer too big");
		k = l->h->read(l->sock, base + have, (long)(l->http_len >= 0 ? (size_t)l->http_len - have : room - have));
		if (k < 0) {
			if (l->http_len < 0 || have < (size_t)l->http_len)
				return fail(l, "Telegram closed the connection");
			break;
		}
		if (!k)
			break;
		l->http_head += (size_t)k;
		l->n_in += (unsigned long)k;
		if (!l->got_any) {
			l->got_any = 1;
			say(l, "the first answer, %lu ms after the line opened", now - l->t_open);
		}
		l->t_last = now;
		if (l->http_len < 0) {
			size_t i;
			for (i = 3; i < l->http_head; i++)
				if (!memcmp(base + i - 3, "\r\n\r\n", 4))
					break;
			if (i < l->http_head) {
				size_t hl = i + 1;
				if (l->http_head < 12 || memcmp(base, "HTTP/1.", 7))
					return fail(l, "not an HTTP answer");
				l->http_status = (base[9] - '0') * 100 + (base[10] - '0') * 10 + (base[11] - '0');
				if (l->http_status != 200)
					say(l, "HTTP status %d", l->http_status);
				l->http_len = http_num((char *)base, hl, "content-length");
				if (l->http_len < 0)
					l->http_len = 0;
				if (l->http_len > MTP_MAXPACKET)
					return fail(l, "a packet of a size that can't be");
				memmove(base, base + hl, l->http_head - hl);
				l->http_head -= hl;
			}
		}
	}
	if (l->http_len >= 0 && l->http_head >= (size_t)l->http_len) {
		l->http_busy = 0;
		if (l->http_status == 404) {
			l->err = -404;
			return fail(l, "Telegram's transport error -404");
		}
		if (l->http_status != 200)
			return fail(l, "Telegram's web transport refused the request");
		if (l->http_len > 0) {
			put_le32(l->in + l->in_n, (uint32_t)l->http_len);
			l->in_n += 4 + (size_t)l->http_len;
		}
		l->http_head = 0;
		l->http_len = -1;
	}
	return 0;
}

int tg_link_step(TG_LINK *l)
{
	int r = l->kind == LINK_HTTP ? http_step(l) : tcp_step(l);
	if (r)
		return r;
	if ((l->http_busy || (l->out_packets && l->sock >= 0)) && l->h->ms() - l->t_last > TIMEOUT_MS)
		return fail(l, "Telegram stopped answering");
	/* TCP: an answer due (tg_link_expect) and nothing come for the
	   timeout. Without this a line that took the bytes and brought
	   nothing back (a connection never made, a port closed on the way)
	   left "Connecting to Telegram..." on the screen for good, with
	   nothing said (EChat 0.2). A call's silence first asks the owner for
	   a ping (probe_due), which a live server always answers, and fails
	   only when a quarter of the time more brings nothing: an answer slow
	   to come is not a dead line (a stalled hop, a server that takes its
	   time). The key exchange's silence fails at once: no ping without a key */
	if (l->kind != LINK_HTTP && l->expect && l->sock >= 0 &&
	    l->h->ms() - l->t_expect > (l->probed ? TIMEOUT_MS / 4 : TIMEOUT_MS)) {
		if (l->expect == 1 && !l->probed) {
			l->probed = l->probe_due = 1;
			l->t_expect = l->h->ms();
			say(l, "nothing for %lu s while an answer is due: a ping asked", TIMEOUT_MS / 1000);
			return 0;
		}
		return fail(l, l->in_n || l->t_expect != l->t_open ? "Telegram doesn't answer" :
			    "Telegram's data centre doesn't answer");
	}
	return 0;
}
