/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * mtplive.c - phase 0's live check from the build machine, on Telegram's
 * TEST data centres only: make an auth key (the DH timed), then use the
 * encrypted channel with service messages, which need no api_id:
 *   get_future_salts, answered in an rpc_result (and a bad_server_salt first,
 *   since the salt from the key exchange is only the first);
 *   ping_delay_disconnect, answered with pong;
 *   new_session_created, msg_container and msgs_ack handled as they come.
 * Nothing is signed in: that needs the owner's api_id (docs/DESIGN.md 4.6).
 * The transport here is MTProto's HTTP one (this container passes only HTTP).
 * usage: mtplive [DC_IP [DC]]   (default: test DC 2, 149.154.167.40)
 */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include <strings.h>
#include "../../src/net/telegram/mtp.h"
#include "../../src/net/telegram/tl.h"

#define TL_MSG_CONTAINER 0x73f1f8dcUL
#define TL_RPC_RESULT 0xf35c6d01UL

/* ---- MTProto's HTTP transport, under the TCP framing mtp.c speaks ----
   (this container's network passes only HTTP on ports 80 and 443, so the
   live test POSTs each packet to http://DC/api; mtp.c is unchanged) */
static int sock = -1;
static const char *dc_ip;
static unsigned char out_buf[1 << 21], in_buf[1 << 21];
static size_t out_n, in_n, in_r;
static int started;
int http_posts;

static int raw_send(const void *d, size_t n)
{
	const char *p = d;
	while (n) {
		ssize_t k = send(sock, p, n, 0);
		if (k <= 0)
			return -1;
		p += k;
		n -= (size_t)k;
	}
	return 0;
}

static int raw_line(char *l, size_t max)
{
	size_t k = 0;
	char c;
	while (k + 1 < max) {
		if (recv(sock, &c, 1, 0) != 1)
			return -1;
		if (c == '\n')
			break;
		if (c != '\r')
			l[k++] = c;
	}
	l[k] = 0;
	return 0;
}

/* POST one packet; its answer (a packet or nothing) goes framed into in_buf */
static int post(const unsigned char *d, size_t n)
{
	char head[300], l[300];
	long len = -1;
	int status = 0;
	struct sockaddr_in a;
	struct timeval tv = { 30, 0 };
	/* a connection per POST: the proxy closes each after its answer */
	if (sock >= 0)
		close(sock);
	sock = socket(AF_INET, SOCK_STREAM, 0);
	memset(&a, 0, sizeof a);
	a.sin_family = AF_INET;
	a.sin_port = htons(80);
	inet_pton(AF_INET, dc_ip, &a.sin_addr);
	setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
	if (connect(sock, (struct sockaddr *)&a, sizeof a))
		return -1;
	snprintf(head, sizeof head, "POST /api HTTP/1.1\r\nHost: %s\r\nContent-Type: application/octet-stream\r\n"
		 "Content-Length: %zu\r\nConnection: keep-alive\r\n\r\n", dc_ip, n);
	if (raw_send(head, strlen(head)) || raw_send(d, n) || raw_line(l, sizeof l))
		return -1;
	sscanf(l, "HTTP/%*s %d", &status);
	while (!raw_line(l, sizeof l) && l[0])
		if (!strncasecmp(l, "Content-Length:", 15))
			len = atol(l + 15);
	http_posts++;
	if (status != 200 || len < 0 || len > (long)(sizeof in_buf - in_n - 4)) {
		printf("  !! HTTP %d, %ld bytes\n", status, len);
		return -1;
	}
	if (len == 0)
		return 0;
	in_buf[in_n++] = (unsigned char)len;
	in_buf[in_n++] = (unsigned char)(len >> 8);
	in_buf[in_n++] = (unsigned char)(len >> 16);
	in_buf[in_n++] = (unsigned char)(len >> 24);
	while (len > 0) {
		ssize_t k = recv(sock, in_buf + in_n, (size_t)len, 0);
		if (k <= 0)
			return -1;
		in_n += (size_t)k;
		len -= k;
	}
	return 0;
}

static int http_send(void *c, const void *d, size_t n)
{
	(void)c;
	memcpy(out_buf + out_n, d, n);
	out_n += n;
	if (!started && out_n >= 4) {		/* the TCP transport's 0xeeeeeeee: not for HTTP */
		memmove(out_buf, out_buf + 4, out_n - 4);
		out_n -= 4;
		started = 1;
	}
	while (out_n >= 4) {
		size_t len = out_buf[0] | out_buf[1] << 8 | (size_t)out_buf[2] << 16 | (size_t)out_buf[3] << 24;
		if (out_n < 4 + len)
			break;
		if (post(out_buf + 4, len))
			return -1;
		memmove(out_buf, out_buf + 4 + len, out_n - 4 - len);
		out_n -= 4 + len;
	}
	return 0;
}

