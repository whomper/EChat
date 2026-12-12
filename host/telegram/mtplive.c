/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * mtplive.c - the live check from the build machine, on Telegram's TEST data
 * centres only: EChat's Telegram adapter (src/net/telegram/tg_net.c) driven
 * as the Atari's window drives it, through net.h, with non-blocking sockets
 * for the host's connections and step() given 20 ms slices:
 *   1. a fresh start: the auth key made in slices, kept (in memory here),
 *      then the session checked (get_future_salts, ping) until "Online";
 *   2. a second start with the kept key: "Online" without a key exchange.
 * Nothing is signed in without an api_id; with TG_API_ID set in the
 * environment the adapter asks for the phone number, and the check stops
 * there. The transport is MTProto's HTTP one by default (this container
 * passes only HTTP); MTPLIVE_TRANSPORT=tcp tries the TCP one.
 * usage: mtplive [DC_IP]   (default: test DC 2, 149.154.167.40)
 * Built with -DTG_STANDIN (build/itest_live) and MTPLIVE_STANDIN=1 it runs
 * against tests/standin's stand-in DC at DC_IP:PORT (make itest).
 */
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "../../src/net/net.h"

static unsigned long ms_now(void)
{
	struct timeval tv;
	gettimeofday(&tv, 0);
	return (unsigned long)(tv.tv_sec * 1000UL + tv.tv_usec / 1000);
}

static int64_t now_s(void)
{
	return (int64_t)time(0);
}

static int h_open(const char *host, int port)
{
	struct addrinfo hints, *ai;
	char ps[8];
	int s;
	memset(&hints, 0, sizeof hints);
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	snprintf(ps, sizeof ps, "%d", port);
	if (getaddrinfo(host, ps, &hints, &ai))
		return -1;
	s = socket(AF_INET, SOCK_STREAM, 0);
	if (s < 0) {
		freeaddrinfo(ai);
		return -1;
	}
	fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK);
	if (connect(s, ai->ai_addr, ai->ai_addrlen) && errno != EINPROGRESS) {
		close(s);
		s = -1;
	}
	freeaddrinfo(ai);
	return s;
}

static long h_read(int h, void *b, long max)
{
	ssize_t k = recv(h, b, (size_t)max, 0);
	if (k > 0)
		return k;
	if (k == 0)
		return -1;
	return errno == EAGAIN || errno == EWOULDBLOCK || errno == ENOTCONN || errno == EINPROGRESS ? 0 : -1;
}

static long h_write(int h, const void *b, long n)
{
	ssize_t k = send(h, b, (size_t)n, MSG_NOSIGNAL);
	if (k >= 0)
		return k;
	return errno == EAGAIN || errno == EWOULDBLOCK || errno == ENOTCONN || errno == EINPROGRESS ? 0 : -1;
}

static void h_close(int h)
{
	close(h);
}

/* the kept files, in memory: the second start finds the key the first made */
static char kept_name[16];
static unsigned char kept[512];
static long kept_len;

static char *h_load(const char *name, long *len)
{
	char *b;
	if (!kept_len || strcmp(name, kept_name))
		return 0;
	b = malloc((size_t)kept_len);
	memcpy(b, kept, (size_t)kept_len);
	*len = kept_len;
	return b;
}

static int h_save(const char *name, const void *d, long len)
{
	if (len > (long)sizeof kept)
		return -1;
	snprintf(kept_name, sizeof kept_name, "%s", name);
	memcpy(kept, d, (size_t)len);
	kept_len = len;
	return 0;
}

static void h_log(const char *l)
{
	printf("  log: %s\n", l);
}

static const char *server;
static const char *h_setting(const char *name)
{
	const char *v;
	if (!strcmp(name, "test"))
		return getenv("MTPLIVE_STANDIN") ? "0" : "1";
	if (!strcmp(name, "transport"))
		return (v = getenv("MTPLIVE_TRANSPORT")) ? v : "http";
	if (!strcmp(name, "server"))
		return server;
	if (!strcmp(name, "standin"))		/* a stand-in DC (make itest): its own key, in a -DTG_STANDIN build */
		return (v = getenv("MTPLIVE_STANDIN")) ? v : "";
	if (!strcmp(name, "api_id"))		/* only whether it is set: never printed */
		return getenv("TG_API_ID") && getenv("TG_API_ID")[0] ? "set" : "";
	return "";
}

static const ECN_HOST host = { h_open, h_read, h_write, h_close, ms_now, now_s, h_load, h_save, h_log, h_setting, 0 };

/* one start, until Online and what follows it, or an error; 0 when it got there */
static int run(const char *what, unsigned long limit_ms)
{
	const ECN_NET *t = ecn_find("telegram");
	ECN *n = t->create(&host);
	ECN_EVENT ev;
	unsigned long t0 = ms_now(), longest = 0, last;
	int online = 0, done = 0, steps = 0;
	printf("%s\n", what);
	t->start(n);
	while (!done && ms_now() - t0 < limit_ms) {
		last = ms_now();
		t->step(n, 20);
		steps++;
		if (ms_now() - last > longest)
			longest = ms_now() - last;
		while (t->poll(n, &ev)) {
			if (ev.type == ECN_EV_STATUS) {
				printf("  status (%5lu ms): %s\n", ms_now() - t0, ev.text);
				online |= !strcmp(ev.text, "Online");
			} else if (ev.type == ECN_EV_ERROR) {
				printf("  error  (%5lu ms): %s\n", ms_now() - t0, ev.text);
				done = 1;
			} else if (ev.type == ECN_EV_SIGNIN) {
				printf("  sign-in asks for step %d (the phone number)\n", ev.ask);
				done = 1;
			}
		}
		usleep(2000);
	}
	printf("  %d steps; the longest %lu ms\n", steps, longest);
	t->destroy(n);
	return online ? 0 : 1;
}

int main(int argc, char **argv)
{
	int bad = 0;
	server = argc > 1 ? argv[1] : "149.154.167.40";
	printf("mtplive: EChat's Telegram adapter against %s at %s\n",
	       getenv("MTPLIVE_STANDIN") ? "the stand-in DC" : "the test DC", server);
	bad |= run("1. a fresh start: the key made, then the session", 120000);
	if (!kept_len) {
		printf("FAIL: no key kept\n");
		return 1;
	}
	bad |= run("2. again with the kept key", 60000);
	printf("mtplive: %s\n", bad ? "FAIL" : "PASS");
	return bad;
}
