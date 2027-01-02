/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * sglive.c - the Signal adapter (src/net/gateway) driven through net.h as the window drives it, against
 * tests/standin/signal_standin.py over plain TCP on 127.0.0.1 (no signal-cli, no Signal, no account: the stand-in's
 * fake secret and fake chats only). tests/signal/run.py starts the stand-in with the options a scenario needs and
 * checks its log afterwards.
 *   usage: sglive PORT SCENARIO
 * Prints "ok   ..." and "FAIL ..." lines; the exit status is the number of failures.
 */
#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "../../src/net/net.h"

static int fails;
static void check(int ok, const char *what)
{
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	fails += !ok;
}

static int port;
static char server[48];
static char ping_ms[12] = "", dead_ms[12] = "", backoff_ms[12] = "100", send_ms[12] = "";
static int use_server = 1;
static char s_picture[8] = "", s_colours[8] = "", s_machine[8] = "", s_maxpic[16] = "";
static int pal_n;		/* the screen's pens the host gives (0: none); the gray ramp tests/standin's fixtures were made for */
static int pal_tint;		/* not 0: pen 1's gray is this instead (the screen's pens changed under the program) */

/* ---- the host's calls ---- */
static unsigned long h_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (unsigned long)(ts.tv_sec * 1000UL + ts.tv_nsec / 1000000UL);
}
static int64_t h_now(void) { return (int64_t)time(0); }

static int h_open(const char *host, int p)
{
	struct sockaddr_in a;
	int s = socket(AF_INET, SOCK_STREAM, 0), one = 1;
	memset(&a, 0, sizeof a);
	a.sin_family = AF_INET;
	a.sin_port = htons((unsigned short)p);
	if (s < 0 || inet_pton(AF_INET, host, &a.sin_addr) != 1 || connect(s, (struct sockaddr *)&a, sizeof a) < 0) {
		if (s >= 0)
			close(s);
		return -1;
	}
	setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
	fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK);
	return s;
}
static long h_read(int h, void *b, long m)
{
	ssize_t r = recv(h, b, (size_t)m, 0);
	if (r > 0)
		return r;
	if (r == 0)
		return -1;
	return errno == EAGAIN || errno == EINTR ? 0 : -1;
}
static long h_write(int h, const void *b, long n)
{
	ssize_t r = send(h, b, (size_t)n, MSG_NOSIGNAL);
	if (r >= 0)
		return r;
	return errno == EAGAIN || errno == EINTR ? 0 : -1;
}
static void h_close(int h) { close(h); }

static char kept_name[8][16];
static char kept[8][160];
static long kept_len[8];
static char *h_load(const char *name, long *len)
{
	int i;
	for (i = 0; i < 8; i++)
		if (kept_len[i] && !strcmp(kept_name[i], name)) {
			char *b = malloc((size_t)kept_len[i]);
			memcpy(b, kept[i], (size_t)kept_len[i]);
			*len = kept_len[i];
			return b;
		}
	return 0;
}
static int h_save(const char *name, const void *d, long len)
{
	int i, f = -1;
	for (i = 0; i < 8; i++) {
		if (kept_len[i] && !strcmp(kept_name[i], name)) {
			f = i;
			break;
		}
		if (!kept_len[i] && f < 0)
			f = i;
	}
	if (f < 0 || len <= 0 || len > (long)sizeof kept[0])
		return -1;
	snprintf(kept_name[f], sizeof kept_name[f], "%s", name);
	memcpy(kept[f], d, (size_t)len);
	kept_len[f] = len;
	return 0;
}
static const char *kept_of(const char *name)
{
	int i;
	static char b[160];
	for (i = 0; i < 8; i++)
		if (kept_len[i] && !strcmp(kept_name[i], name)) {
			memcpy(b, kept[i], (size_t)kept_len[i]);
			b[kept_len[i]] = 0;
			return b;
		}
	return "";
}

static char logbuf[1 << 16];
static size_t loglen;
static void h_log(const char *line)
{
	size_t k = strlen(line);
	if (loglen + k + 2 < sizeof logbuf) {
		memcpy(logbuf + loglen, line, k);
		loglen += k;
		logbuf[loglen++] = '\n';
		logbuf[loglen] = 0;
	}
}
static const char *h_setting(const char *name)
{
	if (!strcmp(name, "server"))
		return use_server ? server : "";
	if (!strcmp(name, "ping_ms"))
		return ping_ms;
	if (!strcmp(name, "dead_ms"))
		return dead_ms;
	if (!strcmp(name, "backoff_ms"))
		return backoff_ms;
	if (!strcmp(name, "send_ms"))
		return send_ms;
	if (!strcmp(name, "picture"))
		return s_picture;
	if (!strcmp(name, "colors"))
		return s_colours;
	if (!strcmp(name, "machine"))
		return s_machine;
	if (!strcmp(name, "maxpic"))
		return s_maxpic;
	return "";
}
static int h_palette(unsigned char *rgb, int max)
{
	int i;
	if (pal_n < 2 || pal_n > max)
		return 0;
	for (i = 0; i < pal_n; i++)
		rgb[3 * i] = rgb[3 * i + 1] = rgb[3 * i + 2] = (unsigned char)(i == 1 && pal_tint ? pal_tint : i * 255 / (pal_n - 1));
	return pal_n;
}
/* the files a photo is sent from: the real file, except "big.jpg" which says it is 9 MB and "five.jpg", 5 MB of a JPEG's start
   and 0x55 (made as it is read) */
static long h_fsize(const char *path)
{
	FILE *f;
	long n;
	if (!strcmp(path, "big.jpg"))
		return 9L * 1024 * 1024;
	if (!strcmp(path, "five.jpg"))
		return 5L * 1024 * 1024;
	f = fopen(path, "rb");
	if (!f)
		return -1;
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	fclose(f);
	return n;
}
static long h_fread(const char *path, long off, void *buf, long n)
{
	FILE *f;
	long got;
	if (!strcmp(path, "five.jpg")) {
		long i;
		if (off + n > 5L * 1024 * 1024)
			n = 5L * 1024 * 1024 - off;
		for (i = 0; i < n; i++)
			((unsigned char *)buf)[i] = off + i == 0 ? 0xff : off + i == 1 ? 0xd8 : 0x55;
		return n;
	}
	f = fopen(path, "rb");
	if (!f)
		return -1;
	fseek(f, off, SEEK_SET);
	got = (long)fread(buf, 1, (size_t)n, f);
	fclose(f);
	return got;
}
static const ECN_HOST host = { h_open, h_read, h_write, h_close, h_ms, h_now, h_load, h_save, h_log, h_setting, 0, h_fsize, h_fread, h_palette };
/* a host with no palette call (a program that has none: net.h says NULL) */
static const ECN_HOST host_nopal = { h_open, h_read, h_write, h_close, h_ms, h_now, h_load, h_save, h_log, h_setting, 0, h_fsize, h_fread, 0 };
static const ECN_HOST *hostp = &host;

/* ---- the events seen ---- */
typedef struct {
	int type, ask, code, seconds;
	char hint[64], text[160];
	ECN_CHAT chat;
	char mchat[48], mid[48], mreply[48], msender[64], mtext[2100], mwhat[64];
	int64_t mtime;
	unsigned mflags;
	int mkind, mw, mh;
	long plen;			/* ECN_EV_PHOTO: its bytes; -1 none */
	unsigned char pdata[64];
	int pcode;
	unsigned long at;
} REC;
#define NREC 1024
static REC rec[NREC];
static int nrec;

static const ECN_NET *net;
static ECN *ac;

static void drain(void)
{
	ECN_EVENT ev;
	while (net->poll(ac, &ev)) {
		REC *r;
		if (nrec >= NREC)
			continue;
		r = &rec[nrec++];
		memset(r, 0, sizeof *r);
		r->at = h_ms();
		r->type = ev.type, r->ask = ev.ask, r->code = ev.code, r->seconds = ev.seconds;
		snprintf(r->hint, sizeof r->hint, "%s", ev.hint);
		snprintf(r->text, sizeof r->text, "%s", ev.text);
		r->chat = ev.chat;
		snprintf(r->mchat, sizeof r->mchat, "%s", ev.msg.chat);
		snprintf(r->mid, sizeof r->mid, "%s", ev.msg.id);
		snprintf(r->mreply, sizeof r->mreply, "%s", ev.msg.reply_to);
		snprintf(r->msender, sizeof r->msender, "%s", ev.msg.sender);
		if (ev.type == ECN_EV_MESSAGE && ev.msg.text)
			snprintf(r->mtext, sizeof r->mtext, "%s", ev.msg.text);
		if (ev.type == ECN_EV_MESSAGE && ev.msg.what)
			snprintf(r->mwhat, sizeof r->mwhat, "%s", ev.msg.what);
		r->mtime = ev.msg.time;
		r->mflags = ev.msg.flags;
		r->mkind = ev.msg.kind, r->mw = ev.msg.photo_w, r->mh = ev.msg.photo_h;
		if (ev.type == ECN_EV_ICON) {
			r->pcode = ev.code;
			r->plen = ev.data ? ev.len : -1;
			if (ev.data)
				memcpy(r->pdata, ev.data, (size_t)(ev.len < 64 ? ev.len : 64));
		}
		if (ev.type == ECN_EV_PHOTO) {
			r->pcode = ev.code;
			r->plen = ev.data ? ev.len : -1;
			if (ev.data)
				memcpy(r->pdata, ev.data, (size_t)(ev.len < 64 ? ev.len : 64));
			if (ev.data && (ev.code & ECN_PHOTO_BIG) && net->take_data) {	/* the big one: handed over, then freed */
				void *p = net->take_data(ac, &ev);
				r->plen = p && !memcmp(p, ev.data, (size_t)ev.len) ? ev.len : -2;
				if (p && net->free_data)
					net->free_data(p);
			}
		}
	}
}

