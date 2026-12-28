/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * country.c - the country of a phone number: the button and the list
 * (country.h). The list is the Languages dialog's (common/ui/langs.c),
 * copied: its rows, pane bar, scrolling by the screen's copy, keys and
 * presses, with a Find field (the guidelines' 5.7: a long list's dialog
 * has a field that finds in it) in place of its check boxes and total. The
 * button is Settings' set_value (common/ui/settings.c).
 *
 * The dialog takes the system font (font_sys_push/pop), draws with the
 * app's gemui.h calls and turns every clip it set off before it returns
 * (2.2: NVDI clips raster copies with it). Only the rows that changed are
 * drawn again (the guidelines' Speed).
 */
#include <string.h>
#include <stdio.h>
#include "gemui.h"
#include "dialog.h"
#include "dlgbuild.h"
#include "field.h"
#include "panebar.h"
#include "click.h"
#include "country.h"
#include "country_tab.h"

/* ---------------- the table ---------------- */

short country_count(void)
{
	return CT_N;
}

const char *country_name(short k)
{
	return k >= 0 && k < CT_N ? ct_pool + ct_name[k] : "";
}

static unsigned short code_of(short k)
{
	return (unsigned short)(ct_code[k] & ~CT_MAIN);
}

void country_code(short k, char *out)
{
	unsigned short v;
	if (k < 0 || k >= CT_N) {
		out[0] = 0;
		return;
	}
	v = code_of(k);
	if (v >= 1000)			/* +1 and an area code: "+1 876" */
		sprintf(out, "+%u %03u", v / 1000, v % 1000);
	else
		sprintf(out, "+%u", v);
}

static char low(char c)
{
	return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
}

/* the digits of a code after the '+' at p (spaces and dashes between them
   allowed: "+1 876"), up to 4; end[i] is where the (i + 1)th digit ends */
static short lead(const char *p, short *dig, const char **end)
{
	short n = 0;
	while (*p && n < 4) {
		if (*p >= '0' && *p <= '9') {
			dig[n] = (short)(*p - '0');
			end[n++] = p + 1;
		} else if (*p != ' ' && *p != '-') {
			break;
		}
		p++;
	}
	return n;
}

/* the longest code the number at '+' p starts with: its value, *after where it ends; 0 none */
static unsigned short known(const char *p, const char **after)
{
	short dig[4], n, l, i, k;
	const char *end[4];
	n = lead(p + 1, dig, end);
	for (l = n; l > 0; l--) {
		unsigned short v = 0;
		if (!dig[0])
			break;
		for (i = 0; i < l; i++)
			v = (unsigned short)(v * 10 + dig[i]);
		for (k = 0; k < CT_N; k++)
			if (code_of(k) == v) {
				*after = end[l - 1];
				return v;
			}
	}
	return 0;
}

short country_of(const char *number, short prefer)
{
	const char *after;
	unsigned short v;
	short k, first = -1;
	while (*number == ' ')
		number++;
	if (*number != '+' || !(v = known(number, &after)))
		return -1;
	if (prefer >= 0 && prefer < CT_N && code_of(prefer) == v)
		return prefer;
	for (k = 0; k < CT_N; k++)
		if (code_of(k) == v) {
			if (ct_code[k] & CT_MAIN)
				return k;
			if (first < 0)
				first = k;
		}
	return first;
}

static int same(const char *a, const char *b, short n)
{
	short i;
	for (i = 0; i < n || (n < 0 && (a[i] || b[i])); i++)
		if (low(a[i]) != low(b[i]))
			return 0;
	return 1;
}

short country_of_zone(const char *zone)
{
	const char *city;
	short i, rn;
	if (!zone || !(city = strchr(zone, '/')))
		return -1;
	rn = (short)(city - zone);
	city++;
	for (i = 0; i < CT_NZONE; i++) {
		const char *r = ct_pool + ct_region[ct_zone[i].region], *c = ct_pool + ct_zone[i].city;
		if ((short)strlen(r) == rn && same(r, zone, rn) && (!c[0] || same(c, city, -1)))
			return ct_zone[i].country;
	}
	return -1;
}

int country_put(char *number, short size, short k)
{
	char code[8], out[128];
	const char *rest = number, *after;
	if (k < 0 || k >= CT_N || size > (short)sizeof(out))
		return 0;
	while (*rest == ' ')
		rest++;
	if (*rest == '+') {
		if (known(rest, &after)) {
			rest = after;
		} else {		/* a code we don't know: its digits go */
			rest++;
			while (*rest >= '0' && *rest <= '9')
				rest++;
		}
	}
	while (*rest == ' ' || *rest == '-')
		rest++;
	country_code(k, code);
	if ((short)(strlen(code) + 1 + strlen(rest)) > size - 1)
		return 0;
	sprintf(out, "%s %s", code, rest);
	strcpy(number, out);
	return 1;
}

/* the button's text (settings.c's set_value: a space, the choice, padded; a choice from a long list
   ends in "...", 5.7): the name cut to leave room for the code */
static void label(COUNTRY *c)
{
	char code[8];
	short w = c->w, room = (short)(w - 5), n;
	memset(c->label, ' ', (size_t)w);
	c->label[w] = 0;
	if (c->sel < 0) {
		const char *s = "Choose your country";
		n = (short)strlen(s);
		memcpy(c->label + 1, s, (size_t)(n < room ? n : room));
	} else {
		const char *s = country_name(c->sel);
		short cl;
		country_code(c->sel, code);
		cl = (short)strlen(code);
		n = (short)strlen(s);
		if (n > room - cl - 1)
			n = (short)(room - cl - 1);
		memcpy(c->label + 1, s, (size_t)n);
		memcpy(c->label + 2 + n, code, (size_t)cl);
	}
	memcpy(c->label + w - 3, "...", 3);
}

void country_guess(COUNTRY *c, char *number, short size, const char *zone)
{
	short z = country_of_zone(zone), k = country_of(number, z);
	if (k < 0 && z >= 0) {
		const char *p = number;
		while (*p == ' ')
			p++;
		if (!*p && country_put(number, size, z))
			k = z;		/* an empty number starts with the zone's code */
		else if (*p != '+')
			k = z;
	}
	c->sel = k;
	if (c->w < 8)
		c->w = 8;
	label(c);
}

short country_button(DLGB *b, short x, short y, short w, COUNTRY *c)
{
	TEDINFO *t;
	if (w > COUNTRY_W)
		w = COUNTRY_W;
	c->w = w;
	label(c);
	c->obj = db_add(b, G_BOXTEXT, TOUCHEXIT, 0, (long)(t = db_ted(b, c->label, 0, 0x1180)), x, y, w, 1);
	t->te_thickness = -1;	/* an outline (5.7) */
	if (t->te_txtlen < w + 1)
		t->te_txtlen = w + 1;
	return c->obj;
}

/* ---------------- the list (langs.c's) ---------------- */

#define LD_W 50				/* the dialog, in cells */
#define LD_H 20
#define FIND_CAP 32

static OBJECT *lt;			/* the list dialog's tree */
static short o_list, o_find, o_ok, o_cancel;
static char find[FIND_CAP + 1];
static short cur, top, rows, cols;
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
	if (t > CT_N - rows)
		t = (short)(CT_N - rows);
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
	bar.total = CT_N;
	bar.shown = rows;
	bar.top = top;
}

