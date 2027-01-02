/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * keepview.h - what EChat keeps between starts of the window's view: which service was shown in the
 * rail's window, and in a service with servers (Discord) the channel that was open (its guild is the
 * channel's own, so the server is kept with it). Two lines of ECHAT.INF's [OPTIONS]:
 *   LAST_SERVICE=discord        the service's code (the adapter's name, not anything the user typed)
 *   LAST_CHANNEL=1234           the channel's id
 * Only these codes and ids are kept, never a name or a message. A file without the lines, or with ones
 * that no longer match (the service off, the channel gone), leaves the default view: nothing is said.
 * No GEM here: the host tests (tests/keep) run it as it is.
 */
#ifndef EC_KEEPVIEW_H
#define EC_KEEPVIEW_H

#define KV_SVC 16		/* a service's code, with its end */
#define KV_ID 48		/* a channel's id (net.h's ECN_ID), with its end */

typedef struct {
	char svc[KV_SVC];	/* "" none kept */
	char chan[KV_ID];	/* "" none kept */
} KEEP_VIEW;

#define KV_KEYS 2		/* the lines it has: LAST_SERVICE, LAST_CHANNEL */

/* a line of the INF (read in any case, the value up to its end): 1 when it is one of these, taken (a
   value that is not a plain code or id leaves the setting empty) */
short kv_line(KEEP_VIEW *k, const char *l);

/* line n (0 up): its name in name, its value in v (size vn), its note in *note; 1 when a file
   without it gets it (a value kept), 0 the line is left out; -1 when n is past the last */
short kv_value(const KEEP_VIEW *k, short n, char *name, char *v, short vn, const char **note);

/* the service kept: its index among the n services (names[i], on[i]), or -1 when none was kept or it
   is not one that is on */
short kv_service(const KEEP_VIEW *k, const char *const *names, const short *on, short n);

/* the service shown changed, or the channel opened: kept (a code or id that isn't plain is not kept) */
void kv_set_service(KEEP_VIEW *k, const char *name);
void kv_set_chan(KEEP_VIEW *k, const char *id);

/* 1 when id is the channel kept */
short kv_is_chan(const KEEP_VIEW *k, const char *id);

#endif
