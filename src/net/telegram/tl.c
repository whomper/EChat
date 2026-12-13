/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/* tl.c - TL reading and writing for EChat (tl.h) */
#include <string.h>
#include "tl.h"

enum { K_INT = 1, K_LONG, K_DOUBLE, K_I128, K_I256, K_STRING, K_TRUE, K_BOOL, K_FLAGS,
       K_OBJ, K_BARE, K_QUERY };

#define TL_VECTOR 0x1cb5c415UL
#define TL_BOOLTRUE 0x997275b5UL
#define TL_BOOLFALSE 0xbc799737UL
#define TL_MAXDEPTH 24			/* objects inside objects: Telegram's go about 10 deep */
#define TL_MAXVEC 1000000UL		/* no vector has more items than its bytes allow anyway */

/* ---------------- reading ---------------- */

void tlr_init(TLR *r, const void *data, size_t n)
{
	r->p = data;
	r->end = r->p + n;
	r->err = 0;
}

static int have(TLR *r, size_t n)
{
	if (r->err || (size_t)(r->end - r->p) < n) {
		r->err = 1;
		return 0;
	}
	return 1;
}

uint32_t tlr_int(TLR *r)
{
	uint32_t v;
	if (!have(r, 4))
		return 0;
	v = r->p[0] | (uint32_t)r->p[1] << 8 | (uint32_t)r->p[2] << 16 | (uint32_t)r->p[3] << 24;
	r->p += 4;
	return v;
}

uint64_t tlr_long(TLR *r)
{
	uint64_t lo = tlr_int(r);
	return lo | (uint64_t)tlr_int(r) << 32;
}

void tlr_raw(TLR *r, void *out, size_t n)
{
	if (!have(r, n)) {
		memset(out, 0, n);
		return;
	}
	memcpy(out, r->p, n);
	r->p += n;
}

const uint8_t *tlr_bytes(TLR *r, uint32_t *len)
{
	uint32_t n, head;
	const uint8_t *d;
	*len = 0;
	if (!have(r, 1))
		return 0;
	n = r->p[0];
	head = 1;
	if (n == 254) {
		if (!have(r, 4))
			return 0;
		n = r->p[1] | (uint32_t)r->p[2] << 8 | (uint32_t)r->p[3] << 16;
		head = 4;
	} else if (n == 255) {
		r->err = 1;		/* not a length TL uses */
		return 0;
	}
	/* head + n, padded to 4 */
	if (!have(r, ((head + n + 3) & ~3UL)))
		return 0;
	d = r->p + head;
	r->p += (head + n + 3) & ~3UL;
	*len = n;
	return d;
}

void tlr_string(TLR *r, char *out, size_t max)
{
	uint32_t n;
	const uint8_t *d = tlr_bytes(r, &n);
	if (!max)
		return;
	if (n > max - 1)
		n = (uint32_t)(max - 1);
	if (d)
		memcpy(out, d, n);
	else
		n = 0;
	out[n] = 0;
}

int tl_ctor_index(uint32_t id)
{
	int lo = 0, hi = TL_NCTORS + TL_NCALLS - 1;
	while (lo <= hi) {
		int mid = (lo + hi) / 2;
		uint32_t m = tl_ctors[tl_by_id[mid]].id;
		if (m == id)
			return tl_by_id[mid];
		if (m < id)
			lo = mid + 1;
		else
			hi = mid - 1;
	}
	return -1;
}

static int skip_ctor(TLR *r, int c, int depth);
static int skip_type(TLR *r, int type, int depth);

/* one value of a field's kind (not a vector) */
static int skip_one(TLR *r, const TLFIELD *f, int depth)
{
	uint32_t n, id;
	switch (f->kind) {
	case K_INT:
	case K_FLAGS:
		return have(r, 4) ? (r->p += 4, 0) : -1;
	case K_LONG:
	case K_DOUBLE:
		return have(r, 8) ? (r->p += 8, 0) : -1;
	case K_I128:
		return have(r, 16) ? (r->p += 16, 0) : -1;
	case K_I256:
		return have(r, 32) ? (r->p += 32, 0) : -1;
	case K_STRING:
		tlr_bytes(r, &n);
		return r->err ? -1 : 0;
	case K_TRUE:
		return 0;
	case K_BOOL:
		id = tlr_int(r);
		return (!r->err && (id == TL_BOOLTRUE || id == TL_BOOLFALSE)) ? 0 : -1;
	case K_OBJ:
		return skip_type(r, f->ref, depth + 1);
	case K_BARE:
		return skip_ctor(r, f->ref, depth + 1);
	default:		/* a query: only in what we write */
		r->err = 1;
		return -1;
	}
}