static int http_recv(void *c, void *d, size_t n)
{
	(void)c;
	if (in_r + n > in_n)
		return -1;		/* nothing more came: the caller long-polls with http_wait */
	memcpy(d, in_buf + in_r, n);
	in_r += n;
	if (in_r == in_n)
		in_r = in_n = 0;
	return 0;
}

static int pending(void)
{
	return in_n > in_r;
}

static int64_t now_s(void)
{
	return (int64_t)time(0);
}

static double now_ms(void)
{
	struct timeval tv;
	gettimeofday(&tv, 0);
	return tv.tv_sec * 1000.0 + tv.tv_usec / 1000.0;
}

static void say(const char *l)
{
	printf("  mtp: %s\n", l);
}

static uint64_t salts_req, ping_req;
static int got_salts, got_pong, bad_salt, new_session, acks;
static uint64_t to_ack[64];
static int nack;

static void handle(MTP *m, TLR *r, uint64_t msg_id, uint32_t seq, int depth);

static void handle_body(MTP *m, const uint8_t *d, size_t n, uint64_t msg_id, uint32_t seq, int depth)
{
	TLR r;
	tlr_init(&r, d, n);
	handle(m, &r, msg_id, seq, depth);
}

static void handle(MTP *m, TLR *r, uint64_t msg_id, uint32_t seq, int depth)
{
	const uint8_t *start = r->p;
	uint32_t id = tlr_int(r);
	if (seq & 1 && nack < 64)
		to_ack[nack++] = msg_id;
	if (id == TL_MSG_CONTAINER && depth == 0) {
		uint32_t i, count = tlr_int(r);
		printf("  <- msg_container of %u\n", count);
		for (i = 0; i < count && !r->err && i < 1024; i++) {
			uint64_t mid = tlr_long(r);
			uint32_t sq = tlr_int(r), len = tlr_int(r);
			if (r->err || len > (uint32_t)(r->end - r->p) || len % 4) {
				printf("  !! a container item that doesn't fit\n");
				return;
			}
			handle_body(m, r->p, len, mid, sq, depth + 1);
			r->p += len;
		}
		return;
	}
	if (id == TL_RPC_RESULT) {
		uint64_t req = tlr_long(r);
		uint32_t inner;
		TLR in = *r;
		inner = tlr_int(&in);
		if (req == salts_req && inner == (uint32_t)TL_future_salts) {
			TLR s = *r;
			int rc = tl_skip_type(&s, TLT_FutureSalts);
			TLOBJ o;
			tl_open(&o, r, TLT_FutureSalts);
			tl_field(&o, TLF_future_salts_now);
			printf("  <- rpc_result: future_salts (%s), the server's clock %u\n",
			       rc == 0 && s.p == s.end ? "walked whole by the generated tables" : "NOT walked",
			       tlr_int(r));
			got_salts = 1;
		} else if (inner == (uint32_t)TL_rpc_error) {
			char msg[120];
			uint32_t code = tlr_int(&in);
			tlr_string(&in, msg, sizeof msg);
			printf("  <- rpc_error %u %s\n", code, msg);
		} else
			printf("  <- rpc_result for %016llx: %08x\n", (unsigned long long)req, inner);
		return;
	}
	switch (id) {
	case (uint32_t)TL_pong: {
		uint64_t mid = tlr_long(r), pid = tlr_long(r);
		printf("  <- pong (for our message %s, ping id %llx)\n", mid == ping_req ? "yes" : "no",
		       (unsigned long long)pid);
		got_pong = 1;
		break;
	}
	case (uint32_t)TL_bad_server_salt: {
		uint64_t bad = tlr_long(r);
		uint32_t bseq = tlr_int(r), code = tlr_int(r);
		uint64_t salt = tlr_long(r);
		printf("  <- bad_server_salt (code %u): the new salt is taken, and %s sent again\n", code,
		       bad == salts_req ? "get_future_salts" : "the message");
		(void)bseq;
		m->salt = salt;
		bad_salt = 1;
		break;
	}
	case (uint32_t)TL_bad_msg_notification: {
		uint64_t bad = tlr_long(r);
		uint32_t bseq = tlr_int(r), code = tlr_int(r);
		printf("  <- bad_msg_notification %u for %016llx (seq %u)\n", code, (unsigned long long)bad, bseq);
		if (code == 16 || code == 17) {		/* our clock: take the server's from its msg_id */
			m->time_offset = (int64_t)(msg_id >> 32) - now_s();
			printf("     clock fixed: off by %lld s\n", (long long)m->time_offset);
		}
		break;
	}
	case (uint32_t)TL_new_session_created: {
		uint64_t first = tlr_long(r), unique = tlr_long(r), salt = tlr_long(r);
		printf("  <- new_session_created (its salt taken)\n");
		(void)first;
		(void)unique;
		m->salt = salt;
		new_session = 1;
		break;
	}
	case (uint32_t)TL_future_salts: {
		TLR w;
		int rc;
		TLOBJ o;
		tlr_init(&w, start, (size_t)(r->end - start));
		rc = tl_skip_type(&w, TLT_FutureSalts);
		r->p = start;
		tl_open(&o, r, TLT_FutureSalts);
		tl_field(&o, TLF_future_salts_now);
		printf("  <- future_salts (%s), the server's clock %u\n",
		       rc == 0 && w.p == w.end ? "walked whole by the generated tables" : "NOT walked", tlr_int(r));
		got_salts = 1;
		break;
	}
	case (uint32_t)TL_msgs_ack:
		printf("  <- msgs_ack\n");
		acks++;
		break;
	default: {
		TLR s;
		tlr_init(&s, start, (size_t)(r->end - start));
		printf("  <- %08x (%s)\n", id, tl_skip_type(&s, -1) == 0 ? "a known object" : "unknown");
	}
	}
}

