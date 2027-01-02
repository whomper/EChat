/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/* test_icons.c - ui/icons.c on the build machine: the lazy queue, the throttle, the quiet rules, the RAM table and the
   disk cache, against a fake clock, a fake network and a temporary folder. Fake data only. */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>
#include "plat.h"
#include "icons.h"

/* ---- plat.h's files, on POSIX ---- */
void pf_now(PFTIME *t)
{
	time_t n = time(0);
	struct tm *l = localtime(&n);
	t->year = (short)(l->tm_year + 1900);
	t->mon = (short)(l->tm_mon + 1);
	t->day = (short)l->tm_mday;
	t->hour = (short)l->tm_hour;
	t->min = (short)l->tm_min;
	t->sec = (short)l->tm_sec;
}
unsigned long pf_info(const char *path, long *size)
{
	struct stat st;
	struct tm *l;
	if (stat(path, &st)) {
		*size = -1;
		return 0;
	}
	*size = (long)st.st_size;
	l = localtime(&st.st_mtime);
	return ((unsigned long)(((l->tm_year - 80) << 9) | ((l->tm_mon + 1) << 5) | l->tm_mday) << 16) | 1;
}
int pf_mkdir(const char *path) { return mkdir(path, 0700) == 0 ? 1 : 0; }
int pf_remove(const char *path) { return unlink(path); }
int pf_rename(const char *a, const char *b) { return rename(a, b); }
int pf_list(const char *dir, int (*cb)(const char *, long, void *), void *ud)
{
	DIR *d = opendir(dir);
	struct dirent *e;
	int n = 0;
	if (!d)
		return 0;
	while ((e = readdir(d)) != 0) {
		if (e->d_name[0] == '.')
			continue;
		n++;
		if (cb(e->d_name, 0, ud))
			break;
	}
	closedir(d);
	return n;
}
char *pf_load(const char *path, long *len)
{
	FILE *f = fopen(path, "rb");
	long n;
	char *b;
	if (!f)
		return 0;
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	fseek(f, 0, SEEK_SET);
	b = malloc((size_t)n + 1);
	if (b && fread(b, 1, (size_t)n, f) != (size_t)n) {
		free(b);
		b = 0;
	}
	fclose(f);
	if (b) {
		b[n] = 0;
		if (len)
			*len = n;
	}
	return b;
}
int pf_save(const char *path, const void *data, long len)
{
	FILE *f = fopen(path, "wb");
	int ok;
	if (!f)
		return -1;
	ok = fwrite(data, 1, (size_t)len, f) == (size_t)len;
	fclose(f);
	return ok ? 0 : -1;
}

/* ---- the fake program ---- */
static unsigned long T = 100000;
static int asks, disk_allowed = 1, online = 1, busy_answer, redraws, decodes, can = 1;
static char last_ask[48], asked_ids[64][48];
static unsigned short last_rgb[4];
static unsigned long ms(void) { return T; }
static int ask(int svc, int what, const char *id)
{
	(void)svc; (void)what;
	if (busy_answer)
		return ICON_BUSY;
	if (asks < 64)
		strcpy(asked_ids[asks], id);
	strcpy(last_ask, id);
	asks++;
	return ICON_ASKED;
}
static int svc_ok(int svc) { (void)svc; return online; }
static int disk_ok(int svc) { return svc != 2 && disk_allowed; }
static long gap(int svc) { (void)svc; return 0; }
static int make_steps = 1, aborts, last_round, last_size;
static int make(const unsigned char *d, long n, int size, int round, void **form)
{
	static int step;
	int i;
	unsigned short *f;
	decodes++;
	if (n < 2 || d[0] == 'X') {
		step = 0;
		return 0;
	}
	if (++step < make_steps)
		return 2;		/* a job that gives the machine back: called again */
	step = 0;
	f = (unsigned short *)malloc((size_t)(2 * size * size));
	for (i = 0; i < size * size; i++)
		f[i] = (unsigned short)(0x1200 + d[0]);
	last_round = round;
	last_size = size;
	last_rgb[0] = f[0];
	*form = f;
	return 1;
}
static void abort_job(void) { aborts++; }
static void redraw(int svc, int what, const char *id, int size) { (void)svc; (void)what; (void)id; (void)size; redraws++; }
static int can_work(void) { return can; }

static char dir[100];
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void start(int ram, int on)
{
	ICON_CFG c;
	memset(&c, 0, sizeof c);
	c.dir = dir;
	c.ms = ms;
	c.ask = ask;
	c.svc_ok = svc_ok;
	c.disk_ok = disk_ok;
	c.gap = gap;
	c.make = make;
	c.abort = abort_job;
	c.redraw = redraw;
	c.can_work = can_work;
	icons_init(&c, ram, on);
	asks = 0;
	decodes = 0;
	redraws = 0;
}