/* step for up to ms (or until pred says so, from rec[from..]) */
static int pump(int ms, int (*pred)(int from), int from)
{
	unsigned long t0 = h_ms();
	while (h_ms() - t0 < (unsigned long)ms) {
		net->step(ac, 20);
		drain();
		if (pred && pred(from))
			return 1;
		usleep(2000);
	}
	return pred ? pred(from) : 0;
}

static int count_type(int from, int type)
{
	int i, n = 0;
	for (i = from; i < nrec; i++)
		n += rec[i].type == type;
	return n;
}
static int find_status(int from, const char *s)
{
	int i;
	for (i = from; i < nrec; i++)
		if (rec[i].type == ECN_EV_STATUS && !strncmp(rec[i].text, s, strlen(s)))
			return i;
	return -1;
}
static int count_status(int from, const char *s)
{
	int i, n = 0;
	for (i = from; i < nrec; i++)
		n += rec[i].type == ECN_EV_STATUS && !strncmp(rec[i].text, s, strlen(s));
	return n;
}
static int count_ask(int from, int ask)
{
	int i, n = 0;
	for (i = from; i < nrec; i++)
		n += rec[i].type == ECN_EV_SIGNIN && rec[i].ask == ask;
	return n;
}
static REC *chat_row(int from, const char *title_has)
{
	int i;
	REC *last = 0;
	for (i = from; i < nrec; i++)
		if (rec[i].type == ECN_EV_CHAT && strstr(rec[i].chat.title, title_has))
			last = &rec[i];
	return last;
}
static REC *msg_with(int from, const char *text)
{
	int i;
	for (i = from; i < nrec; i++)
		if (rec[i].type == ECN_EV_MESSAGE && strstr(rec[i].mtext, text))
			return &rec[i];
	return 0;
}
static REC *error_with(int from, const char *text)
{
	int i;
	for (i = from; i < nrec; i++)
		if (rec[i].type == ECN_EV_ERROR && strstr(rec[i].text, text))
			return &rec[i];
	return 0;
}

static int p_ready(int from) { return count_ask(from, ECN_ASK_NONE) > 0; }
static int p_token(int from) { return count_ask(from, ECN_ASK_TOKEN) > 0; }
static int p_server(int from) { return count_ask(from, ECN_ASK_SERVER) > 0; }
static int p_page(int from) { return count_type(from, ECN_EV_PAGE) > 0; }
static int p_rows6(int from) { return count_type(from, ECN_EV_CHAT) >= 6; }
static int p_message(int from) { return count_type(from, ECN_EV_MESSAGE) > 0; }
static int p_error(int from) { return count_type(from, ECN_EV_ERROR) > 0; }
static int p_photo(int from) { return count_type(from, ECN_EV_PHOTO) > 0; }
static int p_qr1(int from) { return count_ask(from, ECN_ASK_QR) >= 1; }
static int p_deleted(int from) { return count_type(from, ECN_EV_DELETED) > 0; }
static int p_wait(int from) { return count_type(from, ECN_EV_WAIT) > 0; }
static int p_online2(int from) { return count_status(from, "Online") >= 1 && count_status(from, "Offline") >= 1; }
static int p_phone(int from) { return find_status(from, "Phone not seen") >= 0; }

static void start(void)
{
	nrec = 0;
	ac = net->create(hostp);
	check(ac != 0, "create");
	net->start(ac);
}

/* the usual start: the secret is kept, the Gateway is linked */
static void up(void)
{
	h_save("SGSECRET", "ABCDEFGHJKMNPQRS", 16);
	start();
	check(pump(4000, p_ready, 0), "the connection is made, authenticated, and the account is ready");
	check(find_status(0, "Online") >= 0, "the status says Online");
}

static void finish(void)
{
	pump(200, 0, 0);
	if (ac) {
		net->destroy(ac);
		ac = 0;
	}
}

/* the privacy rule: no secret, name, message text, address or id in what the adapter logged */
static void check_log(void)
{
	static const char *const bad[] = { "ABCD", "EFGH", "FAKE", "sgnl", "Ann", "Ben", "Cleo", "Family", "Atari club", "Hello", "Dinner",
					   "group note", "127.0.0.1", "c1", "c3", "photo.jpg", "0011", 0 };
	int i, run = 0, ok = 1;
	size_t k;
	char pt[16];
	for (i = 0; bad[i]; i++)
		if (strstr(logbuf, bad[i])) {
			printf("     the log has \"%s\"\n", bad[i]);
			ok = 0;
		}
	snprintf(pt, sizeof pt, ":%d", port);
	if (strstr(logbuf, pt)) {
		printf("     the log has the port\n");
		ok = 0;
	}
	for (k = 0; k < loglen; k++) {
		run = isdigit((unsigned char)logbuf[k]) ? run + 1 : 0;
		if (run >= 10) {
			printf("     the log has a long number\n");
			ok = 0;
			break;
		}
	}
	check(ok, "the log has no secret, name, message, address or id");
	check(loglen > 0, "the adapter logged something (counts and codes)");
}

/* ---- the scenarios ---- */

static void sc_list(void)
{
	REC *a, *f, *c4, *n5;
	up();
	check(net->list(ac, 0, 50) == ECN_OK, "list(0, 50) starts");
	check(pump(3000, p_rows6, 0), "six rows come");
	a = chat_row(0, "Ann Test");
	f = chat_row(0, "Family group");
	c4 = chat_row(0, "Atari club");
	n5 = chat_row(0, "Note to Self");
	check(a && !strcmp(a->chat.id, "c1") && a->chat.unread == 2 && !(a->chat.flags & ECN_CHAT_GROUP), "Ann: a person, two unread");
	check(a && !strcmp(a->chat.preview, "Look at this"), "Ann's preview");
	check(f && (f->chat.flags & ECN_CHAT_GROUP) && (f->chat.flags & ECN_CHAT_PINNED), "the family group: a group, pinned");
	check(f && !strncmp(f->chat.preview, "Ben: ", 5) && strstr(f->chat.preview, "group note"), "its preview names the sender");
	check(c4 && (c4->chat.flags & ECN_CHAT_READONLY) && (c4->chat.flags & ECN_CHAT_GROUP), "the club: read only");
	check(n5 && n5->chat.time == 0, "Note to Self has no time");
	check(a && a->chat.time > 1700000000, "times are Unix seconds");
	check(net->list(ac, 0, 50) == ECN_E_NOTYET, "a second list within two seconds: not yet");
	check(net->list(ac, 60, 50) == ECN_E_END, "a page past the total: the end");
	check(net->sign_in(ac, ECN_ASK_PHONE, "1") == ECN_E_NOTSUP, "a phone number is not a Signal step");
	finish();
	check_log();
}

