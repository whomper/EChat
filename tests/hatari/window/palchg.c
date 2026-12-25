/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * PALCHG.ACC - the window rig's stand-in for whatever changes the screen's pens while EChat runs (a control
 * panel, another program's palette): a desk accessory that looks twice a second for C:\PALCHG.TRG, deletes it
 * and sets the colours of pens 1 to 3 through the VDI (vs_color), which the window's own vq_color then reads.
 * The file's first byte picks the set: '1' or '2'. Used by standin_rig.py --signal ... --only palette.
 */
#include "tos.h"
#include "gem.h"

long nf_on = 1;		/* a test program: NatFeats always */

static const short set[2][3][3] = {
	{ { 1000, 500, 0 }, { 0, 500, 1000 }, { 300, 300, 300 } },
	{ { 0, 1000, 500 }, { 1000, 0, 500 }, { 700, 700, 100 } },
};

int main(void)
{
	short msg[8], id, h, ph, wc, hc, wb, hb, wo[57];
	AEVENT ev;
	id = appl_init();
	menu_register(id, "  Palette test");
	ph = graf_handle(&wc, &hc, &wb, &hb);
	h = v_opnvwk_(ph, wo);
	nf_debug("PALCHG ready\n");
	for (;;) {
		long f;
		evnt_multi_(MU_MESAG | MU_TIMER, 0, 0, 0, 500, msg, &ev);
		f = Fopen("C:\\PALCHG.TRG", 0);
		if (f >= 0) {
			char c = '1';
			short k;
			Fread((short)f, 1, &c);
			Fclose((short)f);
			Fdelete("C:\\PALCHG.TRG");
			for (k = 0; k < 3; k++)
				vs_color(h, k + 1, set[c == '2'][k]);
			nf_debug("PALCHG done\n");
		}
	}
}
