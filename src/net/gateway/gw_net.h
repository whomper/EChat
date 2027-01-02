/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * gw_net.h - the Gateway adapter's engine (gw_net.c), one for every network the Gateway's chat service serves
 * (docs/GATEWAY-PROTOCOL.md). A network is a GW_PROFILE and an ECN_NET table made of these calls
 * (gw_signal.c: Signal's). Telegram through the Gateway waits for a protocol version with TLS (protocol 1, section 1);
 * its profile and table would be a file beside gw_signal.c.
 */
#ifndef GW_NET_H
#define GW_NET_H

#include "../net.h"

typedef struct {
	const char *name;		/* HELLO's network, in both proofs: "signal" (lower case) */
	const char *title;		/* "Signal": in the adapter's own words */
	const char *secret_file;	/* the pairing secret, kept encrypted by the host: "SGSECRET" */
	const char *server_file;	/* the Gateway's address: "SGSERVER" */
	const char *qr_prefix;		/* what a QR text starts with: "sgnl://" */
	const char *qr_hint;		/* the steps on the phone, for the QR dialog */
} GW_PROFILE;

ECN *gw_create(const ECN_HOST *host, const GW_PROFILE *pf);
void gw_destroy(ECN *n);
int gw_start(ECN *n);
void gw_step(ECN *n, unsigned ms);
int gw_poll(ECN *n, ECN_EVENT *ev);
int gw_sign_in(ECN *n, int what, const char *text);
int gw_sign_out(ECN *n);
int gw_list(ECN *n, int offset, int count);
int gw_open(ECN *n, const char *chat, const char *before, int count);
int gw_mark_read(ECN *n, const char *chat, const char *upto);
int gw_send_text(ECN *n, const char *chat, const char *reply_to, const char *utf8);
int gw_get_photo(ECN *n, const char *chat, const char *msg, int big);
int gw_send_photo(ECN *n, const char *chat, const char *path, const char *caption);
void gw_stop(ECN *n);
void *gw_take_data(ECN *n, const ECN_EVENT *ev);
void gw_free_data(void *data);
int gw_open_newer(ECN *n, const char *chat, const char *after_id, int count);
int gw_get_icon(ECN *n, int what, const char *chat);

#endif
