/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * tgsurvey.c - a read-only look at a real account from the build machine,
 * on Telegram's main data centres, through EChat's adapter (net.h) as the
 * window drives it. It answers questions the design needs from real use
 * (how many of the chat's 'm' photos are progressive JPEGs, their sizes,
 * how long they take) and prints counts and timings only: never a name, a
 * number, a chat's title, a message or a photo.
 *
 * It signs in by a QR code (the phone scans it: no number or code typed);
 * the code's text goes to DIR/qr.txt, a fresh one every 30 s. A two-step
 * password, where the account has one, is read once from DIR/password,
 * which is deleted at once. Then it lists the chats, opens each one's last
 * messages and fetches their photos' chat size. It sends nothing as the
 * account: no messages, no read marks, no changes.
 *
 * The session (keys, the account's DC) is kept in DIR, which must be
 * outside every repository: TGSURVEY_DIR (default ~/.aera/echat). The api_id
 * and api_hash come from the environment (TG_API_ID, TG_API_HASH), never
 * printed. usage: tgsurvey [CHATS]   (default 40 chats, 50 messages each)
 */
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "../../src/net/net.h"

static char dir[PATH_MAX];

static unsigned long ms_now(void)
{
	struct timeval tv;
	gettimeofday(&tv, 0);
	return (unsigned long)(tv.tv_sec * 1000UL + tv.tv_usec / 1000);
}

static int64_t now_s(void)
{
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
	if (k > 0)
		return k;
	if (k == 0)
		return -1;
	return errno == EAGAIN || errno == EWOULDBLOCK || errno == ENOTCONN || errno == EINPROGRESS ? 0 : -1;
}

static long h_write(int h, const void *b, long n)
{
	ssize_t k = send(h, b, (size_t)n, MSG_NOSIGNAL);
	if (k >= 0)
		return k;
	return errno == EAGAIN || errno == EWOULDBLOCK || errno == ENOTCONN || errno == EINPROGRESS ? 0 : -1;
}

static void h_close(int h)
{
	close(h);
}

/* the adapter's files (its keys, the account's DC) in DIR, readable by no one else */
static void path(char *out, size_t n, const char *name)
{
	snprintf(out, n, "%s/%s", dir, name);
}

static char *h_load(const char *name, long *len)
{
	char p[PATH_MAX + 32];
	FILE *f;
	char *b;
	long n;
	path(p, sizeof p, name);
	if (!(f = fopen(p, "rb")))
		return 0;
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	fseek(f, 0, SEEK_SET);
	b = n > 0 && n < 65536 ? malloc((size_t)n) : 0;
	if (b && fread(b, 1, (size_t)n, f) != (size_t)n) {
		free(b);
		b = 0;
	}
	fclose(f);
	*len = b ? n : 0;
	return b;
}

static int h_save(const char *name, const void *d, long len)
{
	char p[PATH_MAX + 32];
	int fd;
	path(p, sizeof p, name);
	fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0600);
	if (fd < 0)
		return -1;
	if (write(fd, d, (size_t)len) != (ssize_t)len) {
		close(fd);
		return -1;
	}
	return close(fd);
}

/* the adapter's own lines can name a DC or an error, nothing of the account's; kept quiet unless asked */
static void h_log(const char *l)
{
	if (getenv("TGSURVEY_LOG"))
		printf("  log: %s\n", l);
}

static const char *h_setting(const char *name)
{
	const char *v;
#ifdef TG_STANDIN				/* a trial against tests/standin (make itest's), never the real DCs */
	if (!strcmp(name, "standin"))
		return "1";
	if (!strcmp(name, "server"))
		return (v = getenv("TGSURVEY_SERVER")) ? v : "";
	if (!strcmp(name, "api_id"))
		return "12345";
	if (!strcmp(name, "api_hash"))
		return "0123456789abcdef0123456789abcdef";
#endif
	if (!strcmp(name, "test"))
		return "0";			/* the main DCs */
	if (!strcmp(name, "transport"))
		return (v = getenv("TGSURVEY_TRANSPORT")) ? v : "http";
	if (!strcmp(name, "api_id"))
		return (v = getenv("TG_API_ID")) ? v : "";
	if (!strcmp(name, "api_hash"))
		return (v = getenv("TG_API_HASH")) ? v : "";
	if (!strcmp(name, "device"))
		return "EChat survey";
	if (!strcmp(name, "app_version"))
		return "EChat";
	return "";
}

