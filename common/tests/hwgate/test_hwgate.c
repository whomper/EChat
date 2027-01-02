/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
#include <stdio.h>
#include "../../src/hwgate.h"
static int failed;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) failed = 1; }
int main(void)
{
	check(!tls_cpu_ok(0, 0), "an ST (_CPU 0): refused");
	check(!tls_cpu_ok(10, 0), "a 68010 (_CPU 10): refused");
	check(tls_cpu_ok(20, 0), "a 68020 (_CPU 20): let through");
	check(tls_cpu_ok(30, 0), "a Falcon or TT (_CPU 30): let through");
	check(tls_cpu_ok(60, 0), "a CT60 (_CPU 60): let through");
	check(tls_cpu_ok(60, 1), "a FireBee under FireTOS (_CPU 60, _CF_): let through");
	check(tls_cpu_ok(0, 1), "a FireBee with _CPU 0 (_CF_): let through");
	check(tls_cpu_ok(10, 0x12345678L), "a FireBee with _CPU 10, any _CF_ value: let through");
	check(dsp_cookies_present(0x1F, 0), "a Falcon (_SND 0x1F, no _CF_): the DSP is there");
	check(dsp_cookies_present(8, 0), "_SND bit 3 alone: the DSP is there");
	check(!dsp_cookies_present(0, 0), "a TT or an ST (_SND 0): no DSP");
	check(!dsp_cookies_present(0x17, 0), "_SND 0x17 (bit 3 clear): no DSP");
	check(!dsp_cookies_present(0x1F, 1), "a FireBee whose TOS copies a Falcon's _SND: no DSP");
	check(!dsp_cookies_present(8, 0x12345678L), "bit 3 and any _CF_ value: no DSP");
	check(!dsp_cookies_present(0, 1), "a FireBee with _SND 0: no DSP");
	return failed;
}