static void sc_history(void)
{
	int i, mark, n = 0, own = 0;
	REC *m, *x;
	up();
	net->list(ac, 0, 50);
	pump(1000, p_rows6, 0);
	mark = nrec;
	check(net->open(ac, "c3", "", 30) == ECN_OK, "open the family group");
	check(pump(3000, p_page, mark), "its page comes whole");
	for (i = mark; i < nrec; i++)
		if (rec[i].type == ECN_EV_MESSAGE) {
			n++;
			own += !!(rec[i].mflags & ECN_MSG_OUT);
		}
	check(n == 30, "30 messages");
	check(own >= 3 && own <= 5, "some of them our own");
	m = msg_with(mark, "group note 16");
	check(m && !strcmp(m->msender, "Cleo") && !(m->mflags & ECN_MSG_OUT), "a message: its sender in a group");
	check(msg_with(mark, "group note 45") != 0, "newest last (45)");
	for (i = mark; i < nrec; i++)
		if (rec[i].type == ECN_EV_PAGE) {
			check(!strcmp(rec[i].mchat, "c3") && rec[i].ask == ECN_PAGE_NEWEST && rec[i].code == 30 && rec[i].seconds == 30,
			      "the page: chat, newest, 30 of 30");
			break;
		}
	m = msg_with(mark, "group note 16");
	{
		char before[48];
		snprintf(before, sizeof before, "%s", m ? m->mid : "0");
		mark = nrec;
		check(net->open(ac, "c3", before, 30) == ECN_OK, "older messages asked for");
		check(pump(3000, p_page, mark), "the older page comes");
		n = count_type(mark, ECN_EV_MESSAGE);
		check(n == 15, "the 15 that remain");
		for (i = mark; i < nrec; i++)
			if (rec[i].type == ECN_EV_PAGE)
				check(rec[i].ask == ECN_PAGE_OLDER && rec[i].code == 15 && rec[i].seconds == 30, "the page says older, 15 of 30");
	}
	m = msg_with(0, "group note 45");
	mark = nrec;
	net->open_newer(ac, "c3", m->mid, 30);
	check(pump(3000, p_page, mark), "a newer page");
	for (i = mark; i < nrec; i++)
		if (rec[i].type == ECN_EV_PAGE)
			check(rec[i].ask == ECN_PAGE_NEWER && rec[i].code == 0, "newer: none, the newest is shown");
	mark = nrec;
	net->open(ac, "c1", "", 30);
	pump(3000, p_page, mark);
	m = msg_with(mark, "Look at this");
	check(m && m->mkind == ECN_KIND_PHOTO && m->mw == 64 && m->mh == 48, "a photo message: its size and caption");
	x = msg_with(mark, "\xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d");
	check(x != 0, "Hebrew arrives as it is (UTF-8)");
	check(msg_with(mark, "Hi Ann") && (msg_with(mark, "Hi Ann")->mflags & ECN_MSG_OUT) && (msg_with(mark, "Hi Ann")->mflags & ECN_MSG_READ),
	      "our message, read by them");
	mark = nrec;
	net->open(ac, "c4", "", 30);
	pump(3000, p_page, mark);
	m = 0;
	for (i = mark; i < nrec; i++)
		if (rec[i].type == ECN_EV_MESSAGE)
			m = &rec[i];
	check(m && m->mkind == ECN_KIND_OTHER && !strcmp(m->mwhat, "Voice message 0:12"), "an attachment the window cannot show: what it is");
	check(net->open(ac, "bad id", "", 30) == ECN_E_NOTSUP, "an id with a space is refused");
	check(net->open(ac, "c3", "12x", 30) == ECN_E_NOTSUP, "a before that is not digits is refused");
	finish();
	check_log();
}

static void sc_photo(void)
{
	int mark;
	REC *m, *p;
	up();
	mark = nrec;
	net->open(ac, "c1", "", 30);
	pump(3000, p_page, mark);
	m = msg_with(mark, "Look at this");
	check(m != 0, "the photo message");
	mark = nrec;
	check(net->get_photo(ac, "c1", m->mid, 0) == ECN_OK, "get_photo");
	check(pump(3000, p_photo, mark), "its bytes come");
	p = 0;
	{
		int i;
		for (i = mark; i < nrec; i++)
			if (rec[i].type == ECN_EV_PHOTO)
				p = &rec[i];
	}
	check(p && p->plen > 100 && p->pdata[0] == 0xff && p->pdata[1] == 0xd8, "a JPEG");
	check(p && !strcmp(p->mchat, "c1") && !strcmp(p->mid, m->mid) && p->mw == 64 && p->mh == 48 && p->pcode == 0, "its chat, id, size, small");
	mark = nrec;
	net->get_photo(ac, "c1", m->mid, 1);
	pump(3000, p_photo, mark);
	p = 0;
	{
		int i;
		for (i = mark; i < nrec; i++)
			if (rec[i].type == ECN_EV_PHOTO)
				p = &rec[i];
	}
	check(p && p->pcode == 1 && p->plen > 100, "the big one handed over (take_data), the same bytes");
	finish();
	check_log();
}

/* ---- pictures as pens (picture=pens, GATEWAY-PROTOCOL 8.3) ---- */
static unsigned long crc32_(const unsigned char *d, int n)
{
	unsigned long c = 0xFFFFFFFFUL;
	int i, k;
	for (i = 0; i < n; i++) {
		c ^= d[i];
		for (k = 0; k < 8; k++)
			c = c & 1 ? (c >> 1) ^ 0xEDB88320UL : c >> 1;
	}
	return c ^ 0xFFFFFFFFUL;
}

static REC *last_photo(int from)
{
	int i;
	REC *p = 0;
	for (i = from; i < nrec; i++)
		if (rec[i].type == ECN_EV_PHOTO)
			p = &rec[i];
	return p;
}

/* the chat c1 opened and its photo's message found */
static REC *photo_msg(void)
{
	int mark = nrec;
	net->open(ac, "c1", "", 30);
	pump(3000, p_page, mark);
	return msg_with(mark, "Look at this");
}

static void pens_check(int n)
{
	int mark, bits = n == 2 ? 1 : n == 4 ? 2 : n == 16 ? 4 : 8;
	REC *m, *p;
	unsigned char rgb[768];
	unsigned long want;
	int i;
	up();
	m = photo_msg();
	check(m != 0, "the photo message");
	mark = nrec;
	check(net->get_photo(ac, "c1", m->mid, 0) == ECN_OK, "get_photo");
	check(pump(3000, p_photo, mark), "its bytes come");
	p = last_photo(mark);
	for (i = 0; i < n; i++)
		rgb[3 * i] = rgb[3 * i + 1] = rgb[3 * i + 2] = (unsigned char)(i * 255 / (n - 1));
	want = crc32_(rgb, 3 * n);
	check(p && p->plen == 20 + ((64 * bits + 7) / 8) * 48, "the pens file: a header and the rows");
	check(p && p->pcode == ECN_PHOTO_PENS, "marked as pens, small");
	check(p && !memcmp(p->pdata, "EWPN", 4) && p->pdata[7] == n - 1 && p->pdata[5] == bits, "EWPN, with its pens' count");
	check(p && ((unsigned long)p->pdata[16] << 24 | (unsigned long)p->pdata[17] << 16 | (unsigned long)p->pdata[18] << 8 | p->pdata[19]) == want,
	      "its CRC is the palette's: the Gateway holds the palette the adapter sent");
	check(p && p->mw == 64 && p->mh == 48, "the size from P's header");
	mark = nrec;
	net->get_photo(ac, "c1", m->mid, 1);
	pump(3000, p_photo, mark);
	p = last_photo(mark);
	check(p && p->pcode == (ECN_PHOTO_BIG | ECN_PHOTO_PENS) && p->plen > 100, "the big one: both bits, handed over (take_data)");
	finish();
	check_log();
}
/* pens, and the account not linked yet (the QR code shown): no PAL before the link (the Gateway would answer X 409 and the program
   would alert over the QR dialog); the pens go once it is linked, and a picture then comes */
static void sc_penslink(void)
{
	int mark;
	REC *m, *p;
	h_save("SGSECRET", "ABCDEFGHJKMNPQRS", 16);
	start();
	check(pump(6000, p_ready, 0), "linked after the scan");
	check(count_ask(0, ECN_ASK_QR) >= 1, "a QR code came first");
	check(count_type(0, ECN_EV_ERROR) == 0, "no alert while linking (no PAL refused as not signed in)");
	m = photo_msg();
	check(m != 0, "the photo message");
	mark = nrec;
	check(net->get_photo(ac, "c1", m->mid, 0) == ECN_OK, "get_photo");
	check(pump(3000, p_photo, mark), "its bytes come");
	p = last_photo(mark);
	check(p && p->pcode == ECN_PHOTO_PENS && !memcmp(p->pdata, "EWPN", 4), "as pens: the palette went after the link");
	check(count_type(0, ECN_EV_ERROR) == 0, "still no alert");
	finish();
	check_log();
}

/* unlinked while running: the Gateway answers the pens X 409 (and says its state again): no alert, and the pens go again */
static void sc_palunlink(void)
{
	up();
	pump(300, 0, 0);
	{
		int mark;
		REC *m, *p;
		m = photo_msg();
		check(m != 0, "the photo message");
		mark = nrec;
		check(net->get_photo(ac, "c1", m->mid, 0) == ECN_OK, "get_photo");
		check(pump(4000, p_photo, mark), "its bytes come, the pens sent again");
		p = last_photo(mark);
		check(p && p->pcode == ECN_PHOTO_PENS && !memcmp(p->pdata, "EWPN", 4), "as pens");
	}
	check(count_type(0, ECN_EV_ERROR) == 0, "X 409 on PAL: no alert");
	finish();
	check_log();
}
static void sc_pens2(void) { pens_check(2); }
static void sc_pens4(void) { pens_check(4); }
static void sc_pens16(void) { pens_check(16); }
static void sc_pens256(void) { pens_check(256); }

/* the Gateway lost the palette after one picture: K need, PAL again, the picture comes */
static void sc_pensneed(void)
{
	int mark;
	REC *m, *p, *q;
	up();
	m = photo_msg();
	mark = nrec;
	net->get_photo(ac, "c1", m->mid, 0);
	pump(3000, p_photo, mark);
	p = last_photo(mark);
	check(p && p->plen > 20, "the first picture");
	mark = nrec;
	net->get_photo(ac, "c1", m->mid, 1);
	check(pump(4000, p_photo, mark), "the second asked after K need: it comes");
	q = last_photo(mark);
	check(q && q->plen > 20 && (q->pcode & ECN_PHOTO_PENS), "as pens");
	finish();
	check_log();
}

