/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/* mtp_keys.h - Telegram's RSA keys and the known DH prime (mtp_keys.c, tools/mkkeys.py) */
#ifndef MTP_KEYS_H
#define MTP_KEYS_H
#include <stdint.h>
typedef struct {
	uint64_t fingerprint;
	const unsigned char *n;
	int nlen;
	const unsigned char *e;
	int elen;
} MTP_RSAKEY;
extern const MTP_RSAKEY mtp_rsa_test, mtp_rsa_main;
extern const unsigned char mtp_dh_prime[256];
#endif
