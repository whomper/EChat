/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * mtp.h - MTProto 2.0 for EChat's Direct connection: the TCP "intermediate"
 * transport, the auth key's creation, and the encrypted message layer
 * (docs/DESIGN.md 3.1, 3.3). Portable C: the same file on the Atari and on
 * the build machine, which signs in from Linux against Telegram's test DCs.
 *
 * The network and the clock are the caller's (hooks below): on the Atari
 * common's conn layer in slices, on the build machine plain sockets.
 */
#ifndef MTP_H
#define MTP_H
#include <stddef.h>
#include <stdint.h>
#include "mtp_keys.h"

#define MTP_DH_EXP_BITS 320		/* the secret exponent (decided 10 Dec 2026); 2048 = the specification */
/* the largest packet either way; two buffers of it are static. 1 MB fits any
   answer (upload.getFile's limit); the Atari's build sets what its 64 KB file
   parts need (docs/DESIGN.md 3.5) */
#ifndef MTP_MAXPACKET
#define MTP_MAXPACKET (1024 * 1024 + 4096)
#endif

typedef struct {
	/* the caller's: write all n bytes (0 on success); read exactly n bytes (0) */
	int (*send)(void *ctx, const void *d, size_t n);
	int (*recv)(void *ctx, void *d, size_t n);
	void *ctx;
	int64_t (*now)(void);		/* Unix time, seconds; may be wrong: we keep an offset */
	void (*log)(const char *line);	/* may be NULL */

	int dc;				/* 1..5; the test DCs are dc + 10000 in p_q_inner_data_dc */
	int test;
	int started;			/* the transport's first bytes sent */

	unsigned char auth_key[256];
	uint64_t auth_key_id;
	int have_key;
	uint64_t salt, session_id;
	int64_t time_offset;		/* the server's time minus ours */
	uint64_t last_msg_id;
	uint32_t content_sent;		/* content-related messages sent this session (seq_no) */

	/* what the last mtp_recv gave */
	uint64_t in_msg_id;
	uint32_t in_seq;

	unsigned long dh_ms[2];		/* the two exponentiations' times, for the log and TGBENCH */
	char err[160];
} MTP;

void mtp_init(MTP *m, int dc, int test);
/* make the auth key with the DC (3.1): 0, or -1 with m->err */
int mtp_create_key(MTP *m, int exp_bits);
/* a new session (a new session_id; the key and salt kept) */
void mtp_new_session(MTP *m);
/* send one message (encrypted); content: 1 for a call or anything answered,
   0 for msgs_ack and the like; the message's id in *msg_id */
int mtp_send(MTP *m, const void *body, size_t n, int content, uint64_t *msg_id);
/* receive one message, checked and decrypted: its body in buf[0..*n) */
int mtp_recv(MTP *m, unsigned char *buf, size_t max, size_t *n);
/* a new msg_id now (for the caller's containers) */
uint64_t mtp_msg_id(MTP *m);

/* exposed for the tests */
int mtp_factor(uint64_t pq, uint32_t *p, uint32_t *q);
void mtp_kdf2(const unsigned char *auth_key, const unsigned char msg_key[16], int x,
	      unsigned char key[32], unsigned char iv[32]);

#endif
