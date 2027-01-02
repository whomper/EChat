/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * mtplive.c - the live check from the build machine, on Telegram's TEST data
 * centers only: EChat's Telegram adapter (src/net/telegram/tg_net.c) driven
 * as the Atari's window drives it, through net.h, with non-blocking sockets
 * for the host's connections and step() given 20 ms slices:
 *   1. a fresh start: the auth key made in slices, kept (in memory here),
 *      then the session checked (get_future_salts, ping) until "Online";
 *   2. a second start with the kept key: "Online" without a key exchange.
 * Nothing is signed in without an api_id. With one (TG_API_ID and
 * TG_API_HASH from the environment, never printed; the stand-in's made-up
 * pair under make itest) it signs in as a user would: a test number
 * (99966 2 xxxx, DC 2's), a wrong code first, then the right one (22222), a
 * name if the account is new; the second start finds itself signed in. The transport is MTProto's HTTP one by default (this container
 * passes only HTTP); MTPLIVE_TRANSPORT=tcp tries the TCP one.
 * MTPLIVE_KEYONLY with MTPLIVE_KEPT=1 goes on to the kept key's start too.
 * usage: mtplive [DC_IP]   (default: test DC 2, 149.154.167.40)
 * Built with -DTG_STANDIN (build/itest_live) and MTPLIVE_STANDIN=1 it runs
 * against tests/standin's stand-in DC at DC_IP:PORT (make itest).
 */
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "../../src/net/net.h"
#include "../../src/net/telegram/tg_link.h"

static unsigned long ms_now(void)
{
	struct timeval tv;
	gettimeofday(&tv, 0);
	return (unsigned long)(tv.tv_sec * 1000UL + tv.tv_usec / 1000);
}

static int64_t now_s(void)
{
	/* MTPLIVE_CLOCK_OFF=s: a clock that is off (an Atari's in local time) */
	if (getenv("MTPLIVE_CLOCK_OFF"))
		return (int64_t)time(0) + strtol(getenv("MTPLIVE_CLOCK_OFF"), 0, 10);
	return (int64_t)time(0);
}

static int h_open(const char *host, int port)
{
	struct addrinfo hints, *ai;
	char ps[8];
	int s;
	memset(&hints, 0, sizeof hints);
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	snprintf(ps, sizeof ps, "%d", port);
	if (getaddrinfo(host, ps, &hints, &ai))
		return -1;
	s = socket(AF_INET, SOCK_STREAM, 0);
	if (s < 0) {
		freeaddrinfo(ai);
		return -1;
	}
	fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK);
	if (connect(s, ai->ai_addr, ai->ai_addrlen) && errno != EINPROGRESS) {
		close(s);
		s = -1;
	}
	freeaddrinfo(ai);
	return s;
}

static long h_read(int h, void *b, long max)
{
	ssize_t k = recv(h, b, (size_t)max, 0);
	if (k > 0 && getenv("MTPLIVE_TRACE"))
		fprintf(stderr, "  trace %lu ms: socket %d read %ld\n", ms_now(), h, (long)k);
	if (k > 0)
		return k;
	if (k == 0)
		return -1;
	return errno == EAGAIN || errno == EWOULDBLOCK || errno == ENOTCONN || errno == EINPROGRESS ? 0 : -1;
}

static long h_write(int h, const void *b, long n)
{
	ssize_t k = send(h, b, (size_t)n, MSG_NOSIGNAL);
	if (k > 0 && getenv("MTPLIVE_TRACE"))
		fprintf(stderr, "  trace %lu ms: socket %d wrote %ld\n", ms_now(), h, (long)k);
	if (k >= 0)
		return k;
	return errno == EAGAIN || errno == EWOULDBLOCK || errno == ENOTCONN || errno == EINPROGRESS ? 0 : -1;
}

static void h_close(int h)
{
	close(h);
}

/* the kept files, in memory: the second start finds what the first kept (a key a DC, the account's DC) */
#define KEPT 8
static char kept_name[KEPT][16];
static unsigned char kept[KEPT][512];
static long kept_len[KEPT];

static int kept_slot(const char *name, int make)
{
	int i;
	for (i = 0; i < KEPT; i++)
		if (kept_len[i] && !strcmp(kept_name[i], name))
			return i;
	for (i = 0; make && i < KEPT; i++)
		if (!kept_len[i])
			return i;
	return -1;
}

static char *h_load(const char *name, long *len)
{
	char *b;
	int i = kept_slot(name, 0);
	if (i < 0)
		return 0;
	b = malloc((size_t)kept_len[i]);
	memcpy(b, kept[i], (size_t)kept_len[i]);
	*len = kept_len[i];
	return b;
}

static int h_save(const char *name, const void *d, long len)
{
	int i = kept_slot(name, 1);
	if (i < 0 || len > (long)sizeof kept[i] || len <= 0)
		return -1;
	snprintf(kept_name[i], sizeof kept_name[i], "%s", name);
	memcpy(kept[i], d, (size_t)len);
	kept_len[i] = len;
	return 0;
}

/* a file to send (a photo): its size, a part of it */
static long h_file_size(const char *path)
{
	FILE *f = fopen(path, "rb");
	long n;
	if (!f)
		return -1;
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	fclose(f);
	return n;
}

