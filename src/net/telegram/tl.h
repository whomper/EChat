/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * tl.h - Telegram's TL serialisation for EChat: reading what Telegram sends
 * through the generated tables (tl_gen.c, tools/tlgen.py), writing calls.
 *
 * Everything read is network data: every length, count and flag is checked
 * against what came (G 7.1) and an object that doesn't fit its type is an
 * error, never a crash. Little-endian, 4-byte aligned, as TL is.
 */
#ifndef TL_H
#define TL_H

#include <stddef.h>
#include <stdint.h>
#include "tl_gen.h"

/* ---------------- reading ---------------- */

typedef struct {
	const uint8_t *p, *end;
	int err;			/* set once anything didn't fit; then every read gives 0 */
} TLR;

void tlr_init(TLR *r, const void *data, size_t n);
uint32_t tlr_int(TLR *r);
uint64_t tlr_long(TLR *r);
void tlr_raw(TLR *r, void *out, size_t n);	/* int128, int256 */
/* a string or bytes: where it is and its length (not copied, not 0-ended) */
const uint8_t *tlr_bytes(TLR *r, uint32_t *len);
/* copied, 0-ended, cut to max - 1 */
void tlr_string(TLR *r, char *out, size_t max);

/* skip one object of a type (TLT_...), checking it whole; 0 on success */
int tl_skip_type(TLR *r, int type);
/* the same for a bare constructor (TLC_...) whose id isn't there */
int tl_skip_bare(TLR *r, int ctor);
/* the TLC_ index of a constructor id, or -1 */
int tl_ctor_index(uint32_t id);

/* reading the fields of one object in order: tl_open reads its id (which must
   be one of type's constructors; type -1: any kept one), and tl_field moves
   the reader to field k (a TLF_ index), skipping those before it and giving 0
   when a flag says the field isn't there. Fields are taken in increasing k. */
typedef struct {
	TLR *r;
	int ctor;			/* TLC_ index */
	int next;			/* the next field the reader is at */
	uint32_t flags[4];		/* the flag fields read so far, by their field index */
	int flagfi[4];
} TLOBJ;

int tl_open(TLOBJ *o, TLR *r, int type);
int tl_field(TLOBJ *o, int k);
/* skip whatever fields are left; 0 on success */
int tl_close(TLOBJ *o);
/* the field tl_field moved to was read by the caller (tlr_int, tlr_string, a
   nested tl_open...): the next tl_field or tl_close goes on from after it */
void tl_took(TLOBJ *o);

/* ---------------- writing ---------------- */

typedef struct {
	uint8_t *p, *start, *end;
	int err;			/* the buffer was too small */
} TLW;

void tlw_init(TLW *w, void *buf, size_t n);
void tlw_int(TLW *w, uint32_t v);
void tlw_long(TLW *w, uint64_t v);
void tlw_raw(TLW *w, const void *d, size_t n);
void tlw_bytes(TLW *w, const void *d, size_t n);	/* TL's string/bytes, padded */
uint8_t *tlw_bytes_room(TLW *w, size_t n);	/* the same, its n bytes left to the caller to fill
						   (a file's part read into place); 0 if it doesn't fit */
void tlw_string(TLW *w, const char *s);
size_t tlw_len(const TLW *w);

#endif
