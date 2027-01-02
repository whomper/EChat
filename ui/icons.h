/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * icons.h - small pictures for chats and servers, loaded lazily and cached (docs/DESIGN-ICONS.md): a RAM table of
 * decoded pictures with the screen's forms, a lazy queue (one request in flight, the rows in view first, throttled,
 * quiet while the user types) and a disk cache of the pictures as the services sent them (ICONS beside ECHAT.INF).
 *
 * No GEM in here: the window gives the module what it needs through ICON_CFG (ui/icons_gem.c is the Atari's). The
 * module never logs a name, an id, a version or a path: counts only (icons_stats).
 */
#ifndef ICONS_H
#define ICONS_H

#define ICON_ROW 24		/* a chat row's picture, in the avatar's disc */
#define ICON_HEAD 16		/* a server's icon in the list's title bar */

/* what a picture is of (the same numbers as net.h's ECN_ICON_...) */
enum { ICON_CHAT = 1, ICON_SERVER = 2 };

/* what ask() answers */
enum { ICON_ASKED = 0, ICON_BUSY = -1, ICON_NOPE = -2 };

typedef struct {
	const char *dir;		/* the folder (no trailing separator); "" or NULL: no disk cache */
	unsigned long (*ms)(void);	/* a millisecond clock */
	/* start the network's request for a picture: ICON_ASKED when it started (its answer comes through icons_got),
	   ICON_BUSY when it can't now (the module tries again later), ICON_NOPE when the service has none for this */
	int (*ask)(int svc, int what, const char *id);
	int (*svc_ok)(int svc);		/* the service is online and signed in */
	int (*disk_ok)(int svc);	/* its pictures may be written to disk (Signal's: not unless the hub allows it) */
	long (*gap)(int svc);		/* least milliseconds between its requests (0: 600) */
	/* the picture (JPEG, PNG) made into the screen's own form (malloc'd, freed with free()) at size x size pixels, its
	   corners cut round where round; 1 done (*form set), 0 failed (damaged, no memory), 2 not finished: called again
	   at the next turn with the same arguments (a job that gives the machine back every few milliseconds) */
	int (*make)(const unsigned char *d, long n, int size, int round, void **form);
	/* a job under way put aside (its bytes are about to be freed); NULL: none */
	void (*abort)(void);
	/* a picture came: the window draws its row (or the title bar) again */
	void (*redraw)(int svc, int what, const char *id, int size);
	/* 1: other work allows icon work now (no dialog, no photo in work, the window on top, memory enough) */
	int (*can_work)(void);
} ICON_CFG;

/* the module started with cfg (copied), its RAM table of ram_max pictures (16 to 64); on 1, pictures are wanted.
   icons_exit frees everything */
void icons_init(const ICON_CFG *cfg, int ram_max, int on);
void icons_exit(void);
/* pictures on or off (the Settings check box): off frees the RAM table, nothing is asked or read */
void icons_enable(int on);
int icons_on(void);

/* the hash of a version text, never 0 (0 means no picture) */
unsigned long icons_hash(const char *s);

/* the form of the picture of chat (or server) id of service svc at size, whose version is ver (icons_hash of the
   row's text; 0: it has none, nothing is asked), or NULL when it isn't in the table (yet): then it is wanted, at
   position prio in view (0 the top row; negative: first of all), and the lazy queue brings it. A picture held for
   an older version is returned (no flicker) and the new one wanted */
const void *icons_get(int svc, int what, const char *id, unsigned long ver, int size, int prio);

/* the answer to ask(): the picture's bytes (d, n; copied), or d 0 and the service's reason (not kept) */
void icons_got(int svc, int what, const char *id, const char *ver, const unsigned char *d, long n);
/* the service asks for a pause: nothing is asked of it for this many seconds */
void icons_wait(int svc, long seconds);
/* the list shown changed (scrolled, put in another order, another service or server): the wants the next drawing doesn't ask
   again within a moment are dropped, so a scrolled-past picture is never fetched; those still in view stay wanted, however
   long their turn takes */
void icons_view(void);
/* a key or a mouse press: the module's work waits for a quiet spell */
void icons_activity(void);
/* one step of the lazy work (at most one request, one file read, or one decode), 1 when it did something.
   Called once an event turn, when nothing else needs the time */
int icons_turn(void);
/* the pictures of one service forgotten (signed out), or everything with the disk cache's files removed
   (icons_clear: Settings > Clear icon cache); the number of files removed */
void icons_drop(int svc);
int icons_clear(void);
/* counts for the log: pictures asked for, read from disk, received, failed, shown (ready) now */
void icons_stats(long *asked, long *disk, long *got, long *failed, long *ready);
/* the disk cache: files and bytes known (after its scan; -1 before) */
void icons_disk(long *files, long *bytes);
#endif