static const ECN_HOST host = { h_open, h_read, h_write, h_close, ms_now, now_s, h_load, h_save, h_log, h_setting, 0, 0, 0, 0 };

/* ---------------- what is counted ---------------- */

#define CHATS 200
static char chat[CHATS][ECN_ID];
static int nchat;
static long msgs, photo_msgs, asked, got, failed, cdn, baseline, progressive, other, bytes;
static long biggest, smallest = -1;
static unsigned long t_asked[CHATS * 8], t_sum, t_max;
static int pending;

/* a JPEG's frame: 0xc0 baseline, 0xc1 extended, 0xc2 progressive; 0 none found */
static int sof(const unsigned char *d, long n)
{
	long i = 2;
	while (i + 4 <= n && d[i] == 0xff) {
		int m = d[i + 1];
		long len = (long)d[i + 2] << 8 | d[i + 3];
		if (m >= 0xc0 && m <= 0xcf && m != 0xc4 && m != 0xc8 && m != 0xcc)
			return m;
		if (m == 0xd8 || (m >= 0xd0 && m <= 0xd7)) {
			i += 2;
			continue;
		}
		i += 2 + len;
	}
	return 0;
}

static int in_repo(const char *d)
{
	char p[PATH_MAX + 8];
	struct stat st;
	char *s;
	snprintf(p, sizeof p, "%s", d);
	for (;;) {
		char g[PATH_MAX + 16];
		snprintf(g, sizeof g, "%s/.git", p);
		if (!stat(g, &st))
			return 1;
		s = strrchr(p, '/');
		if (!s || s == p)
			return 0;
		*s = 0;
	}
}