/* the screen's pens changed while linked (a control panel's colors): when the next picture is asked for the adapter sends the pens as
   the host has them now (another CRC, no K need), and the picture comes made for them */
static void sc_pensrepal(void)
{
	int mark, n = pal_n;
	REC *m, *p, *q;
	unsigned char rgb[768];
	int i;
	up();
	m = photo_msg();
	mark = nrec;
	net->get_photo(ac, "c1", m->mid, 0);
	pump(3000, p_photo, mark);
	p = last_photo(mark);
	check(p && p->plen > 20, "the first picture, for the pens as they were");
	pal_tint = 77;
	for (i = 0; i < n; i++)
		rgb[3 * i] = rgb[3 * i + 1] = rgb[3 * i + 2] = (unsigned char)(i == 1 ? pal_tint : i * 255 / (n - 1));
	mark = nrec;
	net->get_photo(ac, "c1", m->mid, 1);
	check(pump(4000, p_photo, mark), "the second, after the new pens were sent: it comes");
	q = last_photo(mark);
	check(q && q->plen > 20 && (q->pcode & ECN_PHOTO_PENS), "as pens");
	check(q && p && q->plen > 20 && ((unsigned long)q->pdata[16] << 24 | (unsigned long)q->pdata[17] << 16 | (unsigned long)q->pdata[18] << 8 | q->pdata[19])
	      == crc32_(rgb, 3 * n), "its CRC is the changed palette's: the Gateway holds what the adapter sent last");
	finish();
	check_log();
}

/* the screen changed its number of pens while linked (a new resolution): when the next picture is asked for the adapter finds it, connects
   again with the new count in HELLO (the picture asked for is not loaded, as on any lost link), sends that many pens, and the next
   picture comes made for them */
static void sc_pensresize(void)
{
	int mark;
	REC *m, *p, *q, *s;
	up();
	m = photo_msg();
	mark = nrec;
	net->get_photo(ac, "c1", m->mid, 0);
	pump(3000, p_photo, mark);
	p = last_photo(mark);
	check(p && p->plen > 20, "the first picture, 4 pens");
	pal_n = 16;
	strcpy(s_colours, "16");
	mark = nrec;
	net->get_photo(ac, "c1", m->mid, 1);
	check(pump(8000, p_photo, mark), "the second: answered at once, not loaded (the link is made again)");
	s = last_photo(mark);
	check(s && s->plen == -1 && strstr(s->text, "link"), "no picture, and the link as the reason");
	check(pump(8000, p_ready, mark), "the account is ready again, on the new screen");
	mark = nrec;
	net->get_photo(ac, "c1", m->mid, 1);
	check(pump(8000, p_photo, mark), "the third comes");
	q = last_photo(mark);
	check(q && q->plen > 20 && (q->pcode & ECN_PHOTO_PENS), "as pens");
	check(q && q->pdata[7] == 15, "made for 16 pens");
	finish();
	check_log();
}

/* the Gateway never keeps the palette: the adapter gives up after three tries, with EChat's words */
static void sc_pensgiveup(void)
{
	int mark;
	REC *m, *p;
	up();
	m = photo_msg();
	mark = nrec;
	net->get_photo(ac, "c1", m->mid, 0);
	check(pump(6000, p_photo, mark), "the answer comes");
	p = last_photo(mark);
	check(p && p->plen == -1 && !strcmp(p->text, "Pictures for this screen are not available"), "no data, and EChat's words");
	check(net->list(ac, 0, 50) == ECN_OK, "the link goes on");
	finish();
	check_log();
}

/* a Gateway without aerapens: EChat's words for the user, the Gateway's only in the log, and no more asking */
static void sc_noaerapens(void)
{
	int mark;
	REC *m, *p;
	up();
	m = photo_msg();
	mark = nrec;
	net->get_photo(ac, "c1", m->mid, 0);
	check(pump(3000, p_photo, mark), "the answer comes");
	p = last_photo(mark);
	check(p && p->plen == -1 && !strcmp(p->text, "Pictures for this screen are not available"), "no data, and EChat's words");
	check(p && !strstr(p->text, "Gateway") && !strstr(p->text, "aerapens"), "the Gateway's text is not in what the user sees");
	check(strstr(logbuf, "pictures refused by the Gateway: Pictures for this screen are not available") != 0,
	      "but it is in the log");
	mark = nrec;
	net->get_photo(ac, "c1", m->mid, 1);
	check(pump(3000, p_photo, mark), "a second picture: refused at once, with the same words");
	p = last_photo(mark);
	check(p && p->plen == -1 && !strcmp(p->text, "Pictures for this screen are not available"), "the same words");
	finish();
	check_log();
}

/* picture=pens asked of a host that has no palette call (or whose colors do not agree): jpeg, and the log says so */
static void sc_pensnopal(void)
{
	int mark;
	REC *m, *p;
	hostp = &host_nopal;
	up();
	m = photo_msg();
	mark = nrec;
	net->get_photo(ac, "c1", m->mid, 0);
	pump(3000, p_photo, mark);
	p = last_photo(mark);
	check(p && p->plen > 100 && p->pdata[0] == 0xff && p->pcode == 0, "a JPEG, not marked as pens");
	check(strstr(logbuf, "no palette") != 0, "the log says there was no palette");
	finish();
}
static void sc_pensmismatch(void)
{
	int mark;
	REC *m, *p;
	up();
	m = photo_msg();
	mark = nrec;
	net->get_photo(ac, "c1", m->mid, 0);
	pump(3000, p_photo, mark);
	p = last_photo(mark);
	check(p && p->plen > 100 && p->pdata[0] == 0xff && p->pcode == 0, "a JPEG: the colors setting is not the screen's");
	check(strstr(logbuf, "not the screen's") != 0, "the log says so");
	finish();
}

/* HELLO refused: another network is served (X 421), another version (X 426): an alert once, no more tries */
static void hello_refused(int code, const char *words)
{
	REC *e;
	h_save("SGSECRET", "ABCDEFGHJKMNPQRS", 16);
	start();
	check(pump(3000, p_error, 0), "an alert");
	e = error_with(0, words);
	check(e && e->code == code, "its words and its code");
	pump(800, 0, 0);
	check(count_type(0, ECN_EV_ERROR) == 1, "once");
	finish();
}
static void sc_hello421(void) { hello_refused(421, "does not serve Signal"); }
static void sc_hello426(void) { hello_refused(426, "another version"); }

/* the upload's cap is the Gateway's own (OK's fifth field), up to 8 MB */
static void sc_put5(void)
{
	int mark;
	up();
	mark = nrec;
	check(net->send_photo(ac, "c1", "five.jpg", "") == ECN_OK, "5 MB is taken where the Gateway announced 8 MB");
	check(pump(8000, p_message, mark), "its message comes back");
	check(net->send_photo(ac, "c1", "big.jpg", "") == ECN_E_NOTSUP, "9 MB is still refused");
	finish();
}
static void sc_put5capped(void)
{
	up();
	check(net->send_photo(ac, "c1", "five.jpg", "") == ECN_E_NOTSUP, "5 MB is refused where the Gateway announced 1 MB");
	finish();
}

/* ---- pictures (docs/PROPOSAL-GATEWAY-ICONS.md): the rows' version tokens, ICON and its N answers ---- */
static int p_icon(int from) { return count_type(from, ECN_EV_ICON) > 0; }
static REC *icon_ev(int from, int nth)
{
	int i;
	for (i = from; i < nrec; i++)
		if (rec[i].type == ECN_EV_ICON && nth-- == 0)
			return &rec[i];
	return 0;
}

static void sc_icons(void)
{
	int mark;
	REC *a, *p;
	up();
	net->list(ac, 0, 50);
	check(pump(3000, p_rows6, 0), "the six rows");
	a = chat_row(0, "Ann Test");
	check(a && !strcmp(a->chat.icon, "k3f9a1"), "Ann's row carries her picture's version");
	check(chat_row(0, "Family group") && !strcmp(chat_row(0, "Family group")->chat.icon, "g7b2c9"), "so does the group's");
	check(chat_row(0, "Ben Sample") && !chat_row(0, "Ben Sample")->chat.icon[0], "Ben has none");
	check(net->get_icon != 0 && net->get_icon(ac, ECN_ICON_SERVER, "c1") == ECN_E_NOTSUP, "a server's icon is not a Signal thing");
	check(net->get_icon(ac, ECN_ICON_CHAT, "bad id") == ECN_E_NOTSUP, "a bad id is refused");
	mark = nrec;
	check(net->get_icon(ac, ECN_ICON_CHAT, "c1") == ECN_OK, "get_icon accepted");
	check(net->get_icon(ac, ECN_ICON_CHAT, "c3") == ECN_E_NOTYET, "one at a time: the second waits");
	check(net->get_icon(ac, ECN_ICON_CHAT, "c1") == ECN_OK, "the same again: the same wish");
	check(pump(3000, p_icon, mark), "the picture comes (ECN_EV_ICON)");
	p = icon_ev(mark, 0);
	check(p && p->pcode == ECN_ICON_CHAT && !strcmp(p->mchat, "c1") && !strcmp(p->hint, "k3f9a1") && p->plen > 100 &&
	      p->pdata[0] == 0xff && p->pdata[1] == 0xd8, "a JPEG for Ann, with its version");
	mark = nrec;
	check(net->get_icon(ac, ECN_ICON_CHAT, "c6") == ECN_OK && pump(3000, p_icon, mark), "Cleo: answered");
	p = icon_ev(mark, 0);
	check(p && p->plen == -1 && !strcmp(p->mchat, "c6") && p->text[0], "no picture, and why");
	mark = nrec;
	check(net->get_icon(ac, ECN_ICON_CHAT, "c3") == ECN_OK && pump(3000, p_icon, mark), "the group's picture");
	check(count_type(0, ECN_EV_ERROR) == 0, "no alert");
	finish();
	check_log();
}