static int skip_ctor(TLR *r, int c, int depth)
{
	const TLCTOR *ct = &tl_ctors[c];
	const TLFIELD *f;
	/* the flags fields read so far: their field index and value (no
	   constructor has more than a few) */
	uint32_t fval[8];
	uint8_t fidx[8];
	int i, nfl = 0;
	if (depth > TL_MAXDEPTH) {
		r->err = 1;
		return -1;
	}
	if (ct->n > 64) {		/* no constructor has that many: the tables are wrong */
		r->err = 1;
		return -1;
	}
	f = &tl_fields[ct->first];
	for (i = 0; i < ct->n; i++, f++) {
		if (f->flag != 0xff) {
			uint32_t fl = 0;
			int j;
			for (j = 0; j < nfl; j++)
				if (fidx[j] == f->flag) {
					fl = fval[j];
					break;
				}
			if (!(fl >> f->bit & 1))
				continue;
		}
		switch (f->vec ? 0 : f->kind) {	/* the common kinds without a call */
		case K_FLAGS: {
			uint32_t v = tlr_int(r);
			if (r->err)
				return -1;
			if (nfl < 8) {
				fidx[nfl] = (uint8_t)i;
				fval[nfl++] = v;
			}
			continue;
		}
		case K_INT:
			if (!have(r, 4))
				return -1;
			r->p += 4;
			continue;
		case K_LONG:
		case K_DOUBLE:
			if (!have(r, 8))
				return -1;
			r->p += 8;
			continue;
		case K_TRUE:
			continue;
		case 0:
			break;
		default:
			if (skip_one(r, f, depth + 1))
				return -1;
			continue;
		}
		{
			uint32_t n, j;
			if (f->vec == 1 && tlr_int(r) != TL_VECTOR) {
				r->err = 1;
				return -1;
			}
			n = tlr_int(r);
			if (r->err || n > TL_MAXVEC || n > (uint32_t)(r->end - r->p)) {
				/* every item takes 4 bytes or more, except true, which no vector holds */
				r->err = 1;
				return -1;
			}
			if (f->kind == K_INT || f->kind == K_LONG || f->kind == K_DOUBLE) {
				uint32_t sz = f->kind == K_INT ? 4 : 8;
				if (n > (uint32_t)(r->end - r->p) / sz) {
					r->err = 1;
					return -1;
				}
				r->p += n * sz;
				continue;
			}
			for (j = 0; j < n; j++)
				if (skip_one(r, f, depth + 1))
					return -1;
		}
	}
	return r->err ? -1 : 0;
}

static int skip_type(TLR *r, int type, int depth)
{
	uint32_t id = tlr_int(r);
	int c;
	if (r->err || depth > TL_MAXDEPTH) {
		r->err = 1;
		return -1;
	}
	c = tl_ctor_index(id);
	if (c < 0 || c >= TL_NCTORS || (type >= 0 && tl_ctors[c].type != type)) {
		r->err = 1;
		return -1;
	}
	return skip_ctor(r, c, depth);
}

int tl_skip_type(TLR *r, int type)
{
	return skip_type(r, type, 0);
}

int tl_skip_bare(TLR *r, int ctor)
{
	return skip_ctor(r, ctor, 0);
}

/* ---------------- one object's fields ---------------- */

int tl_open(TLOBJ *o, TLR *r, int type)
{
	uint32_t id = tlr_int(r);
	memset(o, 0, sizeof *o);
	o->r = r;
	o->ctor = -1;
	if (r->err)
		return -1;
	o->ctor = tl_ctor_index(id);
	if (o->ctor < 0 || (type >= 0 && tl_ctors[o->ctor].type != type)) {
		r->err = 1;
		o->ctor = -1;
		return -1;
	}
	return 0;
}

static int present(const TLOBJ *o, const TLFIELD *f)
{
	int i;
	if (f->flag == 0xff)
		return 1;
	for (i = 0; i < 4 && o->flagfi[i]; i++)
		if (o->flagfi[i] == f->flag + 1)
			return o->flags[i] >> f->bit & 1;
	return 0;
}

