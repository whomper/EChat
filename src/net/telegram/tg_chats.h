/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * tg_chats.h - Telegram's people and chats as EChat's network core sees them
 * (net.h's ECN_CHAT): the peers Telegram has told us of (users, groups,
 * supergroups) with the access hashes later calls need, and
 * messages.dialogs read into chat-list rows. A chat's id in net.h is the
 * peer's kind and number: "u42" a user, "g42" a basic group, "s42" a
 * supergroup or a broadcast channel (Telegram's channels share the numbers);
 * a channel's row says it is one, and whether the account may post in it.
 */
#ifndef TG_CHATS_H
#define TG_CHATS_H
#include <stdint.h>
#include "../net.h"
#include "tl.h"

typedef struct {
	uint64_t id, hash;		/* hash: the access hash (users, supergroups) */
	char kind;			/* 'u', 'g', 's'; 'b' a broadcast channel */
	char self;			/* the account's own user */
	char post;			/* a broadcast channel the account may post in (its creator, an
					   admin with post_messages) */
	char name[ECN_NAME];		/* a user's first and last name, a group's title */
	uint64_t photo;			/* the profile photo's id (0: none): the picture's version */
	unsigned char pdc;		/* its data centre */
} TG_PEER;

/* a chat-list answer (messages.dialogs or messages.dialogsSlice) once its
   chats and users are read: whether more may come, and where the page after
   it starts (messages.getDialogs' offset_date, offset_id, offset_peer): its
   last dialog in Telegram's order that isn't pinned (the pinned ones come
   first, on the first page only), the date of its top message, its peer
   with the access hash an InputPeer needs */
typedef struct {
	int ready;			/* set when an answer has been read (the adapter clears it) */
	int slice;			/* a dialogsSlice: part of the list; 0: the whole list */
	long count;			/* a slice's count: the account's dialogs in all */
	int dialogs;			/* the dialogs in this answer (folders too) */
	int have;			/* the next page's offset below was found */
	int64_t date;
	uint32_t id;
	char kind;
	uint64_t peer, hash;
} TG_PAGE;

typedef struct {
	TG_PEER *p;
	int n, max;
	int64_t now;			/* Unix time, for a mute's end (the adapter sets it) */
	TG_PAGE page;			/* the last chat-list answer read */
	char last_kind;			/* the peer the last single Chat or Peer read named (tg_read_chat, tg_read_peer) */
	uint64_t last_id;
} TG_PEERS;

int tg_peers_init(TG_PEERS *ps, int max);
void tg_peers_free(TG_PEERS *ps);
TG_PEER *tg_peer(TG_PEERS *ps, char kind, uint64_t id);
/* a Vector<User> or Vector<Chat> read into the table: 0, or -1 when it doesn't fit */
int tg_read_users(TG_PEERS *ps, TLR *r);
int tg_read_chats(TG_PEERS *ps, TLR *r);
/* a peer's id as net.h's text ("u42"), and back: 0, or -1 */
void tg_chat_id(char kind, uint64_t id, char out[ECN_ID]);
int tg_chat_parse(const char *s, char *kind, uint64_t *id);

/* messages.dialogs or messages.dialogsSlice: its users and chats into the
   table, then each dialog as a row, newest first, through emit; the number
   of rows, or -1 when the answer doesn't fit */
int tg_read_dialogs(TG_PEERS *ps, TLR *r, void (*emit)(void *u, const ECN_CHAT *c), void *u);

/* a photo's file, as upload.getFile asks for it: the size EChat shows in
   the chat ('m', 320 px, or the largest under it) and the one the viewer
   shows ('x', 800 px, or the nearest); each with its width, height and
   bytes. The file reference points into the packet. */
#define TG_FREF 64
typedef struct {
	uint64_t id, hash;
	const uint8_t *ref;
	uint32_t reflen;
	int dc;
	char type[2];			/* [0] the chat's size, [1] the viewer's */
	int w[2], h[2];
	uint32_t bytes[2];
	const uint8_t *strip;		/* the stripped size (a blurred thumbnail), in the packet; 0 none */
	uint32_t striplen;
} TG_PHOTO;

/* one message as the network core needs it: the text points into the
   packet (tlen bytes, no NUL), valid while the packet is */
typedef struct {
	char kind, from_kind;		/* the chat's peer; the sender's ('u' a user) */
	uint64_t peer, from;
	uint32_t id, reply_to;
	int out, service, photo;
	int64_t date;
	const char *text;
	uint32_t tlen;
	TG_PHOTO ph;			/* photo: 1 and this filled (photo: 2, an empty one) */
	const char *what;		/* media EChat doesn't show: its name ("Sticker", "Voice message"); 0 none */
} TG_MSG;

/* a Message: 1 and *m filled, 0 for one EChat leaves out (messageEmpty), -1 when it doesn't fit */
int tg_read_message(TLR *r, TG_MSG *m);
/* messages.Messages (getHistory's answer): users and chats into the table,
   then each message, newest first, through emit; their number, or -1 */
int tg_read_history(TG_PEERS *ps, TLR *r, void (*emit)(void *u, const TG_MSG *m), void *u);

/* ---------------- a big answer read in slices ----------------
   messages.Dialogs or messages.Messages read one item at a time (a dialog,
   a message, a chat or a user), so that the adapter's step() can stop
   whenever its slice's time is up ("nothing blocks"). The answer is read
   in one pass, as it comes: the dialogs (or messages) kept, then the chats
   and users into the table, then the rows (or messages) given out. */
enum { TG_JOB_DIALOGS, TG_JOB_HISTORY, TG_JOB_DIFF };
/* a job's phases: the dialogs, the messages, (a difference's other
   updates,) the chats, the users read; then the rows (or messages, and a
   difference's updates) given out */
enum { TG_JOB_READ, TG_JOB_MSGS, TG_JOB_UPDS, TG_JOB_CHATS, TG_JOB_USERS, TG_JOB_EMIT, TG_JOB_DONE };
#define TG_JOB_MAX 200			/* rows or messages kept from one answer (Telegram sends 100 at most) */

typedef struct {
	char kind;
	uint64_t id;
	uint32_t top;
	int unread;
	unsigned flags;
} TG_DLG;

/* a dialog's last message, as much as a row needs */
typedef struct {
	char kind, from_kind;
	uint64_t peer, from;
	uint32_t id;
	int out;
	int64_t date;
	char text[ECN_NAME];
} TG_LAST;

typedef struct {
	int what;			/* TG_JOB_... */
	int phase, err;			/* TG_JOB_READ ... */
	TLR r;
	TLOBJ o;			/* the answer's object (o.r points at r: a job isn't moved) */
	int fd, fm, fc, fu;		/* its fields: dialogs, messages, chats, users */
	int fup, fst;			/* a difference's: other updates, state */
	TLR ups;			/* a difference's other updates, given out after its messages */
	uint32_t nups;
	uint32_t left;			/* the items left in the vector being read */
	int max;
	TG_DLG *dlg;
	TG_LAST *last;
	TG_MSG *msg;
	int ndlg, nlast, nmsg, next;
	int ndlgs;			/* the dialogs in the answer (ndlg: those kept) */
	long count;			/* a dialogsSlice's count; -1 the whole list */
	int rows;			/* given out so far */
	uint8_t *own;			/* the answer's bytes, freed with the job (0: the caller's) */
	int tag;			/* the caller's (the adapter's page of a chat's history) */
	/* a difference (updates.Difference): its state, then each of its other
	   updates, given to these as the giving out begins and after its
	   messages (the reader at the object; set them after tg_job_begin) */
	void (*state)(void *u, TLR *r);
	void (*update)(void *u, TLR *r);
} TG_JOB;

/* a job begun on len bytes at data (own: a malloc'd block it frees, or 0):
   1 with items to read, 0 when there is nothing (not modified; for a
   difference, an empty or too long one: j->o.ctor says which, j->r at its
   fields), -1 when the answer doesn't fit. The bytes stay put until
   tg_job_free. */
int tg_job_begin(TG_JOB *j, int what, const uint8_t *data, size_t len, uint8_t *own);
/* one item read, or one row (chat) or message (msg) given out: 1 while
   there is more, 0 when the job is done (j->rows given out), -1 when the
   answer doesn't fit */
int tg_job_step(TG_JOB *j, TG_PEERS *ps, void (*chat)(void *u, const ECN_CHAT *c),
		void (*msg)(void *u, const TG_MSG *m), void *u);
void tg_job_free(TG_JOB *j);

/* one Chat read into the table (a ChatInvite's, a ResolvedPeer's): its kind and id in ps->last_kind
   and last_id; 0, or -1 when it doesn't fit */
int tg_read_chat(TG_PEERS *ps, TLR *r);
/* one Peer: 'u', 'g' or 's' (a channel) and its id; 0, or -1 */
int tg_read_peer(TLR *r, char *kind, uint64_t *id);
/* a peer of the table as a chat-list row (no time, no preview), as the list gives it; 0, or -1 when
   the table doesn't know it */
int tg_peer_row(TG_PEERS *ps, char kind, uint64_t id, ECN_CHAT *row);

#endif