/* the picture changes after the first one: the pushed row carries the new version, and it is fetched */
static void sc_iconchange(void)
{
	int mark;
	REC *p;
	up();
	net->list(ac, 0, 50);
	check(pump(3000, p_rows6, 0), "the six rows");
	mark = nrec;
	net->get_icon(ac, ECN_ICON_CHAT, "c1");
	check(pump(3000, p_icon, mark), "the first picture");
	check(pump(2000, 0, 0) == 0 && chat_row(mark, "Ann Test") && !strcmp(chat_row(mark, "Ann Test")->chat.icon, "k3f9a2"), "her row comes again with a new version");
	mark = nrec;
	net->get_icon(ac, ECN_ICON_CHAT, "c1");
	check(pump(3000, p_icon, mark), "the new picture");
	p = icon_ev(mark, 0);
	check(p && !strcmp(p->hint, "k3f9a2") && p->plen > 100, "its version is the new one");
	finish();
}

/* an old Gateway: no pictures limit last in OK, no version in the rows; get_icon says so */
static void sc_noicons(void)
{
	REC *a;
	up();
	net->list(ac, 0, 50);
	check(pump(3000, p_rows6, 0), "the six rows");
	a = chat_row(0, "Ann Test");
	check(a && !a->chat.icon[0], "no picture version in the rows");
	check(net->get_icon(ac, ECN_ICON_CHAT, "c1") == ECN_E_NOTSUP, "get_icon: not supported by this Gateway");
	finish();
}

static void sc_photofail(void)
{
	int mark;
	REC *m, *p = 0;
	up();
	mark = nrec;
	net->open(ac, "c1", "", 30);
	pump(3000, p_page, mark);
	m = msg_with(mark, "Look at this");
	mark = nrec;
	net->get_photo(ac, "c1", m->mid, 0);
	pump(3000, p_photo, mark);
	{
		int i;
		for (i = mark; i < nrec; i++)
			if (rec[i].type == ECN_EV_PHOTO)
				p = &rec[i];
	}
	check(p && p->plen == -1 && strstr(p->text, "no longer"), "the picture is gone: no data, and the Gateway's reason");
	check(net->list(ac, 0, 50) == ECN_OK, "the link goes on");
	finish();
}

static void sc_send(void)
{
	int mark, i;
	REC *m, *q;
	char big[2100];
	up();
	mark = nrec;
	net->open(ac, "c3", "", 30);
	pump(3000, p_page, mark);
	q = msg_with(mark, "group note 45");
	mark = nrec;
	check(net->send_text(ac, "c3", q->mid, "Hi\nthere \xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d\tend") == ECN_OK, "send_text with a reply");
	check(net->send_text(ac, "c3", "", "second") == ECN_E_NOTYET, "a second send while one is on its way: not yet");
	check(pump(3000, p_message, mark), "the sent message comes back");
	m = msg_with(mark, "there");
	check(m && (m->mflags & ECN_MSG_OUT) && !strcmp(m->mreply, q->mid) && !strcmp(m->mchat, "c3") &&
	      !strcmp(m->mtext, "Hi\nthere \xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d\tend"), "outgoing, the reply's id, the text unchanged (newline, Hebrew, TAB)");
	pump(100, 0, 0);
	check(chat_row(mark, "Family") != 0, "and the row follows");
	mark = nrec;
	check(net->send_text(ac, "c3", "", "second") == ECN_OK, "the next one goes");
	check(pump(2000, p_message, mark), "and comes back");
	check(net->send_text(ac, "c3", "", "") == ECN_E_NOTSUP, "an empty text is refused");
	memset(big, 'x', 2001);
	big[2001] = 0;
	pump(300, 0, 0);
	check(net->send_text(ac, "c3", "", big) == ECN_E_NOTSUP, "2001 bytes is refused before it goes");
	memset(big, 'x', 2000);
	big[2000] = 0;
	for (i = 0; i < 1000; i++)
		big[i * 2] = '\n';
	mark = nrec;
	check(net->send_text(ac, "c3", "", big) == ECN_OK, "2000 bytes of which 1000 are newlines (a 3000-byte line) goes");
	check(pump(3000, p_message, mark), "and comes back");
	mark = nrec;
	pump(300, 0, 0);
	net->send_text(ac, "c4", "", "can I?");
	check(pump(2000, p_error, mark), "a read only group: an error");
	check(error_with(mark, "not write") && error_with(mark, "not write")->code == 403, "its words and code (403)");
	check(net->send_text(ac, "c3", "", "after the error") == ECN_OK, "the next send is allowed after an error");
	pump(1000, 0, 0);
	mark = nrec;
	check(net->mark_read(ac, "c1", "99999") == ECN_OK, "mark_read");
	check(pump(2000, p_rows6, mark) || chat_row(mark, "Ann Test") != 0, "the row comes back");
	check(chat_row(mark, "Ann Test") && chat_row(mark, "Ann Test")->chat.unread == 0, "with nothing unread");
	finish();
	check_log();
}

static void sc_sendphoto(void)
{
	int mark;
	REC *m;
	const char *jp = getenv("SGLIVE_JPEG");
	up();
	check(jp != 0, "a JPEG to send");
	check(net->send_photo(ac, "c1", "big.jpg", "") == ECN_E_NOTSUP, "a 9 MB file is refused");
	check(net->send_photo(ac, "c1", "no-such.jpg", "") == ECN_E_NOTSUP, "a file that is not there is refused");
	mark = nrec;
	check(net->send_photo(ac, "c1", jp, "Look!") == ECN_OK, "send_photo");
	check(net->send_text(ac, "c1", "", "while it goes") == ECN_E_NOTYET, "no text while a picture goes");
	check(pump(4000, p_message, mark), "the picture's message comes back");
	m = msg_with(mark, "Look!");
	check(m && m->mkind == ECN_KIND_PHOTO && (m->mflags & ECN_MSG_OUT) && m->mw == 64, "a photo, ours, with its caption");
	finish();
	check_log();
}

static void sc_link(void)
{
	REC *q;
	int i, mark;
	h_save("SGSECRET", "ABCDEFGHJKMNPQRS", 16);
	start();
	check(pump(6000, p_ready, 0), "linked after the scan");
	check(count_ask(0, ECN_ASK_QR) >= 3, "QR codes came, refreshed");
	q = 0;
	for (i = 0; i < nrec; i++)
		if (rec[i].type == ECN_EV_SIGNIN && rec[i].ask == ECN_ASK_QR) {
			q = &rec[i];
			break;
		}
	check(q && !strncmp(q->text, "sgnl://linkdevice?", 18) && q->seconds >= 1 && q->hint[0], "the text to draw, its life in seconds, the steps");
	check(net->list(ac, 0, 50) == ECN_OK, "the list can be asked for now");
	mark = nrec;
	check(pump(3000, p_rows6, mark), "its rows");
	finish();
	check_log();
}

static void sc_linkfail(void)
{
	int mark;
	h_save("SGSECRET", "ABCDEFGHJKMNPQRS", 16);
	start();
	check(pump(4000, p_error, 0), "the link failed: an alert");
	check(error_with(0, "refused") != 0, "its words (the phone refused)");
	check(error_with(0, "refused") && error_with(0, "refused")->code == ECN_ERR_LINK_REFUSED, "its own code (the phone refused)");
	check(net->list(ac, 0, 50) == ECN_E_NOTYET, "no list while not linked");
	mark = nrec;
	check(net->sign_in(ac, ECN_ASK_QR, "") == ECN_OK, "sign_in(ECN_ASK_QR) asks for a new link");
	check(pump(3000, p_qr1, mark), "and a new QR comes");
	finish();
}

/* each reason the Gateway gives for a failed link has its own code (the window tells them apart by it) */
static void linkfail_code(const char *words, int code)
{
	REC *e;
	h_save("SGSECRET", "ABCDEFGHJKMNPQRS", 16);
	start();
	check(pump(4000, p_error, 0), "the link failed: an alert");
	e = error_with(0, words);
	check(e != 0, "its words");
	check(e && e->code == code, "its own code");
	finish();
}
static void sc_linkfail_timeout(void) { linkfail_code("not scanned", ECN_ERR_LINK_TIMEOUT); }
static void sc_linkfail_limit(void) { linkfail_code("too many", ECN_ERR_LINK_LIMIT); }
static void sc_linkfail_other(void) { linkfail_code("could not start", ECN_ERR_LINK_FAILED); }

