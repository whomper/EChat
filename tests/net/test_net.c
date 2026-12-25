/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * test_net.c - EChat's networks as adapters (src/net/net.h): the registry
 * finds each network by name, every adapter fills every call, and the
 * Telegram adapter, given a stand-in host whose network refuses, says so in
 * events (status, then an error) and never blocks or crashes; a photo's
 * bytes can be handed over (take_data, free_data), nothing else.
 */
#include <stdio.h>
#include <string.h>
#include "../../src/net/net.h"
#include "../../atari/echat_host.h"	/* ECHAT_SLOTS: the services the window can run at once */

static int fails, checks;
static void check(int ok, const char *what)
{
	checks++;
	if (!ok) {
		printf("FAIL %s\n", what);
		fails++;
	}
}

static unsigned long clock_ms;
static int h_open(const char *host, int port) { (void)host; (void)port; return -1; }
static long h_read(int h, void *b, long m) { (void)h; (void)b; (void)m; return -1; }
static long h_write(int h, const void *b, long n) { (void)h; (void)b; (void)n; return -1; }
static void h_close(int h) { (void)h; }
static unsigned long h_ms(void) { return clock_ms += 10; }
static int64_t h_now(void) { return 1796900000; }
static char *h_load(const char *name, long *len) { (void)name; *len = 0; return 0; }
static int h_save(const char *name, const void *d, long len) { (void)name; (void)d; (void)len; return 0; }
static void h_log(const char *l) { (void)l; }
static const char *h_setting(const char *name) { (void)name; return ""; }
static const ECN_HOST host = { h_open, h_read, h_write, h_close, h_ms, h_now, h_load, h_save, h_log, h_setting, 0, 0, 0, 0 };

int main(void)
{
	int i;
	for (i = 0; ecn_nets[i]; i++) {
		const ECN_NET *t = ecn_nets[i];
		check(ecn_find(t->name) == t, "found by its name");
		check(t->title && t->about && t->caps, "a title, its terms' line and what it can do");
		check(t->create && t->destroy && t->start && t->step && t->poll && t->sign_in && t->sign_out &&
		      t->list && t->open && t->mark_read && t->send_text && t->get_photo && t->send_photo && t->stop,
		      "every call filled");
		check(!t->take_data == !t->free_data, "a photo's bytes handed over: both calls, or neither");
	}
	/* the window runs every registered network at once, one slot each: the registry fits its slots,
	   and no two networks share a name (the INF's [SERVICES] and [NAME] sections) */
	check(i >= 1 && i <= ECHAT_SLOTS, "the registry fits the window's service slots");
	{
		int a, b;
		for (a = 0; ecn_nets[a]; a++)
			for (b = a + 1; ecn_nets[b]; b++)
				check(strcmp(ecn_nets[a]->name, ecn_nets[b]->name) != 0, "network names are unique");
		for (a = 0; ecn_nets[a]; a++) {
			const char *p;
			int lower = 1;
			for (p = ecn_nets[a]->name; *p; p++)
				lower &= *p >= 'a' && *p <= 'z';
			check(lower, "a network's name is lower case letters (its INF key)");
		}
	}
	check(ecn_find("nonesuch") == 0, "an unknown network: none");
	{
		const ECN_NET *t = ecn_find("telegram");
		ECN *n = t ? t->create(&host) : 0;
		ECN_EVENT ev;
		int status = 0, error = 0, k;
		check(n != 0, "a Telegram account made");
		if (n) {
			check(t->start(n) == ECN_OK, "started");
			for (k = 0; k < 10; k++) {
				t->step(n, 20);
				while (t->poll(n, &ev)) {
					status += ev.type == ECN_EV_STATUS;
					error += ev.type == ECN_EV_ERROR;
				}
			}
			check(status >= 1 && error == 1, "a refused network: a status, then one error");
			check(t->list(n, 0, 20) == ECN_E_STATE, "the chat list: not before signing in");
			if (t->take_data) {
				/* only an ECN_EV_PHOTO's bytes are handed over: the
				   error just polled has none */
				memset(&ev, 0, sizeof ev);
				ev.type = ECN_EV_ERROR;
				check(t->take_data(n, &ev) == 0, "nothing handed over but a photo's bytes");
			}
			t->destroy(n);
		}
	}
	for (i = 0; ecn_nets[i]; i++)
		;
	printf("test_net: %d network(s), %d checks, %d failures\n", i, checks, fails);
	return fails != 0;
}
