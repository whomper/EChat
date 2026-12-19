/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * find.h - "Find people and groups..." (DESIGN 5.2): a dialog with a field and the list of what
 * matches it. The account's own chats are filtered at once as the name is typed; after about half
 * a second of no typing, and from 3 characters, the service is asked (contacts.search for Telegram)
 * and its answers are added below the own ones. A pick (Return, a double click, Open) is handed
 * back: the chat is opened, or a preview of it.
 *
 * EChat's, built as country.c is: common's dialog machinery (title band, long field, the list of
 * the Languages dialog's with its pane bar), nothing of EChat's in it but the calls it is given.
 */
#ifndef EC_FIND_H
#define EC_FIND_H

#include "net.h"

#define FIND_MAX 48

enum { FIND_PERSON, FIND_GROUP, FIND_CHANNEL };

typedef struct {
	char id[ECN_ID];		/* the chat's id (net.h's) */
	char label[ECN_NAME];		/* its name, in the Atari's characters */
	short svc;			/* its service */
	short kind;			/* FIND_PERSON, FIND_GROUP, FIND_CHANNEL */
	short mine;			/* one of the account's own chats (in its list) */
	unsigned flags;			/* net.h's ECN_CHAT_... and the title as the service gave it, to list
					   a chat that isn't in the list yet */
	char title8[ECN_NAME];
} FIND_ROW;

typedef struct {
	/* the own chats whose names hold q (a part of a word counts), at most max, at once */
	short (*local)(const char *q, FIND_ROW *rows, short max);
	/* the services asked for q, once the typing has stopped; 1 when one was asked */
	short (*ask)(const char *q);
	/* the app's work while the dialog waits (the services' turn: their answers come to find_add) */
	void (*idle)(void);
} FIND_HOOKS;

/* the dialog: 1 when a row was picked (in *pick), 0 when it was cancelled */
short find_run(const FIND_HOOKS *h, FIND_ROW *pick);
/* a result from a service while the dialog is open (not one already shown), and its end */
void find_add(const FIND_ROW *r);
void find_done(void);
/* the dialog is open */
short find_open(void);

#endif