static void sc_push(void)
{
	int mark;
	REC *r;
	up();
	mark = nrec;
	net->open(ac, "c1", "", 30);
	pump(2000, p_page, mark);
	mark = nrec;
	check(pump(4000, p_deleted, mark), "pushed events came (message, row, read, delete)");
	r = msg_with(mark, "pushed");
	check(r && !(r->mflags & ECN_MSG_OUT) && !strcmp(r->mchat, "c1"), "the new message in the open chat");
	check(chat_row(mark, "Ann Test") && chat_row(mark, "Ann Test")->chat.unread == 3, "the row: three unread");
	check(count_type(mark, ECN_EV_READ) == 1, "read up to a message");
	check(count_type(mark, ECN_EV_DELETED) == 1, "a message deleted");
	finish();
	check_log();
}

static void sc_unlink(void)
{
	int mark;
	up();
	mark = nrec;
	check(pump(4000, p_error, mark), "unlinked on the phone: an alert");
	check(error_with(mark, "unlinked") != 0, "its words");
	check(error_with(mark, "unlinked") && error_with(mark, "unlinked")->code == ECN_ERR_UNLINKED, "its code (unlinked)");
	check(net->list(ac, 0, 50) == ECN_E_NOTYET, "no list now");
	check(net->sign_in(ac, ECN_ASK_QR, "") == ECN_OK, "a new link can be asked for");
	finish();
}

static void sc_expire(void)
{
	int mark;
	up();
	mark = nrec;
	check(pump(4000, p_error, mark), "expired: an alert");
	check(error_with(mark, "30 days") != 0, "its words (30 days)");
	check(error_with(mark, "30 days") && error_with(mark, "30 days")->code == ECN_ERR_EXPIRED, "its own code (expired)");
	finish();
}

static void sc_offline(void)
{
	up();
	check(pump(3000, p_phone, 0), "the phone-offline warning reaches the status line");
	pump(800, 0, 0);
	check(find_status(0, "Online") >= 0, "Online was said");
	finish();
}

static void sc_secret(void)
{
	int mark;
	start();
	check(pump(2000, p_token, 0), "no secret kept: the sign-in asks for one (ECN_ASK_TOKEN)");
	check(net->sign_in(ac, ECN_ASK_QR, "") == ECN_E_STATE, "a link cannot be asked for yet");
	mark = nrec;
	check(net->sign_in(ac, ECN_ASK_TOKEN, "abcd-efgh") == ECN_OK && pump(500, p_token, mark), "a secret that is too short asks again");
	check(!strstr(rec[nrec - 1].hint, "ABCD") && rec[nrec - 1].hint[0], "the hint does not repeat it");
	mark = nrec;
	net->sign_in(ac, ECN_ASK_TOKEN, "aaaa-bbbb-cccc-dddd");
	check(pump(3000, p_token, mark), "a wrong secret: the Gateway's proof does not match, so it asks again");
	check(strstr(rec[nrec - 1].hint, "does not know") != 0, "and says why");
	mark = nrec;
	net->sign_in(ac, ECN_ASK_TOKEN, "abcd-efgh-jkmn-pqrs");
	check(pump(3000, p_ready, mark), "the right secret, typed with dashes and lower case: ready");
	check(!strcmp(kept_of("SGSECRET"), "ABCDEFGHJKMNPQRS"), "kept by the host as given in capitals without dashes");
	finish();
	check_log();
}

/* a new secret entered by the user while the link is up (Settings > Signal) */
static void sc_newsecret(void)
{
	int mark;
	up();
	mark = nrec;
	check(net->sign_in(ac, ECN_ASK_TOKEN, "abcd-efgh") == ECN_OK && pump(500, p_token, mark),
	      "a bad secret while linked: asked again, with its words");
	check(strstr(rec[nrec - 1].hint, "not a pairing secret") != 0, "the hint says why");
	check(net->list(ac, 0, 50) == ECN_OK, "and the link was left as it was");
	mark = nrec;
	check(net->sign_in(ac, ECN_ASK_TOKEN, "aaaa-bbbb-cccc-dddd") == ECN_OK, "a new secret is taken while linked");
	check(pump(3000, p_token, mark) && strstr(rec[nrec - 1].hint, "does not know") != 0,
	      "the link is made again with it: this Gateway does not know it, so it is asked for again");
	check(!strcmp(kept_of("SGSECRET"), "AAAABBBBCCCCDDDD"), "the new one is kept");
	mark = nrec;
	net->sign_in(ac, ECN_ASK_TOKEN, "abcd-efgh-jkmn-pqrs");
	check(pump(3000, p_ready, mark), "the right one again: ready");
	check(!strcmp(kept_of("SGSECRET"), "ABCDEFGHJKMNPQRS"), "kept");
	finish();
	check_log();
}

static void sc_badproof(void)
{
	h_save("SGSECRET", "ABCDEFGHJKMNPQRS", 16);
	start();
	check(pump(3000, p_token, 0), "a Gateway that cannot prove the secret: the secret is asked for again");
	check(find_status(0, "Online") < 0, "never Online");
	finish();
	check_log();
}

static void sc_lockout2(void)
{
	h_save("SGSECRET", "ABCDEFGHJKMNPQRS", 16);
	start();
	check(pump(3000, p_error, 0), "locked out: an alert with the Gateway's words");
	check(error_with(0, "Locked out") != 0 && error_with(0, "Locked out")->code == 423, "and its code");
	pump(1500, 0, 0);
	finish();
}

static void sc_askserver(void)
{
	char a[64];
	use_server = 0;
	h_save("SGSECRET", "ABCDEFGHJKMNPQRS", 16);
	start();
	check(pump(2000, p_server, 0), "no address: the sign-in asks for one (ECN_ASK_SERVER)");
	check(net->sign_in(ac, ECN_ASK_SERVER, "has a space") == ECN_OK, "an address with a space is taken as an answer");
	pump(100, 0, 0);
	check(count_ask(0, ECN_ASK_SERVER) == 2, "and it asks again");
	snprintf(a, sizeof a, "127.0.0.1:%d", port);
	net->sign_in(ac, ECN_ASK_SERVER, a);
	check(pump(4000, p_ready, 0), "the right address: ready");
	check(!strcmp(kept_of("SGSERVER"), a), "the address kept by the host");
	finish();
	check_log();
}

static void sc_reconnect(void)
{
	int mark;
	up();
	net->list(ac, 0, 50);
	pump(500, p_rows6, 0);
	mark = nrec;
	net->open(ac, "c3", "", 30);
	pump(1500, p_page, mark);
	mark = nrec;
	check(pump(6000, p_online2, mark), "the link is cut by the Gateway: Offline, then Online again");
	pump(1500, 0, 0);
	check(count_type(mark, ECN_EV_PAGE) >= 1, "the open chat's newest page is asked for again");
	check(count_type(mark, ECN_EV_CHAT) >= 6, "and the rows are listed again");
	check(count_ask(mark, ECN_ASK_NONE) >= 1, "the account is ready again");
	mark = nrec;
	check(net->send_text(ac, "c3", "", "after the reconnect") == ECN_OK, "a send works after it");
	check(pump(2000, p_message, mark), "and is confirmed");
	finish();
	check_log();
}

static void sc_dropfirst2(void)
{
	h_save("SGSECRET", "ABCDEFGHJKMNPQRS", 16);
	start();
	check(pump(6000, p_ready, 0), "two connections closed at once: the third gets through");
	check(count_status(0, "Offline") >= 1, "the status said Offline meanwhile");
	finish();
}

static void sc_down(void)
{
	h_save("SGSECRET", "ABCDEFGHJKMNPQRS", 16);
	start();
	pump(2000, 0, 0);
	check(count_type(0, ECN_EV_ERROR) == 1 && error_with(0, "does not answer"), "no Gateway: one alert, said once");
	check(error_with(0, "does not answer") && error_with(0, "does not answer")->code == ECN_ERR_NOANSWER, "its own code (no answer)");
	check(count_status(0, "Offline") >= 1, "the status says Offline");
	check(strstr(logbuf, "again in 100 ms") && strstr(logbuf, "again in 200 ms") && strstr(logbuf, "again in 400 ms"),
	      "retried with a doubling wait (100, 200, 400 ms here)");
	check(net->list(ac, 0, 50) == ECN_E_NOTYET, "list: not yet");
	check(net->send_text(ac, "c1", "", "x") == ECN_E_NOTYET, "send: not yet");
	finish();
	check_log();
}

static void sc_slow(void)
{
	int mark;
	unsigned long t0;
	up();
	mark = nrec;
	net->open(ac, "c3", "", 30);
	check(pump(6000, p_page, mark), "a page from a slow Gateway still comes");
	mark = nrec;
	t0 = h_ms();
	net->send_text(ac, "c3", "", "slow");
	check(pump(6000, p_message, mark) && h_ms() - t0 >= 380, "a send takes its time and is still confirmed");
	finish();
}