/* row k's words: the name, the code at the right */
static void row_text(short k, char *buf)
{
	char code[8];
	short n = (short)strlen(country_name(k)), cl;
	country_code(k, code);
	cl = (short)strlen(code);
	memset(buf, ' ', (size_t)cols);
	buf[cols] = 0;
	if (n > cols - cl - 2)
		n = (short)(cols - cl - 2);
	if (n > 0)
		memcpy(buf + 1, country_name(k), (size_t)n);
	if (cl < cols)
		memcpy(buf + cols - cl - 1, code, (size_t)cl);
}

/* row k in its place, in the clip and with the mouse hidden by the caller; white_done: the list's
   white is already there, only the cursor's row has a ground to fill */
static void draw_one(short k, int white_done)
{
	GRECT r;
	char buf[64];
	short fl = TX_LTR;
	if (k < top || k >= top + rows || k >= CT_N || k < 0)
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
		for (k = top; k < top + rows && k < CT_N; k++)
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
	if (k < 0 || k >= CT_N || k == cur)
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
static short move(short scan, int shift)
{
	short step = shift ? (short)(rows > 1 ? rows - 1 : 1) : 1, k = cur < 0 ? 0 : cur;
	if (cur >= 0)
		k = (short)(scan == 0x48 ? k - step : k + step);
	if (k < 0)
		k = 0;
	if (k > CT_N - 1)
		k = CT_N - 1;
	return k;
}

/* the first country, from the cursor on (round to the top), whose name starts with what was found,
   or whose code does ("+44", "44"); -1 none */
static short found(void)
{
	const char *f = find;
	short n, i, k, from = cur < 0 ? 0 : cur;
	while (*f == ' ')
		f++;
	if (!*f)
		return -1;
	if (*f == '+' || (*f >= '0' && *f <= '9')) {
		char num[FIND_CAP + 2];
		num[0] = '+';
		strcpy(num + 1, *f == '+' ? f + 1 : f);
		return country_of(num, cur);
	}
	n = (short)strlen(f);
	for (i = 0; i < CT_N; i++) {
		k = (short)((from + i) % CT_N);
		if (same(country_name(k), f, n))
			return k;
	}
	return -1;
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
	if (lf && lf_key(lf, k, as, kstate, idx)) {
		short j = found();
		if (j >= 0)
			cursor_to(j);
	}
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
		if (k >= CT_N || k >= top + rows)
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

static short list_run(short start)
{
	DLGB b;
	short x, y, w, h, m[8], idx = 0, band, k;
	int done = 0;
	LFIELD *lf;
	AEVENT e;
	if (!db_alloc(&b, 12, 6, 0, 1, 0))
		return -1;
	find[0] = 0;
	cur = start;
	top = 0;
	font_sys_push();
	db_begin(&b, LD_W, LD_H);
	band = db_band(&b, LD_W, " Country");
	db_text(&b, 2, 2, "Find");
	o_find = db_framed(&b, db_long(&b, 8, 2, find, 24, FIND_CAP, 0));
	db_text(&b, 34, 2, "name or +code");
	o_list = db_add(&b, G_BOX, 0, 0, 0x00FF1100L, 2, 4, LD_W - 4, 13);
	/* Cancel then OK, OK at the right, 10 wide each (5.10, D26) */
	o_cancel = db_button(&b, LD_W - 24, LD_H - 2, 10, "Cancel", EXIT);
	o_ok = db_button(&b, LD_W - 12, LD_H - 2, 10, "OK", EXIT | DEFAULT);
	db_end(&b);
	lt = b.tree;
	/* the list a few pixels down, so the field's frame keeps its air (langs.c) */
	lt[o_list].ob_y += 3;
	lt[o_list].ob_height -= 3;
	lt[o_ok].ob_y += 6;
	lt[o_cancel].ob_y += 6;
	lt[0].ob_height += 8;
	bar.across = 0;

	dlg_name("Country");
	dlg_band(band);			/* in a window its title says it (3.5) */
	dlg_open(lt, &x, &y, &w, &h);
	place();
	top = show_top((short)(cur - rows / 2), cur);
	bar.top = top;
	if (!dlg_in_window())
		list_all();		/* over the screen: the tree is drawn; the list with it */
	dlg_more(more);
	lf = lf_of(lt, o_find);
	if (lf)
		lf_enter(lf, &idx);
	else
		objc_edit(lt, o_find, 0, &idx, ED_INIT);

	while (!done) {
		/* a press when the button is up (5.8: one click asked for) */
		dlg_evnt(MU_KEYBD | MU_BUTTON, 1, 1, 1, 0, m, &e);
		place();			/* the window may have moved */
		if (e.which & MU_KEYBD)
			done = on_key(lf, &idx, e.kreturn, e.kstate);
		if ((e.which & MU_BUTTON) && !done)
			done = on_click(e.mx, e.my);
	}
	objc_edit(lt, o_find, 0, &idx, ED_END);
	dlg_close();
	clip_off();			/* no clip left on vdi_h */
	font_sys_pop();
	db_free(&b);
	k = done > 0 ? cur : -1;
	memset(find, 0, sizeof(find));
	return k;
}

int country_run(COUNTRY *c, OBJECT *tree, short field, char *number, short size)
{
	short k, now = country_of(number, c->sel);
	LFIELD *lf;
	tree[c->obj].ob_state &= ~SELECTED;
	k = list_run(now >= 0 ? now : c->sel);
	if (k >= 0) {
		c->sel = k;
		label(c);
		country_put(number, size, k);
		if (field > 0 && (lf = lf_of(tree, field)) != 0)
			lf_end(lf);
	}
	/* ours again over what the list covered (settings.c's act_run) */
	if (dlg_in_window()) {
		dlg_draw(tree, c->obj);
		if (field > 0)
			dlg_draw(tree, field);
	} else {
		dlg_draw(tree, 0);
	}
	return k >= 0;
}
