/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * hwgate.h - what the cookies say about the machine, as decisions on their
 * own (atari/tls_ovl.c, atari/dsprsa.c, dspec.c, dsppoly.c, dspjpeg.c), so
 * tests/hwgate can try them on the build machine.
 * `cf` is the value of the '_CF_' cookie (0: none).
 */
#ifndef HWGATE_H
#define HWGATE_H

/* TLS.OVL's loader: 1 when a Direct connection may go on. `_CPU` of 20 and
   up is a 68020 or better; a ColdFire machine (a FireBee) is let through
   whatever its `_CPU` says (FireTOS says 60; EmuTOS on a FireBee is not
   confirmed to), since it takes tlsfb.ovl */
static inline int tls_cpu_ok(long cpu, long cf)
{
	return cpu >= 20 || cf != 0;
}

/* the DSP56001 is there: `_SND` bit 3, and not on a ColdFire (the FireBee
   has none, whatever a TOS puts in `_SND`). Not told apart here: a V4SA
   (a 68080 Falcon with no DSP) whose TOS sets the bit */
static inline int dsp_cookies_present(long snd, long cf)
{
	return (snd & 8) != 0 && cf == 0;
}

#endif