static void sc_oversize(void)
{
	up();
	check(strstr(logbuf, "line over 4096 bytes skipped (1 so far)") != 0, "a line of 5000 bytes is skipped and counted");
	check(net->list(ac, 0, 50) == ECN_OK && pump(2000, p_rows6, 0), "the link goes on: the list comes");
	finish();
	check_log();
}

static void sc_oversizephoto(void)
{
	int mark;
	REC *m, *p = 0;
	up();
	mark = nrec;
	net->open(ac, "c1", "", 30);
	pump(2000, p_page, mark);
	m = msg_with(mark, "Look at this");
	mark = nrec;
	net->get_photo(ac, "c1", m->mid, 1);
	pump(3000, p_photo, mark);
	{
		int i;
		for (i = mark; i < nrec; i++)
			if (rec[i].type == ECN_EV_PHOTO)
				p = &rec[i];
	}
	check(p && p->plen == -1 && strstr(p->text, "too big"), "a block over the limit: no data, and why");
	pump(300, 0, 0);
	mark = nrec;
	check(net->list(ac, 0, 50) == ECN_OK && pump(2000, p_rows6, mark), "its bytes were skipped: the link is still in step");
	finish();
}

static void sc_ratelimit(void)
{
	int mark;
	REC *e, *w;
	up();
	mark = nrec;
	net->send_text(ac, "c1", "", "one");
	check(pump(2000, p_wait, mark), "a rate limit: the Gateway asks for a pause (ECN_EV_WAIT)");
	e = error_with(mark, "pause");
	w = 0;
	{
		int i;
		for (i = mark; i < nrec; i++)
			if (rec[i].type == ECN_EV_WAIT)
				w = &rec[i];
	}
	check(e && e->code == 429, "the send's error (429)");
	check(w && w->seconds == 1, "one second");
	check(net->send_text(ac, "c1", "", "two") == ECN_E_NOTYET, "nothing sent during the pause");
	pump(1300, 0, 0);
	mark = nrec;
	check(net->send_text(ac, "c1", "", "two") == ECN_OK, "after it, a send goes");
	check(pump(2000, p_message, mark), "and is confirmed");
	finish();
}

static void sc_silent(void)
{
	int mark;
	up();
	mark = nrec;
	check(pump(6000, p_online2, mark), "a Gateway that goes silent is dropped (no line in time) and reconnected");
	check(count_ask(mark, ECN_ASK_NONE) >= 1 || pump(3000, p_ready, mark), "and is ready again");
	finish();
}

static void sc_sendsilent(void)
{
	int mark;
	up();
	mark = nrec;
	net->send_text(ac, "c1", "", "no answer");
	check(pump(3000, p_error, mark), "no confirmation in time: an alert");
	check(error_with(mark, "may or may not") && error_with(mark, "may or may not")->code == 504, "its words and code (504)");
	check(net->send_text(ac, "c1", "", "again") == ECN_OK, "and the next send is allowed");
	finish();
}

static void sc_putstop(void)
{
	int mark, k;
	FILE *f;
	char path[64];
	unsigned char blk[4096];
	up();
	snprintf(path, sizeof path, "/tmp/sglive-%d.jpg", (int)getpid());
	f = fopen(path, "wb");
	memset(blk, 0x55, sizeof blk);
	blk[0] = 0xff, blk[1] = 0xd8;
	for (k = 0; k < 200; k++)
		fwrite(blk, 1, sizeof blk, f);	/* 800 KB */
	fclose(f);
	mark = nrec;
	check(net->send_photo(ac, "c1", path, "x") == ECN_OK, "a big picture goes out in pieces");
	for (k = 0; k < 6; k++) {
		net->step(ac, 20);
		drain();
	}
	net->stop(ac);
	check(pump(4000, p_online2, mark), "stopped half way: the link is dropped and made again");
	check(pump(2000, p_ready, mark) || count_ask(mark, ECN_ASK_NONE) > 0, "ready again");
	check(net->send_text(ac, "c1", "", "after") == ECN_OK, "and the next send goes");
	unlink(path);
	finish();
}


/* ---- against the real Gateway (chatgate + fakesignal): no fixed ids or counts, the chats found by their titles ---- */
static char gw_ann[48], gw_grp[48];

static void gw_rows(void)
{
	REC *a, *g;
	net->list(ac, 0, 50);
	pump(4000, p_rows6, 0);
	pump(500, 0, 0);
	a = chat_row(0, "Ann Test");
	g = chat_row(0, "Family group");
	check(a != 0 && g != 0, "gw: Ann's and the family group's rows come");
	snprintf(gw_ann, sizeof gw_ann, "%s", a ? a->chat.id : "x");
	snprintf(gw_grp, sizeof gw_grp, "%s", g ? g->chat.id : "x");
	check(a && !(a->chat.flags & ECN_CHAT_GROUP) && g && (g->chat.flags & ECN_CHAT_GROUP), "gw: person and group");
}

static void sc_gw(void)
{
	int mark, i, n = 0;
	REC *m, *p, *q;
	up();
	gw_rows();
	mark = nrec;
	check(net->open(ac, gw_grp, "", 30) == ECN_OK, "gw: open the group");
	check(pump(3000, p_page, mark), "gw: its page comes");
	for (i = mark; i < nrec; i++)
		n += rec[i].type == ECN_EV_MESSAGE;
	check(n == 30, "gw: 30 messages");
	q = msg_with(mark, "group note 45");
	check(q != 0, "gw: the newest is last");
	mark = nrec;
	net->open(ac, gw_ann, "", 30);
	pump(3000, p_page, mark);
	m = msg_with(mark, "Look at this");
	check(m && m->mkind == ECN_KIND_PHOTO && m->mw == 640 && m->mh == 480, "gw: the photo message, its size");
	check(msg_with(mark, "\xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d") != 0, "gw: Hebrew arrives");
	if (m) {
		mark = nrec;
		check(net->get_photo(ac, gw_ann, m->mid, 0) == ECN_OK, "gw: get_photo small");
		check(pump(5000, p_photo, mark), "gw: its bytes come");
		p = last_photo(mark);
		check(p && p->plen > 100 && p->pdata[0] == 0xff && p->pdata[1] == 0xd8 && p->plen <= 32768 && p->mw <= 320 && p->mh <= 240 && p->pcode == 0,
		      "gw: a small baseline JPEG that fits 320x240 and 32 KB");
		mark = nrec;
		net->get_photo(ac, gw_ann, m->mid, 1);
		pump(5000, p_photo, mark);
		p = last_photo(mark);
		check(p && p->pcode == ECN_PHOTO_BIG && p->plen > 100 && p->plen <= 196608 && p->mw <= 640 && p->mh <= 400, "gw: the big one, handed over");
	}
	mark = nrec;
	check(net->send_text(ac, gw_grp, q ? q->mid : "", "Hi\nthere \xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d\tend") == ECN_OK, "gw: send_text with a reply");
	check(pump(4000, p_message, mark), "gw: the sent message comes back");
	m = msg_with(mark, "there");
	check(m && (m->mflags & ECN_MSG_OUT) && q && !strcmp(m->mreply, q->mid) && !strcmp(m->mchat, gw_grp) &&
	      !strcmp(m->mtext, "Hi\nthere \xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d\tend"), "gw: outgoing, reply id, text unchanged");
	pump(300, 0, 0);
	{
		char big[2100];
		memset(big, 'x', 2000);
		big[2000] = 0;
		for (i = 0; i < 1000; i++)
			big[i * 2] = '\n';
		mark = nrec;
		check(net->send_text(ac, gw_grp, "", big) == ECN_OK, "gw: 2000 bytes with 1000 newlines goes");
		check(pump(4000, p_message, mark), "gw: and comes back");
	}
	pump(300, 0, 0);
	mark = nrec;
	check(net->mark_read(ac, gw_ann, "99999") == ECN_OK, "gw: mark_read");
	pump(2000, 0, 0);
	check(chat_row(mark, "Ann Test") && chat_row(mark, "Ann Test")->chat.unread == 0, "gw: the row comes back with nothing unread");
	if (getenv("SGLIVE_JPEG")) {
		mark = nrec;
		check(net->send_photo(ac, gw_ann, getenv("SGLIVE_JPEG"), "Look!") == ECN_OK, "gw: send_photo");
		check(pump(6000, p_message, mark), "gw: the picture's message comes back");
		m = msg_with(mark, "Look!");
		check(m && m->mkind == ECN_KIND_PHOTO && (m->mflags & ECN_MSG_OUT) && m->mw == 64, "gw: a photo, ours, caption, size");
	}
	finish();
	check_log();
}