static long h_file_read(const char *path, long off, void *buf, long n)
{
	FILE *f = fopen(path, "rb");
	long k;
	if (!f)
		return -1;
	fseek(f, off, SEEK_SET);
	k = (long)fread(buf, 1, (size_t)n, f);
	fclose(f);
	return k;
}

static void h_log(const char *l)
{
	printf("  log: %s\n", l);
}

static const char *server;
static const char *h_setting(const char *name)
{
	const char *v;
	if (!strcmp(name, "test"))	/* MTPLIVE_MAIN=1: Telegram's own DCs (with MTPLIVE_KEYONLY: no account touched) */
		return getenv("MTPLIVE_STANDIN") || getenv("MTPLIVE_MAIN") ? "0" : "1";
	if (!strcmp(name, "transport"))
		return (v = getenv("MTPLIVE_TRANSPORT")) ? v : "http";
	if (!strcmp(name, "server"))
		return server;
	if (!strcmp(name, "standin"))		/* a stand-in DC (make itest): its own key, in a -DTG_STANDIN build */
		return (v = getenv("MTPLIVE_STANDIN")) ? v : "";
	/* from the environment only, never printed; the stand-in takes any pair */
	if (!strcmp(name, "api_id"))
		return getenv("MTPLIVE_STANDIN") ? "12345" : (v = getenv("TG_API_ID")) ? v : "";
	if (!strcmp(name, "api_hash"))
		return getenv("MTPLIVE_STANDIN") ? "0123456789abcdef0123456789abcdef" : (v = getenv("TG_API_HASH")) ? v : "";
	if (!strcmp(name, "app_version"))
		return "mtplive";
	return "";
}

static char phone[16];
static int signed_in, wrong_given, asked_name, rows, rows_right, msgs, msgs_right, sent_back, answered, qr_seen;
static int icons_asked, icons_ok, icons_wrong;
static char icons_ver[16][2][48];
static int by_qr, away, by_pw, pw_asked, pw_wrong, photos_asked, photos_ok, photo_big, named, waited, photo_failed, muted_seen, pinned_seen, set_asked, out_asked, out_seen, phone_after_out, photo_sent, sent_shown, ops_asked, gone_seen, link_step, link_seen, links_ok, find_step, found_n, found_mine, found_end;			/* MTPLIVE_QR=1: sign in by the QR code, not the number */

/* MTPLIVE_PAGING=1 (the stand-in's long list, standin.many()): the chat list paged to its end, the
   channels (one read-only, one the account runs) and the pen pal's long chat paged to its start */
#define PG_MAX 400
static char pg_ids[PG_MAX][ECN_ID];
static int pg_n, pg_dups, pg_pages, pg_end, pg_phase, pg_ro_ok, pg_admin_ok, pg_refused, pg_posted, pg_post_back,
	   pg_live, pg_hist_dups, pg_hist_pages, pg_start, pg_newer[2], pg_newer_ok, pg_sender, pg_nasked, pg_ads, pg_ad_ok;
static unsigned char pg_hist[PG_MAX + 1];
static long pg_oldest;

static const ECN_HOST host = { h_open, h_read, h_write, h_close, ms_now, now_s, h_load, h_save, h_log, h_setting, 0, h_file_size, h_file_read, 0 };

