/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * net.h - EChat's messaging networks as adapters (decided 10 Dec 2026: Telegram
 * is one network among those EChat may support, not EChat itself).
 *
 * EChat's core (the window, the chat list, the chat, sign-in, Settings, the
 * cache) knows only what is here: accounts, chats, messages and photos, with
 * opaque ids and UTF-8 text. A network is an ECN_NET: a table of calls its
 * adapter implements. Telegram's is src/net/telegram (MTProto on the Atari,
 * the Direct connection); the Gateway's (src/net/gateway, phase 1b) speaks
 * docs/DESIGN.md 4.3's lines to the Gateway, which serves any network it has
 * a backend for (TDLib for Telegram).
 *
 * Everything is asynchronous for GEM: a call starts work and returns at once;
 * the core calls step() on every event turn (a slice of work, a turn's worth:
 * guidelines "Speed") and takes what happened from poll(). Nothing blocks.
 */
#ifndef NET_H
#define NET_H

#include <stddef.h>
#include <stdint.h>

#define ECN_ID 48		/* ids are the network's, as text: Telegram's 64-bit numbers, others' strings */
#define ECN_NAME 64

/* ---------------- what a network can do ---------------- */

enum {
	ECN_CAP_DIRECT = 1 << 0,	/* runs on the Atari itself (a Direct connection) */
	ECN_CAP_GATEWAY = 1 << 1,	/* reached through the Gateway */
	ECN_CAP_GROUPS = 1 << 2,
	ECN_CAP_PHOTOS = 1 << 3,	/* photos shown */
	ECN_CAP_SEND_PHOTOS = 1 << 4,
	ECN_CAP_REPLY = 1 << 5,		/* a reply names the message it answers */
	ECN_CAP_READ_RECEIPTS = 1 << 6,
	ECN_CAP_ONLINE = 1 << 7,	/* online and last-seen status */
	ECN_CAP_ACCOUNTS = 1 << 8	/* the service takes a bot's account or the person's own: Settings has the choice
					   (the setting "account": "bot", or "user"), and the sign-in asks in its words */
};

/* the sign-in steps a network may ask for, in the order it asks */
enum {
	ECN_ASK_NONE,			/* signed in */
	ECN_ASK_PHONE,			/* a phone number, international */
	ECN_ASK_CODE,			/* a code sent elsewhere (hint: where, its length) */
	ECN_ASK_PASSWORD,		/* a password (hint: the account's own hint) */
	ECN_ASK_QR,			/* show the event's text as a QR code (hint: the steps on the
					   phone, in the network's words; seconds: how long it lasts),
					   wait; a new one may follow. sign_in(ECN_ASK_QR, "") asks for one
					   in place of the phone number */
	ECN_ASK_USER,			/* a user name and a password, together */
	ECN_ASK_SERVER,			/* a server address (networks with many servers) */
	ECN_ASK_NAME,			/* a new account's name: "First Last" (Telegram's sign-up) */
	ECN_ASK_TOKEN			/* a bot's or an account's token (Discord's), masked, one field; hint: a word of
					   guidance or why the last one was refused. Kept encrypted by
					   the host, never logged */
};

/* ---------------- what the program lends an adapter ---------------- */

typedef struct {
	/* the network: a TCP connection to host:port (handles >= 0); read and
	   write never block: they give what they could, 0 when nothing yet, -1
	   when the connection ended */
	int (*open)(const char *host, int port);
	long (*read)(int h, void *buf, long max);
	long (*write)(int h, const void *buf, long n);
	void (*close)(int h);
	/* the clock: ms since some point, and Unix time (may be wrong: networks
	   keep their own offset) */
	unsigned long (*ms)(void);
	int64_t (*now)(void);
	/* this account's files (keys, state), in the program's folder: a name
	   the adapter chooses, prefixed with its own (Telegram's "TG...") so that
	   two networks' files never meet */
	char *(*load)(const char *name, long *len);
	int (*save)(const char *name, const void *data, long len);	/* kept encrypted (G 7.2) */
	void (*log)(const char *line);	/* never a message, a code or a key (G 7.2) */
	/* the program's settings for this network, by name ("" or NULL when not
	   set): Telegram's "transport" (tcp, http), "test" (1: the test DCs),
	   "server" (a stand-in's address, the rigs'), "api_id", "api_hash".
	   Each service has settings of its own (atari/echat_host.c: one table per service slot) */
	const char *(*setting)(const char *name);
	void *ctx;
	/* a file the user picked (a photo to send): its size, and a part of it
	   read at an offset; -1 when it can't be read. NULL: no files to send */
	long (*file_size)(const char *path);
	long (*file_read)(const char *path, long offset, void *buf, long n);
	/* the screen's pens, as the program shows pictures (a Gateway asked for pens, GATEWAY-PROTOCOL 8.3): n
	   colors (R G B, 0-255, by hardware register) into rgb, at most max of them; returns n, 0 when there are
	   none. NULL: the host has none (docs/DESIGN-NOTE-GATEWAY-PALETTE.md) */
	int (*palette)(unsigned char *rgb, int max);
} ECN_HOST;