static int files(void)
{
	int n = 0;
	DIR *d = opendir(dir);
	struct dirent *e;
	if (!d)
		return 0;
	while ((e = readdir(d)) != 0)
		if (e->d_name[0] != '.')
			n++;
	closedir(d);
	return n;
}

/* turns until nothing happens (the clock moving 50 ms a turn), at most n */
static int run(int n)
{
	int i, did = 0;
	for (i = 0; i < n; i++) {
		T += 50;
		did += icons_turn();
	}
	return did;
}

static void give(const char *id, const char *ver, const char *bytes, long n)
{
	icons_got(0, ICON_CHAT, id, ver, (const unsigned char *)bytes, n);
}

int main(void)
{
	long a, d, g, f, r, files_n, bytes_n;
	int i;
	char id[48];
	unsigned long v = icons_hash("v1");
	snprintf(dir, sizeof dir, "/tmp/icons_test_%d", (int)getpid());
	mkdir(dir, 0700);

	/* 1: a want is not served at once (the list is drawn first), then asked once, then ready */
	start(32, 1);
	CHECK(icons_get(0, ICON_CHAT, "u1", v, ICON_ROW, 0) == 0);
	CHECK(run(2) == 0 && asks == 0);			/* within the settle time */
	run(30);
	CHECK(asks == 1 && !strcmp(last_ask, "u1"));
	run(30);
	CHECK(asks == 1);					/* one in flight: no second request for the same */
	give("u1", "v1", "A..", 3);
	run(3);
	CHECK(redraws == 1);
	CHECK(icons_get(0, ICON_CHAT, "u1", v, ICON_ROW, 0) != 0);
	CHECK(last_size == ICON_ROW && last_round == 1 && last_rgb[0] == 0x1241);	/* a row's picture is made round */
	CHECK(files() == 1);
	/* the server icon is square */
	icons_get(0, ICON_SERVER, "g1", v, ICON_HEAD, -1);
	run(30);
	icons_got(0, ICON_SERVER, "g1", "v1", (const unsigned char *)"B..", 3);
	run(3);
	CHECK(icons_get(0, ICON_SERVER, "g1", v, ICON_HEAD, -1) != 0 && last_size == ICON_HEAD && last_round == 0 && last_rgb[0] == 0x1242);

	/* 1b: a make that takes three turns (the coroutine job): not ready until it is done, the redraw once; and dropped
	   while under way: the job is put aside first */
	make_steps = 3;
	icons_get(0, ICON_CHAT, "m1", v, ICON_ROW, 0);
	run(30);
	icons_got(0, ICON_CHAT, "m1", "v1", (const unsigned char *)"M..", 3);
	redraws = 0;
	T += 50;
	icons_turn();
	CHECK(icons_get(0, ICON_CHAT, "m1", v, ICON_ROW, 0) == 0 && redraws == 0);	/* turn 1 of 3 */
	T += 50;
	icons_turn();
	CHECK(redraws == 0);
	T += 50;
	icons_turn();
	CHECK(redraws == 1 && icons_get(0, ICON_CHAT, "m1", v, ICON_ROW, 0) != 0);
	icons_get(0, ICON_CHAT, "m2", v, ICON_ROW, 0);
	run(30);
	icons_got(0, ICON_CHAT, "m2", "v1", (const unsigned char *)"N..", 3);
	T += 50;
	icons_turn();
	aborts = 0;
	icons_drop(0);					/* (the service signed out: the job is put aside before its bytes go) */
	CHECK(aborts == 1);
	make_steps = 1;
	icons_exit();
	start(32, 1);

	/* 2: the rows in view first, one request at a time (the gap is the default 600 ms) */
	icons_exit();
	start(32, 1);
	asks = 0;
	icons_get(0, ICON_CHAT, "c3", v, ICON_ROW, 3);
	icons_get(0, ICON_CHAT, "c1", v, ICON_ROW, 1);
	icons_get(0, ICON_CHAT, "c2", v, ICON_ROW, 2);
	run(20);					/* (the disk misses first, then the asks) */
	CHECK(asks == 1 && !strcmp(asked_ids[0], "c1"));
	give("c1", "v1", "C..", 3);
	run(30);
	icons_get(0, ICON_CHAT, "c3", v, ICON_ROW, 3);	/* the rows are drawn again as the user looks */
	icons_get(0, ICON_CHAT, "c2", v, ICON_ROW, 2);
	run(20);
	CHECK(asks == 2 && !strcmp(asked_ids[1], "c2"));
	CHECK(run(2) == 0);				/* within the gap of the next one: nothing */

	/* 3: quiet after a key: no work at all for 1.5 s */
	icons_exit();
	start(32, 1);
	icons_get(0, ICON_CHAT, "q1", v, ICON_ROW, 0);
	run(20);
	icons_activity();
	CHECK(run(20) == 0 && asks <= 1);		/* (20 turns of 50 ms: 1 s) */
	icons_get(0, ICON_CHAT, "q1", v, ICON_ROW, 0);
	run(20);
	CHECK(asks == 1);
	icons_exit();

	/* 4: a want the view change leaves out (scrolled away) is dropped: never asked; one still in view waits as long as it
	   must, whatever the time */
	start(32, 1);
	icons_get(0, ICON_CHAT, "s1", v, ICON_ROW, 0);
	icons_get(0, ICON_CHAT, "s2", v, ICON_ROW, 1);
	icons_view();
	T += 600;
	icons_get(0, ICON_CHAT, "s2", v, ICON_ROW, 0);	/* the next drawing shows s2 still */
	T += 5000;
	run(40);
	CHECK(asks == 1 && !strcmp(last_ask, "s2"));		/* s1 never asked */
	icons_get(0, ICON_CHAT, "s1", v, ICON_ROW, 0);		/* scrolled back: wanted again */
	run(30);
	CHECK(asks == 1);					/* (s2's request is in flight: one at a time) */
	give("s2", "v1", "S..", 3);
	run(30);
	icons_get(0, ICON_CHAT, "s1", v, ICON_ROW, 0);
	run(30);
	CHECK(asks == 2 && !strcmp(last_ask, "s1"));
	icons_exit();
	start(32, 1);
	icons_get(0, ICON_CHAT, "w1", v, ICON_ROW, 0);
	T += 20000;					/* no view change in 20 s: still wanted (a slow job ahead of it) */
	run(40);
	CHECK(asks == 1);
	icons_exit();

	/* 5: the disk cache: a picture given is kept, and a new session reads it with no request */
	{
		DIR *dd = opendir(dir);
		struct dirent *e;
		char p[400];
		while (dd && (e = readdir(dd)) != 0) {
			snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
			unlink(p);
		}
		if (dd)
			closedir(dd);
	}
	start(32, 1);
	icons_get(0, ICON_CHAT, "d1", v, ICON_ROW, 0);
	run(30);
	give("d1", "v1", "D..", 3);
	run(3);
	CHECK(files() == 1);
	icons_exit();
	start(32, 1);
	icons_get(0, ICON_CHAT, "d1", v, ICON_ROW, 0);
	run(30);
	CHECK(asks == 0 && redraws == 1);		/* from the file */
	CHECK(icons_get(0, ICON_CHAT, "d1", v, ICON_ROW, 0) != 0);
	icons_stats(&a, &d, &g, &f, &r);
	CHECK(a == 0 && d == 1 && r == 1);
	/* a new version of the picture: shown as it was, fetched again, the file written over */
	{
		unsigned long v2 = icons_hash("v2");
		CHECK(icons_get(0, ICON_CHAT, "d1", v2, ICON_ROW, 0) != 0);	/* the old form meanwhile: no flicker */
		run(30);
		CHECK(asks == 1);
		icons_got(0, ICON_CHAT, "d1", "v2", (const unsigned char *)"E..", 3);
		run(3);
		CHECK(icons_get(0, ICON_CHAT, "d1", v2, ICON_ROW, 0) != 0 && last_rgb[0] == 0x1245);
		CHECK(files() == 1);
	}
	icons_exit();

	/* 6: a service whose pictures may not go to disk (Signal's): none written */
	start(32, 1);
	icons_clear();
	icons_get(2, ICON_CHAT, "sg1", v, ICON_ROW, 0);
	run(30);
	CHECK(asks == 1);
	icons_got(2, ICON_CHAT, "sg1", "v1", (const unsigned char *)"F..", 3);
	run(3);
	CHECK(icons_get(2, ICON_CHAT, "sg1", v, ICON_ROW, 0) != 0 && files() == 0);
	/* 7: no picture: asked once, then not for ten minutes; a new version asks again */
	icons_get(0, ICON_CHAT, "n1", v, ICON_ROW, 0);
	run(30);
	CHECK(asks == 2);
	icons_got(0, ICON_CHAT, "n1", "", 0, 0);
	run(3);
	asks = 0;
	CHECK(icons_get(0, ICON_CHAT, "n1", v, ICON_ROW, 0) == 0);
	run(30);
	CHECK(asks == 0);
	T += 601000;
	icons_get(0, ICON_CHAT, "n1", v, ICON_ROW, 0);
	run(30);
	CHECK(asks == 1);
	icons_got(0, ICON_CHAT, "n1", "", 0, 0);
	asks = 0;
	icons_get(0, ICON_CHAT, "n1", icons_hash("v9"), ICON_ROW, 0);
	run(30);
	CHECK(asks == 1);
	/* a picture that can't be decoded: the same, nothing kept */
	icons_get(0, ICON_CHAT, "bad", v, ICON_ROW, 0);
	run(30);
	give("bad", "v1", "X..", 3);
	run(3);
	CHECK(icons_get(0, ICON_CHAT, "bad", v, ICON_ROW, 0) == 0);
	icons_exit();

	/* 8: the other rules: not online, not allowed to work, busy answered, a wait, the hour's count */
	start(32, 1);
	asks = 0;
	online = 0;
	icons_get(0, ICON_CHAT, "o1", v, ICON_ROW, 0);
	run(40);
	CHECK(asks == 0);
	online = 1;
	can = 0;
	icons_get(0, ICON_CHAT, "o1", v, ICON_ROW, 0);
	run(40);
	CHECK(asks == 0);
	can = 1;
	icons_wait(0, 5);
	icons_get(0, ICON_CHAT, "o1", v, ICON_ROW, 0);
	run(40);					/* 2 s: still waiting */
	CHECK(asks == 0);
	icons_get(0, ICON_CHAT, "o1", v, ICON_ROW, 0);
	run(80);
	CHECK(asks == 1);
	icons_exit();
	start(64, 1);
	asks = 0;
	for (i = 0; i < 64; i++) {			/* an hour: 60 requests at most */
		int k;
		for (k = 0; k < 200 && asks == i; k++) {
			snprintf(id, sizeof id, "h%d", i);
			icons_get(0, ICON_CHAT, id, v, ICON_ROW, 0);
			run(1);
		}
		if (asks == i)
			break;
		icons_got(0, ICON_CHAT, last_ask, "v1", (const unsigned char *)"G..", 3);
		run(3);
	}
	CHECK(asks == 60);
	icons_exit();

	/* 9: the RAM table: 8 places, the one used longest ago goes */
	start(8, 1);
	asks = 0;
	for (i = 0; i < 12; i++) {
		int k;
		snprintf(id, sizeof id, "r%d", i);
		for (k = 0; k < 100 && !icons_get(0, ICON_CHAT, id, v, ICON_ROW, 0); k++) {
			run(1);
			if (asks > i && k > 20) {
				icons_got(0, ICON_CHAT, id, "v1", (const unsigned char *)"H..", 3);
				run(2);
			}
		}
		T += 1000;
	}
	icons_stats(&a, &d, &g, &f, &r);
	CHECK(r <= 8 && r >= 6);
	/* off: the table is freed and nothing is wanted */
	icons_enable(0);
	CHECK(!icons_on() && icons_get(0, ICON_CHAT, "r1", v, ICON_ROW, 0) == 0);
	icons_stats(&a, &d, &g, &f, &r);
	CHECK(r == 0);
	icons_enable(1);
	CHECK(icons_on());
	icons_exit();

	/* 10: the disk's caps: 400 files at most, the oldest go; the old ones by age; Clear removes all */
	{
		DIR *dd = opendir(dir);
		struct dirent *e;
		char p[400];
		while (dd && (e = readdir(dd)) != 0) {
			snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
			unlink(p);
		}
		if (dd)
			closedir(dd);
	}
	start(8, 1);
	{
		int n = 0, k;
		for (n = 0; n < 410; n++) {
			snprintf(id, sizeof id, "f%d", n);
			asks = 0;
			for (k = 0; k < 100 && asks == 0; k++) {
				icons_get(0, ICON_CHAT, id, v, ICON_ROW, 0);
				T += 50;
				icons_turn();
			}
			give(id, "v1", "I..", 3);
			run(2);
			T += n % 50 == 49 ? 3700000UL : 2000;	/* (an hour's requests at most: 60) */
		}
	}
	for (i = 0; i < 60; i++) {		/* the folder scanned in the idle turns */
		T += 50;
		icons_turn();
	}
	icons_disk(&files_n, &bytes_n);
	CHECK(files_n >= 0 && files_n <= 400);
	CHECK(files() <= 400 && files() > 380);
	/* a file older than 60 days goes at the next scan */
	{
		DIR *dd = opendir(dir);
		struct dirent *e = readdir(dd);
		struct utimbuf ub;
		char p[400];
		int k = 0;
		while (e && e->d_name[0] == '.')
			e = readdir(dd);
		snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
		closedir(dd);
		ub.actime = ub.modtime = time(0) - 90L * 86400L;
		utime(p, &ub);
		(void)k;
		icons_exit();
		start(8, 1);
		for (i = 0; i < 200; i++) {
			T += 50;
			icons_turn();
		}
		CHECK(access(p, F_OK) != 0);
	}
	CHECK(icons_clear() > 300 && files() == 0);
	icons_exit();
	rmdir(dir);
	printf(fails ? "icons: %d FAILED\n" : "icons: all passed\n", fails);
	return fails != 0;
}
