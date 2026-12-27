/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * icons.c - small pictures for chats and servers: the RAM table, the lazy queue, the throttle and the disk cache
 * (docs/DESIGN-ICONS.md). Pure logic over plat.h's files and the callbacks of ICON_CFG; no GEM here.
 *
 * Nothing in here logs: the window logs counts from icons_stats. No message, name, id, version, url or path ever
 * leaves this file (the disk files are named by a hash of the key).
 */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdint.h>
#include "plat.h"
#include "icons.h"

#define ID_MAX 48		/* net.h's ECN_ID */
#define QUIET_MS 1500		/* after a key or a press */
#define SETTLE_MS 400		/* after the first want of a burst: the list is drawn first */
#define VIEW_MS 400		/* after a view change, the wants the redraw didn't ask again are dropped (the user scrolled away) */
#define STALE_MS 60000UL	/* and a want nobody has asked again for this long, whatever (a view change missed) */
#define NONE_MS 600000UL	/* a picture that wasn't there is asked for again after ten minutes */
#define FLIGHT_MS 40000UL	/* a request that never answered */
#define PER_HOUR 60		/* requests to one service in an hour */
#define SVCS 6
#define MAX_SRC 24576L		/* the most of a picture's bytes kept or shown */
#define DISK_FILES 400
#define DISK_BYTES 2000000L
#define MAX_AGE 60		/* days */
#define TOUCH_DAYS 7		/* a file used after this many days is written again (its date is its last use) */
#define HDR 16

enum { S_EMPTY, S_WANT, S_ASKED, S_DECODE, S_READY, S_NONE };

typedef struct {
	uint32_t key, key2;	/* the hashes of (svc, what, id) */
	uint32_t want_ver, have_ver;
	unsigned long used, wanted_ms, none_until, asked_ms;
	void *form;			/* the screen's form; NULL while there is none */
	unsigned char *src;		/* bytes waiting to be decoded */
	long srclen;
	short prio;
	unsigned char svc, what, size, state;
	unsigned char disk_tried, from_disk, from_net, working, gen;
	char id[ID_MAX];
} ICON;

typedef struct {
	uint32_t key;
	unsigned short date, size;
} DFILE;

static ICON_CFG cfg;
static ICON *tab;
static int ntab, enabled, started;
static unsigned long clk, last_act, first_want, view_ms;
static unsigned char view_gen;
static unsigned long svc_until[SVCS], svc_last[SVCS], hour_start[SVCS];
static short hour_n[SVCS];
static long n_asked, n_disk, n_got, n_failed;
static int dir_made;
/* the disk cache's table, built in idle turns */
static DFILE *dtab;
static int dcount, dscan;		/* files known, scan stage: 0 not begun, 1 names listed, 2 done */
static int dnext;
static long dbytes;

unsigned long icons_hash(const char *s)
{
	uint32_t h = 2166136261UL;
	for (; *s; s++)
		h = (h ^ (unsigned char)*s) * 16777619UL;
	return h ? h : 1;
}

static uint32_t hash_key(int svc, int what, const char *id, uint32_t basis)
{
	uint32_t h = basis;
	h = (h ^ (uint32_t)(svc + 1)) * 16777619UL;
	h = (h ^ (uint32_t)what) * 16777619UL;
	for (; *id; id++)
		h = (h ^ (unsigned char)*id) * 16777619UL;
	return h;
}

static void cpy(char *d, const char *s, int n)
{
	int i;
	for (i = 0; i < n - 1 && s[i]; i++)
		d[i] = s[i];
	d[i] = 0;
}

/* today as a day count (months of 31 days: only the order and rough ages matter) */
static unsigned short today(void)
{
	PFTIME t;
	pf_now(&t);
	return (unsigned short)((t.year - 1980) * 372 + (t.mon > 0 ? t.mon - 1 : 0) * 31 + (t.day > 0 ? t.day - 1 : 0));
}

