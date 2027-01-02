/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * gw_signal.c - Signal as one of EChat's networks, through the Gateway (docs/GATEWAY-SIGNAL.md, decided 24 Dec 2026):
 * its profile for the shared engine (gw_net.c) and its ECN_NET table, ecn_signal (src/net/nets.c).
 */
#include "gw_net.h"

static const GW_PROFILE signal_profile = {
	"signal", "Signal", "SGSECRET", "SGSERVER", "sgnl://", "Signal: Settings, Linked devices, +"
};

static ECN *sg_create(const ECN_HOST *host)
{
	return gw_create(host, &signal_profile);
}

const ECN_NET ecn_signal = {
	"signal", "Signal",
	"Reaches Signal through your own Gateway.",
	ECN_CAP_GATEWAY | ECN_CAP_GROUPS | ECN_CAP_PHOTOS | ECN_CAP_SEND_PHOTOS | ECN_CAP_REPLY | ECN_CAP_READ_RECEIPTS,
	sg_create, gw_destroy, gw_start, gw_step, gw_poll, gw_sign_in, gw_sign_out,
	gw_list, gw_open, gw_mark_read, gw_send_text, gw_get_photo, gw_send_photo, gw_stop,
	0,			/* set_chat */
	0,			/* key_file: the pairing secret is asked as ECN_ASK_TOKEN */
	gw_take_data, gw_free_data,
	gw_open_newer,
	0, 0, 0, 0, 0, 0,	/* ad, leave, delete_chat, resolve, join, search */
	gw_get_icon
};
