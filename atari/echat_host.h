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

#endif
