/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/* echat_host.h - the Atari's ECN_HOST (echat_host.c) */
#ifndef ECHAT_HOST_H
#define ECHAT_HOST_H
#include "net.h"

extern const ECN_HOST echat_host;
/* the program's folder, ending in a backslash: the networks' files go there */
extern char echat_dir[160];
/* the time zone's offset from UTC, in minutes (east positive) */
extern int echat_tz_minutes;
/* a network's setting (net.h: transport, test, server, api_id ...) */
void echat_set(const char *name, const char *value);
/* TLS.OVL 1.28 or later loaded: its cryptography and random bytes (asked
   once, the answer kept by the caller: G 7.4, tlsc_have's note) */
int echat_crypto_ready(void);
/* the user's own api_id and api_hash (DESIGN 4.6): in memory, where the
   host's setting("api_id") and setting("api_hash") find them (both, or
   neither); kept encrypted in echat_dir's FILE.DAT, never in the INF.
   save: -1 if it couldn't be written; load: 1 when both were there */
void echat_api_set(const char *id, const char *hash);
int echat_api_isset(void);
const char *echat_api_id(void);
const char *echat_api_hash(void);
int echat_api_save(const char *file, const char *id, const char *hash);
int echat_api_load(const char *file);

#endif
