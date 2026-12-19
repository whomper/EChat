/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * find.c - "Find people and groups..." (find.h). The dialog is country.c's list, copied (itself the
 * Languages dialog's, common/ui/langs.c): its rows, pane bar, scrolling by the screen's copy, keys and
 * presses, with the rows made from what is typed: the account's own chats at once, then what the
 * service finds. A pick is chosen on the press (5.8), Return or a double click takes it, Esc cancels
 * (in the field with text, Esc first empties it), Undo cancels.
 *
 * The dialog takes the system font (font_sys_push/pop), draws with the app's gemui.h calls and
 * turns every clip it set off before it returns (2.2: NVDI clips raster copies with it). Only the
 * rows that changed are drawn again (the guidelines' Speed).
 */
#include <string.h>
#include <stdio.h>
#include "tos.h"
#include "gemui.h"
#include "dialog.h"
#include "dlgbuild.h"
#include "field.h"
#include "panebar.h"
#include "click.h"
#include "find.h"

#define LD_W 56				/* the dialog, in cells */
#define LD_H 21
#define FIND_CAP 40
#define QUIET_MS 500			/* no typing for this long: the service is asked */
#define ASK_MIN 3			/* from this many characters */

static OBJECT *lt;			/* the list dialog's tree */
static short o_list, o_find, o_ok, o_cancel;
static char find[FIND_CAP + 1];
static short cur, top, rows, cols;
static FIND_ROW row[FIND_MAX];
static short nrow, nmine;		/* the rows, the first nmine of them the account's own */
static const FIND_HOOKS *hk;
static short is_open, redraw_due, status_obj;
static unsigned long typed_at;		/* the last typing (tos_ms), 0 when the service has been asked for it */
static short asked, answered;		/* the service asked for what is in the field; it answered */
static char shown_q[FIND_CAP + 1];
static GRECT rowsr;			/* where the rows are */
static PANEBAR bar;

/* the mouse hidden once for a whole action: the calls nest */
static int hidden;

static void hide(void)
{
	if (!hidden++)
		graf_mouse(M_OFF, 0);
}

static void show(void)
{
	if (hidden > 0 && !--hidden)
		graf_mouse(M_ON, 0);
}

static short clamp_top(short t)
{
	if (t > nrow - rows)
		t = (short)(nrow - rows);
	if (t < 0)
		t = 0;
	return t;
}

static short show_top(short t, short k)
{
	if (k < 0)
		return clamp_top(t);
	if (k < t)
		t = k;
	if (k >= t + rows)
		t = (short)(k - rows + 1);
	return clamp_top(t);
}

/* where object o is: every object is a child of the root */
static void origin(short o, short *x, short *y)
{
	*x = lt[0].ob_x + lt[o].ob_x;
	*y = lt[0].ob_y + lt[o].ob_y;
}

static int clip(GRECT *r)
{
	GRECT c = *r;
	if (!dlg_cut(&c.x, &c.y, &c.w, &c.h))
		return 0;
	clip_on(&c);
	return 1;
}

/* where the list is, from the tree (the window may have moved) */
static void place(void)
{
	short x, y, w, h;
	origin(o_list, &x, &y);
	w = lt[o_list].ob_width;
	h = lt[o_list].ob_height;
	/* the bar is the list's right edge, its frame the list's line (5.7: one line between panes) */
	bar.r.w = pb_width();
	bar.r.x = x + w + 1 - bar.r.w;
	bar.r.y = y - 1;
	bar.r.h = h + 2;
	rowsr.x = x;
	rowsr.y = y;
	rowsr.w = bar.r.x - x;
	rowsr.h = h;
	rows = h / gl_hchar;
	cols = (rowsr.w - 4) / gl_wchar;
	if (cols > 60)
		cols = 60;
	bar.total = nrow;
	bar.shown = rows;
	bar.top = top;
}

/* row k's words: the name, what it is at the right */
static void row_text(short k, char *buf)
{
	static const char *const kind[] = { "person", "group", "channel" };
	const char *what = kind[row[k].kind];
	short n = (short)strlen(row[k].label), cl = (short)strlen(what);
	memset(buf, ' ', (size_t)cols);
	buf[cols] = 0;
	if (n > cols - cl - 2)
		n = (short)(cols - cl - 2);
	if (n > 0)
		memcpy(buf + 1, row[k].label, (size_t)n);
	if (cl < cols)
		memcpy(buf + cols - cl - 1, what, (size_t)cl);
}

/* row k in its place, in the clip and with the mouse hidden by the caller; white_done: the list's
   white is already there, only the cursor's row has a ground to fill */
static void draw_one(short k, int white_done)
{
	GRECT r;
	char buf[64];
	short fl = TX_LTR;
	if (k < top || k >= top + rows || k >= nrow || k < 0)
		return;
	r.x = rowsr.x;
	r.y = rowsr.y + (short)(k - top) * gl_hchar;
	r.w = rowsr.w;
	r.h = gl_hchar;
	if (k == cur) {
		fill(&r, 1);
		fl |= TX_INVERSE;
	} else if (!white_done) {
		fill(&r, 0);
	}
	row_text(k, buf);
	text_at(rowsr.x + 2, r.y, buf, cols, cols, fl);
}

/* rows a and b drawn in one go: the mouse hidden once, the clip the whole list's */
static void rows_two(short a, short b)
{
	GRECT t = rowsr;
	hide();
	if (clip(&t)) {
		draw_one(a, 0);
		if (b != a)
			draw_one(b, 0);
		clip_off();
	}
	show();
}

static void bar_draw(const GRECT *part)
{
	GRECT c = *part;
	if (!dlg_cut(&c.x, &c.y, &c.w, &c.h))
		return;
	hide();
	pb_draw(&bar, &c);
	show();
}

/* the whole list's rows: the white filled once, then each row's letters (and the cursor's black) */
static void rows_draw(void)
{
	GRECT t = rowsr;
	short k;
	hide();
	if (clip(&t)) {
		fill(&rowsr, 0);
		for (k = top; k < top + rows && k < nrow; k++)
			draw_one(k, 1);
		clip_off();
	}
	show();
}

static void list_all(void)
{
	GRECT all = bar.r;
	rows_draw();
	bar_draw(&all);
}

static void more(short x, short y, short w, short h)
{
	(void)x, (void)y, (void)w, (void)h;
	place();
	list_all();
}

/* the rows moved d rows up the screen (d > 0) or down by the VDI's screen copy (langs.c's move_rows),
   only over TOS's own screen; 1 when it did */
extern void scr_rows(short h, const short *p) __attribute__((weak));

static int move_rows(short d)
{
	short p[8], dy;
	GRECT t;
	MFDB scr;
	if (dlg_in_window() || d == 0 || d >= rows || d <= -rows)
		return 0;
	dy = (short)(d * gl_hchar);
	t.x = rowsr.x;
	t.y = rowsr.y;
	t.w = rowsr.w;
	t.h = rows * gl_hchar;
	p[0] = p[4] = t.x;
	p[2] = p[6] = (short)(t.x + t.w - 1);
	if (d > 0) {
		p[1] = (short)(t.y + dy);
		p[3] = (short)(t.y + t.h - 1);
		p[5] = t.y;
		p[7] = (short)(t.y + t.h - 1 - dy);
	} else {
		p[1] = t.y;
		p[3] = (short)(t.y + t.h - 1 + dy);
		p[5] = (short)(t.y - dy);
		p[7] = (short)(t.y + t.h - 1);
	}
	hide();
	clip_on(&t);
	if (scr_rows) {
		scr_rows(vdi_h, p);
	} else {
		memset(&scr, 0, sizeof(scr));
		vro_cpyfm(vdi_h, 3, p, &scr, &scr);
	}
	clip_off();
	show();
	return 1;
}

/* top becomes nt (and the cursor row cur from old_cur): the list shows it, the slider moves */
static void top_to(short nt, short old_cur)
{
	short ot = top, d = (short)(nt - ot);
	GRECT m;
	top = nt;
	bar.top = top;
	if (move_rows(d)) {
		/* the rows that came into view, and the cursor's old and new rows */
		GRECT t = rowsr;
		short k, from = d > 0 ? (short)(top + rows - d) : top, to = d > 0 ? (short)(top + rows - 1) : (short)(top - d - 1);
		hide();
		if (clip(&t)) {
			for (k = from; k <= to; k++)
				draw_one(k, 0);
			if (old_cur != cur) {
				if (old_cur >= top && old_cur < top + rows && (old_cur < from || old_cur > to))
					draw_one(old_cur, 0);
				if (cur >= top && cur < top + rows && (cur < from || cur > to))
					draw_one(cur, 0);
			}
			clip_off();
		}
		show();
	} else {
		rows_draw();
	}
	m = pb_moved(&bar, ot);
	bar_draw(&m);
}

/* the cursor to row k, kept in sight */
static void cursor_to(short k)
{
	short old = cur, nt;
	if (k < 0 || k >= nrow || k == cur)
		return;
	cur = k;
	nt = show_top(top, cur);
	if (nt != top)
		top_to(nt, old);
	else
		rows_two(old, cur);
}

static int scroll_by(long n)
{
	short nt = clamp_top((short)(top + n));
	if (nt == top)
		return 0;
	top_to(nt, cur);
	return 1;
}

static int scroll_to(long t)
{
	return scroll_by(t - top);
}

/* Up, Down (Shift: a page), as langs_move */
static void retype(void);

static short move(short scan, int shift)
{
	short step = shift ? (short)(rows > 1 ? rows - 1 : 1) : 1, k = cur < 0 ? 0 : cur;
	if (!nrow)
		return -1;
	if (cur >= 0)
		k = (short)(scan == 0x48 ? k - step : k + step);
	if (k < 0)
		k = 0;
	if (k > nrow - 1)
		k = nrow - 1;
	return k;
}

/* a key; 1 picked, -1 Cancel, 0 on */
static int on_key(LFIELD *lf, short *idx, short k, short kstate)
{
	short sc = (k >> 8) & 0xff, as = k & 0xff, shift = kstate & (K_LSHIFT | K_RSHIFT);
	if ((sc == 0x48 || sc == 0x50) && as)
		shift = 1;		/* the shifted arrows give a character (langs.c) */
	if (as == 0x0d || sc == 0x72 || sc == 0x1c)
		return cur >= 0 ? 1 : 0;
	if (sc == 0x48 || sc == 0x50) {
		cursor_to(move(sc, shift));
		return 0;
	}
	if (dlg_undo(k))
		return -1;
	if (dlg_esc(k) && !find[0])
		return -1;		/* Esc in the field with text empties it, as the family's fields */
	if (dlg_esc(k))
		k = 0x011b;
	if (lf && lf_key(lf, k, as, kstate, idx))
		retype();
	return 0;
}

static int rect_in(const GRECT *r, short x, short y)
{
	return x >= r->x && y >= r->y && x < r->x + r->w && y < r->y + r->h;
}

/* a button's press as GEM's: drawn pressed, its action on the release over it */
static int button(short o)
{
	short x, y, b, k;
	graf_mkstate(&x, &y, &b, &k);
	if (!(b & 1))
		return 1;
	return graf_watchbox(lt, o, SELECTED, 0);
}

/* a press of the left button; 1 picked, -1 Cancel, 0 on */
static int on_click(short mx, short my)
{
	short o;
	if (rect_in(&bar.r, mx, my)) {
		pb_click(&bar, mx, my, scroll_by, scroll_to);
		return 0;
	}
	if (rect_in(&rowsr, mx, my)) {
		short k = (short)(top + (my - rowsr.y) / gl_hchar), dx, dy;
		int dbl;
		GRECT box;
		if (k >= nrow || k >= top + rows)
			return 0;
		dbl = press_double(k, mx, my);
		cursor_to(k);		/* the press: the row is the chosen one (5.8) */
		box.x = rowsr.x;
		box.y = rowsr.y + (short)(k - top) * gl_hchar;
		box.w = rowsr.w;
		box.h = gl_hchar;
		if (press_track(&box, mx, my, 0, 0, &dx, &dy) == PRESS_IN && dbl)
			return 1;	/* a double click: picked */
		return 0;
	}
	o = dlg_find(lt, mx, my);
	if ((o == o_ok && cur >= 0) || o == o_cancel) {
		int hit = button(o);
		lt[o].ob_state &= ~SELECTED;
		dlg_draw(lt, o);
		if (hit)
			return o == o_ok ? 1 : -1;
	}
	return 0;
}

/* the status line under the list: what is going on */
static char stat[LD_W + 1];

static void say_status(void)
{
	const char *t;
	short n = (short)strlen(find);
	if (n == 0)
		t = "Your chats, until you type.";
	else if (n < ASK_MIN)
		t = "From 3 letters on, more people and groups are looked for.";
	else if (asked && !answered)
		t = "Looking for more...";
	else if (answered && nrow == nmine)
		t = "Nothing more found.";
	else
		t = "";
	memset(stat, ' ', LD_W - 4);
	stat[LD_W - 4] = 0;
	memcpy(stat, t, strlen(t));
	if (is_open && status_obj > 0)
		dlg_draw(lt, status_obj);
}

/* the rows again: the cursor on the first, the list drawn */
static void remade(short keep_cur)
{
	short old = cur;
	bar.total = nrow;
	if (!keep_cur || cur < 0 || cur >= nrow)
		cur = nrow ? 0 : -1;
	if (!keep_cur)
		top = 0;
	top = clamp_top(top);
	bar.top = top;
	(void)old;
	place();
	list_all();
	say_status();
}

/* the field changed: the own chats that match, at once; the service is asked after a pause */
static void retype(void)
{
	if (!strcmp(find, shown_q))
		return;
	strcpy(shown_q, find);
	nmine = nrow = hk->local(find, row, FIND_MAX);
	asked = answered = 0;
	typed_at = tos_ms() ? tos_ms() : 1;
	remade(0);
}

void find_add(const FIND_ROW *r)
{
	short i;
	if (!is_open || !asked || answered || nrow >= FIND_MAX)
		return;
	for (i = 0; i < nrow; i++)
		if (row[i].svc == r->svc && !strcmp(row[i].id, r->id))
			return;
	row[nrow++] = *r;
	redraw_due = 1;
}

void find_done(void)
{
	if (!is_open || !asked)
		return;
	answered = 1;
	redraw_due = 1;
}

short find_open(void)
{
	return is_open;
}

static void idle(void)
{
	if (hk->idle)
		hk->idle();
	if (typed_at && !asked && (short)strlen(find) >= ASK_MIN && tos_ms() - typed_at >= QUIET_MS) {
		typed_at = 0;
		asked = hk->ask(find);
		answered = 0;
		say_status();
	}
	if (redraw_due) {
		redraw_due = 0;
		remade(1);
	}
}

short find_run(const FIND_HOOKS *h, FIND_ROW *pick)
{
	DLGB b;
	short x, y, w, hh, m[8], idx = 0, band, k;
	int done = 0;
	LFIELD *lf;
	AEVENT e;
	if (!db_alloc(&b, 14, 8, 0, 1, 0))
		return 0;
	hk = h;
	find[0] = shown_q[0] = 0;
	nmine = nrow = h->local("", row, FIND_MAX);
	cur = nrow ? 0 : -1;
	top = 0;
	typed_at = 0;
	asked = answered = redraw_due = 0;
	font_sys_push();
	db_begin(&b, LD_W, LD_H);
	band = db_band(&b, LD_W, " Find people and groups");
	db_text(&b, 2, 2, "Find");
	o_find = db_framed(&b, db_long(&b, 8, 2, find, 30, FIND_CAP, 0));
	o_list = db_add(&b, G_BOX, 0, 0, 0x00FF1100L, 2, 4, LD_W - 4, 13);
	memset(stat, ' ', LD_W - 4);
	stat[LD_W - 4] = 0;
	status_obj = db_text(&b, 2, 17, stat);
	/* Cancel then Open, Open at the right, 10 wide each (5.10, D26) */
	o_cancel = db_button(&b, LD_W - 24, LD_H - 2, 10, "Cancel", EXIT);
	o_ok = db_button(&b, LD_W - 12, LD_H - 2, 10, "Open", EXIT | DEFAULT);
	db_end(&b);
	lt = b.tree;
	/* the list a few pixels down, so the field's frame keeps its air (langs.c) */
	lt[o_list].ob_y += 3;
	lt[o_list].ob_height -= 3;
	lt[status_obj].ob_y += 4;
	lt[o_ok].ob_y += 6;
	lt[o_cancel].ob_y += 6;
	lt[0].ob_height += 8;
	bar.across = 0;
	is_open = 1;

	dlg_name("Find people and groups");
	dlg_band(band);			/* in a window its title says it (3.5) */
	dlg_open(lt, &x, &y, &w, &hh);
	place();
	bar.total = nrow;
	bar.top = top;
	if (!dlg_in_window())
		list_all();		/* over the screen: the tree is drawn; the list with it */
	dlg_more(more);
	say_status();
	lf = lf_of(lt, o_find);
	if (lf)
		lf_enter(lf, &idx);
	else
		objc_edit(lt, o_find, 0, &idx, ED_INIT);
	dlg_idle = idle;

	while (!done) {
		/* a press when the button is up (5.8: one click asked for) */
		dlg_evnt(MU_KEYBD | MU_BUTTON, 1, 1, 1, 0, m, &e);
		place();			/* the window may have moved */
		if (e.which & MU_KEYBD)
			done = on_key(lf, &idx, e.kreturn, e.kstate);
		if ((e.which & MU_BUTTON) && !done)
			done = on_click(e.mx, e.my);
	}
	dlg_idle = 0;
	is_open = 0;
	objc_edit(lt, o_find, 0, &idx, ED_END);
	dlg_close();
	clip_off();			/* no clip left on vdi_h */
	font_sys_pop();
	db_free(&b);
	k = done > 0 && cur >= 0 && cur < nrow;
	if (k)
		*pick = row[cur];
	memset(find, 0, sizeof(find));
	return k;
}
