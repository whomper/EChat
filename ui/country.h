/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * country.h - the country of a phone number (DESIGN 5.4): a button in a
 * dialog that shows the country chosen ("United Kingdom +44..."), and the
 * list of the world's countries it opens, each with its calling code
 * (ITU-T E.164; ui/country_tab.h, written by tools/mkcountries.py).
 *
 * EChat's for now, in one file with nothing of EChat's in it, so it can
 * move to common/ui when a second app (EContact) wants it. It is built on
 * common's dialog machinery: the button is Settings' set_value (a pop-up
 * button without the arrow, its text ending in "...": a choice from a long
 * list, the guidelines' 5.7), and the list is the Languages dialog's
 * (langs.c): a dialog with a title band, the rows with a pane bar at their
 * right (panebar.h), a row chosen on the press (5.8), Up and Down (Shift: a
 * page), and a Find field that jumps to the first country whose name
 * starts with what is typed (or whose code, typed as "+44" or "44"). Return
 * or a double click picks, Esc cancels (in the field with text, Esc first
 * empties it, as every field of the family's), Undo cancels.
 *
 *	static char number[32];
 *	COUNTRY c;
 *	country_guess(&c, number, sizeof(number), zone_name);	the default
 *	...
 *	country_button(&b, 11, 5, 38, &c);			in the DLGB
 *	f = db_framed(&b, db_long(&b, 11, 7, number, 24, 31, 0));
 *	...
 *	while ((r = dlg_do(tree, f, cancel) & 0x7fff) == c.obj)	the button pressed
 *		country_run(&c, tree, f, number, sizeof(number));
 *
 * The default (country_guess): the country whose code the number starts
 * with ("+44..."), else the time zone's (an IANA name, "Europe/London"),
 * else none: "Choose your country...". A country found from the time zone
 * puts its code in an empty number. A pick puts its code at the number's
 * start in place of the code there ("+33 6..." becomes "+44 6..."); a code
 * the user typed is kept as typed until then.
 */
#ifndef EC_COUNTRY_H
#define EC_COUNTRY_H

#include "dlgbuild.h"

#define COUNTRY_W 48			/* the widest button */

typedef struct {
	short sel;			/* the country chosen, -1 none */
	short obj;			/* its button in the dialog (country_button) */
	short w;			/* the button's width in characters */
	char label[COUNTRY_W + 1];	/* the button's text */
} COUNTRY;

/* the countries there are, country k's name, its code as "+44" or "+1 876" (out: 8 bytes) */
short country_count(void);
const char *country_name(short k);
void country_code(short k, char *out);
/* the country whose code the number starts with ("+44 20...", "+1 876..."), -1 none; of those
   that share it, prefer (when it is one of them), else the one it stands for (the US for +1) */
short country_of(const char *number, short prefer);
/* the country of a time zone's IANA name ("Europe/London"), -1 none */
short country_of_zone(const char *zone);
/* country k's code at the number's start, in place of the code there; 0 when it didn't fit */
int country_put(char *number, short size, short k);

/* c's default for the number (size bytes) and the time zone (0 none), as above */
void country_guess(COUNTRY *c, char *number, short size, const char *zone);
/* the button in the dialog being built, w characters wide (at most COUNTRY_W): c->obj */
short country_button(DLGB *b, short x, short y, short w, COUNTRY *c);
/* the button pressed in the open dialog tree: the list over it; a pick puts its code in the
   number (size bytes; the long field `field` of tree, 0 none) and the button and field are
   drawn again. 1 picked, 0 not */
int country_run(COUNTRY *c, OBJECT *tree, short field, char *number, short size);

#endif