static void sc_gwpens(void)
{
	int mark;
	REC *m, *p;
	up();
	gw_rows();
	mark = nrec;
	net->open(ac, gw_ann, "", 30);
	pump(3000, p_page, mark);
	m = msg_with(mark, "Look at this");
	check(m != 0, "gw: the photo message");
	if (m) {
		mark = nrec;
		net->get_photo(ac, gw_ann, m->mid, 0);
		pump(8000, p_photo, mark);
		p = last_photo(mark);
		check(p != 0, "gw: a photo event");
		printf("     small: plen=%ld code=%d size=%dx%d text=[%.60s]\n", p ? p->plen : -9, p ? p->pcode : -9, p ? p->mw : 0, p ? p->mh : 0, p ? p->text : "");
		check(p && p->plen > 20 && p->pcode == ECN_PHOTO_PENS && !memcmp(p->pdata, "EWPN", 4), "gw: the small one as pens (EWPN)");
		check(p && p->plen <= ((240 * (pal_n == 2 ? 1 : pal_n == 4 ? 2 : pal_n == 16 ? 4 : 8) + 7) / 8) * 320 + 64, "gw: small pens within the bytes the adapter asked for");
		mark = nrec;
		net->get_photo(ac, gw_ann, m->mid, 1);
		pump(8000, p_photo, mark);
		p = last_photo(mark);
		printf("     big: plen=%ld code=%d size=%dx%d\n", p ? p->plen : -9, p ? p->pcode : -9, p ? p->mw : 0, p ? p->mh : 0);
		check(p && (p->pcode & ECN_PHOTO_PENS) && p->plen > 20, "gw: the big one as pens");
		check(p && p->plen <= 196608, "gw: big pens within the 192 KB the adapter asked for");
	}
	finish();
}

static void sc_gwlink(void)
{
	REC *q;
	int i, mark;
	h_save("SGSECRET", "ABCDEFGHJKMNPQRS", 16);
	start();
	check(pump(6000, p_qr1, 0), "gw: a QR comes on its own (first A UNLINKED asks for a link)");
	q = 0;
	for (i = 0; i < nrec; i++)
		if (rec[i].type == ECN_EV_SIGNIN && rec[i].ask == ECN_ASK_QR) {
			q = &rec[i];
			break;
		}
	check(q && !strncmp(q->text, "sgnl://linkdevice?", 18) && q->seconds >= 1 && q->hint[0], "gw: text, life, steps");
	check(pump(12000, p_ready, 0), "gw: linked after the scan");
	check(count_ask(0, ECN_ASK_QR) >= 2, "gw: QR codes refreshed");
	mark = nrec;
	check(net->list(ac, 0, 50) == ECN_OK, "gw: list");
	check(pump(3000, p_rows6, mark) || count_type(mark, ECN_EV_CHAT) >= 3, "gw: rows (3 or more: the contacts and the group)");
	finish();
	check_log();
}

/* the real idle timers (PING after 20 s of silence, dead after 45 s) against a Gateway: the Gateway answers PING, EChat stays up */
static void sc_gwidle(void)
{
	int mark;
	unsigned long t0;
	up();
	mark = nrec;
	t0 = h_ms();
	pump(30000, 0, 0);
	printf("     idle for %lu ms\n", h_ms() - t0);
	check(count_status(mark, "Offline") == 0 && count_type(mark, ECN_EV_ERROR) == 0, "gw idle: 30 s without a drop or an alert (PING answered)");
	mark = nrec;
	check(net->list(ac, 0, 50) == ECN_OK && (pump(3000, p_rows6, mark) || count_type(mark, ECN_EV_CHAT) >= 3), "gw idle: still working");
	finish();
}

/* the Gateway's H degraded (signal-cli cannot reach Signal) and H ok (it can again): Offline with the reason, then Online */
static int p_ready_online(int from) { return count_status(from, "Online") >= 1; }
static int p_degraded(int from) { return find_status(from, "Offline: Signal is not reachable from the Gateway") >= 0; }
static void sc_gwdegraded(void)
{
	int mark;
	up();
	mark = nrec;
	check(pump(4000, p_degraded, mark), "gw degraded: the status line says Signal is not reachable from the Gateway");
	check(count_status(mark, "Offline") >= 1 && count_type(mark, ECN_EV_ERROR) == 0, "gw degraded: Offline, no alert");
	mark = find_status(mark, "Offline: Signal is not reachable from the Gateway") + 1;
	check(pump(4000, p_ready_online, mark), "gw degraded: H ok -> Online again");
	finish();
}

/* the Gateway goes silent (stopped by the rig): dead after 45 s, Offline, then Online again when it is back */
static int p_offline(int from) { return count_status(from, "Offline") >= 1; }
static void sc_gwdead(void)
{
	int mark;
	unsigned long t0;
	up();
	mark = nrec;
	t0 = h_ms();
	check(pump(75000, p_offline, mark), "gw dead: the silent Gateway is dropped");
	printf("     Offline after %lu ms from Online\n", h_ms() - t0);
	check(pump(40000, p_online2, mark), "gw dead: Online again when the Gateway is back");
	finish();
}

typedef struct { const char *name; void (*fn)(void); const char *settings; } SC;
static const SC scenarios[] = {
	{ "list", sc_list, "" }, { "history", sc_history, "" }, { "photo", sc_photo, "" }, { "photofail", sc_photofail, "" },
	{ "send", sc_send, "" }, { "sendphoto", sc_sendphoto, "" }, { "link", sc_link, "" }, { "linkfail", sc_linkfail, "" },
	{ "linkfail_timeout", sc_linkfail_timeout, "" }, { "linkfail_limit", sc_linkfail_limit, "" }, { "linkfail_other", sc_linkfail_other, "" },
	{ "push", sc_push, "" }, { "unlink", sc_unlink, "" }, { "expire", sc_expire, "" }, { "offline", sc_offline, "" },
	{ "secret", sc_secret, "" }, { "newsecret", sc_newsecret, "" }, { "badproof", sc_badproof, "" }, { "lockout", sc_lockout2, "" },
	{ "askserver", sc_askserver, "" }, { "reconnect", sc_reconnect, "" }, { "dropfirst", sc_dropfirst2, "" },
	{ "down", sc_down, "" }, { "slow", sc_slow, "" }, { "oversize", sc_oversize, "" }, { "oversizephoto", sc_oversizephoto, "" },
	{ "ratelimit", sc_ratelimit, "" }, { "silent", sc_silent, "ping=100,dead=600" }, { "sendsilent", sc_sendsilent, "send=400" },
	{ "putstop", sc_putstop, "" },
	{ "icons", sc_icons, "" }, { "iconchange", sc_iconchange, "" }, { "noicons", sc_noicons, "" },
	{ "pens2", sc_pens2, "pens=2" }, { "pens4", sc_pens4, "pens=4" }, { "pens16", sc_pens16, "pens=16" },
	{ "pens256", sc_pens256, "pens=256" }, { "pensneed", sc_pensneed, "pens=16" }, { "pensrepal", sc_pensrepal, "pens=4" }, { "pensresize", sc_pensresize, "pens=4" }, { "pensgiveup", sc_pensgiveup, "pens=16" },
	{ "penslink", sc_penslink, "pens=4" }, { "palunlink", sc_palunlink, "pens=4" },
	{ "noaerapens", sc_noaerapens, "pens=16" }, { "pensnopal", sc_pensnopal, "pens=16 nopal" },
	{ "pensmismatch", sc_pensmismatch, "pens=16 colors=4" }, { "hello421", sc_hello421, "" }, { "hello426", sc_hello426, "" },
	{ "put5", sc_put5, "" }, { "put5capped", sc_put5capped, "" },
	{ "gw", sc_gw, "" }, { "gwpens2", sc_gwpens, "pens=2" }, { "gwpens4", sc_gwpens, "pens=4" }, { "gwpens16", sc_gwpens, "pens=16" }, { "gwpens256", sc_gwpens, "pens=256" }, { "gwlink", sc_gwlink, "" },
	{ "gwidle", sc_gwidle, "" }, { "gwdegraded", sc_gwdegraded, "" }, { "gwdead", sc_gwdead, "" },
	{ 0, 0, 0 }
};

int main(int argc, char **argv)
{
	int i;
	if (argc != 3) {
		fprintf(stderr, "usage: sglive PORT SCENARIO\n");
		return 2;
	}
	port = atoi(argv[1]);
	snprintf(server, sizeof server, "127.0.0.1:%d", port);
	net = ecn_find("signal");
	check(net != 0, "the signal network is registered");
	if (!net)
		return 1;
	for (i = 0; scenarios[i].name; i++)
		if (!strcmp(scenarios[i].name, argv[2])) {
			if (strstr(scenarios[i].settings, "ping="))
				strcpy(ping_ms, "100"), strcpy(dead_ms, "600");
			if (strstr(scenarios[i].settings, "send="))
				strcpy(send_ms, "400");
			{
				const char *q = strstr(scenarios[i].settings, "pens=");
				if (q) {	/* the screen of an ST or STE with this many pens: pictures as pens, the pens from the host */
					pal_n = atoi(q + 5);
					strcpy(s_picture, "pens");
					strcpy(s_machine, "st");
					strcpy(s_maxpic, "640x400");
					snprintf(s_colours, sizeof s_colours, "%d", pal_n);
				}
				q = strstr(scenarios[i].settings, "colors=");
				if (q)
					snprintf(s_colours, sizeof s_colours, "%d", atoi(q + 7));
			}
			scenarios[i].fn();
			printf("sglive %s: %d failure(s)\n", argv[2], fails);
			return fails;
		}
	fprintf(stderr, "no scenario %s\n", argv[2]);
	return 2;
}
