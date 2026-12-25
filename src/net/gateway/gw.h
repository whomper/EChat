/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * gw.h - the Gateway adapter's wire code (docs/GATEWAY-PROTOCOL.md; Signal's side docs/GATEWAY-SIGNAL.md): what gw_net.c,
 * gw_wire.c and gw_sha.c share. Plain C with no heap in the helpers, 68000-safe (no 64-bit numbers, no division by a
 * variable in a loop). Nothing here logs a message, a name, a secret or an id.
 */
#ifndef GW_H
#define GW_H

#include <stddef.h>
#include <stdint.h>

/* ---- gw_wire.c: the lines of the protocol ---- */

#define GW_LINE 4096		/* a line with its LF, both ways */
#define GW_FIELDS 12

/* a line (without its LF) split at its TABs, in place: the fields' pointers into it, their number (at most max; the
   rest is ignored). Nothing is unescaped yet */
int gw_split(char *line, char **f, int max);
/* a field unescaped in place: \\ \t \n \r (an unknown escape is the character itself) */
void gw_unesc(char *s);
/* s escaped into d (cap bytes with the NUL): the length, or -1 when it does not fit */
int gw_esc(char *d, int cap, const char *s);
/* a field that is "-" or empty means none */
int gw_none(const char *s);
/* UTF-8 s copied into d (n bytes, always ended), cut at a character boundary */
void gw_copy(char *d, int n, const char *s);
/* decimal digits to a long (0 when there are none, a non-digit ends it, never overflows past 2^31-1) */
long gw_num(const char *s);
/* "WxH" into *w and *h; 0 when it is not that */
int gw_wxh(const char *s, int *w, int *h);
/* bytes as lower case hex (2n+1 bytes in out) */
void gw_hex(const unsigned char *b, int n, char *out);
/* what a user typed as the pairing secret (any case, spaces and dashes between, O read as 0, I and L as 1) into out:
   16 characters of Crockford base32 and a NUL; 1 when it is one, else 0 and out is empty */
int gw_secret(const char *typed, char out[17]);
/* "name:port" or "name" into host (hn bytes) and *port (dflt when none) */
void gw_addr(const char *s, char *host, int hn, int *port, int dflt);

/* ---- gw_sha.c: SHA-256 and HMAC-SHA-256 (the Gateway's proofs; no TLS.OVL, so an ST can do it too) ---- */

typedef struct {
	uint32_t h[8];
	unsigned char buf[64];
	uint32_t lo, hi;	/* bytes so far, 64 bits as two */
	int n;
} GW_SHA;
void gw_sha_begin(GW_SHA *s);
void gw_sha_update(GW_SHA *s, const void *d, size_t n);
void gw_sha_end(GW_SHA *s, unsigned char out[32]);
void gw_hmac(const void *key, size_t klen, const void *msg, size_t mlen, unsigned char out[32]);
/* the protocol's proof (GATEWAY-PROTOCOL 3.2): HMAC-SHA-256(secret, kind ":" net ":" a ":" b) as 64 lower case hex
   characters and a NUL; kind "gw1" or "at1", net HELLO's network name as sent ("signal"), a and b the two nonces */
void gw_proof(const char *secret, const char *kind, const char *net, const char *a, const char *b, char out[65]);

#endif
