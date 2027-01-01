/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * mtp.h - MTProto 2.0 for EChat's Direct connection: the auth key's creation
 * as a job in slices, and the encrypted message layer (docs/DESIGN.md 3.1,
 * 3.3). Portable C: the same file on the Atari and on the build machine.
 *
 * It deals in whole packets: the caller's send hook takes one to the
 * transport (tg_link.c frames it), and each packet that comes is handed to
 * mtp_key_step() during the key exchange, then to mtp_open().
 */
#ifndef MTP_H
#define MTP_H
#include <stddef.h>
#include <stdint.h>
#include "mtp_keys.h"
#include "mtp_crypto.h"

#define MTP_DH_EXP_BITS 320		/* the secret exponent (decided 10 Dec 2026); 2048 = the specification */
/* the largest packet either way; two buffers of it are static. 1 MB fits any
   answer (upload.getFile's limit); the Atari's build sets what its 64 KB file
   parts need (docs/DESIGN.md 3.5) */
#ifndef MTP_MAXPACKET
#define MTP_MAXPACKET (1024 * 1024 + 4096)
#endif

/* a received packet being opened in slices (mtp_open_begin, mtp_open_step):
   decrypted in place, its msg_key's hash taken as it goes */
typedef struct {
	unsigned char *buf;		/* the packet, as it came: auth_key_id, msg_key, then the encrypted part */
	size_t len, done;		/* the encrypted part's bytes; of them decrypted */
	unsigned char key[32];
	unsigned char iv[32];		/* the chain: the last ciphertext block, the last plaintext block */
	MC_SHA256 sha;			/* auth_key[96..127], then the plaintext so far */
	int pieces;			/* the hash taken in pieces (else in one at the end: an older TLS.OVL) */
	int on;
} MTP_RX;

/* an outgoing message being sealed in slices (mtp_seal, mtp_seal_step):
   its msg_key's hash over the plaintext first, then its encryption, in
   place in a buffer of its own; nothing goes to the transport before the
   last slice */
typedef struct {
	unsigned char *buf;		/* malloc'd: auth_key_id, msg_key, then the plaintext (sealed in place) */
	size_t len, done;		/* the plaintext's bytes; of them hashed (phase 1), then encrypted (2) */
	int phase;
	int pieces;			/* the hash taken in pieces (else in one: an older TLS.OVL) */
	unsigned char key[32];
	unsigned char iv[32];		/* the chain: the last ciphertext block, the last plaintext block */
	MC_SHA256 sha;			/* auth_key[88..119], then the plaintext so far */
} MTP_TX;
#define MTP_TXQ 4			/* messages being sealed at a time, sent in this order */
#define MTP_SEAL_SMALL 512		/* a plaintext of up to this (before its random extra padding) is sealed and sent at once */

typedef struct {
	/* the caller's: one whole packet to the transport (0 on success) */
	int (*send)(void *ctx, const void *packet, size_t n);
	void *ctx;
	int64_t (*now)(void);		/* Unix time, seconds; may be wrong: we keep an offset */
	void (*log)(const char *line);	/* may be NULL */

	int dc;				/* 1..5; the test DCs are dc + 10000 in p_q_inner_data_dc */
	int test;
	int standin;			/* a rig build's stand-in DC (-DTG_STANDIN): its own RSA key */

	unsigned char auth_key[256];
	uint64_t auth_key_id;
	int have_key;
	uint64_t salt, session_id;
	uint64_t old_session_id;		/* the session before (mtp_new_session): its answers let go */
	int64_t time_offset;		/* the server's time minus ours */
	uint64_t last_msg_id;
	uint32_t content_sent;		/* content-related messages sent this session (seq_no) */

	/* what the last mtp_open gave */
	uint64_t in_msg_id;
	uint32_t in_seq;

	MTP_RX rx;			/* the packet being opened */
	MTP_TX tx[MTP_TXQ];		/* the messages being sealed, the first first */
	int ntx;

	unsigned long dh_ms[2];		/* the two exponentiations' times, for the log and TGBENCH */
	char err[160];
} MTP;

/* pq's factoring (mtp_pq.c) as a job */
typedef struct {
	uint64_t n, ninv;		/* ninv = -n^-1 mod 2^64 */
} MTP_MONT;
typedef struct {
	MTP_MONT m;
	uint64_t c, y, x, ys, qq, g, r, k, i;
	int ph;
	int nw;				/* 1: mtp_pq.c's copy without the 64-bit mulu.l (MTP_PQ_NW) */
} MTP_FACTOR;
int mtp_factor_begin(MTP_FACTOR *f, uint64_t pq);
/* at most `budget` steps: 1 and *p < *q when done, 0 for more, -1 when it can't */
int mtp_factor_step(MTP_FACTOR *f, unsigned long budget, uint32_t *p, uint32_t *q);
#ifdef MTP_PQ_NW
/* the second copy of mtp_pq.c (built without the 68030's 64-bit mulu.l, which a 68040
   or 68060 traps) and the host's word on which to run: 1 on those CPUs */