/* one start, until Online and what follows it, or an error; 0 when it got there */
static int run(const char *what, unsigned long limit_ms)
{
	const ECN_NET *t = ecn_find("telegram");
	ECN *n = t->create(&host);
	ECN_EVENT ev;
	unsigned long t0 = ms_now(), longest = 0, last;
	int online = 0, done = 0, steps = 0;
	unsigned long listed = 0;
	int phase = 0;
	int think_ask = 0;		/* MTPLIVE_THINK_MS: an answer held back */
	const char *think_give = 0;
	unsigned long think_at = 0;
	/* nothing more for this long: on HTTP a call may wait behind the long poll */
	unsigned long quiet = h_setting("transport")[0] == 'h' ? 6000 : 1500;
	printf("%s\n", what);
	t->start(n);
	while (!done && ms_now() - t0 < limit_ms) {
		last = ms_now();
		t->step(n, 20);
		steps++;
		if (think_give && ms_now() - think_at >= strtoul(getenv("MTPLIVE_THINK_MS"), 0, 10)) {
			/* the user's answer, after a while to think (MTPLIVE_THINK_MS) */
			printf("  sign-in answered after %lu ms of thinking\n", ms_now() - think_at);
			if (t->sign_in(n, think_ask, think_give) != ECN_OK)
				printf("  sign_in refused\n");
			think_give = 0;
		}
		if (ms_now() - last > longest)
			longest = ms_now() - last;
		while (t->poll(n, &ev)) {
			if (ev.type == ECN_EV_STATUS) {
				printf("  status (%5lu ms): %s\n", ms_now() - t0, ev.text);
				out_seen += out_asked && !strcmp(ev.text, "Signed out");
				online |= !strcmp(ev.text, "Online");
				if (online && getenv("MTPLIVE_KEYONLY") && !getenv("MTPLIVE_KEPT")) {	/* the key made and the session up: no more */
					printf("key only: online, nothing asked of an account\n");
					exit(0);
				}
			} else if (ev.type == ECN_EV_CHAT) {
				char when[16];
				time_t tt = (time_t)ev.chat.time;
				strftime(when, sizeof when, "%H:%M", localtime(&tt));
				printf("  chat %-8s %-14s %5s %s%s(%d) %s\n", ev.chat.id, ev.chat.title, when,
				       ev.chat.flags & ECN_CHAT_PINNED ? "pinned " : "",
				       ev.chat.flags & ECN_CHAT_GROUP ? "group " : "", ev.chat.unread, ev.chat.preview);
				rows++;
				listed = ms_now();
				/* MTPLIVE_ICONS: each row with a picture asks for it (the stand-in's profile photos) */
				if (getenv("MTPLIVE_ICONS") && ev.chat.icon[0] && icons_asked < 16 &&
				    t->get_icon(n, ECN_ICON_CHAT, ev.chat.id) == ECN_OK) {
					snprintf(icons_ver[icons_asked][0], 48, "%s", ev.chat.id);
					snprintf(icons_ver[icons_asked][1], 48, "%s", ev.chat.icon);
					icons_asked++;
				}
				/* the stand-in's: Atari Club pinned, a group, one unread, Tom's line */
				if (!strcmp(ev.chat.title, "Atari Club") && ev.chat.flags & ECN_CHAT_PINNED &&
				    ev.chat.flags & ECN_CHAT_GROUP && ev.chat.unread == 1 &&
				    !strcmp(ev.chat.preview, "Tom: Has anyone got a DSP56001 manual?"))
					rows_right++;
				if (!strcmp(ev.chat.title, "Dana Cohen") && !strcmp(ev.chat.preview, "You: See you on Monday"))
					rows_right++;
				/* the channels: listed, marked so; their posts with no name before them */
				if (!strcmp(ev.chat.id, "s4001") && ev.chat.flags & ECN_CHAT_CHANNEL &&
				    ev.chat.flags & ECN_CHAT_READONLY && !(ev.chat.flags & ECN_CHAT_GROUP) &&
				    !strchr(ev.chat.preview, ':'))
					rows_right++;
				if (!strcmp(ev.chat.id, "s4002") && ev.chat.flags & ECN_CHAT_CHANNEL &&
				    !(ev.chat.flags & ECN_CHAT_READONLY) && !strcmp(ev.chat.preview, "The next meeting is on Friday"))
					rows_right++;
				if (getenv("MTPLIVE_PAGING") && signed_in == 1) {	/* each chat once, page after page */
					int i;
					for (i = 0; i < pg_n && strcmp(pg_ids[i], ev.chat.id); i++)
						;
					if (i < pg_n)
						pg_dups++;
					else if (pg_n < PG_MAX)
						strcpy(pg_ids[pg_n++], ev.chat.id);
					pg_ro_ok |= !strcmp(ev.chat.id, "s4001") && (ev.chat.flags & (ECN_CHAT_CHANNEL | ECN_CHAT_READONLY)) ==
						    (ECN_CHAT_CHANNEL | ECN_CHAT_READONLY);
					pg_admin_ok |= !strcmp(ev.chat.id, "s4002") && (ev.chat.flags & (ECN_CHAT_CHANNEL | ECN_CHAT_READONLY)) ==
						       ECN_CHAT_CHANNEL;
				}
				/* MTPLIVE_SETCHAT=1: Dana's chat muted and Ann's pinned, the rows come again so */
				if (set_asked && !strcmp(ev.chat.id, "u2003") && ev.chat.flags & ECN_CHAT_MUTED)
					muted_seen++;
				if (set_asked && !strcmp(ev.chat.id, "u2001") && ev.chat.flags & ECN_CHAT_PINNED)
					pinned_seen++;
			} else if (ev.type == ECN_EV_MESSAGE) {
				printf("  msg %s #%-4s %s%-6s %s%s%s\n", ev.msg.chat, ev.msg.id,
				       ev.msg.flags & ECN_MSG_OUT ? "out " : "", ev.msg.sender,
				       ev.msg.reply_to[0] ? "(re " : "", ev.msg.reply_to[0] ? ev.msg.reply_to : "",
				       ev.msg.reply_to[0] ? ") " : "");
				printf("        %s\n", ev.msg.text);
				msgs++;
				listed = ms_now();
				if (getenv("MTPLIVE_PAGING") && signed_in == 1) {
					if (!strcmp(ev.msg.chat, "u2950")) {	/* the pen pal's letters, 20001 ... 20400 */
						long k = atol(ev.msg.id) - 20000;
						if (pg_phase == 2 && k >= 1 && k <= PG_MAX) {
							pg_hist_dups += pg_hist[k]++ > 0;
							if (!pg_oldest || k + 20000 < pg_oldest)
								pg_oldest = k + 20000;
						} else if (pg_phase == 3) {	/* asked again after 20100, then 20380 */
							pg_newer_ok += pg_nasked == 2 ? k > 380 && k <= 400 : k > 100 && k <= 140;
						}
					}
					if (!strncmp(ev.msg.chat, "s400", 4) && ev.msg.sender[0])
						pg_sender++;	/* a channel's post has no sender */
					pg_live += !strcmp(ev.msg.chat, "s4001") && !strcmp(ev.msg.text, "Spring's dates are out");
					pg_post_back += !strcmp(ev.msg.chat, "s4002") && ev.msg.flags & ECN_MSG_OUT &&
							!strcmp(ev.msg.text, "A note from the Atari");
				}
				if (!strcmp(ev.msg.id, "10") && ev.msg.flags & ECN_MSG_OUT && !strcmp(ev.msg.reply_to, "9") &&
				    !strcmp(ev.msg.text, "Yes, what time?"))
					msgs_right++;
				if (!strcmp(ev.msg.id, "11") && !strcmp(ev.msg.sender, "Ann Levi"))
					msgs_right++;
				if (ev.msg.flags & ECN_MSG_OUT && !strcmp(ev.msg.text, "Hello from the Atari") &&
				    !strcmp(ev.msg.reply_to, "11"))
					sent_back++;
				if (!(ev.msg.flags & ECN_MSG_OUT) && !strncmp(ev.msg.text, "Got it: Hello", 13))
					answered++;
				if (!strcmp(ev.msg.text, "While you were away") && !strcmp(ev.msg.sender, "Ann Levi"))
					away++;		/* the second start's getDifference */
				if (ev.msg.kind == ECN_KIND_OTHER && !(ev.msg.flags & ECN_MSG_SERVICE)) {
					printf("        [%s]\n", ev.msg.what);
					named += !strcmp(ev.msg.what, "File") || !strcmp(ev.msg.what, "Voice message");
				}
				sent_shown += photo_sent > 0 && ev.msg.kind == ECN_KIND_PHOTO && ev.msg.flags & ECN_MSG_OUT &&
					      !strcmp(ev.msg.text, "The stand from the fair");
				if (ev.msg.kind == ECN_KIND_PHOTO) {	/* its chat size, then the viewer's */
					printf("        a photo, %d x %d, a thumbnail of %ld bytes: both sizes asked for\n",
					       ev.msg.photo_w, ev.msg.photo_h, ev.msg.thumb_len);
					if (ev.msg.thumb && ev.msg.thumb_len > 4) {	/* kept for itest to decode */
						FILE *f = fopen("build/mtplive_thumb.jpg", "wb");
						if (f) {
							fwrite(ev.msg.thumb, 1, (size_t)ev.msg.thumb_len, f);
							fclose(f);
						}
					}
					if (t->get_photo(n, ev.msg.chat, ev.msg.id, 0) == ECN_OK &&
					    t->get_photo(n, ev.msg.chat, ev.msg.id, 1) == ECN_OK)
						photos_asked += 2;
				}
			} else if (ev.type == ECN_EV_PHOTO) {
				/* a whole JPEG: its start and end marks, kept in build/ to look at */
				int whole = ev.data && ev.len > 4 && ev.data[0] == 0xff && ev.data[1] == 0xd8 &&
					    ev.data[ev.len - 2] == 0xff && ev.data[ev.len - 1] == 0xd9;
				printf("  photo %s #%s %s, %d x %d: %ld bytes%s%s\n", ev.msg.chat, ev.msg.id,
				       ev.code ? "big" : "small", ev.msg.photo_w, ev.msg.photo_h, ev.len,
				       whole ? ", a whole JPEG" : ", NOT a JPEG ", ev.data ? "" : ev.text);
				photos_ok += whole;
				photo_failed += !ev.data && ev.text[0];
				photo_big += whole && ev.code && ev.len > 64 * 1024L;
				listed = ms_now();
				if (whole) {
					FILE *f = fopen(ev.code ? "build/mtplive_x.jpg" : "build/mtplive_m.jpg", "wb");
					if (f) {
						fwrite(ev.data, 1, (size_t)ev.len, f);
						fclose(f);
					}
				}
			} else if (ev.type == ECN_EV_ICON) {
				int whole = ev.data && ev.len > 4 && ev.data[0] == 0xff && ev.data[1] == 0xd8 &&
					    ev.data[ev.len - 2] == 0xff && ev.data[ev.len - 1] == 0xd9, i, right = 0;
				for (i = 0; i < icons_asked; i++)
					right |= !strcmp(icons_ver[i][0], ev.msg.chat) && !strcmp(icons_ver[i][1], ev.hint);
				printf("  icon %s: %ld bytes%s, its version %s\n", ev.msg.chat, ev.len, whole ? ", a whole JPEG" : ", NOT a JPEG",
				       right ? "as the row said" : "NOT as the row said");
				icons_ok += whole && right && ev.code == ECN_ICON_CHAT;
				icons_wrong += !whole || !right;
				listed = ms_now();
			} else if (ev.type == ECN_EV_AD) {
				/* a channel's sponsored message: shown (told twice: reported once), then clicked */
				printf("  sponsored in %s (#%s): %s / %s [%s] %s (%s)\n", ev.msg.chat, ev.msg.id, ev.ad.title,
				       ev.ad.text, ev.ad.button, ev.ad.info, ev.ad.url);
				listed = ms_now();
				pg_ads++;
				pg_ad_ok += !strcmp(ev.msg.chat, "s4001") && !strcmp(ev.ad.title, "Falcon Parts") &&
					    !strcmp(ev.ad.button, "View channel") && !strncmp(ev.ad.url, "https://t.me/", 13) &&
					    !strcmp(ev.ad.info, "Advertiser: Falcon Parts Ltd\nPaid for by the sponsor") &&
					    t->ad(n, ev.msg.chat, ev.msg.id, ECN_AD_VIEW) == ECN_OK &&
					    t->ad(n, ev.msg.chat, ev.msg.id, ECN_AD_VIEW) == ECN_OK &&
					    t->ad(n, ev.msg.chat, ev.msg.id, ECN_AD_CLICK) == ECN_OK;
				/* Club Notices again: asked when Falcon News' call was on its way (one at a
				   time), its own call now (the stand-in has none for it) */
				t->open(n, "s4002", "", 20);
			} else if (ev.type == ECN_EV_PAGE) {
				printf("  page %s (%s): %d of %d\n", ev.msg.chat, ev.ask == ECN_PAGE_NEWER ? "newer" :
				       ev.ask == ECN_PAGE_OLDER ? "older" : "newest", ev.code, ev.seconds);
				listed = ms_now();
				if (getenv("MTPLIVE_PAGING") && signed_in == 1 && !strcmp(ev.msg.chat, "u2950")) {
					char b[16];
					if (pg_phase == 2) {
						pg_hist_pages++;
						if (ev.code < ev.seconds) {	/* the start: the newer ones asked again */
							pg_start = 1;
							pg_phase = 3;
							pg_nasked = 1;
							t->open_newer(n, "u2950", "20100", 40);
						} else {
							snprintf(b, sizeof b, "%ld", pg_oldest);
							t->open(n, "u2950", b, 40);
						}
					} else if (pg_phase == 3 && ev.ask == ECN_PAGE_NEWER) {
						pg_newer[pg_newer[0] ? 1 : 0] = ev.code + 1000 * (ev.code < ev.seconds);
						if (!pg_newer[1] && pg_newer[0] && pg_nasked == 1) {
							pg_nasked = 2;
							t->open_newer(n, "u2950", "20380", 40);
						}
					}
				}
			} else if (ev.type == ECN_EV_GONE) {	/* MTPLIVE_CHATOPS=1: a chat left or deleted */
				printf("  gone   %s\n", ev.msg.chat);
				gone_seen++;
				listed = ms_now();
			} else if (ev.type == ECN_EV_FOUND) {	/* MTPLIVE_FIND=1: a search's results */
				printf("  found  %s %s %u%s\n", ev.chat.id, ev.chat.title, ev.chat.flags, ev.code ? " (ours)" : "");
				found_n++;
				found_mine += ev.code;
				listed = ms_now();
			} else if (ev.type == ECN_EV_FOUND_END) {
				printf("  found end\n");
				found_end++;
				listed = ms_now();
			} else if (ev.type == ECN_EV_LINK) {	/* MTPLIVE_LINKS=1: links followed, one after another */
				printf("  link   %d %s %s %s (%d) %s\n", ev.code, ev.chat.id, ev.msg.id, ev.chat.title, ev.seconds, ev.text);
				link_seen++;
				listed = ms_now();
			} else if (ev.type == ECN_EV_WAIT) {	/* Telegram's pause: this run ends, nothing sent again */
				printf("  wait   (%5lu ms): %s\n", ms_now() - t0, ev.text);
				waited++;
				/* the stand-in's short pause is waited out: the adapter asks again after it */
				done = !getenv("MTPLIVE_STANDIN") || ev.seconds > 5;
			} else if (ev.type == ECN_EV_ERROR) {
				printf("  error  (%5lu ms): %s\n", ms_now() - t0, ev.text);
				/* a wrong code is answered by asking again; anything else ends the run */
				pw_wrong += strstr(ev.text, "password isn't right") != 0;
				/* a lost line is tried again by the adapter: the run goes on */
				done = !strstr(ev.text, "code isn't right") && !strstr(ev.text, "password isn't right") &&
				       !strstr(ev.text, "connection") && !strstr(ev.text, "doesn't answer") &&
				       !strstr(ev.text, "isn't Telegram's");
			} else if (ev.type == ECN_EV_SIGNIN) {
				const char *give = 0;
				switch (ev.ask) {
				case ECN_ASK_PHONE:
					if (out_seen && !phone_after_out++) {	/* MTPLIVE_SIGNOUT: asked again: the run ends */
						printf("  signed out: the number asked for again\n");
						done = 1;
						break;
					}
					if (by_qr && !qr_seen) {
						printf("  sign-in asks for the phone number: a QR code asked for instead\n");
						if (t->sign_in(n, ECN_ASK_QR, "") != ECN_OK)
							printf("  sign_in refused\n");
						break;
					}
					give = phone;
					break;
				case ECN_ASK_QR:
					printf("  a QR code to show (%d s; %s): %.24s...\n", ev.seconds, ev.hint, ev.text);
					qr_seen += !strncmp(ev.text, "tg://login?token=", 17) && strlen(ev.text) > 40;
					break;
				case ECN_ASK_CODE: {	/* a wrong code first: refused, asked again (MTPLIVE_RIGHT=1: not) */
					/* the test DCs' code is the DC's digit five times, or six (it has changed) */
					static char code[8];
					char d = phone[5];
					if (!wrong_given && getenv("MTPLIVE_RIGHT"))
						wrong_given = 1;
					if (wrong_given > 2) {
						printf("  the code refused in both lengths: given up\n");
						done = 1;
						break;
					}
					memset(code, wrong_given ? d : '1', sizeof code - 1);
					code[wrong_given == 2 ? 6 : 5] = 0;
					give = code;
					wrong_given++;
					break;
				}
					break;
				case ECN_ASK_PASSWORD:	/* a wrong password first: refused, asked again */
					give = pw_asked++ ? "hunter2" : "nope";
					break;
				case ECN_ASK_NAME:
					asked_name = 1;
					give = "Ada Lovelace";
					break;
				case ECN_ASK_NONE:
					printf("  signed in%s%s; the chat list asked for\n", ev.hint[0] ? " as " : "", ev.hint);
					signed_in++;
					listed = ms_now();
					if (t->list(n, 0, 20) != ECN_OK)
						printf("  list refused\n");
					break;
				}
				if (give) {
					printf("  sign-in asks for step %d (%s) at %lu ms: %s\n", ev.ask, ev.hint, ms_now(),
					       ev.ask == ECN_ASK_PHONE ? "a test number" : give);
					if (getenv("MTPLIVE_THINK_MS") && ev.ask == ECN_ASK_CODE) {
						think_ask = ev.ask;
						think_give = give;
						think_at = ms_now();
					} else if (t->sign_in(n, ev.ask, give) != ECN_OK)
						printf("  sign_in refused\n");
				}
			}
		}
		/* MTPLIVE_PAGING: the next page as soon as the one before has come, until the end */
		if (getenv("MTPLIVE_PAGING") && signed_in == 1 && pg_phase == 0 && rows) {
			int k = t->list(n, rows, 50);
			if (k == ECN_OK)
				pg_pages++;
			else if (k == ECN_E_END) {
				pg_end = 1;
				pg_phase = 1;
			}
		}
		/* the stand-in's account: Ann's chat opened, a reply sent, its answer waited for */
		if (listed && ms_now() - listed > quiet) {
			if (by_qr || by_pw) {
				done = 1;
			} else if (getenv("MTPLIVE_PAGING")) {
				if (signed_in == 1 && pg_phase == 1) {
					printf("  the channels opened, Falcon News read; a post refused here, one sent to ours\n");
					t->open(n, "s4001", "", 20);
					t->open(n, "s4002", "", 20);
					t->mark_read(n, "s4001", "0");
					pg_refused = t->send_text(n, "s4001", "", "Not for here") == ECN_E_NOTSUP;
					pg_posted = t->send_text(n, "s4002", "", "A note from the Atari") == ECN_OK;
					printf("  the pen pal's chat opened, paged back to its start\n");
					t->open(n, "u2950", "", 40);
					pg_phase = 2;
				} else if (signed_in != 1 || pg_phase >= 3) {
					done = 1;
				}
			} else if (getenv("MTPLIVE_SENDPHOTO") && !photo_sent) {
				/* MTPLIVE_SENDPHOTO=FILE: sent to Ann with a caption, its message comes back as a photo */
				printf("  a photo sent to Ann\n");
				photo_sent = t->send_photo(n, "u2001", getenv("MTPLIVE_SENDPHOTO"), "The stand from the fair") == ECN_OK ? 1 : -1;
				if (photo_sent < 0)
					done = 1;
			} else if (getenv("MTPLIVE_SENDPHOTO")) {
				done = 1;
			} else if (getenv("MTPLIVE_SIGNOUT") && !out_asked) {
				printf("  signing out\n");
				out_asked = t->sign_out(n) == ECN_OK;
				if (!out_asked)
					done = 1;
			} else if (getenv("MTPLIVE_SETCHAT") && !set_asked) {
				printf("  Dana's chat muted, Ann's pinned\n");
				set_asked = t->set_chat(n, "u2003", ECN_SET_MUTE, 1) == ECN_OK &&
					    t->set_chat(n, "u2001", ECN_SET_PIN, 1) == ECN_OK;
				if (!set_asked)
					done = 1;
			} else if (getenv("MTPLIVE_SETCHAT")) {
				done = 1;
			} else if (getenv("MTPLIVE_FIND")) {
				/* MTPLIVE_FIND=1: two searches asked at once (the first's answer dropped), then one that finds
				   nothing; two letters are not asked */
				if (find_step == 0) {
					find_step = t->search(n, "at") == ECN_E_STATE ? 1 : -1;	/* (3 characters or more) */
					if (find_step > 0)
						find_step = t->search(n, "ata") == ECN_OK && t->search(n, "atari") == ECN_OK ? 2 : -1;
				} else if (find_step == 2 && found_end == 1) {
					find_step = t->search(n, "zzzz") == ECN_OK ? 3 : -1;
				}
				if (find_step < 0 || (find_step == 3 && found_end == 2))
					done = 1;
			} else if (getenv("MTPLIVE_LINKS")) {
				/* MTPLIVE_LINKS=1: a link to a message of a channel we are in, @name, a public channel we
				   are not in, a name nobody has, an invite (its preview, then joined), a link that is
				   no chat's, a private channel's message link; a call while one is on its way waits */
				static const char *const to[] = { "https://t.me/falcon_news/14", "@ann_levi", "t.me/atari_forum",
								  "t.me/nobody_here", "t.me/+AbCdEf123456", 0, "https://example.com/x",
								  "t.me/c/4002/15", "t.me/c/9999/1", "t.me/addstickers/Falcons" };
				if (link_step == 0 && t->resolve(n, to[0]) == ECN_OK)
					link_step = 1;
				else if (link_step > 0 && link_step < 11 && link_seen == link_step) {
					int k;
					link_step++;
					if (link_step == 6)
						k = t->join(n, "AbCdEf123456");
					else if (link_step == 7)
						k = t->resolve(n, to[6]) == ECN_E_NOTSUP ? ECN_OK : -1, link_seen++;
					else if (link_step == 11)
						k = t->join(n, "s4003");	/* the public channel found above, joined */
					else if (link_step == 10)
						k = t->resolve(n, to[9]) == ECN_E_NOTSUP ? ECN_OK : -1, link_seen++;
					else
						k = t->resolve(n, to[link_step - 1]);
					if (k != ECN_OK)
						done = 1;
					links_ok += k == ECN_OK;
				}
				if (link_step >= 11 && link_seen >= 11)
					done = 1;
			} else if (getenv("MTPLIVE_CHATOPS") && !ops_asked) {
				/* MTPLIVE_CHATOPS=1: Dana's history deleted for both, the club left and deleted, the
				   read-only channel left, the other channel deleted, one-to-one chats can't be left */
				printf("  chats deleted and left\n");
				ops_asked = t->leave(n, "u2001") == ECN_E_NOTSUP &&
					    t->delete_chat(n, "u2003", 1) == ECN_OK;
				if (!ops_asked)
					done = 1;
			} else if (getenv("MTPLIVE_CHATOPS")) {
				static int step;
				if (gone_seen == 1 && step == 0)
					step = t->delete_chat(n, "g3001", 0) == ECN_OK ? 1 : -1;
				else if (gone_seen == 2 && step == 1)
					step = t->leave(n, "s4001") == ECN_OK && t->delete_chat(n, "s4002", 0) == ECN_E_STATE ? 2 : -1;
				else if (gone_seen == 3 && step == 2)
					step = t->delete_chat(n, "s4002", 0) == ECN_OK ? 3 : -1;
				done = step < 0 || gone_seen >= 4;
			} else if (getenv("MTPLIVE_ICONS")) {
				done = 1;
			} else if (getenv("MTPLIVE_STANDIN") && phase == 0) {
				printf("  Ann's chat opened, and marked read\n");
				t->open(n, "u2001", "", 20);
				t->mark_read(n, "u2001", "11");
				t->open(n, "u2003", "", 20);	/* Dana's, with a photo */
				t->open(n, "g3001", "", 20);	/* the club's, with Tom's photo kept at DC 1 */
				phase = 1;
			} else if (getenv("MTPLIVE_STANDIN") && phase == 1 && signed_in == 1) {
				printf("  a reply sent\n");
				t->send_text(n, "u2001", "11", "Hello from the Atari");
				phase = 2;
			} else if (!getenv("MTPLIVE_STANDIN") || phase == 2 || signed_in > 1) {
				done = 1;	/* nothing more for 1.5 s */
			}
			listed = ms_now();
		}
		usleep(2000);
	}
	printf("  %d steps; the longest %lu ms\n", steps, longest);
	t->destroy(n);
	return online ? 0 : 1;
}