/* ---------------- what comes back ---------------- */

enum {
	ECN_EV_NONE,
	ECN_EV_STATUS,			/* text: the connection's words ("Online", "Connecting…") */
	ECN_EV_SIGNIN,			/* ask: the next step (ECN_ASK_...), hint */
	ECN_EV_CHAT,			/* a chat-list row, new or changed: chat */
	ECN_EV_MESSAGE,			/* a message, new or changed: msg */
	ECN_EV_DELETED,			/* msg.chat, msg.id */
	ECN_EV_READ,			/* the other side read up to msg.id in msg.chat */
	ECN_EV_PHOTO,			/* a photo's bytes came: msg.chat, msg.id, msg.photo_w/h,
					   data, len (a JPEG, or with ECN_PHOTO_PENS in code the
					   screen's pens as EWeb's EWPN file); code & ECN_PHOTO_BIG the
					   big one. data 0: it couldn't be fetched, and text says why.
					   The core may keep data past the next poll without a copy:
					   take_data */
	ECN_EV_WAIT,			/* the network asks for a pause: seconds */
	ECN_EV_ERROR,			/* text, for an alert; code the network's */
	ECN_EV_AD,			/* a sponsored message for a channel (Telegram's terms 3.3), to
					   show after its newest post marked "Sponsored": msg.chat,
					   msg.id (the adapter's, for ad()), ad */
	ECN_EV_PAGE,			/* a page of a chat's messages (open, open_newer) has come
					   whole, after its ECN_EV_MESSAGEs: msg.chat; ask which way
					   (ECN_PAGE_...); code the messages it held, seconds the
					   count asked for (fewer: the chat's start, or its newest) */
	ECN_EV_GONE,			/* a chat left or its history deleted (leave, delete_chat): msg.chat; the
					   core takes its row out and closes it if it is open */
	ECN_EV_LINK,			/* a link followed (resolve, join): code says what it led to
					   (ECN_LINK_...); for a chat, chat is its row (id, title, flags: not in
					   the list, no time) and msg.id the message the link names ("" none); for an
					   invite chat has the title and flags (id ""), hint the token join() takes,
					   seconds its members, text its description; for none text says why */
	ECN_EV_FOUND,			/* a result of search(): chat is its row (id, title, flags; a person's flags
					   have no GROUP or CHANNEL); code 1: one of the account's own chats */
	ECN_EV_FOUND_END,		/* the search is answered: all its results came before this */
	ECN_EV_ICON			/* a picture's bytes came (get_icon, docs/DESIGN-ICONS.md): code what
					   (ECN_ICON_...), msg.chat its id, hint its version (the text the row's icon
					   field carries), data, len (a JPEG or PNG, up to 24 KB; core copies). data 0:
					   there is none, or it couldn't be fetched (text says why, never shown) */
};
enum { ECN_ICON_CHAT = 1, ECN_ICON_SERVER = 2 };
/* ECN_EV_PHOTO's code, bits */
enum { ECN_PHOTO_BIG = 1, ECN_PHOTO_PENS = 2 };
enum { ECN_LINK_CHAT = 1, ECN_LINK_INVITE, ECN_LINK_NONE };
enum { ECN_PAGE_NEWEST, ECN_PAGE_OLDER, ECN_PAGE_NEWER };

/* ECN_EV_ERROR's codes that a window tells apart without reading the words (a Gateway-linked network's link, DESIGN 16).
   401 and 423 are the Gateway's own (unlinked on the phone; locked out); the rest are the adapter's, above 900 so that
   no code the Gateway passes on (HTTP-like, GATEWAY-SIGNAL 6) can meet them. Any other error has its words alone */
enum {
	ECN_ERR_UNLINKED = 401, ECN_ERR_LOCKED = 423,
	ECN_ERR_EXPIRED = 901,		/* the phone was not online for 30 days: the Gateway dropped the device */
	ECN_ERR_LINK_TIMEOUT = 902,	/* the QR code was not scanned in time */
	ECN_ERR_LINK_REFUSED = 903,	/* the phone refused the link */
	ECN_ERR_LINK_LIMIT = 904,	/* the phone has its most linked devices */
	ECN_ERR_LINK_FAILED = 905,	/* any other reason the link failed */
	ECN_ERR_NOANSWER = 906		/* the Gateway does not answer */
};