int mtp_factor_begin_nw(MTP_FACTOR *f, uint64_t pq);
int mtp_factor_step_nw(MTP_FACTOR *f, unsigned long budget, uint32_t *p, uint32_t *q);
int mtp_factor_nw(uint64_t pq, uint32_t *p, uint32_t *q);
int mc_pq_nowide(void);
#endif
/* which copy a CPU runs: the second on a 68040 or better (its _CPU cookie), except a Vampire's 68080
   (is080: common's cpu_is_080(), whatever _CPU reads: its TOS 80, EmuTOS 40, FreeMiNT 60 or 80), which
   does the 64-bit mulu.l in hardware. Here, not in echat_host.c, so the table is tested on the build machine */
static inline int mtp_pq_nowide_for(long cpu, int is080)
{
	return cpu >= 40 && !is080;
}

/* the auth key's creation (3.1) as a job */
typedef struct {
	int state, exp_bits;
	unsigned char nonce[16], server_nonce[16], new_nonce[32];
	unsigned char pqs[8];
	uint32_t pqlen, p, q, g;
	MTP_FACTOR f;
	unsigned char key[32], iv[32];		/* the temporary AES key from the nonces */
	unsigned char g_a[256], b[256], g_b[256], auth_key[256];
	int64_t server_time;
} MTP_KEYJOB;
enum { MTP_K_DONE = 0, MTP_K_WAIT = 1, MTP_K_MORE = 2 };

void mtp_init(MTP *m, int dc, int test);
/* start it: req_pq_multi goes out. 0, or -1 with m->err */
int mtp_key_begin(MTP *m, MTP_KEYJOB *j, int exp_bits);
/* the job's next slice: MTP_K_WAIT wants the next packet (pkt, n), MTP_K_MORE
   is to be called again (pkt NULL), MTP_K_DONE: m has its key; -1 with
   m->err. `budget` bounds pq's factoring steps in one call (an exponentiation
   is one call, on the DSP where there is one) */
int mtp_key_step(MTP *m, MTP_KEYJOB *j, const unsigned char *pkt, size_t n, unsigned long budget);
/* the job's slice that comes next: 1 when it waits for a packet */
int mtp_key_waits(const MTP_KEYJOB *j);
/* a new session (a new session_id; the key and salt kept) */
void mtp_new_session(MTP *m);

/* random bytes from the pool (mtp.c): mtp_pool_fill draws MTP_POOL_STEP
   bytes from TLS.OVL, one call, in a turn that does nothing else, while
   mtp_pool_low says the pool is filling (from half to nearly full);
   mtp_random hands bytes out, each once */
#define MTP_POOL_SIZE 384	/* the random pool (mtp.c) */
#define MTP_POOL_STEP 64	/* drawn in one turn */
void mtp_random(void *out, size_t n);
int mtp_pool_low(void);
void mtp_pool_fill(void);
void mtp_pool_wipe(void);
/* send one message (encrypted); content: 1 for a call or anything answered,
   0 for msgs_ack and the like; the message's id in *msg_id */
int mtp_send(MTP *m, const void *body, size_t n, int content, uint64_t *msg_id);
/* a packet that came, checked and decrypted in place: its body at *body, *n bytes */
int mtp_open(MTP *m, unsigned char *pkt, size_t len, unsigned char **body, size_t *n);
/* the same in slices (a 64 KB file part is seconds of a 68030's AES and
   SHA-256): begin takes the packet (it stays where it is until the end;
   0, or -1 with m->err), then each step decrypts and hashes up to `bytes`
   more (a multiple of 16; at least 16): 0 for more, 1 when it is whole and
   its msg_key, session, length and padding have been checked (*body, *n
   as mtp_open's), -1 when it is refused. Nothing of it is given before the
   last step's checks, so a forged packet costs only the time */
int mtp_open_begin(MTP *m, unsigned char *pkt, size_t len);
int mtp_open_step(MTP *m, size_t bytes, unsigned char **body, size_t *n);
/* a packet being opened let go (its connection closed) */
void mtp_open_cancel(MTP *m);
/* a message sealed in slices: as mtp_send (its msg_id, seq_no and salt
   taken now, its padding drawn now), but a plaintext of more than
   MTP_SEAL_SMALL bytes is queued, and each mtp_seal_step hashes or encrypts
   up to `bytes` more of the first in the queue (a multiple of 16; at least
   16; a TLS.OVL without SHA-256 in pieces hashes it in one step). A message
   goes to the transport, whole, at its last slice, the queue's messages in
   their order; small ones (and any while the queue is full or there is no
   memory) at once, as mtp_send. 0, or -1 with m->err */
int mtp_seal(MTP *m, const void *body, size_t n, int content, uint64_t *msg_id);
/* the next slice: 1 while more is being sealed, 0 when nothing is, -1 when
   a sealed message couldn't be given to the transport (m->err) */
int mtp_seal_step(MTP *m, size_t bytes);
/* the messages being sealed, let go (a new session, the connection closed) */
void mtp_seal_cancel(MTP *m);
/* a new msg_id now (for the caller's containers) */
uint64_t mtp_msg_id(MTP *m);
/* the server's time minus ours, learned: the msg_ids from here on by it */
void mtp_set_offset(MTP *m, int64_t offset);

/* exposed for the tests */
int mtp_factor(uint64_t pq, uint32_t *p, uint32_t *q);
void mtp_kdf2(const unsigned char *auth_key, const unsigned char msg_key[16], int x,
	      unsigned char key[32], unsigned char iv[32]);

#endif