int main(int argc, char **argv)
{
	int bad = 0;
	server = argc > 1 ? argv[1] : "149.154.167.40";
	/* a DC 2 number, or with MTPLIVE_DC3=1 a DC 3 one: Telegram moves EChat there */
	setvbuf(stdout, 0, _IOLBF, 0);	/* each line as it comes: a run the itest ends keeps them */
	if (getenv("MTPLIVE_TIMEOUT_MS"))	/* the itest's silent line: the wait shortened */
		tg_link_timeout = strtoul(getenv("MTPLIVE_TIMEOUT_MS"), 0, 10);
	by_pw = getenv("MTPLIVE_PW") && getenv("MTPLIVE_PW")[0] == '1';
	/* MTPLIVE_PW=1: a number whose account has a password (the stand-in's 99966 X 9yyy) */
	snprintf(phone, sizeof phone, "99966%c%s%03d", getenv("MTPLIVE_DC3") ? '3' : '2', by_pw ? "9" : "1",
		 (int)(time(0) % 1000));
	by_qr = getenv("MTPLIVE_QR") && getenv("MTPLIVE_QR")[0] == '1';
	printf("mtplive: EChat's Telegram adapter against %s at %s\n",
	       getenv("MTPLIVE_STANDIN") ? "the stand-in DC" : "the test DC", server);
	bad |= run("1. a fresh start: the key made, then the session", 120000);
	if (kept_slot("TGKEY2", 0) < 0 && kept_slot("TGKEY3", 0) < 0) {
		printf("FAIL: no key kept\n");
		return 1;
	}
	bad |= run("2. again with the kept key", 60000);
	if (by_pw) {
		printf("signing in with a password: %s, a wrong one refused %s, asked %d times\n",
		       signed_in == 2 ? "both starts" : "NOT", pw_wrong ? "yes" : "NO", pw_asked);
		bad |= signed_in != 2 || !pw_wrong || pw_asked != 2;
	} else if (by_qr) {
		printf("signing in by a QR code: %s, the code's text %s\n", signed_in == 2 ? "both starts" : "NOT",
		       qr_seen ? "right" : "NOT seen");
		bad |= signed_in != 2 || !qr_seen || rows < 3;
	} else if (h_setting("api_id")[0] && !getenv("MTPLIVE_PAGING")) {
		printf("signing in: %s, a wrong code refused %s, a new account's name %s\n",
		       signed_in == 2 ? "both starts" : signed_in ? "the first start only" : "NOT",
		       wrong_given >= 2 ? "yes" : "NO", asked_name ? "asked" : "not asked (an old account)");
		printf("the chat list: %d rows%s\n", rows, getenv("MTPLIVE_STANDIN") ?
		       (rows == 10 && rows_right == 8 ? ", the stand-in's as they should be" : ", NOT the stand-in's") : "");
		bad |= signed_in != 2 || wrong_given < 2;
		if (getenv("MTPLIVE_STANDIN")) {
			printf("Ann's chat: %d messages%s; the reply %s; the pushed answer %s\n", msgs,
			       msgs_right >= 2 ? ", hers and ours as they should be" : ", NOT as they should be",
			       sent_back >= 1 ? "confirmed" : "NOT confirmed", answered >= 1 ? "came" : "did NOT come");
			printf("while away: Ann's message %s\n", away ? "came on the second start" : "did NOT come");
			printf("photos: %d asked for, %d came whole, %d of them big (in parts)\n", photos_asked, photos_ok, photo_big);
			bad |= rows != 10 || rows_right != 8 || msgs_right < 2 || sent_back < 1 || answered < 1 || !away;
			/* MTPLIVE_FAULTS=1: the stand-in's pause before the code and one photo refused */
			if (getenv("MTPLIVE_FAULTS")) {
				printf("faults: %d pause(s) waited out, %d photo(s) refused with a reason\n", waited, photo_failed);
				bad |= !waited || photo_failed != 1 || photos_ok != photos_asked - 1 || !photo_big;
			} else {
				bad |= photos_asked < 2 || photos_ok != photos_asked || !photo_big;
			}
			printf("media named: %d (a file and a voice message, each start)\n", named);
			bad |= named < 4;
		}
	}
	if (getenv("MTPLIVE_PAGING")) {		/* this run pages the list, the channels and a long chat */
		int k, gaps = 0;
		for (k = 1; k <= PG_MAX; k++)
			gaps += !pg_hist[k];
		printf("paging: %d chats, %d twice, %d pages asked after the first, the end %s\n", pg_n, pg_dups, pg_pages,
		       pg_end ? "reached" : "NOT reached");
		printf("channels: read-only %s, ours %s, a post refused here %s, ours sent %s and back %s, "
		       "a pushed post %s, senders named %d\n", pg_ro_ok ? "marked" : "NOT marked",
		       pg_admin_ok ? "writable" : "NOT writable", pg_refused ? "yes" : "NO", pg_posted ? "yes" : "NO",
		       pg_post_back ? "yes" : "NO", pg_live ? "came" : "did NOT come", pg_sender);
		printf("sponsored: %d (%s)\n", pg_ads, pg_ad_ok == 1 ? "Falcon News', as it should be" : "NOT as it should be");
		printf("history: %d pages to the start (%s), %d gaps, %d twice; newer after 20100: %d, after 20380: %d (%d in range)\n",
		       pg_hist_pages, pg_start ? "reached" : "NOT reached", gaps, pg_hist_dups, pg_newer[0], pg_newer[1],
		       pg_newer_ok);
		bad = signed_in != 2 || !pg_end || pg_dups || pg_n != (getenv("MTPLIVE_PAGING_CHATS") ?
		      atoi(getenv("MTPLIVE_PAGING_CHATS")) : 0) || !pg_ro_ok || !pg_admin_ok || !pg_refused ||
		      !pg_posted || !pg_post_back || !pg_live || pg_sender || !pg_start || gaps || pg_hist_dups ||
		      pg_newer[0] != 40 || pg_newer[1] != 1020 || pg_newer_ok != 60 || pg_ads != 1 || pg_ad_ok != 1;
	}
	if (getenv("MTPLIVE_ICONS")) {		/* this run only asks for the profile pictures */
		printf("icons: %d asked for, %d came whole with the versions the rows carried, %d wrong\n", icons_asked, icons_ok, icons_wrong);
		bad = signed_in != 2 || icons_asked < 4 || icons_ok != icons_asked || icons_wrong;
	}
	if (getenv("MTPLIVE_SENDPHOTO")) {	/* this run only sends a photo */
		printf("sending a photo: %s, its message %s\n", photo_sent > 0 ? "started" : "NOT started",
		       sent_shown ? "came back" : "did NOT come back");
		bad = photo_sent <= 0 || !sent_shown;
	}
	if (getenv("MTPLIVE_SIGNOUT")) {	/* this run only signs in, then out */
		printf("signing out: %s, the number asked again %s\n", out_seen ? "done" : "NOT done",
		       phone_after_out ? "yes" : "NO");
		bad = !out_seen || !phone_after_out;
	}
	if (getenv("MTPLIVE_SETCHAT")) {	/* this run only sets and checks the chats' settings */
		printf("chat settings: muted %s, pinned %s\n", muted_seen ? "seen" : "NOT seen", pinned_seen ? "seen" : "NOT seen");
		bad = signed_in != 2 || !muted_seen || !pinned_seen;
	}
	if (getenv("MTPLIVE_FIND")) {		/* this run only searches */
		printf("search: %d results, %d ours, %d answers\n", found_n, found_mine, found_end);
		bad = signed_in != 2 || found_n != 3 || found_mine != 1 || found_end != 2;
	}
	if (getenv("MTPLIVE_LINKS")) {		/* this run only follows links */
		printf("links followed: %d, %d answers\n", link_step, link_seen);
		bad = signed_in != 2 || link_step < 11 || link_seen < 11;
	}
	if (getenv("MTPLIVE_CHATOPS")) {	/* this run only deletes and leaves chats */
		printf("chats deleted and left: %d gone, the calls %s\n", gone_seen, ops_asked ? "made" : "NOT made");
		bad = signed_in != 2 || !ops_asked || gone_seen != 4;
	}
	printf("mtplive: %s\n", bad ? "FAIL" : "PASS");
	return bad;
}
