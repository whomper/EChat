/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * sg.h - Signal as one of EChat's networks, through the Gateway (docs/GATEWAY-SIGNAL.md): what sg_net.c, sg_wire.c
 * and sg_sha.c share. Plain C with no heap in the helpers, 68000-safe (no 64-bit numbers, no division by a
 * variable in a loop). Nothing here logs a message, a name, a secret or an id.
 */
#ifndef SG_H
#define SG_H

#include <stddef.h>
#include <stdint.h>

/* ---- sg_wire.c: the lines of the protocol ---- */

#define SG_LINE 4096		/* a line with its LF, both ways */
#define SG_FIELDS 12

/* a line (without its LF) split at its TABs, in place: the fields' pointers into it, their number (at most max; the
   rest is ignored). Nothing is unescaped yet */
int sg_split(char *line, char **f, int max);
/* a field unescaped in place: \\ \t \n \r (an unknown escape is the character itself) */
void sg_unesc(char *s);
/* s escaped into d (cap bytes with the NUL): the length, or -1 when it does not fit */
int sg_esc(char *d, int cap, const char *s);
/* a field that is "-" or empty means none */
int sg_none(const char *s);
/* UTF-8 s copied into d (n bytes, always ended), cut at a character boundary */
void sg_copy(char *d, int n, const char *s);
/* decimal digits to a long (0 when there are none, a non-digit ends it, never overflows past 2^31-1) */
long sg_num(const char *s);
/* "WxH" into *w and *h; 0 when it is not that */
int sg_wxh(const char *s, int *w, int *h);
/* bytes as lower case hex (2n+1 bytes in out) */
void sg_hex(const unsigned char *b, int n, char *out);
/* what a user typed as the pairing secret (any case, spaces and dashes between, O read as 0, I and L as 1) into out:
   16 characters of Crockford base32 and a NUL; 1 when it is one, else 0 and out is empty */
int sg_secret(const char *typed, char out[17]);
/* "name:port" or "name" into host (hn bytes) and *port (dflt when none) */
void sg_addr(const char *s, char *host, int hn, int *port, int dflt);

/* ---- sg_sha.c: SHA-256 and HMAC-SHA-256 (the Gateway's proofs; no TLS.OVL, so an ST can do it too) ---- */

typedef struct {
	uint32_t h[8];
	unsigned char buf[64];
	uint32_t lo, hi;	/* bytes so far, 64 bits as two */
	int n;
} SG_SHA;
void sg_sha_begin(SG_SHA *s);
void sg_sha_update(SG_SHA *s, const void *d, size_t n);
void sg_sha_end(SG_SHA *s, unsigned char out[32]);
void sg_hmac(const void *key, size_t klen, const void *msg, size_t mlen, unsigned char out[32]);
/* the protocol's proof: HMAC-SHA-256(secret, kind ":" a ":" b) as 64 lower case hex characters and a NUL */
void sg_proof(const char *secret, const char *kind, const char *a, const char *b, char out[65]);

#endif
