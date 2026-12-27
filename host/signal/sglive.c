/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * sglive.c - the Signal adapter (src/net/signal) driven through net.h as the window drives it, against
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
	return "";
}
/* the files a photo is sent from: the real file, except "big.jpg" which says it is 9 MB */
static long h_fsize(const char *path)
{
	FILE *f;
	long n;
	if (!strcmp(path, "big.jpg"))
		return 9L * 1024 * 1024;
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
	FILE *f = fopen(path, "rb");
	long got;
	if (!f)
		return -1;
	fseek(f, off, SEEK_SET);
	got = (long)fread(buf, 1, (size_t)n, f);
	fclose(f);
	return got;
}
static const ECN_HOST host = { h_open, h_read, h_write, h_close, h_ms, h_now, h_load, h_save, h_log, h_setting, 0, h_fsize, h_fread };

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
			if (ev.data && ev.code && net->take_data) {	/* the big one: handed over, then freed */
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
	ac = net->create(&host);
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

/* an old Gateway: no seventh field in OK, no version in the rows; get_icon says so */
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
	check(net->list(ac, 0, 50) == ECN_E_NOTYET, "no list while not linked");
	mark = nrec;
	check(net->sign_in(ac, ECN_ASK_QR, "") == ECN_OK, "sign_in(ECN_ASK_QR) asks for a new link");
	check(pump(3000, p_qr1, mark), "and a new QR comes");
	finish();
}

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

typedef struct { const char *name; void (*fn)(void); const char *settings; } SC;
static const SC scenarios[] = {
	{ "list", sc_list, "" }, { "history", sc_history, "" }, { "photo", sc_photo, "" }, { "photofail", sc_photofail, "" },
	{ "send", sc_send, "" }, { "sendphoto", sc_sendphoto, "" }, { "link", sc_link, "" }, { "linkfail", sc_linkfail, "" },
	{ "push", sc_push, "" }, { "unlink", sc_unlink, "" }, { "expire", sc_expire, "" }, { "offline", sc_offline, "" },
	{ "secret", sc_secret, "" }, { "badproof", sc_badproof, "" }, { "lockout", sc_lockout2, "" },
	{ "askserver", sc_askserver, "" }, { "reconnect", sc_reconnect, "" }, { "dropfirst", sc_dropfirst2, "" },
	{ "down", sc_down, "" }, { "slow", sc_slow, "" }, { "oversize", sc_oversize, "" }, { "oversizephoto", sc_oversizephoto, "" },
	{ "ratelimit", sc_ratelimit, "" }, { "silent", sc_silent, "ping=100,dead=600" }, { "sendsilent", sc_sendsilent, "send=400" },
	{ "putstop", sc_putstop, "" },
	{ "icons", sc_icons, "" }, { "iconchange", sc_iconchange, "" }, { "noicons", sc_noicons, "" },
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
			scenarios[i].fn();
			printf("sglive %s: %d failure(s)\n", argv[2], fails);
			return fails;
		}
	fprintf(stderr, "no scenario %s\n", argv[2]);
	return 2;
}