typedef struct {
	char id[ECN_ID];
	char title[ECN_NAME];
	char preview[ECN_NAME];		/* the last message, a line */
	int64_t time;			/* of the last message, Unix */
	int unread;
	unsigned flags;			/* ECN_CHAT_... */
	/* where a network with servers files the row (Discord's guild and
	   category; DESIGN 15, layout A): "" for a row that has none (Telegram's
	   all, Discord's direct messages, which come first). Rows of one guild
	   and category come in the order the network shows them */
	char guild[ECN_NAME];
	char category[ECN_NAME];
	/* pictures (DESIGN-ICONS.md): the version of this chat's picture (a tag that changes when the picture
	   does and never otherwise: Telegram's photo id, Discord's avatar hash), "" none; for a row with a guild
	   the guild's id and the version of its icon. Only compared and hashed by the core */
	char icon[40];
	char gid[24], gicon[40];
} ECN_CHAT;
/* CHANNEL: a broadcast channel (its posts have no sender of their own);
   READONLY: the account can't write in it (a channel it doesn't run) */
enum { ECN_CHAT_GROUP = 1, ECN_CHAT_PINNED = 2, ECN_CHAT_MUTED = 4, ECN_CHAT_ONLINE = 8, ECN_CHAT_CHANNEL = 16,
       ECN_CHAT_READONLY = 32, ECN_CHAT_SUPER = 64 };
/* SUPER: a group that is a channel in the network's own terms (Telegram's supergroup): the account
   leaves it as it leaves a channel, and deleting it is leaving it */

typedef struct {
	char chat[ECN_ID], id[ECN_ID], reply_to[ECN_ID];
	char sender[ECN_NAME];		/* in a group; "" for one's own */
	int64_t time;
	unsigned flags;			/* ECN_MSG_... */
	int kind;			/* ECN_KIND_... */
	const char *text;		/* UTF-8, valid until the next poll */
	int photo_w, photo_h;		/* ECN_KIND_PHOTO */
	const unsigned char *thumb;	/* ECN_KIND_PHOTO: a tiny blurred JPEG to show until the
					   photo comes (Telegram's stripped size), valid until the
					   next poll; 0 none */
	long thumb_len;
	const char *what;		/* ECN_KIND_OTHER: "Sticker", "Voice message 0:12" */
} ECN_MSG;
enum { ECN_MSG_OUT = 1, ECN_MSG_READ = 2, ECN_MSG_EDITED = 4, ECN_MSG_SERVICE = 8, ECN_MSG_SENDING = 16 };
enum { ECN_KIND_TEXT, ECN_KIND_PHOTO, ECN_KIND_OTHER };

/* a sponsored message: UTF-8, valid until the next poll; "" where it has none */
typedef struct {
	const char *title, *text, *button;	/* its sponsor's name, its words, its button's */
	const char *info;		/* sponsor_info and additional_info, for small print (a line each) */
	const char *url;		/* where a click leads (a t.me link, a web address) */
} ECN_AD;

typedef struct {
	int type;			/* ECN_EV_... */
	int ask;			/* ECN_EV_SIGNIN */
	char hint[ECN_NAME];
	char text[160];			/* ECN_EV_STATUS, ECN_EV_ERROR */
	int code, seconds;
	ECN_CHAT chat;
	ECN_MSG msg;
	const unsigned char *data;	/* ECN_EV_PHOTO, valid until the next poll (unless taken:
					   ECN_NET's take_data) */
	long len;
	ECN_AD ad;			/* ECN_EV_AD */
} ECN_EVENT;

/* ---------------- a network ---------------- */

typedef struct ECN ECN;		/* one account on one network: the adapter's own */