static unsigned short dos_day(unsigned long info)
{
	unsigned short d = (unsigned short)(info >> 16);
	return (unsigned short)(((d >> 9) & 127) * 372 + (((d >> 5) & 15) ? ((d >> 5) & 15) - 1 : 0) * 31 + ((d & 31) ? (d & 31) - 1 : 0));
}

/* ---------------- the disk cache ---------------- */

static void path_of(char *out, int n, uint32_t key, const char *ext)
{
	snprintf(out, (size_t)n, "%s%c%08lX.%s", cfg.dir, PF_SEP, (unsigned long)key, ext);
}

static int disk_on(void)
{
	return cfg.dir && cfg.dir[0];
}

static void be32(unsigned char *p, uint32_t v)
{
	p[0] = (unsigned char)(v >> 24);
	p[1] = (unsigned char)(v >> 16);
	p[2] = (unsigned char)(v >> 8);
	p[3] = (unsigned char)v;
}

static uint32_t rd32(const unsigned char *p)
{
	return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void dtab_note(uint32_t key, unsigned short date, long size)
{
	int i;
	if (!dtab)
		return;
	for (i = 0; i < dcount; i++)
		if (dtab[i].key == key) {
			dbytes += size - dtab[i].size;
			dtab[i].date = date;
			dtab[i].size = (unsigned short)size;
			return;
		}
	if (dcount < DISK_FILES + 16) {
		dtab[dcount].key = key;
		dtab[dcount].date = date;
		dtab[dcount].size = (unsigned short)size;
		dcount++;
		dbytes += size;
	}
}

static void dtab_drop(int i)
{
	char p[260];
	path_of(p, sizeof p, dtab[i].key, "ICN");
	pf_remove(p);
	dbytes -= dtab[i].size;
	dtab[i] = dtab[--dcount];
}

/* the oldest files out while the table is over its caps or a file is too old */
static void disk_trim(int old_too)
{
	unsigned short t = today();
	for (;;) {
		int i, o = -1;
		for (i = 0; i < dcount; i++)
			if (o < 0 || dtab[i].date < dtab[o].date)
				o = i;
		if (o < 0)
			return;
		if (dcount > DISK_FILES || dbytes > DISK_BYTES || (old_too && t - dtab[o].date > MAX_AGE))
			dtab_drop(o);
		else
			return;
	}
}

static int name_cb(const char *name, long size, void *ud)
{
	int n = (int)strlen(name);
	(void)size; (void)ud;
	if (n == 12 && name[8] == '.' && (name[9] == 'T' || name[9] == 't')) {
		char p[260];
		snprintf(p, sizeof p, "%s%c%s", cfg.dir, PF_SEP, name);
		pf_remove(p);		/* a half-written file from a crash */
		return 0;
	}
	if (n == 12 && name[8] == '.' && dcount < DISK_FILES + 16) {
		uint32_t k = 0;
		int i;
		for (i = 0; i < 8; i++) {
			char c = name[i];
			int v = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
			if (v < 0)
				return 0;
			k = k << 4 | (uint32_t)v;
		}
		dtab[dcount].key = k;
		dtab[dcount].date = 0;
		dtab[dcount].size = 0;
		dcount++;
	}
	return 0;
}

/* a step of the scan of the folder: its names at once (cheap), then the dates of 20 files a turn; 1 when it worked */
static int disk_scan_step(void)
{
	int i, n = 0;
	if (!disk_on() || dscan >= 2)
		return 0;
	if (!dtab) {
		dtab = calloc(DISK_FILES + 16, sizeof(DFILE));
		if (!dtab) {
			dscan = 2;
			return 0;
		}
	}
	if (dscan == 0) {
		dcount = 0;
		dbytes = 0;
		pf_list(cfg.dir, name_cb, 0);
		dscan = 1;
		dnext = 0;
		return 1;
	}
	for (i = dnext; i < dcount && n < 20; i++, n++) {
		char p[260];
		long sz = 0;
		unsigned long info;
		path_of(p, sizeof p, dtab[i].key, "ICN");
		info = pf_info(p, &sz);
		if (!info || sz < HDR) {
			pf_remove(p);
			dtab[i--] = dtab[--dcount];
			continue;
		}
		dtab[i].date = dos_day(info);
		dtab[i].size = (unsigned short)(sz > 65535L ? 65535L : sz);
		dbytes += dtab[i].size;
		dnext = i + 1;
	}
	dnext = i;
	if (dnext >= dcount) {
		dscan = 2;
		disk_trim(1);
	}
	return 1;
}

/* the file's picture for e: its bytes in e->src, or 0 (no file, another version, damaged) */
static int disk_read(ICON *e)
{
	char p[260];
	long n = 0;
	unsigned char *b;
	uint32_t v;
	long len;
	path_of(p, sizeof p, e->key, "ICN");
	b = (unsigned char *)pf_load(p, &n);
	if (!b)
		return 0;
	if (n < HDR + 1 || memcmp(b, "EIC1", 4) || rd32(b + 4) != e->key2 || n - HDR != (long)((unsigned long)b[14] << 8 | b[15]) ||
	    n - HDR > MAX_SRC) {
		free(b);
		pf_remove(p);
		return 0;
	}
	v = rd32(b + 8);
	if (v != e->want_ver) {		/* the service's picture has changed since: fetched again */
		free(b);
		return 0;
	}
	len = n - HDR;
	e->src = (unsigned char *)malloc((size_t)len);
	if (!e->src) {
		free(b);
		return 0;
	}
	memcpy(e->src, b + HDR, (size_t)len);
	e->srclen = len;
	e->have_ver = v;
	e->from_disk = 1;
	/* a file not used for a week is written again: its date is its last use */
	if ((unsigned short)(today() - (unsigned short)((unsigned short)b[12] << 8 | b[13])) > TOUCH_DAYS) {
		unsigned short t = today();
		char tmp[260];
		b[12] = (unsigned char)(t >> 8);
		b[13] = (unsigned char)t;
		path_of(tmp, sizeof tmp, e->key, "TMP");
		if (pf_save(tmp, b, n) == 0) {
			pf_remove(p);
			pf_rename(tmp, p);
			dtab_note(e->key, t, n);
		}
	}
	free(b);
	return 1;
}

static void disk_write(ICON *e)
{
	unsigned char *b;
	char p[260], tmp[260];
	long n = HDR + e->srclen;
	unsigned short t = today();
	if (!disk_on() || !cfg.disk_ok || !cfg.disk_ok(e->svc) || e->srclen <= 0 || e->srclen > MAX_SRC)
		return;
	b = (unsigned char *)malloc((size_t)n);
	if (!b)
		return;
	memcpy(b, "EIC1", 4);
	be32(b + 4, e->key2);
	be32(b + 8, e->have_ver);
	b[12] = (unsigned char)(t >> 8);
	b[13] = (unsigned char)t;
	b[14] = (unsigned char)(e->srclen >> 8);
	b[15] = (unsigned char)e->srclen;
	memcpy(b + HDR, e->src, (size_t)e->srclen);
	if (!dir_made) {
		pf_mkdir(cfg.dir);
		dir_made = 1;
	}
	path_of(p, sizeof p, e->key, "ICN");
	path_of(tmp, sizeof tmp, e->key, "TMP");
	if (pf_save(tmp, b, n) == 0) {
		pf_remove(p);
		if (pf_rename(tmp, p) == 0) {
			dtab_note(e->key, t, n);
			if (dscan >= 2)
				disk_trim(0);
		} else
			pf_remove(tmp);
	}
	free(b);
}

/* ---------------- the table ---------------- */

static void ent_free(ICON *e)
{
	free(e->form);
	free(e->src);
	memset(e, 0, sizeof *e);
}

static ICON *ent_find(int svc, int what, const char *id, int size)
{
	int i;
	uint32_t k = hash_key(svc, what, id, 2166136261UL);
	for (i = 0; i < ntab; i++)
		if (tab[i].state != S_EMPTY && tab[i].key == k && tab[i].size == size && tab[i].svc == svc && tab[i].what == what &&
		    !strcmp(tab[i].id, id))
			return &tab[i];
	return 0;
}

/* a place: an empty one, else the used-longest-ago picture that is at rest; 0 when all are at work */
static ICON *ent_new(void)
{
	int i, v = -1;
	for (i = 0; i < ntab; i++)
		if (tab[i].state == S_EMPTY)
			return &tab[i];
	for (i = 0; i < ntab; i++)
		if ((tab[i].state == S_READY || tab[i].state == S_NONE) && (v < 0 || tab[i].used < tab[v].used))
			v = i;
	if (v < 0)
		return 0;
	ent_free(&tab[v]);
	return &tab[v];
}

void icons_init(const ICON_CFG *c, int ram_max, int on)
{
	icons_exit();
	cfg = *c;
	if (ram_max < 8)
		ram_max = 8;
	if (ram_max > 64)
		ram_max = 64;
	ntab = ram_max;
	started = 1;
	icons_enable(on);
}

void icons_enable(int on)
{
	int i;
	if (!started)
		return;
	if (!on && tab) {
		if (cfg.abort)
			cfg.abort();
		for (i = 0; i < ntab; i++)
			ent_free(&tab[i]);
		free(tab);
		tab = 0;
	}
	enabled = on != 0;
	if (on && !tab) {
		tab = (ICON *)calloc((size_t)ntab, sizeof(ICON));
		if (!tab)
			enabled = 0;
	}
}

int icons_on(void)
{
	return enabled && tab;
}

void icons_exit(void)
{
	int i;
	if (tab) {
		if (cfg.abort)
			cfg.abort();
		for (i = 0; i < ntab; i++)
			ent_free(&tab[i]);
		free(tab);
	}
	free(dtab);
	tab = 0;
	dtab = 0;
	enabled = started = 0;
	dcount = dscan = dnext = 0;
	dbytes = 0;
	dir_made = 0;
	n_asked = n_disk = n_got = n_failed = 0;
	first_want = last_act = 0;
	memset(svc_until, 0, sizeof svc_until);
	memset(svc_last, 0, sizeof svc_last);
	memset(hour_start, 0, sizeof hour_start);
	memset(hour_n, 0, sizeof hour_n);
}

const void *icons_get(int svc, int what, const char *id, unsigned long ver, int size, int prio)
{
	ICON *e;
	unsigned long now;
	if (!icons_on() || !ver || !id[0] || svc < 0 || svc >= SVCS)
		return 0;
	now = cfg.ms();
	e = ent_find(svc, what, id, size);
	if (!e) {
		e = ent_new();
		if (!e)
			return 0;
		memset(e, 0, sizeof *e);
		e->svc = (unsigned char)svc;
		e->what = (unsigned char)what;
		e->size = (unsigned char)size;
		cpy(e->id, id, ID_MAX);
		e->key = hash_key(svc, what, id, 2166136261UL);
		e->key2 = hash_key(svc, what, id, 0x811c9dc5UL ^ 0x5bd1e995UL);
		e->state = S_WANT;
		e->have_ver = 0;
	}
	e->used = ++clk;
	e->gen = view_gen;
	e->want_ver = (uint32_t)ver;
	e->prio = (short)prio;
	if (e->state == S_NONE && e->have_ver == (uint32_t)ver && now < e->none_until)
		return 0;
	if (e->state == S_READY && e->have_ver == (uint32_t)ver)
		return e->form;
	if (e->state == S_READY || e->state == S_NONE) {
		e->state = S_WANT;		/* another version (or the pause is over): wanted again, the old form shown meanwhile */
		e->disk_tried = 0;
	}
	if (e->state == S_WANT) {
		e->wanted_ms = now;
		if (!first_want || now - first_want > 10000UL)
			first_want = now;
	}
	return e->form;
}

void icons_view(void)
{
	view_gen++;
	view_ms = icons_on() ? cfg.ms() : 0;
}

void icons_activity(void)
{
	last_act = cfg.ms();
	if (!last_act)
		last_act = 1;
}

void icons_wait(int svc, long seconds)
{
	if (svc >= 0 && svc < SVCS && seconds > 0)
		svc_until[svc] = cfg.ms() + (unsigned long)seconds * 1000UL;
}

void icons_got(int svc, int what, const char *id, const char *ver, const unsigned char *d, long n)
{
	int i;
	ICON *e = 0;
	if (!icons_on())
		return;
	for (i = 0; i < ntab; i++)
		if (tab[i].state == S_ASKED && tab[i].svc == svc && tab[i].what == what && !strcmp(tab[i].id, id)) {
			e = &tab[i];
			break;
		}
	if (!e)
		return;			/* (not wanted any more: dropped) */
	svc_last[svc] = cfg.ms();
	if (!d || n <= 0 || n > MAX_SRC) {
		e->state = S_NONE;
		e->have_ver = e->want_ver;
		e->none_until = cfg.ms() + NONE_MS;
		n_failed++;
		return;
	}
	e->src = (unsigned char *)malloc((size_t)n);
	if (!e->src) {
		e->state = S_NONE;
		e->have_ver = e->want_ver;
		e->none_until = cfg.ms() + NONE_MS;
		n_failed++;
		return;
	}
	memcpy(e->src, d, (size_t)n);
	e->srclen = n;
	e->have_ver = ver && ver[0] ? (uint32_t)icons_hash(ver) : e->want_ver;
	e->from_net = 1;
	e->state = S_DECODE;
	n_got++;
}

static void fail(ICON *e)
{
	if (e->from_disk) {
		char p[260];
		path_of(p, sizeof p, e->key, "ICN");
		pf_remove(p);
	}
	free(e->src);
	e->src = 0;
	e->state = S_NONE;
	e->have_ver = e->want_ver;
	e->none_until = cfg.ms() + NONE_MS;
	n_failed++;
}

/* the bytes made into the screen's form (a job a few milliseconds a turn: make says 2 until it is done), and kept on
   disk when they came from the network */
static void do_decode(ICON *e)
{
	void *form = 0;
	int r = cfg.make(e->src, e->srclen, e->size, e->what == ICON_CHAT && e->size == ICON_ROW, &form);
	if (r == 2) {
		e->working = 1;
		return;
	}
	e->working = 0;
	if (r != 1 || !form) {
		fail(e);
		return;
	}
	if (e->from_net)
		disk_write(e);
	free(e->src);
	e->src = 0;
	free(e->form);
	e->form = form;
	e->state = e->want_ver == e->have_ver ? S_READY : S_WANT;
	if (e->state == S_WANT) {
		e->disk_tried = 0;
		e->wanted_ms = cfg.ms();
	}
	e->from_net = e->from_disk = 0;
	if (cfg.redraw)
		cfg.redraw(e->svc, e->what, e->id, e->size);
}

int icons_turn(void)
{
	int i, best = -1, dec = -1;
	ICON *e;
	long gap;
	unsigned long now;
	if (!icons_on())
		return 0;
	now = cfg.ms();
	/* the wants nobody asked again lately are dropped; a request that never answered ends */
	for (i = 0; i < ntab; i++) {
		e = &tab[i];
		if (e->state == S_WANT && ((e->gen != view_gen && now - view_ms > VIEW_MS) || now - e->wanted_ms > STALE_MS)) {
			if (e->form)
				e->state = S_READY;
			else
				ent_free(e);
		} else if (e->state == S_ASKED && now - e->asked_ms > FLIGHT_MS) {
			e->state = S_NONE;
			e->have_ver = e->want_ver;
			e->none_until = now + NONE_MS;
			n_failed++;
		}
	}
	if (last_act && now - last_act < QUIET_MS)
		return 0;
	/* what there is to do: a picture's bytes to decode first (one a turn), else the best wanted */
	for (i = 0; i < ntab; i++)
		if (tab[i].state == S_DECODE && (dec < 0 || tab[i].working || (!tab[dec].working && tab[i].prio < tab[dec].prio)))
			dec = i;
	for (i = 0; i < ntab; i++)
		if (tab[i].state == S_WANT && (best < 0 || tab[i].prio < tab[best].prio ||
		    (tab[i].prio == tab[best].prio && tab[i].wanted_ms < tab[best].wanted_ms)))
			best = i;
	/* nothing: no call into the window at all (a turn with no pictures costs a loop of the table) */
	if (dec < 0 && best < 0 && (!disk_on() || dscan >= 2))
		return 0;
	if (cfg.can_work && !cfg.can_work())
		return 0;
	if (dec >= 0) {
		do_decode(&tab[dec]);
		return 1;
	}
	if (best < 0)
		return disk_scan_step();	/* nothing wanted: the folder's table is built in the quiet */
	if (first_want && now - first_want < SETTLE_MS)
		return 0;
	e = &tab[best];
	if (!e->disk_tried) {
		e->disk_tried = 1;
		if (disk_on() && cfg.disk_ok && cfg.disk_ok(e->svc) && disk_read(e)) {
			e->state = S_DECODE;
			n_disk++;
		}
		return 1;
	}
	/* the network: one request in flight, spaced, within the hour's count */
	for (i = 0; i < ntab; i++)
		if (tab[i].state == S_ASKED)
			return 0;
	if (e->svc >= SVCS || !cfg.svc_ok(e->svc) || now < svc_until[e->svc])
		return 0;
	gap = cfg.gap ? cfg.gap(e->svc) : 0;
	if (gap <= 0)
		gap = 600;
	if (svc_last[e->svc] && now - svc_last[e->svc] < (unsigned long)gap)
		return 0;
	if (!hour_start[e->svc] || now - hour_start[e->svc] > 3600000UL) {
		hour_start[e->svc] = now;
		hour_n[e->svc] = 0;
	}
	if (hour_n[e->svc] >= PER_HOUR)
		return 0;
	switch (cfg.ask(e->svc, e->what, e->id)) {
	case ICON_ASKED:
		e->state = S_ASKED;
		e->asked_ms = now;
		svc_last[e->svc] = now;
		hour_n[e->svc]++;
		n_asked++;
		return 1;
	case ICON_NOPE:
		e->state = S_NONE;
		e->have_ver = e->want_ver;
		e->none_until = now + NONE_MS;
		return 1;
	default:
		svc_last[e->svc] = now;		/* busy: after a gap */
		return 0;
	}
}

void icons_drop(int svc)
{
	int i;
	if (cfg.abort)
		cfg.abort();
	for (i = 0; tab && i < ntab; i++)
		if (tab[i].state != S_EMPTY && tab[i].svc == svc)
			ent_free(&tab[i]);
}

static int clear_cb(const char *name, long size, void *ud)
{
	int n = (int)strlen(name);
	(void)size;
	if (n == 12 && name[8] == '.') {
		char p[260];
		snprintf(p, sizeof p, "%s%c%s", cfg.dir, PF_SEP, name);
		if (pf_remove(p) == 0)
			++*(int *)ud;
	}
	return 0;
}

int icons_clear(void)
{
	int n = 0, i;
	if (cfg.abort)
		cfg.abort();
	for (i = 0; tab && i < ntab; i++)
		if (tab[i].state == S_READY || tab[i].state == S_NONE || tab[i].state == S_WANT)
			ent_free(&tab[i]);
	if (disk_on())
		pf_list(cfg.dir, clear_cb, &n);
	dcount = 0;
	dbytes = 0;
	dscan = dtab ? 2 : 0;
	return n;
}

void icons_stats(long *asked, long *disk, long *got, long *failed, long *ready)
{
	int i;
	long r = 0;
	for (i = 0; tab && i < ntab; i++)
		r += tab[i].state == S_READY;
	*asked = n_asked;
	*disk = n_disk;
	*got = n_got;
	*failed = n_failed;
	*ready = r;
}

void icons_disk(long *files, long *bytes)
{
	*files = dscan >= 2 ? dcount : -1;
	*bytes = dscan >= 2 ? dbytes : -1;
}
