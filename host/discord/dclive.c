/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * dclive.c - the Discord adapter (src/net/discord) driven through net.h as the window drives it, against
 * tests/standin/discord_standin.py over plain HTTP and WebSocket on 127.0.0.1 (no Discord, no TLS, only the
 * stand-in's fake token). tests/discord/run.py starts the stand-in with the options a scenario needs and
 * checks its log afterwards.
 *   usage: dclive PORT SCENARIO
 *   SCENARIO: (add -plain: no zlib-stream) basic push zlib zlibresume zlibbig zlibbad resume badtoken kept big pad limit noack send hebrew toolong send403 send429
 *   and, for the person's own account (the stand-in with --user; "user" is set as the account's kind): user userbad
 *   userinvalid usercheck usercaptcha userbig userlimit
 * Prints "ok   ..." and "FAIL ..." lines; the exit status is the number of failures.
 */
#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "../../src/net/net.h"

void hostplat_drop(void);	/* hostplat.c: every open socket shut down (a link lost) */

static int fails;
static void check(int ok, const char *what)
{
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	fails += !ok;
}

static unsigned short port;
static char server[32];

/* ---- the host's calls ---- */
static unsigned long h_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (unsigned long)(ts.tv_sec * 1000UL + ts.tv_nsec / 1000000UL);
}
static int64_t h_now(void) { return (int64_t)time(0); }
static int h_open(const char *host, int p) { (void)host; (void)p; return -1; }
static long h_read(int h, void *b, long m) { (void)h; (void)b; (void)m; return -1; }
static long h_write(int h, const void *b, long n) { (void)h; (void)b; (void)n; return -1; }
static void h_close(int h) { (void)h; }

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
static int plain;	/* the scenario's name ends in -plain: no zlib-stream */
static int user;	/* the scenario's name begins with "user": the person's own account, not a bot */
static const char *h_setting(const char *name)
{
	if (!strcmp(name, "compress"))
		return plain ? "0" : "1";
	if (!strcmp(name, "account"))
		return user ? "user" : "bot";
	return !strcmp(name, "server") ? server : "";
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
static const ECN_HOST host = { h_open, h_read, h_write, h_close, h_ms, h_now, h_load, h_save, h_log, h_setting, 0, h_fsize, h_fread, 0 };

/* ---- the events seen ---- */
typedef struct {
	int type, ask, code, seconds;
	char hint[64], text[160];
	ECN_CHAT chat;
	char mchat[48], mid[48], mreply[48], msender[64], mtext[512];
	int64_t mtime;
	unsigned mflags;
	int mkind, mw, mh;
	long plen;			/* ECN_EV_PHOTO: its bytes (the first 4096 kept) */
	unsigned char pdata[4096];
	int pcode;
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
		r->mtime = ev.msg.time;
		r->mflags = ev.msg.flags;
		r->mkind = ev.msg.kind, r->mw = ev.msg.photo_w, r->mh = ev.msg.photo_h;
		if (ev.type == ECN_EV_ICON) {
			r->pcode = ev.code;
			r->plen = ev.data ? ev.len : -1;
			if (ev.data)
				memcpy(r->pdata, ev.data, (size_t)(ev.len < 4096 ? ev.len : 4096));
		}
		if (ev.type == ECN_EV_PHOTO) {
			r->pcode = ev.code;
			r->plen = ev.data ? ev.len : -1;
			if (ev.data)
				memcpy(r->pdata, ev.data, (size_t)(ev.len < 4096 ? ev.len : 4096));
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

static int p_online(int from) { return find_status(from, "Online") >= 0; }
static int p_token(int from)
{
	int i;
	for (i = from; i < nrec; i++)
		if (rec[i].type == ECN_EV_SIGNIN && rec[i].ask == ECN_ASK_TOKEN)
			return 1;
	return 0;
}
static int p_page(int from) { return count_type(from, ECN_EV_PAGE) > 0; }
static int p_rows2(int from) { return count_type(from, ECN_EV_CHAT) >= 2; }

#define GENERAL "700000000000000002"
#define HARDWARE "700000000000000003"

static void start(void)
{
	nrec = 0;
	ac = net->create(&host);
	check(ac != 0, "create");
	net->start(ac);
}

static void sign_in(const char *tok)
{
	int r;
	pump(1500, p_token, 0);
	r = net->sign_in(ac, ECN_ASK_TOKEN, tok);
	check(r == ECN_OK, "sign_in accepts the token step");
}

/* the privacy rule: no token, name, message text or id in what the adapter logged */
static void check_log(void)
{
	static const char *const bad[] = { "fake-bot-token", "fake-user-token", "wrong-token", "Studio", "general", "hardware", "Falcon",
					   "Tinkerer", "Blitter", "Welcome", "Pushed", "while away", "board.png", "echat-standin", "spare_acct",
					   "Spare Account", "Atari club", "Unnamed", "Hi, this", "Extra", "me@", 0 };
	int i, run = 0, ok = 1;
	size_t k;
	for (i = 0; bad[i]; i++)
		if (strstr(logbuf, bad[i])) {
			printf("     the log has \"%s\"\n", bad[i]);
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
	check(ok, "the log has no token, name, message or id");
	check(loglen > 0, "the adapter logged something (counts and codes)");
}

/* a message posted to the stand-in over REST (the other person's side of a test) */
static void post_msg(const char *chat, const char *text, int as_user)
{
	struct sockaddr_in a;
	char req[512], body[200], buf[1024];
	int s = socket(AF_INET, SOCK_STREAM, 0), n;
	memset(&a, 0, sizeof a);
	a.sin_family = AF_INET;
	a.sin_port = htons(port);
	inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
	if (connect(s, (struct sockaddr *)&a, sizeof a) < 0) {
		check(0, "post_msg connects");
		return;
	}
	snprintf(body, sizeof body, "{\"content\":\"%s\"}", text);
	n = snprintf(req, sizeof req, "POST /api/v10/channels/%s/messages HTTP/1.1\r\nHost: x\r\nAuthorization: Bot fake-bot-token\r\n"
		     "%sContent-Type: application/json\r\nContent-Length: %d\r\nConnection: close\r\n\r\n%s", chat,
		     as_user ? "X-Standin-Author: 100000000000000003\r\n" : "", (int)strlen(body), body);
	if (write(s, req, (size_t)n) < 0)
		check(0, "post_msg writes");
	while (read(s, buf, sizeof buf) > 0)
		;
	close(s);
}

static void basic(void)
{
	REC *g, *h, *m;
	int i, mark, last = -1, ordered = 1;
	start();
	check(pump(2000, p_token, 0), "no token yet: the sign-in asks for one (ECN_ASK_TOKEN)");
	check(net->sign_in(ac, ECN_ASK_PHONE, "1") == ECN_E_NOTSUP, "a phone number is not a Discord step");
	check(net->sign_in(ac, ECN_ASK_TOKEN, "short") == ECN_OK && pump(300, p_token, 1), "a token that is too short asks again");
	mark = nrec;
	net->sign_in(ac, ECN_ASK_TOKEN, "fake-bot-token");
	check(pump(5000, p_online, mark), "Online after the token (HELLO, IDENTIFY, READY)");
	check(pump(2000, p_rows2, mark), "the guild's channels come as chat rows");
	g = chat_row(mark, "#general");
	h = chat_row(mark, "#hardware");
	check(g && h, "rows #general and #hardware");
	if (g && h) {
		check(!strcmp(g->chat.guild, "Studio Atari") && !strcmp(g->chat.category, "Text"), "guild and category on the row");
		check(!strcmp(g->chat.id, GENERAL) && !strcmp(h->chat.id, HARDWARE), "ids stay strings");
		check((g->chat.flags & ECN_CHAT_GROUP) && !(g->chat.flags & ECN_CHAT_READONLY), "a group, writable until Discord says otherwise");
		check(g->chat.time > 1500000000, "the row's time from the last message id");
	}
	{
		int k, n = 0;
		for (k = mark; k < nrec; k++)
			n += rec[k].type == ECN_EV_SIGNIN && rec[k].ask == ECN_ASK_NONE;
		check(n == 1, "signed in (ECN_ASK_NONE) once");
	}
	/* the history of #general: oldest first, four messages, a reply, a reaction */
	mark = nrec;
	check(net->open(ac, GENERAL, "", 40) == ECN_OK, "open #general");
	check(pump(5000, p_page, mark), "its page comes whole (ECN_EV_PAGE)");
	check(count_type(mark, ECN_EV_MESSAGE) == 4, "four messages");
	for (i = mark; i < nrec; i++)
		if (rec[i].type == ECN_EV_MESSAGE) {
			if (last >= 0 && !(strlen(rec[last].mid) < strlen(rec[i].mid) || strcmp(rec[last].mid, rec[i].mid) < 0))
				ordered = 0;
			last = i;
		}
	check(ordered, "oldest first");
	m = msg_with(mark, "Welcome to the studio");
	check(m && !strcmp(m->msender, "Falcon Fan") && m->mtime > 1700000000, "sender's name and the time");
	m = msg_with(mark, "rock solid");
	check(m && !strcmp(m->mreply, "600000000000000002") && !strstr(m->mtext, "[re "),
	      "a reply: reply_to is the message it answers, and no quote line (the page has that message: the core shows it)");
	m = msg_with(mark, "Great, thanks");
	check(m && strstr(m->mtext, "[\xf0\x9f\x91\x8d 2]"), "a reaction chip as text");
	i = 0;
	for (last = mark; last < nrec; last++)
		if (rec[last].type == ECN_EV_PAGE)
			i = rec[last].code == 4 && rec[last].seconds == 40 && rec[last].ask == ECN_PAGE_NEWEST && !strcmp(rec[last].mchat, GENERAL);
	check(i, "the page says its chat, its way and its count");
	/* older than the second message: only the first */
	mark = nrec;
	check(net->open(ac, GENERAL, "600000000000000002", 40) == ECN_OK && pump(5000, p_page, mark), "an older page (before=)");
	check(count_type(mark, ECN_EV_MESSAGE) == 1 && msg_with(mark, "Welcome"), "before= keeps what is older");
	/* #hardware: an attachment as a line */
	mark = nrec;
	net->open(ac, HARDWARE, "", 40);
	pump(5000, p_page, mark);
	m = msg_with(mark, "Board photo");
	check(m && m->mkind == ECN_KIND_PHOTO && m->mw == 640 && m->mh == 480 && !strcmp(m->mtext, "Board photo attached."),
	      "an image attachment: a photo message of its size, its text the caption");
	m = msg_with(mark, "Datasheet");
	check(m && m->mkind == ECN_KIND_TEXT && strstr(m->mtext, "[notes.pdf]"), "another kind of file: a [name] line");
	{	/* a page that has the reply but not its message: reply_to and the line */
		int k = nrec;
		net->open(ac, HARDWARE, "", 40);
		pump(5000, p_page, k);
		k = nrec;
		net->open(ac, GENERAL, "600000000000000004", 1);
		pump(5000, p_page, k);
		m = msg_with(k, "rock solid");
		check(m && !strcmp(m->mreply, "600000000000000002") && strstr(m->mtext, "[re ST Tinkerer: Anyone running"),
		      "the quoted message not delivered: reply_to, and the line as the fallback");
	}
	check(net->list(ac, 0, 50) == ECN_OK && net->list(ac, 1, 50) == ECN_E_END, "list: the rows again, then the end");
	net->destroy(ac);
	check_log();
}

static int p_unread1(int from)
{
	REC *g = chat_row(from, "#general");
	return g && g->chat.unread == 1;
}
static int p_away(int from) { return msg_with(from, "while away") != 0; }
static int p_live(int from) { return msg_with(from, "live while open") != 0; }

static void push(void)
{
	REC *g;
	int mark;
	start();
	sign_in("fake-bot-token");
	mark = nrec;
	check(pump(6000, p_unread1, 0), "a pushed message in a chat that is not open: its row has unread 1");
	g = chat_row(mark, "#general");
	check(g && !strcmp(g->chat.preview, "Pushed hello from the stand-in."), "and its preview");
	check(count_type(0, ECN_EV_MESSAGE) == 0, "no message event for a chat that is not open");
	mark = nrec;
	net->open(ac, GENERAL, "", 40);
	pump(5000, p_page, mark);
	check(msg_with(mark, "Pushed hello") != 0, "its history has the pushed message");
	g = chat_row(mark, "#general");
	check(g && g->chat.unread == 0, "opening clears the unread count");
	mark = nrec;
	post_msg(GENERAL, "live while open", 1);
	post_msg(GENERAL, "bot talking", 0);
	check(pump(4000, p_live, mark), "MESSAGE_CREATE in the open chat arrives as a message");
	{
		REC *m = msg_with(mark, "live while open");
		check(m && !(m->mflags & ECN_MSG_OUT) && !strcmp(m->msender, "Blitter Bob"), "another person's message: not out, named");
		m = msg_with(mark, "bot talking");
		check(m && (m->mflags & ECN_MSG_OUT) != 0, "the bot's own message is marked out");
	}
	net->destroy(ac);
	check_log();
}

static void resume(void)
{
	int mark;
	start();
	sign_in("fake-bot-token");
	check(pump(5000, p_online, 0) && pump(3000, p_rows2, 0), "online, with its rows");
	net->open(ac, GENERAL, "", 40);
	check(pump(5000, p_page, 0), "history");
	mark = nrec;
	hostplat_drop();
	pump(300, 0, 0);
	post_msg(GENERAL, "while away", 1);
	check(pump(12000, p_away, mark), "the message posted while the link was down comes after the resume");
	pump(2000, p_online, mark);
	check(find_status(mark, "Reconnecting") >= 0, "the status said Reconnecting");
	check(find_status(mark, "Online") >= 0, "and Online again");
	check(strstr(logbuf, "sent resume") != 0, "a RESUME was sent");
	check(count_type(mark, ECN_EV_SIGNIN) == 0, "no new sign-in question");
	net->destroy(ac);
	check_log();
}

static int p_second_token(int from)
{
	int i, n = 0;
	for (i = from; i < nrec; i++)
		n += rec[i].type == ECN_EV_SIGNIN && rec[i].ask == ECN_ASK_TOKEN;
	return n;
}

static void badtoken(void)
{
	int mark;
	start();
	sign_in("wrong-token-here");
	mark = nrec;
	check(pump(6000, p_token, mark), "Discord closes 4004: the token is asked for again");
	{
		int k, hint = 0;
		for (k = mark; k < nrec; k++)
			hint |= rec[k].type == ECN_EV_SIGNIN && strstr(rec[k].hint, "did not accept") != 0;
		check(hint && count_type(mark, ECN_EV_ERROR) == 0, "with a hint, not an alert");
	}
	(void)p_second_token;
	mark = nrec;
	net->sign_in(ac, ECN_ASK_TOKEN, "fake-bot-token");
	check(pump(6000, p_online, mark), "the right token goes online");
	net->destroy(ac);
	/* the refused token was not kept: a new start asks */
	nrec = 0;
	{
		long len;
		char *t = h_load("DCTOKEN", &len);
		check(t && len == 14 && !memcmp(t, "fake-bot-token", 14), "the good token is kept");
		free(t);
	}
	check_log();
}

static void kept_run(void)
{
	start();
	sign_in("fake-bot-token");
	check(pump(5000, p_online, 0), "first start: online");
	net->destroy(ac);
	start();
	check(pump(5000, p_online, 0), "second start: online with the kept token");
	check(!p_token(0), "no token question");
	net->sign_out(ac);
	net->destroy(ac);
	start();
	check(pump(2000, p_token, 0), "after sign out the token is asked for again");
	net->destroy(ac);
	check_log();
}

static void big(void)
{
	int mark = 0;
	start();
	sign_in("fake-bot-token");
	check(pump(6000, p_online, 0), "online though GUILD_CREATE is too big for the buffer");
	pump(1500, 0, 0);
	check(count_type(mark, ECN_EV_CHAT) == 0, "its channels are not shown");
	check(strstr(logbuf, "too big") != 0, "the skip was counted in the log");
	check(count_type(0, ECN_EV_ERROR) == 0, "and is no error");
	net->destroy(ac);
	check_log();
}

static void pad(void)
{
	start();
	sign_in("fake-bot-token");
	check(pump(8000, p_rows2, 0), "a 100 KB GUILD_CREATE still fits the 128 KB buffer: two rows");
	check(strstr(logbuf, "too big") == 0, "nothing skipped");
	net->destroy(ac);
	check_log();
}

/* the zlib stream can't go on (a packed event too big for its buffer, a damaged frame): the adapter connects again
   without it and ends up online with its rows */
static void zfallback(void)
{
	start();
	sign_in("fake-bot-token");
	check(pump(15000, p_rows2, 0), "online with the channels after falling back to the plain gateway");
	check(strstr(logbuf, "link lost") != 0, "the lost stream was logged");
	check(count_type(0, ECN_EV_ERROR) == 0, "no alert for it");
	net->destroy(ac);
	check_log();
}

/* the link goes down (hostplat_drop) with a message posted meanwhile: a refused RESUME means a new session, and the
   open chat's messages are asked for again so the one that came meanwhile is not lost */
static void invalid(void)
{
	int mark;
	start();
	sign_in("fake-bot-token");
	check(pump(5000, p_online, 0) && pump(3000, p_rows2, 0), "online, with its rows");
	net->open(ac, GENERAL, "", 40);
	check(pump(5000, p_page, 0), "history");
	mark = nrec;
	hostplat_drop();
	pump(300, 0, 0);
	post_msg(GENERAL, "while away", 1);
	check(pump(20000, p_away, mark), "after INVALID_SESSION and a new IDENTIFY, the message posted while away comes (the history asked again)");
	check(find_status(mark, "Reconnecting") >= 0, "the status said Reconnecting");
	check(strstr(logbuf, "invalid session, resumable 0") != 0, "the invalid session was logged");
	check(count_type(mark, ECN_EV_SIGNIN) == 0 && count_type(mark, ECN_EV_ERROR) == 0, "no sign-in question, no alert");
	{
		int i, n = 0;
		for (i = mark; i < nrec; i++)
			n += rec[i].type == ECN_EV_MESSAGE && strstr(rec[i].mtext, "while away");
		pump(500, 0, 0);
		check(n == 1, "once");
	}
	net->destroy(ac);
	check_log();
}

/* INVALID_SESSION with d true: the RESUME is sent again, and works */
static void invalid_true(void)
{
	int mark;
	start();
	sign_in("fake-bot-token");
	check(pump(5000, p_online, 0) && pump(3000, p_rows2, 0), "online, with its rows");
	net->open(ac, GENERAL, "", 40);
	pump(5000, p_page, 0);
	mark = nrec;
	hostplat_drop();
	pump(300, 0, 0);
	post_msg(GENERAL, "while away", 1);
	check(pump(20000, p_away, mark), "a resumable INVALID_SESSION: resumed in the end, the message comes");
	check(strstr(logbuf, "invalid session, resumable 1") != 0, "logged");
	net->destroy(ac);
	check_log();
}

/* the stand-in closes the socket (--close-after S:CODE) or sends RECONNECT (--op7-after): back online once more */
static int p_online2(int from)
{
	int i, n = 0;
	for (i = from; i < nrec; i++)
		n += rec[i].type == ECN_EV_STATUS && !strncmp(rec[i].text, "Online", 6);
	return n >= 2;
}

static void reconn(void)
{
	start();
	sign_in("fake-bot-token");
	check(pump(16000, p_online2, 0), "online, closed or told to reconnect, online again");
	check(find_status(0, "Reconnecting") >= 0, "the status said Reconnecting");
	check(count_type(0, ECN_EV_ERROR) == 0 && count_type(0, ECN_EV_SIGNIN) == 1 + 1, "no alert; the token asked for once, then signed in");
	net->destroy(ac);
	check_log();
}

static int p_error(int from) { return count_type(from, ECN_EV_ERROR) > 0; }

/* close code 4014 (disallowed intents): one alert that says what to turn on, no reconnecting */
static void fatal(void)
{
	int i, found = 0;
	start();
	sign_in("fake-bot-token");
	check(pump(8000, p_error, 0), "close code 4014: an alert");
	for (i = 0; i < nrec; i++)
		found |= rec[i].type == ECN_EV_ERROR && strstr(rec[i].text, "Message Content") != 0;
	check(found, "it names the Message Content intent");
	pump(2500, 0, 0);
	check(count_type(0, ECN_EV_ERROR) == 1, "once, and no reconnecting");
	net->destroy(ac);
	check_log();
}

static int count_status(int from, const char *s);
/* ---- permissions: read-only rows from the roles and overwrites, before any 403 ---- */
#define RULES "700000000000000004"
#define STAFF "700000000000000005"
static int p_rows4(int from) { return count_type(from, ECN_EV_CHAT) >= 4; }
static int ro(const char *title)
{
	REC *r = chat_row(0, title);
	return r && (r->chat.flags & ECN_CHAT_READONLY) != 0;
}
static int p_hw_ro(int from) { (void)from; return ro("#hardware"); }
static int p_gen_ro(int from) { (void)from; return ro("#general") && ro("#hardware"); }
static int p_rules_ro(int from) { (void)from; return ro("#rules"); }

static void perms(void)
{
	int mark;
	start();
	sign_in("fake-bot-token");
	check(pump(8000, p_rows4, 0), "four rows");
	check(!ro("#general") && !ro("#hardware"), "no overwrites: writable");
	check(ro("#rules"), "#rules (@everyone's overwrite denies sending): read only at once");
	check(!ro("#staff"), "#staff (the bot's role may send though @everyone may not): writable");
	check(strstr(logbuf, "guild permissions known") != 0, "the permissions were known from the event");
	mark = nrec;
	check(net->send_text(ac, RULES, "", "hello") == ECN_E_NOTSUP, "sending to the read only channel is refused at once");
	pump(300, 0, 0);
	check(count_status(mark, "Discord: the bot may not post") == 1 && count_type(mark, ECN_EV_ERROR) == 0, "with one status line, no alert");
	check(net->send_text(ac, STAFF, "", "hello staff") == ECN_OK, "sending to #staff goes");
	pump(1500, 0, 0);
	check(count_type(mark, ECN_EV_ERROR) == 0 && !ro("#staff"), "and works (no 403)");
	net->destroy(ac);
	check_log();
}

/* CHANNEL_UPDATE changes #hardware's overwrites: its row turns read only */
static void permchan(void)
{
	start();
	sign_in("fake-bot-token");
	check(pump(5000, p_rows2, 0) && !ro("#hardware"), "#hardware writable at first");
	check(pump(8000, p_hw_ro, 0), "CHANNEL_UPDATE with a deny: its row turns read only");
	check(!ro("#general"), "#general stays writable");
	net->destroy(ac);
	check_log();
}

/* GUILD_ROLE_UPDATE takes @everyone's SEND_MESSAGES away: the permissions are fetched again, rows turn read only (#staff
   keeps its role's allow) */
static void permrole(void)
{
	start();
	sign_in("fake-bot-token");
	check(pump(8000, p_rows4, 0) && !ro("#general"), "writable at first");
	check(pump(12000, p_gen_ro, 0), "after the role update and the refresh: #general and #hardware read only");
	pump(500, 0, 0);
	check(strstr(logbuf, "permissions fetched again") != 0, "the permissions were fetched again");
	net->destroy(ac);
	check_log();
}

/* the event has no member of the bot's: its permissions are fetched (member, roles, channels), then the rows say */
static void nomember(void)
{
	start();
	sign_in("fake-bot-token");
	check(pump(8000, p_rows4, 0), "four rows");
	check(pump(8000, p_rules_ro, 0), "after the fetch #rules is read only");
	check(strstr(logbuf, "guild permissions not known") != 0 && strstr(logbuf, "permissions fetched again") != 0, "not known at first, then fetched");
	check(!ro("#general") && !ro("#staff"), "the others writable");
	net->destroy(ac);
	check_log();
}

static int p_wait(int from) { return count_type(from, ECN_EV_WAIT) > 0; }

static void limit(void)
{
	int mark;
	start();
	sign_in("fake-bot-token");
	pump(5000, p_online, 0);
	pump(3000, p_rows2, 0);
	mark = nrec;
	check(net->open(ac, GENERAL, "", 40) == ECN_OK, "open");
	check(pump(5000, p_wait, mark), "a 429 on the history: ECN_EV_WAIT");
	{
		int i;
		for (i = mark; i < nrec; i++)
			if (rec[i].type == ECN_EV_WAIT) {
				check(rec[i].seconds == 1, "the wait is retry_after (0.4 s) rounded up");
				break;
			}
	}
	check(count_type(mark, ECN_EV_ERROR) == 0, "no alert for it");
	check(pump(6000, p_page, mark), "the page comes after the wait");
	check(count_type(mark, ECN_EV_MESSAGE) == 4, "with its four messages");
	net->destroy(ac);
	check_log();
}

static int p_reconnecting(int from) { return find_status(from, "Reconnecting") >= 0; }

static void noack(void)
{
	int mark;
	start();
	sign_in("fake-bot-token");
	check(pump(5000, p_online, 0), "online");
	mark = nrec;
	check(pump(9000, p_reconnecting, mark), "no ACK for a heartbeat: the link is called dead and reconnected");
	check(strstr(logbuf, "no heartbeat ack") != 0, "logged");
	mark = nrec;
	check(pump(8000, p_online, mark), "Online again after the back-off, by RESUME");
	check(strstr(logbuf, "sent resume") != 0, "a RESUME was sent");
	net->destroy(ac);
	check_log();
}


/* ---- sending ---- */
static int count_msgs(int from, const char *text)
{
	int i, n = 0;
	for (i = from; i < nrec; i++)
		n += rec[i].type == ECN_EV_MESSAGE && !strcmp(rec[i].mtext, text);
	return n;
}
static int count_status(int from, const char *s)
{
	int i, n = 0;
	for (i = from; i < nrec; i++)
		n += rec[i].type == ECN_EV_STATUS && !strncmp(rec[i].text, s, strlen(s));
	return n;
}
static int p_two_status(int from) { return count_status(from, "Discord:") + count_status(from, "Too long") > 0; }

/* online, rows, #general open with its history */
static int ready_open(void)
{
	int mark;
	start();
	sign_in("fake-bot-token");
	check(pump(5000, p_online, 0), "online");
	pump(3000, p_rows2, 0);
	mark = nrec;
	check(net->open(ac, GENERAL, "", 40) == ECN_OK && pump(5000, p_page, mark), "#general open");
	return nrec;
}

static const char *HEB = "\xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d \xd7\xa2\xd7\x95\xd7\x9c\xd7\x9d";	/* shalom olam */
static const char *TRICKY = "say \"hi\" \\ back, a control \x01 byte\nanother line, {\"json\":1}, \xf0\x9f\x91\x8d";
static int p_hello(int from) { return count_msgs(from, "hello from echat") > 0; }
static int p_heb(int from) { return count_msgs(from, HEB) > 0; }
static int p_tricky(int from) { return count_msgs(from, TRICKY) > 0; }
static int p_reply(int from) { return msg_with(from, "a reply from echat") != 0; }

static void send_ok(void)
{
	int mark;
	REC *m;
	mark = ready_open();
	check(net->send_text(ac, GENERAL, "", "hello from echat") == ECN_OK, "send_text accepts it");
	check(net->send_text(ac, GENERAL, "", "second at once") == ECN_E_NOTYET, "a second one at once waits (the text stays in the field)");
	check(pump(5000, p_hello, mark), "the sent message comes back as a message in the open chat");
	m = msg_with(mark, "hello from echat");
	check(m && (m->mflags & ECN_MSG_OUT) && !strcmp(m->mchat, GENERAL), "marked out, in its chat");
	pump(1500, 0, 0);
	check(count_msgs(mark, "hello from echat") == 1, "the gateway's echo adds no second line");
	m = chat_row(mark, "#general");
	check(m && !strcmp(m->chat.preview, "hello from echat") && !(m->chat.flags & ECN_CHAT_READONLY), "the row's preview is it, still writable");
	/* a reply: the quote line first, then the text */
	mark = nrec;
	check(net->send_text(ac, GENERAL, "600000000000000002", "a reply from echat") == ECN_OK, "a reply to a message");
	check(pump(5000, p_reply, mark), "it comes back");
	m = msg_with(mark, "a reply from echat");
	check(m && !strcmp(m->mreply, "600000000000000002") && !strcmp(m->mtext, "a reply from echat"),
	      "as a reply: reply_to is the message answered (it is in the open chat's history, so no quote line)");
	pump(1000, 0, 0);
	check(count_type(mark, ECN_EV_ERROR) == 0, "no alert");
	net->destroy(ac);
	check_log();
}

static void hebrew(void)
{
	int mark;
	mark = ready_open();
	check(net->send_text(ac, GENERAL, "", HEB) == ECN_OK, "Hebrew text accepted");
	check(pump(5000, p_heb, mark), "it comes back byte for byte (UTF-8 intact)");
	mark = nrec;
	check(net->send_text(ac, GENERAL, "", TRICKY) == ECN_OK, "quotes, backslash, control byte, newline, braces and an emoji accepted");
	check(pump(5000, p_tricky, mark), "they come back as typed");
	{	/* 2000 two-byte letters: 4000 bytes but 2000 characters, so it goes */
		static char big[4100];
		int i;
		for (i = 0; i < 2000; i++)
			memcpy(big + 2 * i, "\xd7\x90", 2);
		big[4000] = 0;
		mark = nrec;
		check(net->send_text(ac, GENERAL, "", big) == ECN_OK, "2000 Hebrew letters (4000 bytes) are within the limit");
		pump(5000, 0, 0);
		check(count_type(mark, ECN_EV_MESSAGE) == 1 && count_type(mark, ECN_EV_ERROR) == 0, "and arrive");
	}
	net->destroy(ac);
	check_log();
}

static void toolong(void)
{
	static char big[2100];
	int mark;
	mark = ready_open();
	memset(big, 'x', 2001);
	big[2001] = 0;
	mark = nrec;
	check(net->send_text(ac, GENERAL, "", big) == ECN_E_NOTSUP, "2001 characters: refused, so the text stays in the field");
	check(pump(500, p_two_status, mark) && count_status(mark, "Too long for Discord: 2001") == 1, "a clear status says how many");
	check(count_type(mark, ECN_EV_ERROR) == 0 && count_type(mark, ECN_EV_MESSAGE) == 0, "no alert, nothing sent or cut");
	big[2000] = 0;
	check(net->send_text(ac, GENERAL, "", big) == ECN_OK, "2000 go");
	check(pump(5000, 0, 0) == 0 && count_type(mark, ECN_EV_MESSAGE) == 1, "and arrive whole");
	net->destroy(ac);
	check_log();
}

static int p_row_ro(int from)
{
	REC *g = chat_row(from, "#general");
	return g && (g->chat.flags & ECN_CHAT_READONLY);
}

static void send403(void)
{
	int mark;
	REC *g;
	mark = ready_open();
	mark = nrec;
	check(net->send_text(ac, GENERAL, "", "not allowed") == ECN_OK, "accepted for sending");
	check(pump(5000, p_row_ro, mark), "a 403: the row turns read only");
	check(count_status(mark, "Discord: the bot may not post") == 1, "with one short status line");
	check(count_type(mark, ECN_EV_ERROR) == 0 && count_type(mark, ECN_EV_MESSAGE) == 0, "no alert, no message");
	g = chat_row(mark, "#hardware");
	check(!g || !(g->chat.flags & ECN_CHAT_READONLY), "other channels stay writable");
	mark = nrec;
	check(net->send_text(ac, GENERAL, "", "again") == ECN_E_NOTSUP, "a second try is refused at once");
	pump(300, 0, 0);
	check(count_status(mark, "Discord: the bot may not post") == 1 && count_type(mark, ECN_EV_ERROR) == 0, "one status again, still no alert");
	net->destroy(ac);
	check_log();
}

static void send429(void)
{
	int mark;
	mark = ready_open();
	mark = nrec;
	check(net->send_text(ac, GENERAL, "", "hello from echat") == ECN_OK, "accepted");
	check(pump(5000, p_wait, mark), "a 429 on the POST: ECN_EV_WAIT (not an alert)");
	check(pump(6000, p_hello, mark), "the message goes after retry_after and is shown");
	pump(1000, 0, 0);
	check(count_msgs(mark, "hello from echat") == 1 && count_type(mark, ECN_EV_ERROR) == 0, "once, no alert");
	net->destroy(ac);
	check_log();
}

/* ---- photos ---- */
static int p_photo(int from) { return count_type(from, ECN_EV_PHOTO) > 0; }
static int p_photo2(int from) { return count_type(from, ECN_EV_PHOTO) > 1; }
static REC *photo_ev(int from, int nth)
{
	int i;
	for (i = from; i < nrec; i++)
		if (rec[i].type == ECN_EV_PHOTO && nth-- == 0)
			return &rec[i];
	return 0;
}
#define PHOTO_MSG "600000000000000011"
#define PDF_MSG "600000000000000013"

static void open_hardware(void)
{
	int mark;
	start();
	sign_in("fake-bot-token");
	check(pump(5000, p_online, 0) && pump(3000, p_rows2, 0), "online, with its rows");
	mark = nrec;
	net->open(ac, HARDWARE, "", 40);
	check(pump(5000, p_page, mark), "#hardware open");
}

static void photo(void)
{
	int mark;
	REC *p;
	open_hardware();
	mark = nrec;
	check(net->get_photo(ac, HARDWARE, PHOTO_MSG, 0) == ECN_OK, "get_photo accepted");
	check(net->get_photo(ac, HARDWARE, PHOTO_MSG, 0) == ECN_OK, "asked again: the same wish");
	check(pump(6000, p_photo, mark), "the photo's bytes come (ECN_EV_PHOTO)");
	pump(500, 0, 0);
	p = photo_ev(mark, 0);
	check(p && count_type(mark, ECN_EV_PHOTO) == 1 && !strcmp(p->mchat, HARDWARE) && !strcmp(p->mid, PHOTO_MSG) && p->pcode == 0, "for that message, once");
	check(p && p->plen == 802 && p->pdata[0] == 0xff && p->pdata[1] == 0xd8 && p->pdata[2] == 0xff, "a JPEG (the media proxy's, ?format=jpeg)");
	mark = nrec;
	check(net->get_photo(ac, HARDWARE, PHOTO_MSG, 1) == ECN_OK && pump(6000, p_photo, mark), "the big one");
	p = photo_ev(mark, 0);
	check(p && p->pcode == 1 && p->plen == 802, "code 1, and handed over by take_data (then free_data)");
	check(count_type(0, ECN_EV_ERROR) == 0, "no alert");
	net->destroy(ac);
	check_log();
}

static void photo_fallback(void)
{
	int mark;
	REC *p;
	open_hardware();
	mark = nrec;
	net->get_photo(ac, HARDWARE, PHOTO_MSG, 0);
	check(pump(8000, p_photo, mark), "the proxy refuses (404): the original comes");
	p = photo_ev(mark, 0);
	check(p && p->plen > 100 && !memcmp(p->pdata, "\x89PNG", 4), "a PNG, as it was uploaded");
	check(count_type(0, ECN_EV_ERROR) == 0, "no alert");
	net->destroy(ac);
	check_log();
}

/* ---- pictures: a server's icon and a direct message's avatar, from the CDN without the token ---- */
#define ICON_G "4f1c2a9e7b3d5a60918273645f0e1d2c"
#define ICON_U "b7e0d3c4a5961827f0e1d2c3b4a59687"
#define DM_CH "700000000000000099"
static int p_icon(int from) { return count_type(from, ECN_EV_ICON) > 0; }
static int p_icon2(int from) { return count_type(from, ECN_EV_ICON) > 1; }
static int p_dm_icon(int from)
{
	REC *r = chat_row(from, "Falcon Fan");
	return r && r->chat.icon[0];
}
static REC *icon_ev(int from, int nth)
{
	int i;
	for (i = from; i < nrec; i++)
		if (rec[i].type == ECN_EV_ICON && nth-- == 0)
			return &rec[i];
	return 0;
}

static void icons(void)
{
	int mark;
	REC *r, *p;
	start();
	sign_in("fake-bot-token");
	check(pump(5000, p_online, 0) && pump(3000, p_rows2, 0), "online, with its rows");
	r = chat_row(0, "#hardware");
	check(r && !strcmp(r->chat.gid, "800000000000000001") && !strcmp(r->chat.gicon, ICON_G) && !r->chat.icon[0],
	      "a channel's row carries its server's id and icon version, and has no picture of its own");
	r = chat_row(0, "Retro Lab");
	check(r && !r->chat.gicon[0], "a server without an icon: none");
	check(pump(6000, p_dm_icon, 0), "the direct message's row carries the other side's avatar version");
	r = chat_row(0, "Falcon Fan");
	check(r && !strcmp(r->chat.icon, ICON_U) && !r->chat.gid[0], "its version is the avatar's hash");
	mark = nrec;
	check(net->get_icon && net->get_icon(ac, ECN_ICON_SERVER, "800000000000000001") == ECN_OK, "get_icon (a server) accepted");
	check(net->get_icon(ac, ECN_ICON_CHAT, DM_CH) == ECN_E_NOTYET, "one at a time: the second waits");
	check(pump(6000, p_icon, mark), "the server's icon comes (ECN_EV_ICON)");
	p = icon_ev(mark, 0);
	check(p && p->pcode == ECN_ICON_SERVER && !strcmp(p->mchat, "800000000000000001") && !strcmp(p->hint, ICON_G), "for that server, with its version");
	check(p && p->plen > 100 && p->pdata[0] == 0xff && p->pdata[1] == 0xd8, "a JPEG");
	mark = nrec;
	check(net->get_icon(ac, ECN_ICON_CHAT, DM_CH) == ECN_OK, "get_icon (the direct message) accepted");
	check(pump(6000, p_icon, mark), "the avatar comes");
	p = icon_ev(mark, 0);
	check(p && p->pcode == ECN_ICON_CHAT && !strcmp(p->mchat, DM_CH) && !strcmp(p->hint, ICON_U) && p->plen > 100, "its bytes, its version");
	mark = nrec;
	check(net->get_icon(ac, ECN_ICON_SERVER, "800000000000000002") == ECN_OK && pump(6000, p_icon, mark), "a server with no icon is answered");
	p = icon_ev(mark, 0);
	check(p && p->plen == -1 && p->text[0], "no data, and why");
	check(net->get_icon(ac, ECN_ICON_CHAT, "x/y") == ECN_E_STATE, "a bad id is refused");
	(void)p_icon2;
	check(count_type(0, ECN_EV_ERROR) == 0, "no alert");
	net->destroy(ac);
	check_log();
}

static void photo_fail(void)
{
	int mark;
	REC *p;
	open_hardware();
	mark = nrec;
	net->get_photo(ac, HARDWARE, PDF_MSG, 0);
	net->get_photo(ac, HARDWARE, "600000000000000099", 0);
	check(net->get_photo(ac, "x/y", PDF_MSG, 0) == ECN_E_STATE, "a bad chat id is refused");
	check(pump(8000, p_photo2, mark), "two answers");
	p = photo_ev(mark, 0);
	check(p && p->plen == -1 && strstr(p->text, "no picture"), "a message without a picture: no data, and why");
	p = photo_ev(mark, 1);
	check(p && p->plen == -1 && strstr(p->text, "could not be fetched"), "an unknown message: no data, and why");
	check(count_type(mark, ECN_EV_ERROR) == 0, "no alert");
	net->destroy(ac);
	check_log();
}

static int p_photo_msg(int from)
{
	int i;
	for (i = from; i < nrec; i++)
		if (rec[i].type == ECN_EV_MESSAGE && rec[i].mkind == ECN_KIND_PHOTO && (rec[i].mflags & ECN_MSG_OUT))
			return 1;
	return 0;
}

static void sendphoto(void)
{
	int mark, i;
	const char *jpg = getenv("DCLIVE_JPEG");
	static unsigned char want[4096];
	long wn = 0;
	REC *m = 0, *p;
	FILE *f;
	if (!jpg) {
		check(0, "DCLIVE_JPEG (a JPEG file) is set");
		return;
	}
	f = fopen(jpg, "rb");
	if (f) {
		wn = (long)fread(want, 1, sizeof want, f);
		fclose(f);
	}
	mark = ready_open();
	check(net->send_photo(ac, GENERAL, "/nonexistent/photo.jpg", "") == ECN_E_STATE, "a file that can't be read: refused");
	check(net->send_photo(ac, GENERAL, "big.jpg", "") == ECN_E_NOTSUP, "9 MB: refused, with its words");
	mark = nrec;
	check(net->send_photo(ac, RULES, jpg, "no") == ECN_E_NOTSUP, "a read only channel: refused at once");
	{
		static char big[2100];
		memset(big, 'x', 2001);
		check(net->send_photo(ac, GENERAL, jpg, big) == ECN_E_NOTSUP, "a caption of 2001 characters: refused");
	}
	pump(300, 0, 0);
	check(count_status(mark, "Too big for EChat") == 1 && count_status(mark, "Discord: the bot may not post") == 1 &&
	      count_status(mark, "Too long for Discord") == 1, "each with a status line");
	mark = nrec;
	check(net->send_photo(ac, GENERAL, jpg, HEB) == ECN_OK, "a photo with a Hebrew caption accepted");
	check(net->send_photo(ac, GENERAL, jpg, "again") == ECN_E_NOTYET, "a second at once waits");
	check(pump(8000, p_photo_msg, mark), "the sent photo comes back as a photo message");
	for (i = mark; i < nrec; i++)
		if (rec[i].type == ECN_EV_MESSAGE && rec[i].mkind == ECN_KIND_PHOTO)
			m = &rec[i];
	check(m && m->mw == 64 && m->mh == 48 && !strcmp(m->mtext, HEB) && (m->mflags & ECN_MSG_OUT), "its size and its caption (Hebrew intact), marked out");
	pump(800, 0, 0);
	check(count_type(mark, ECN_EV_MESSAGE) == 1, "once (the gateway's echo adds nothing)");
	if (m) {
		char mid[48];
		snprintf(mid, sizeof mid, "%s", m->mid);
		mark = nrec;
		net->get_photo(ac, GENERAL, mid, 0);
		check(pump(6000, p_photo, mark), "get_photo of the sent photo");
		p = photo_ev(mark, 0);
		check(p && wn > 0 && p->plen == wn && !memcmp(p->pdata, want, (size_t)wn), "the bytes uploaded come back byte for byte");
	}
	check(count_type(0, ECN_EV_ERROR) == 0, "no alert");
	net->destroy(ac);
	check_log();
}


/* ---- the person's own account (the stand-in with --user) ---- */

#define UDM "700000000000000099"
#define UGDM "700000000000000098"
#define UGDM2 "700000000000000097"
#define UTOK "fake-user-token"

static int count_err(int from, const char *has)
{
	int i, n = 0;
	for (i = from; i < nrec; i++)
		n += rec[i].type == ECN_EV_ERROR && strstr(rec[i].text, has) != 0;
	return n;
}
static int p_check_err(int from) { return count_err(from, "wants a check") > 0; }
static int p_ugen_unread2(int from)
{
	REC *g = chat_row(from, "#general");
	return g && g->chat.unread == 2;
}
static int p_usent(int from) { return msg_with(from, "sent as myself") != 0; }

static void user_basic(void)
{
	REC *r, *d, *g2;
	int mark, i, groups = 0;
	start();
	check(pump(2000, p_token, 0), "no token yet: the sign-in asks for one");
	mark = nrec;
	check(net->sign_in(ac, ECN_ASK_TOKEN, "me@example.com-and-a-long-password") == ECN_OK && pump(300, p_token, mark), "an e-mail address asks again");
	check(strstr(rec[nrec - 1].hint, "password") != 0, "and says a password won't do");
	mark = nrec;
	check(net->sign_in(ac, ECN_ASK_TOKEN, "short") == ECN_OK && pump(300, p_token, mark) && strstr(rec[nrec - 1].hint, "account token"), "a short one: not an account token");
	mark = nrec;
	net->sign_in(ac, ECN_ASK_TOKEN, "\"" UTOK "\"");	/* (copied with its quotes) */
	check(pump(5000, p_online, mark), "Online after the token, quotes taken off (HELLO, IDENTIFY, READY)");
	check(pump(2500, p_rows2, mark), "rows come");
	pump(500, 0, 0);
	d = chat_row(mark, "Falcon Fan");
	r = chat_row(mark, "Atari club");
	g2 = chat_row(mark, "ST Tinkerer, Blitter Bob");
	check(d && r && g2, "a direct message, a named group chat and an unnamed one (its members' names)");
	check(d && !strcmp(d->chat.id, UDM) && !d->chat.guild[0] && !(d->chat.flags & ECN_CHAT_READONLY), "the DM: no server, writable");
	check(d && d->chat.unread == 2, "its unread: the two mentions of the read state");
	check(r && r->chat.unread == 1, "a group chat never read: unread 1");
	check(g2 && g2->chat.unread == 0, "no read state entry: not unread");
	r = chat_row(mark, "#general");
	check(r && !strcmp(r->chat.guild, "Studio Atari") && !strcmp(r->chat.category, "Text") && (r->chat.flags & ECN_CHAT_GROUP), "a server channel: the guild's name from properties, its category");
	check(r && r->chat.unread == 1 && !(r->chat.flags & ECN_CHAT_READONLY), "#general: one unread against the read state, writable (no permission maths)");
	r = chat_row(mark, "#hardware");
	check(r && r->chat.unread == 0, "#hardware: read");
	for (i = mark; i < nrec; i++)
		if (rec[i].type == ECN_EV_CHAT && !rec[i].chat.guild[0])
			groups++;
	check(groups >= 3, "the direct chats come as rows");
	/* a direct message's history */
	mark = nrec;
	check(net->open(ac, UDM, "", 40) == ECN_OK && pump(5000, p_page, mark), "open the DM");
	check(count_type(mark, ECN_EV_MESSAGE) == 2 && msg_with(mark, "Hi, this is") && msg_with(mark, "Saturday"), "its two messages");
	check(msg_with(mark, "Saturday") && !strcmp(msg_with(mark, "Saturday")->msender, "Falcon Fan"), "from the other person, named");
	d = chat_row(mark, "Falcon Fan");
	check(d && d->chat.unread == 0, "opening clears its unread");
	/* the server channel, the pushed message and a send as myself */
	mark = nrec;
	check(net->open(ac, GENERAL, "", 40) == ECN_OK && pump(5000, p_page, mark), "open #general");
	check(net->send_text(ac, GENERAL, "", "sent as myself") == ECN_OK, "send_text");
	check(pump(6000, p_usent, mark), "it comes back from the POST");
	r = msg_with(mark, "sent as myself");
	check(r && (r->mflags & ECN_MSG_OUT), "marked out (the account's own id came from READY)");
	pump(1500, 0, 0);
	check(count_msgs(mark, "sent as myself") == 1, "the gateway's echo adds no second line");
	check(count_type(0, ECN_EV_ERROR) == 0, "no alert");
	net->destroy(ac);
	{	/* the token kept is the account's own file, not the bot's */
		long len;
		char *t = h_load("DCUTOKEN", &len), *b = h_load("DCTOKEN", &len);
		check(t != 0 && b == 0, "kept under its own name (DCUTOKEN), the bot's token file untouched");
		free(t);
		free(b);
	}
	check_log();
}

static int p_ugen2(int from) { return p_ugen_unread2(from); }

static void user_push(void)
{
	start();
	sign_in(UTOK);
	check(pump(8000, p_ugen2, 0), "a pushed message in a chat that is not open: the row's unread goes from 1 to 2");
	net->destroy(ac);
	check_log();
}

static void user_bad(void)
{
	int mark;
	start();
	sign_in("wrong-token-that-is-long-enough");	/* long enough to be tried: Discord does not know it */
	mark = nrec;
	check(pump(6000, p_token, mark), "Discord closes 4004: the token is asked for again");
	{
		int k, hint = 0;
		for (k = mark; k < nrec; k++)
			hint |= rec[k].type == ECN_EV_SIGNIN && strstr(rec[k].hint, "did not accept") != 0;
		check(hint && count_type(mark, ECN_EV_ERROR) == 0, "with a hint, not an alert");
	}
	{
		long len;
		char *t = h_load("DCUTOKEN", &len);
		check(!t || (len == 1 && t[0] == '-'), "the refused token is not kept");
		free(t);
	}
	mark = nrec;
	net->sign_in(ac, ECN_ASK_TOKEN, UTOK);
	check(pump(6000, p_online, mark), "the right one goes online");
	net->destroy(ac);
	check_log();
}

static void user_invalid(void)
{
	int mark;
	start();
	sign_in(UTOK);
	mark = nrec;
	check(pump(40000, p_check_err, mark), "an account that is never given a session: after three tries, an alert");
	check(count_err(mark, "discord.com") == 1, "that says what to do (a check, on discord.com)");
	pump(7000, 0, 0);
	check(count_err(0, "wants a check") == 1, "once, and no more IDENTIFYs");
	check(find_status(0, "Online") < 0, "never Online");
	net->destroy(ac);
	check_log();
}

static void user_check(void)
{
	int mark;
	start();
	sign_in(UTOK);
	check(pump(5000, p_online, 0), "online");
	pump(2500, p_rows2, 0);
	mark = nrec;
	check(net->send_text(ac, GENERAL, "", "wants a check") == ECN_OK, "a send");
	check(pump(8000, p_check_err, mark), "the answer asks for a check: one alert saying so");
	pump(1500, 0, 0);
	{
		REC *r = chat_row(mark, "#general");
		check(!r || !(r->chat.flags & ECN_CHAT_READONLY), "the row does not turn read only");
	}
	mark = nrec;
	check(net->send_text(ac, GENERAL, "", "again") == ECN_OK, "a second send");
	pump(4000, 0, 0);
	check(count_err(mark, "wants a check") == 0, "no second alert in the session");
	net->destroy(ac);
	check_log();
}

static void user_big(void)
{
	int mark = 0;
	REC *d;
	start();
	sign_in(UTOK);
	check(pump(8000, p_online, 0), "online though READY is too big for the buffer");
	check(pump(8000, p_rows2, 0) || chat_row(0, "Falcon Fan") != 0, "the direct messages come by REST");
	pump(1500, 0, 0);
	d = chat_row(mark, "Falcon Fan");
	check(d && !strcmp(d->chat.id, UDM), "the direct message is a row");
	check(chat_row(mark, "#general") == 0, "the servers are not shown");
	check(find_status(0, "Online: too much data for servers") >= 0, "and a status line says so");
	check(count_type(0, ECN_EV_ERROR) == 0, "no alert");
	check(strstr(logbuf, "ready too big") != 0, "the log says the READY was skipped");
	/* its id was fetched: a message of ours is marked out */
	net->destroy(ac);
	check_log();
}

static int p_limit(int from)
{
	int i;
	for (i = from; i < nrec; i++)
		if (rec[i].type == ECN_EV_STATUS && !strncmp(rec[i].text, "Online: ", 8) && strstr(rec[i].text, "don't fit"))
			return 1;
	return 0;
}

static void user_limit(void)
{
	int i, rows = 0, gd = 0, dm = 0, mark;
	char seen[40][40];
	start();
	sign_in(UTOK);
	check(pump(8000, p_online, 0), "online");
	check(pump(6000, p_limit, 0), "a status line says that servers and chats don't fit");
	pump(1500, 0, 0);
	for (i = 0; i < nrec; i++)
		if (rec[i].type == ECN_EV_CHAT) {
			rows++;
			if (!rec[i].chat.guild[0])
				dm++;
			else {
				int k, f = 0;
				for (k = 0; k < gd && !f; k++)
					f = !strcmp(seen[k], rec[i].chat.guild);
				if (!f && gd < 40)
					snprintf(seen[gd++], sizeof seen[0], "%s", rec[i].chat.guild);
			}
		}
	printf("     %d rows, %d direct, %d servers\n", rows, dm, gd);
	check(rows <= 256 && rows >= 200, "the table is full, no more than 256 rows");
	check(dm == 3, "the direct chats first (all three)");
	check(chat_row(0, "#general") == 0, "the servers with the oldest messages are the ones left out");
	{
		int newest = 0;
		for (i = 0; i < nrec; i++)
			newest |= rec[i].type == ECN_EV_CHAT && !strcmp(rec[i].chat.guild, "Extra 30");
		check(newest, "the server with the newest messages is shown");
	}
	mark = nrec;
	check(net->open(ac, UDM, "", 40) == ECN_OK && pump(5000, p_page, mark), "a chat still opens");
	net->destroy(ac);
	check_log();
}

static void user_scenario(const char *sc)
{
	if (!strcmp(sc, "user")) user_basic();
	else if (!strcmp(sc, "userpush")) user_push();
	else if (!strcmp(sc, "userbad")) user_bad();
	else if (!strcmp(sc, "userinvalid")) user_invalid();
	else if (!strcmp(sc, "usercheck") || !strcmp(sc, "usercaptcha")) user_check();
	else if (!strcmp(sc, "userbig")) user_big();
	else if (!strcmp(sc, "userlimit")) user_limit();
	else {
		fprintf(stderr, "no scenario %s\n", sc);
		fails++;
	}
}

int main(int argc, char **argv)
{
	const char *sc;
	if (argc < 3) {
		fprintf(stderr, "usage: dclive PORT SCENARIO\n");
		return 2;
	}
	port = (unsigned short)atoi(argv[1]);
	sc = argv[2];
	{
		size_t k = strlen(sc);
		if (k > 6 && !strcmp(sc + k - 6, "-plain")) {
			static char b[32];
			snprintf(b, sizeof b, "%.*s", (int)(k - 6), sc);
			sc = b;
			plain = 1;
		}
	}
	snprintf(server, sizeof server, "127.0.0.1:%u", port);
	net = ecn_find("discord");
	if (!net) {
		printf("FAIL no discord network registered\n");
		return 1;
	}
	user = !strncmp(sc, "user", 4);
	if (!strcmp(sc, "basic")) basic();
	else if (user) user_scenario(sc);
	else if (!strcmp(sc, "push") || !strcmp(sc, "zlib")) push();
	else if (!strcmp(sc, "resume") || !strcmp(sc, "zlibresume")) resume();
	else if (!strcmp(sc, "invalid")) invalid();
	else if (!strcmp(sc, "invalidtrue")) invalid_true();
	else if (!strcmp(sc, "fatal")) fatal();
	else if (!strcmp(sc, "photo")) photo();
	else if (!strcmp(sc, "photofallback")) photo_fallback();
	else if (!strcmp(sc, "photofail")) photo_fail();
	else if (!strcmp(sc, "icons")) icons();
	else if (!strcmp(sc, "sendphoto")) sendphoto();
	else if (!strcmp(sc, "perms")) perms();
	else if (!strcmp(sc, "permchan")) permchan();
	else if (!strcmp(sc, "permrole")) permrole();
	else if (!strcmp(sc, "nomember")) nomember();
	else if (!strncmp(sc, "reconn", 6)) reconn();
	else if (!strcmp(sc, "zlibbig") || !strcmp(sc, "zlibbad")) zfallback();
	else if (!strcmp(sc, "badtoken")) badtoken();
	else if (!strcmp(sc, "kept")) kept_run();
	else if (!strcmp(sc, "big")) big();
	else if (!strcmp(sc, "pad")) pad();
	else if (!strcmp(sc, "limit")) limit();
	else if (!strcmp(sc, "noack")) noack();
	else if (!strcmp(sc, "send")) send_ok();
	else if (!strcmp(sc, "hebrew")) hebrew();
	else if (!strcmp(sc, "toolong")) toolong();
	else if (!strcmp(sc, "send403")) send403();
	else if (!strcmp(sc, "send429")) send429();
	else {
		fprintf(stderr, "no scenario %s\n", sc);
		return 2;
	}
	if (getenv("DCLIVE_LOG"))
		printf("--- the adapter's log ---\n%s", logbuf);
	printf("%s: %d failure(s)\n", sc, fails);
	return fails;
}