int main(int argc, char **argv)
{
	const ECN_NET *t = ecn_find("telegram");
	ECN *n;
	ECN_EVENT ev;
	const char *v = getenv("TGSURVEY_DIR");
	char home[PATH_MAX];
	int want = argc > 1 ? atoi(argv[1]) : 40, signed_in = 0, listed = 0, next = 0, qr_asked = 0;
	unsigned long t0 = ms_now(), quiet = 0, wait_until = 0;
#ifndef TG_STANDIN
	if (!getenv("TG_API_ID") || !getenv("TG_API_HASH")) {
		printf("tgsurvey: TG_API_ID and TG_API_HASH aren't set: skipped\n");
		return 0;
	}
#endif
	if (!v) {
		snprintf(home, sizeof home, "%s/.aera/echat", getenv("HOME") ? getenv("HOME") : ".");
		v = home;
	}
	mkdir(v, 0700);
	if (!realpath(v, dir)) {
		printf("tgsurvey: no directory %s\n", v);
		return 1;
	}
	chmod(dir, 0700);
	if (in_repo(dir)) {
		printf("tgsurvey: %s is inside a repository: the session must be kept outside\n", dir);
		return 1;
	}
	if (want < 1 || want > CHATS)
		want = 40;
	n = t->create(&host);
	if (!n || t->start(n) != ECN_OK) {
		printf("tgsurvey: the adapter didn't start\n");
		return 1;
	}
	printf("tgsurvey: the main DCs, the session in TGSURVEY_DIR\n");
	while (ms_now() - t0 < 30 * 60 * 1000UL) {
		t->step(n, 20);
		while (t->poll(n, &ev)) {
			quiet = ms_now();
			if (ev.type == ECN_EV_STATUS) {
				printf("  status (%6lu ms): %s\n", ms_now() - t0, ev.text);
			} else if (ev.type == ECN_EV_ERROR) {
				printf("  error  (%6lu ms): %s\n", ms_now() - t0, ev.text);
			} else if (ev.type == ECN_EV_WAIT) {
				printf("  wait   (%6lu ms): %d s\n", ms_now() - t0, ev.seconds);
				wait_until = ms_now() + (unsigned long)(ev.seconds + 1) * 1000UL;
			} else if (ev.type == ECN_EV_SIGNIN) {
				char p[PATH_MAX + 32];
				FILE *f;
				if (ev.ask == ECN_ASK_PHONE) {
					if (qr_asked++) {
						printf("tgsurvey: the QR sign-in ended without signing in\n");
						goto out;
					}
					t->sign_in(n, ECN_ASK_QR, "");
				} else if (ev.ask == ECN_ASK_QR) {
					char q[PATH_MAX + 32];
					path(p, sizeof p, "qr.tmp");
					path(q, sizeof q, "qr.txt");
					if ((f = fopen(p, "w"))) {
						fprintf(f, "%s\n", ev.text);
						fclose(f);
						rename(p, q);
					}
					printf("  a QR code in qr.txt, for %d s\n", ev.seconds);
				} else if (ev.ask == ECN_ASK_PASSWORD) {
					char pw[256];
					printf("  the account has a password: waiting for the file 'password'\n");
					path(p, sizeof p, "password");
					while (!(f = fopen(p, "r")))
						usleep(500000);
					pw[0] = 0;
					if (fgets(pw, sizeof pw, f))
						pw[strcspn(pw, "\r\n")] = 0;
					fclose(f);
					unlink(p);
					t->sign_in(n, ECN_ASK_PASSWORD, pw);
					memset(pw, 0, sizeof pw);
				} else if (ev.ask == ECN_ASK_NONE) {
					char q[PATH_MAX + 32];
					path(q, sizeof q, "qr.txt");
					unlink(q);
					printf("  signed in (%lu ms)\n", ms_now() - t0);
					signed_in = 1;
					t->list(n, 0, 100);
				} else {
					printf("tgsurvey: sign-in asked for something it doesn't give (%d)\n", ev.ask);
					goto out;
				}
			} else if (ev.type == ECN_EV_CHAT) {
				int i;
				for (i = 0; i < nchat && strcmp(chat[i], ev.chat.id); i++)
					;
				if (i == nchat && nchat < CHATS)
					snprintf(chat[nchat++], ECN_ID, "%s", ev.chat.id);
			} else if (ev.type == ECN_EV_MESSAGE) {
				msgs++;
				if (ev.msg.kind == ECN_KIND_PHOTO) {
					photo_msgs++;
					if (asked < (long)(sizeof t_asked / sizeof t_asked[0]) &&
					    t->get_photo(n, ev.msg.chat, ev.msg.id, 0) == ECN_OK) {
						t_asked[asked++] = ms_now();
						pending++;
					}
				}
			} else if (ev.type == ECN_EV_PHOTO) {
				unsigned long took = ms_now() - t_asked[got + failed < asked ? got + failed : 0];
				pending--;
				if (!ev.data) {
					failed++;
					cdn += strstr(ev.text, "CDN") != 0;
					continue;
				}
				got++;
				bytes += ev.len;
				if (ev.len > biggest)
					biggest = ev.len;
				if (smallest < 0 || ev.len < smallest)
					smallest = ev.len;
				t_sum += took;
				if (took > t_max)
					t_max = took;
				switch (sof(ev.data, ev.len)) {
				case 0xc0: baseline++; break;
				case 0xc2: progressive++; break;
				default: other++; break;
				}
			}
		}
		/* the chats one at a time, a second apart, when nothing is coming */
		if (signed_in && quiet && ms_now() - quiet > 1500 && ms_now() > wait_until) {
			if (!listed) {
				listed = 1;
				printf("  %d chats listed; their last 50 messages read\n", nchat);
			}
			if (next < nchat && next < want && pending < 8) {
				t->open(n, chat[next++], "", 50);
				quiet = ms_now();
			} else if ((next >= nchat || next >= want) && !pending) {
				break;
			}
		}
		usleep(2000);
	}
out:
	printf("\ntgsurvey: %d chats read, %ld messages, %ld with a photo\n", next, msgs, photo_msgs);
	printf("  the chat size ('m'): %ld asked for, %ld came, %ld failed (%ld of them from the CDN)\n", asked, got,
	       failed, cdn);
	printf("  baseline %ld, progressive %ld, other %ld\n", baseline, progressive, other);
	if (got)
		printf("  bytes: %ld on average, %ld to %ld; fetched in %lu ms on average, %lu at most\n",
		       bytes / got, smallest, biggest, t_sum / (unsigned long)got, t_max);
	t->destroy(n);
	return 0;
}