typedef struct {
	const char *name;		/* "telegram": in the INF (NET=), the Gateway's HELLO */
	const char *title;		/* "Telegram": in menus and Settings */
	const char *about;		/* the line its terms ask the user to see (Telegram's 2.2) */
	unsigned caps;			/* ECN_CAP_... */

	/* an account: made (its files read through host), and ended */
	ECN *(*create)(const ECN_HOST *host);
	void (*destroy)(ECN *n);

	/* start: connect, and sign in if the account has keys; events follow */
	int (*start)(ECN *n);
	/* a slice of work for this event turn: at most about `ms` milliseconds */
	void (*step)(ECN *n, unsigned ms);
	/* what happened: 1 and *ev filled, or 0 */
	int (*poll)(ECN *n, ECN_EVENT *ev);

	/* the answer to an ECN_EV_SIGNIN (ask says which); text may be "" for
	   "send the code again" (ECN_ASK_CODE) or "use another way" */
	int (*sign_in)(ECN *n, int ask, const char *text);
	int (*sign_out)(ECN *n);

	/* chat rows: offset 0 the first page (asked again, its rows come
	   changed), offset > 0 the page after the last one given; ECN_E_NOTYET
	   while a page is on its way, ECN_E_END when there are no more */
	int (*list)(ECN *n, int offset, int count);
	int (*open)(ECN *n, const char *chat, const char *before, int count);	/* messages */
	int (*mark_read)(ECN *n, const char *chat, const char *upto);
	int (*send_text)(ECN *n, const char *chat, const char *reply_to, const char *utf8);
	int (*get_photo)(ECN *n, const char *chat, const char *msg, int big);
	/* a photo from a file (host's file_read), with a caption; the status
	   line says how it goes, and the message comes back as ECN_EV_MESSAGE */
	int (*send_photo)(ECN *n, const char *chat, const char *path, const char *caption);
	void (*stop)(ECN *n);		/* Esc or Undo: drop what waits */
	/* a chat's settings: ECN_SET_MUTE, ECN_SET_PIN, on or off; the row comes
	   back changed as ECN_EV_CHAT. NULL: the network has none */
	int (*set_chat)(ECN *n, const char *chat, int what, int on);
	/* where the user's own key for the network is kept, when it needs one
	   (Settings asks for it, the host keeps it encrypted under this name and
	   gives it as the "api_id" and "api_hash" settings); NULL: none */
	const char *key_file;
	/* an ECN_EV_PHOTO's bytes kept without a copy (a big photo is some
	   200 KB: 50 ms of a Falcon's copying). Called with the event poll()
	   has just given, before the next poll: the data is the core's from
	   then on, valid until the core gives it to free_data (which needs no
	   account: it may come after destroy). 0: not handed over (the core
	   copies it, as before). NULL calls: the network hands nothing over */
	void *(*take_data)(ECN *n, const ECN_EVENT *ev);
	void (*free_data)(void *data);
	/* a chat's messages after the message `after`, count of them (the
	   core kept fewer than the chat has and dropped its newest end: they
	   are asked for again as the user scrolls back down); NULL: none */
	int (*open_newer)(ECN *n, const char *chat, const char *after, int count);
	/* a sponsored message (ECN_EV_AD) shown on the screen (ECN_AD_VIEW,
	   once) or clicked (ECN_AD_CLICK): told to the network, as its terms
	   ask; NULL: the network has none */
	int (*ad)(ECN *n, const char *chat, const char *id, int what);
	/* a group, supergroup or channel left; a chat's history deleted from the account's list
	   (revoke: for the other side too, where the network lets it: a one-to-one chat), a group
	   left first. The answer is ECN_EV_GONE, or ECN_EV_ERROR with the network's words; NULL: the
	   network has none */
	int (*leave)(ECN *n, const char *chat);
	int (*delete_chat)(ECN *n, const char *chat, int revoke);
	/* a link in a message (a t.me link, an invite, @name) followed: ECN_OK and ECN_EV_LINK
	   follows, or ECN_E_NOTSUP when it is not a link to a chat of this network's (the core then
	   shows where it leads); join(token) joins the chat an ECN_LINK_INVITE named, and ECN_EV_LINK
	   (ECN_LINK_CHAT) follows; a chat id (a public channel or group not joined: the chat of a link or a
	   search result) is joined the same way. NULL: the network has none */
	int (*resolve)(ECN *n, const char *link);
	int (*join)(ECN *n, const char *token);
	/* people, groups and channels whose names start with q (3 characters or more, UTF-8): ECN_EV_FOUND
	   for each, then ECN_EV_FOUND_END; a search asked while another is on its way takes its place (the
	   first's answer is dropped). NULL: the network has none */
	int (*search)(ECN *n, const char *q);
	/* a small picture of a chat's person or group (ECN_ICON_CHAT, id its row's) or of a guild (ECN_ICON_SERVER,
	   id the row's gid): ECN_OK and ECN_EV_ICON follows (data 0 when there is none), or ECN_E_NOTSUP/ECN_E_STATE.
	   The core asks lazily, one at a time, never faster than the network's rules (icons.c). NULL: none */
	int (*get_icon)(ECN *n, int what, const char *id);
} ECN_NET;
enum { ECN_AD_VIEW = 1, ECN_AD_CLICK = 2 };
enum { ECN_SET_MUTE = 1, ECN_SET_PIN = 2 };

/* calls answer 0 when the work started, or one of these */
enum { ECN_OK = 0, ECN_E_NOTYET = -1, ECN_E_NOTSUP = -2, ECN_E_STATE = -3, ECN_E_MEMORY = -4,
       ECN_E_END = -5 };

/* the networks this build knows (src/net/nets.c), and one by name */
extern const ECN_NET *const ecn_nets[];
const ECN_NET *ecn_find(const char *name);

#endif