static int send_salts(MTP *m)
{
	unsigned char b[16];
	TLW w;
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_get_future_salts);
	tlw_int(&w, 4);
	printf("  -> get_future_salts 4\n");
	return mtp_send(m, b, tlw_len(&w), 1, &salts_req);
}

static int send_ping(MTP *m)
{
	unsigned char b[16];
	TLW w;
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_ping_delay_disconnect);
	tlw_long(&w, 0x41455241ULL);		/* "AERA" */
	tlw_int(&w, 75);
	printf("  -> ping_delay_disconnect 75\n");
	return mtp_send(m, b, tlw_len(&w), 1, &ping_req);
}

static void send_acks(MTP *m)
{
	unsigned char b[600];
	TLW w;
	int i;
	if (!nack)
		return;
	tlw_init(&w, b, sizeof b);
	tlw_int(&w, (uint32_t)TL_msgs_ack);
	tlw_int(&w, 0x1cb5c415UL);
	tlw_int(&w, (uint32_t)nack);
	for (i = 0; i < nack; i++)
		tlw_long(&w, to_ack[i]);
	printf("  -> msgs_ack of %d\n", nack);
	mtp_send(m, b, tlw_len(&w), 0, 0);
	nack = 0;
}

int main(int argc, char **argv)
{
	const char *ip = argc > 1 ? argv[1] : "149.154.167.40";
	int dc = argc > 2 ? atoi(argv[2]) : 2, s, rounds;
	struct sockaddr_in a;
	struct timeval tv = { 20, 0 };
	MTP m;
	double t0;
	static unsigned char buf[MTP_MAXPACKET];
	size_t n;

	printf("mtplive: Telegram's test DC %d at %s, MTProto over HTTP (port 80), layer %d tables\n", dc, ip, TL_LAYER);
	dc_ip = ip;
	(void)a;
	(void)tv;
	(void)s;
	mtp_init(&m, dc, 1);
	m.send = http_send;
	m.recv = http_recv;
	m.now = now_s;
	m.log = say;

	t0 = now_ms();
	if (mtp_create_key(&m, MTP_DH_EXP_BITS)) {
		printf("FAIL auth key: %s\n", m.err);
		return 1;
	}
	printf("auth key: made in %.0f ms (with the network), %d-bit exponent\n", now_ms() - t0, MTP_DH_EXP_BITS);

	if (send_salts(&m) || send_ping(&m))
		return printf("FAIL send: %s\n", m.err), 1;
	for (rounds = 0; rounds < 12 && !(got_salts && got_pong); rounds++) {
		if (!pending()) {	/* long-poll: http_wait, so the server sends what it holds */
			unsigned char b[16];
			TLW w;
			tlw_init(&w, b, sizeof b);
			tlw_int(&w, (uint32_t)TL_http_wait);
			tlw_int(&w, 0);
			tlw_int(&w, 0);
			tlw_int(&w, 5000);
			printf("  -> http_wait\n");
			if (mtp_send(&m, b, tlw_len(&w), 0, 0))
				return printf("FAIL send: %s\n", m.err), 1;
			if (!pending())
				continue;
		}
		if (mtp_recv(&m, buf, sizeof buf, &n)) {
			printf("FAIL recv: %s\n", m.err);
			return 1;
		}
		handle_body(&m, buf, n, m.in_msg_id, m.in_seq, 0);
		send_acks(&m);
		if (bad_salt == 1) {		/* the first salt was refused: once more with the right one */
			bad_salt = 2;
			if (send_salts(&m) || send_ping(&m))
				return printf("FAIL send: %s\n", m.err), 1;
		}
	}
	printf("HTTP posts: %d\n", http_posts);
	printf("mtplive: %s (future_salts %s, pong %s, new_session_created %s, bad_server_salt %s, acks %d)\n",
	       got_salts && got_pong ? "PASS" : "FAIL", got_salts ? "yes" : "no", got_pong ? "yes" : "no",
	       new_session ? "yes" : "no", bad_salt ? "yes" : "no", acks);
	return !(got_salts && got_pong);
}
