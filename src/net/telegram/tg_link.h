/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * tg_link.h - MTProto's transport to one data center, in slices: whole
 * packets in and out over the host's non-blocking connections (net.h's
 * ECN_HOST). Two kinds:
 *   LINK_TCP   the TCP "intermediate" transport (0xeeeeeeee, then each
 *              packet after its length), port 443: the Atari's way;
 *   LINK_HTTP  each packet POSTed to http://DC/api, the answer the next
 *              packet (port 80): for networks that pass only the web, and
 *              the build machine's cloud containers.
 * Nothing blocks: tg_link_step() moves what it can and returns.
 */
#ifndef TG_LINK_H
#define TG_LINK_H
#include <stddef.h>
#include "../net.h"
#include "mtp.h"

enum { LINK_TCP, LINK_HTTP };

#define LINK_OUTQ 8			/* packets waiting to go (HTTP: one a request) */

typedef struct {
	const ECN_HOST *h;
	int kind, sock;
	char host[48];
	int port;
	int started;			/* TCP: the 0xeeeeeeee sent */

	/* out: packets queued, each [4-byte length][bytes] */
	unsigned char *out;
	size_t out_n, out_sent;		/* bytes queued; of them sent (TCP: as a stream) */
	int out_packets;

	/* in: what came; whole packets at in[0] as [4-byte length][bytes] (HTTP's body put so too) */
	unsigned char *in;
	size_t in_n;

	/* HTTP: the request in flight */
	int http_busy;			/* 1: posted, waiting for the answer */
	size_t req_len;			/* the request at the queue's head, header and packet; 0: not made yet */
	int retried;
	size_t http_head;		/* the answer's header bytes seen, before the body */
	long http_len;			/* its Content-Length; -1 until the headers are in */
	int http_status;
	unsigned long t_last;		/* ms of the last byte either way, for the timeout */
	int expect;			/* TCP: an answer is due (tg_link_expect): 1 a call, 2 a key step */
	int probed;			/* TCP: the silence's ping asked (1), until a byte comes */
	int probe_due;			/* TCP: the owner is to send a ping now (tg_net), then clears it */
	unsigned long t_expect;		/* TCP: ms since which nothing came while one was due */
	unsigned long t_open;		/* ms the socket opened */
	unsigned long n_out, n_in;	/* bytes sent and received on this socket (the log) */
	int got_any;			/* a byte came on this socket (the log: the first answer) */

	int err;			/* the transport's error code (Telegram's, e.g. -404), or -1 */
	int not_tg;			/* TCP: what came isn't Telegram's (a filter on port 443) */
	int said_len;			/* TCP: the first packet's length logged */
	char why[80];
} TG_LINK;

/* buffers of MTP_MAXPACKET + 1 KB each from malloc; host may say its port ("host:port"); 0 or -1 */
int tg_link_init(TG_LINK *l, const ECN_HOST *h, int kind, const char *host);
void tg_link_free(TG_LINK *l);
/* queue one packet (copied); 0, or -1 when there is no room */
int tg_link_send(TG_LINK *l, const void *d, size_t n);
/* move bytes: 0 while all is well, -1 when the connection failed (l->why) */
int tg_link_step(TG_LINK *l);
/* the packet at the head of what came: 1 and *p, *n; it stays until tg_link_drop */
int tg_link_packet(TG_LINK *l, unsigned char **p, size_t *n);
void tg_link_drop(TG_LINK *l);
/* nothing waiting to go and no answer awaited */
int tg_link_idle(const TG_LINK *l);
void tg_link_close(TG_LINK *l);

/* the caller says whether an answer is due (a call sent and not yet
   answered, a key exchange's step): over TCP, while one is, a line that
   brings nothing for tg_link_timeout fails. An ack sent has none */
void tg_link_expect(TG_LINK *l, int on);

extern unsigned long tg_link_timeout;	/* ms a line may bring nothing: 60000 */

#endif
