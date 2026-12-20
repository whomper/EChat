/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * hostplat.c - what common's conn.c, http.c and ws.c ask of their platform (plat.h, the net_ calls), for the
 * host's tests and rigs of the Discord adapter: real sockets on the build machine (plain TCP only: tls_none.c),
 * the clock, and no files. The Atari's are common's net_tos.c and the program's own.
 */
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "plat.h"
#include "conn.h"

long pf_read(int h, void *buf, long n) { (void)h; (void)buf; (void)n; return -1; }
int pf_open(const char *path, int mode) { (void)path; (void)mode; return -1; }
long pf_write(int h, const void *buf, long n) { (void)h; (void)buf; return n; }
void pf_close(int h) { (void)h; }
long pf_size(const char *path) { (void)path; return -1; }
int pf_remove(const char *path) { (void)path; return 0; }
int pf_rename(const char *from, const char *to) { (void)from; (void)to; return 0; }
long pf_seek(int h, long off) { (void)h; return off; }
void pf_now(PFTIME *t) { memset(t, 0, sizeof(*t)); }

unsigned long pf_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (unsigned long)(ts.tv_sec * 1000UL + ts.tv_nsec / 1000000UL);
}

static void idle(void) { usleep(500); }
void (*pf_idle)(void) = idle;

static int fds[16];
void hostplat_drop(void)
{
	int i;
	for (i = 0; i < 16; i++)
		if (fds[i] > 0)
			shutdown(fds[i], SHUT_RDWR);
}

int net_open(const char *host, unsigned short port, char *err, int errlen)
{
	struct addrinfo hints, *ai;
	char ps[8];
	int s, one = 1;
	memset(&hints, 0, sizeof hints);
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	snprintf(ps, sizeof ps, "%u", port);
	if (getaddrinfo(host, ps, &hints, &ai)) {
		snprintf(err, (size_t)errlen, "no address");
		return -1;
	}
	s = socket(AF_INET, SOCK_STREAM, 0);
	if (s < 0 || connect(s, ai->ai_addr, ai->ai_addrlen) < 0) {
		snprintf(err, (size_t)errlen, "connect: %s", strerror(errno));
		if (s >= 0)
			close(s);
		freeaddrinfo(ai);
		return -1;
	}
	freeaddrinfo(ai);
	{
		int i;
		for (i = 0; i < 16; i++)
			if (fds[i] <= 0 || (fcntl(fds[i], F_GETFD) < 0)) {
				fds[i] = s;
				break;
			}
	}
	setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
	fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK);
	return s;
}

long net_write(int h, const void *buf, long n)
{
	long done = 0;
	while (done < n) {
		ssize_t r = send(h, (const char *)buf + done, (size_t)(n - done), MSG_NOSIGNAL);
		if (r < 0 && (errno == EAGAIN || errno == EINTR)) {
			usleep(500);
			continue;
		}
		if (r <= 0)
			return -1;
		done += r;
	}
	return n;
}

long net_read(int h, void *buf, long max)
{
	ssize_t r = recv(h, buf, (size_t)max, 0);
	if (r > 0)
		return r;
	if (r == 0)
		return -1;
	return errno == EAGAIN || errno == EINTR ? 0 : -1;
}

void net_close(int h) { close(h); }
void net_close_wait(int h, int seconds) { (void)seconds; close(h); }