/* step over the fields from o->next up to k (not k itself), the common
   kinds without a call: a user or a message has some forty fields, most
   of them flags' trues, ints and longs */
static int step_to(TLOBJ *o, int k)
{
	const TLFIELD *f = &tl_fields[tl_ctors[o->ctor].first + o->next];
	TLR *r = o->r;
	for (; o->next < k; o->next++, f++) {
		if (!present(o, f))
			continue;
		switch (f->vec ? 0 : f->kind) {
		case K_TRUE:
			continue;
		case K_INT:
			if (!have(r, 4))
				return -1;
			r->p += 4;
			continue;
		case K_LONG:
		case K_DOUBLE:
			if (!have(r, 8))
				return -1;
			r->p += 8;
			continue;
		case K_FLAGS: {
			int i;
			uint32_t v = tlr_int(r);
			if (r->err)
				return -1;
			for (i = 0; i < 4; i++)
				if (!o->flagfi[i]) {
					o->flagfi[i] = o->next + 1;
					o->flags[i] = v;
					break;
				}
			continue;
		}
		case 0: {
			uint32_t n, j;
			if (f->vec == 1 && tlr_int(r) != TL_VECTOR)
				r->err = 1;
			n = tlr_int(r);
			if (r->err || n > TL_MAXVEC || n > (uint32_t)(r->end - r->p))
				r->err = 1;
			for (j = 0; !r->err && j < n; j++)
				skip_one(r, f, 1);
			break;
		}
		default:
			skip_one(r, f, 1);
			break;
		}
		if (r->err)
			return -1;
	}
	return r->err ? -1 : 0;
}

int tl_field(TLOBJ *o, int k)
{
	const TLCTOR *ct;
	if (o->ctor < 0 || o->r->err)
		return 0;
	ct = &tl_ctors[o->ctor];
	if (k >= ct->n || k < o->next)
		return 0;
	if (o->next < k && step_to(o, k))
		return 0;
	return present(o, &tl_fields[ct->first + k]);
}

int tl_close(TLOBJ *o)
{
	if (o->ctor < 0)
		return -1;
	if (o->next < tl_ctors[o->ctor].n && step_to(o, tl_ctors[o->ctor].n))
		return -1;
	return o->r->err ? -1 : 0;
}

/* ---------------- writing ---------------- */

void tlw_init(TLW *w, void *buf, size_t n)
{
	w->p = w->start = buf;
	w->end = w->p + n;
	w->err = 0;
}

static int room(TLW *w, size_t n)
{
	if (w->err || (size_t)(w->end - w->p) < n) {
		w->err = 1;
		return 0;
	}
	return 1;
}

void tlw_int(TLW *w, uint32_t v)
{
	if (!room(w, 4))
		return;
	w->p[0] = (uint8_t)v;
	w->p[1] = (uint8_t)(v >> 8);
	w->p[2] = (uint8_t)(v >> 16);
	w->p[3] = (uint8_t)(v >> 24);
	w->p += 4;
}

void tlw_long(TLW *w, uint64_t v)
{
	tlw_int(w, (uint32_t)v);
	tlw_int(w, (uint32_t)(v >> 32));
}

void tlw_raw(TLW *w, const void *d, size_t n)
{
	if (!room(w, n))
		return;
	memcpy(w->p, d, n);
	w->p += n;
}

uint8_t *tlw_bytes_room(TLW *w, size_t n)
{
	size_t head = n < 254 ? 1 : 4, all = (head + n + 3) & ~(size_t)3;
	uint8_t *d;
	if (n > 0xffffff || !room(w, all))
		return 0;
	if (head == 1)
		w->p[0] = (uint8_t)n;
	else {
		w->p[0] = 254;
		w->p[1] = (uint8_t)n;
		w->p[2] = (uint8_t)(n >> 8);
		w->p[3] = (uint8_t)(n >> 16);
	}
	d = w->p + head;
	memset(d + n, 0, all - head - n);
	w->p += all;
	return d;
}

void tlw_bytes(TLW *w, const void *d, size_t n)
{
	uint8_t *p = tlw_bytes_room(w, n);
	if (p && n)
		memcpy(p, d, n);
}

void tlw_string(TLW *w, const char *s)
{
	tlw_bytes(w, s, strlen(s));
}

size_t tlw_len(const TLW *w)
{
	return (size_t)(w->p - w->start);
}

void tl_took(TLOBJ *o)
{
	if (o->ctor >= 0)
		o->next++;
}
