/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/* nets.c - the networks this build of EChat knows (net.h). A new network is
   an adapter in src/net/NAME and one line here; the core needs no change. */
#include <string.h>
#include "net.h"

extern const ECN_NET ecn_telegram;	/* src/net/telegram/tg_net.c */
extern const ECN_NET ecn_discord;	/* src/net/discord/dc_net.c */
extern const ECN_NET ecn_signal;	/* src/net/gateway/gw_signal.c: through the Gateway */

const ECN_NET *const ecn_nets[] = {
	&ecn_telegram,
	&ecn_discord,
	&ecn_signal,
	0
};

const ECN_NET *ecn_find(const char *name)
{
	int i;
	for (i = 0; ecn_nets[i]; i++)
		if (!strcmp(ecn_nets[i]->name, name))
			return ecn_nets[i];
	return 0;
}
