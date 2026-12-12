/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * EChat - the window: an unofficial client using the Telegram API, for the
 * Atari ST, STE, TT, Falcon and FireBee.
 *
 * A single GEM window, ClaudeST's (its st/claudest.c, copied: the family's
 * window, never drawn from words; decided 9 Nov 2026): the chat list on the
 * left, the open chat on the right with the reply line underneath, the
 * status area at the bottom left. Its menus, About box, Font dialog,
 * Settings, Hebrew, help, iconify and keys are ClaudeST's and common's.
 * ClaudeST's bridge (its line protocol to the Gateway) is replaced by
 * EChat's networks: the window knows only src/net/net.h, and reaches
 * Telegram through ecn_find("telegram") and the Atari's ECN_HOST
 * (atari/echat_host.c), a slice of work on every event turn.
 */
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "tos.h"
#include "gem.h"
#include "bidi.h"
#include "crash.h"
#include "help.h"
#include "av.h"
#include "alert.h"
#include "mbar.h"
#include "grect.h"
#include "popup.h"
#include "aboutbox.h"
#include "aboutline.h"
#include "iconify.h"
#include "clip.h"
#include "dd.h"
#include "bigbuf.h"
#include "fontsel.h"
#include "dialog.h"
#include "panebar.h"
#include "plat.h"
#include "text.h"
#include "offdraw.h"
#include "click.h"
#include "hebkey.h"
#include "arrowed.h"
#include "theme.h"
#include "tooltip.h"
#include "dlgbuild.h"
#include "settings.h"
#include "charset.h"
#include "ctime.h"
#include "secret.h"
#include "net.h"
#include "echat_host.h"
/* fontsel.h brings ui/ui.h's names for the shared blocks' drawing calls;
   echat.c's own fill(), frame() and so on take other arguments */
#undef fill
#undef frame
#undef hline
#undef line_col
#undef text_at
#undef clip_on
#undef clip_off
#undef st_ram
#undef font_sys_push
#undef font_sys_pop
#undef vdi_h
#undef gl_wchar
#undef gl_hchar
#include "icon.h"
#include "icon16.h"
#include "icon256.h"

/* TLS.OVL (common's atari/tls_ovl.c): its cryptography for MTProto */
void tls_ovl_dsp(int ec, int use);
int tls_ovl_load(char *err, int errlen);
extern char tls_ovl_path[200];


/* copy at most n-1 characters and always end the string (ClaudeST's;
   the shared C library has none) */
static void strlcpy_(char *d, const char *s, int n)
{
	while (n > 1 && *s) {
		*d++ = *s++;
		n--;
	}
	*d = 0;
}


/* the version: ../VERSION, written into build/atari/version.c by the
   Makefile (a release raises it: tools/bump.py); every build shows it */
extern const char app_version[];
#define APP_VERSION app_version


/* ------------------------------------------------------------------ */
/* state                                                               */
/* ------------------------------------------------------------------ */

static short apid, phys;
short vh;				/* the VDI workstation (and the shared blocks', ui/ui.h) */
short cw, ch;				/* character cell of the text font */
short sys_cw, sys_ch;			/* the system font's, as the AES uses it */
short ec_gl_wchar, ec_gl_hchar;	/* the same, for the shared blocks (ui/ui.h) */
/* eye.c (common) names it itself, without ui/ui.h */
extern short gl_hchar __attribute__((alias("ec_gl_hchar")));

/* the text font (Options > Font), as in EMail and ECal: font_id 1 is the
 * system font (font_pt 8 or 16: its 8x8 or 8x16 size; 0 the screen's
 * own), else a GDOS font at font_pt points */
static short font_id = 1, font_pt;
/* the text font's name, as ECHAT.INF keeps it (FONT=name,points, D43):
   "" the system font; the GDOS id is looked up from it at the start */
static char font_name[33];
static short cur_font_id = 1, cur_font_pt;	/* the font set now (set_font) */
static short set_font(short id, short pt);
static short gdos_fonts = -1;		/* GDOS fonts loaded; -1 not yet */
/* Hebrew in the system and bitmap fonts is the Atari character set's:
   the "Hebrew in fonts" setting went in 2.11 (17 Nov 2026; HEBFONT=
   read once and dropped) */
/* Write a log (Options and Settings, LOG= in ECHAT.INF): CLAUDEST.LOG
   at the quit, only when on; off until the user ticks it (the guidelines,
   6.5: no log without its switch; 14 Nov 2026) */
static short log_on;
/* how the current font gets Hebrew: */
#define HM_MAP     0			/* the Atari character set's (system and bitmap fonts) */
#define HM_UNICODE 1			/* a vector font's own, found by Unicode (NVDI 5) */
#define HM_SYSTEM  2			/* a vector font without them: the system font's */
static short heb_mode;
#define HW_NONE     0
#define HW_NOHEB    1			/* the font has no Hebrew letters */
#define HW_NOLOOKUP 2			/* the VDI can't look letters up (no NVDI 5) */
static short heb_why;
static unsigned short heb_idx[27];	/* HM_UNICODE: the font's index of each letter */
static void font_reselect(void);
static short ncolors;
short scr_w, scr_h;
short desk_x, desk_y, desk_w, desk_h, planes;	/* for the shared popup and About box */
static short win = -1;
static short wx, wy, ww, wh;		/* window work area */
static short quit;

/* layout */
static short sb_w;			/* sidebar width; -1 hidden */
static short sb_hidden;			/* the chat list hidden (Shift+^S, D45) */
static short sb_user;			/* width set by dragging the divider, 0 = auto */
static short over_divider;		/* mouse is over the divider (MU_M1) */
static short px, pw;			/* chat pane x / width */
static short title_h, input_h, row_h;
static short lrow_h;			/* a chat-list row: two lines (DESIGN 5.1) */
static short tx, ty, tw, th;		/* text area */
static short sx;			/* the sidebar's text */


/* x moved to a byte, left if it stays right of floor, else right: TOS
   1.04 draws text that starts on a byte 7 times as fast (5.4 ms against
   36.5 for 39 letters on an ST; the guidelines' Speed) */
static short on_byte(short x, short floor)
{
	short b = x & ~7;
	return b > floor ? b : b + 8;
}
static short rows, cols;
static short list_y, list_rows;		/* the chat list: its first row, the rows shown */
static short status_y;

/* conversation text: paragraphs separated by '\n'.
 * "\x10R" starts a message header line (R = role: 'U' yours, 'A' theirs,
 * then the sender and the time), "\x11" a bold line. */
#define MK_HEADER 0x10
#define MK_BOLD   0x11
#define MK_GREY   0x12		/* a service line ("Avi joined"), a photo's place */
#define HEAD_FX   8		/* a date heading with too few colours for grey: underlined */
#define MK_CODE   0x13		/* a line of a code block, in blue */
#define MK_INL    0x14		/* starts or ends inline code, in red */

static char *tb;
static long tlen, tcap;

typedef struct {
	long off;
	short len;
	u8 kind;
	u8 role;
} LINE;

#define L_TEXT   0
#define L_HEADER 1
#define L_BOLD   2
#define L_GREY   3
#define L_CODE   4
#define L_TYPE   0x0f
#define L_INL    0x20		/* the line starts inside inline code */
#define L_RTL    0x40		/* line of a right-to-left (Hebrew) paragraph */

static LINE *lines;
static short nlines, maxlines;
static short top_line;
static long reply_off = -1;	/* the streaming reply's "Claude" line in tb, else -1;
				   later the start of its newest burst (append) */
static long reply_at;		/* tos_ms() of its last text */
static long hdr_off;		/* begin_message's last header in tb */
static short last_slider_pos = -1, last_slider_size = -1;
static short slider_due;	/* the slider is set in a pass that draws nothing else */

/* the chat list (DESIGN 5.1): the network's chat rows (ECN_EV_CHAT), each
   drawn as two lines, the bold name and the time, then the last message
   and the unread count */
typedef struct {
	char id[ECN_ID];
	char label[ECN_NAME];		/* the chat's name, in the Atari's characters */
	char preview[ECN_NAME];		/* its last message, a line */
	char when[8];			/* "10:42", "Tue", "12/11" */
	short unread;
	char pinned, muted;
	char heading;			/* 0: EChat's list has no date headings (ClaudeST's code keeps the test) */
} ITEM;

#define MAXITEMS 200
static ITEM items[MAXITEMS];
static short nitems, list_top;
static short lcur = -1;			/* keyboard cursor in the list */
static short menu_target = -1;		/* item the open popup menu acts on */
static char notice[64];			/* a passing message (in grey, the header's right) */
static long notice_until;
static short title_cut;			/* the chat title didn't fit */
static short title_xr;			/* where the title area ends */
static char list_title[48] = "Chats";
static char cur_id[ECN_ID];		/* the open chat */
static char chat_title[ECN_NAME];
static char status[64] = "Starting...";
static short online;
static short win_icon;			/* shown as EChat's icon (WM_ICONIFY) */
static short norm_x, norm_y, norm_w, norm_h;	/* where it was before */

/* input line */
#define INMAX 1000
static char input[INMAX + 1];
static short inlen;
static short in_cur, in_start;		/* cursor and scroll position in input */
/* typing in Hebrew (SI-1452): common's hebkey.c, the family's one
   keyboard (hebrew_kbd, key_char, set_hebrew_kbd; guideline 1.2) */

/* dirty regions */
#define D_SIDEBAR 1
#define D_TITLE   2
#define D_TEXT    4
#define D_INPUT   8
#define D_STATUS  16
#define D_LIST    32		/* the list only, not the heading above it */
#define D_WORDS   64		/* the status line's words only */
/* the whole window, its frame, header and status too: uncovered, resized
   or new. D_ALL alone is its four parts, each in its own area: a new chat
   or another area of the sidebar (F2: an ST's 320 ms whole, the status
   and header unchanged; the guidelines' Speed, 300 ms) */
#define D_WHOLE   128
#define D_ALL     15
static short dirty;
static short text_dirty_row = 0x7fff;	/* first text row needing redraw */
/* what each row of the text pane shows (draw_text keeps it, blit_scroll
   moves it): flush_dirty then draws only rows whose line changed, and a
   line that grew (a reply arriving) only from where it changed */
#define SHOWN_MAX 128
static struct {
	long off;		/* -1: not known (as good as changed) */
	short len;
	u8 kind, role;
	u8 stale;		/* the buffer's text was replaced since: the same
				   offset may hold other text, so sum decides */
	u16 sum;		/* while stale: row_sum of the text it showed */
} shown[SHOWN_MAX];
static short text_diff;			/* draw_text: rows as shown are left alone */
static short pending_scroll;		/* lines auto-scrolled since last redraw */

/* the network (src/net/net.h): Telegram's adapter, one account */
static const ECN_NET *net;
static ECN *acct;
static long ticks;			/* turns of the event loop */
static short net_started;		/* net_begin ran (after the first draw) */
static short crypto_ok;			/* TLS.OVL 1.28's crypto: asked once, kept (G 7.4) */
/* the network's settings (ECHAT.INF: TRANSPORT=, TEST=, SERVER=), handed
   to the adapter with echat_set; the api_id is never in the INF */
static char set_transport[8], set_server[64];
static short set_test;
static short use_dsp = 1;		/* Settings > Connection: the DSP for the key exchange */
/* the open chat's messages: who wrote the run shown last (a header goes
   over each run: DESIGN 5.1), and "Loading..." shown until the first */
static char last_from[ECN_NAME + 2];
static short loading_shown;

static void save_config(void);
static char home_dir[128];		/* ECHAT.PRG's own folder (app_dir) */

/* each step of the quit in ECHAT.LOG beside the program, written and
   closed at once, so a quit that bombs leaves the last step it reached
   (the hub, 10 Nov 2026: EFTP and EMail bombed at quit, a program that
   hooked a vector over the crash catcher; EFTP's quit_step). 0 starts the
   file afresh; EChat keeps no other log of its own yet */
static void quit_step(const char *what)
{
	char path[160];
	long fh;
	/* the emulator's console too, only with NATFEATS=1 (a rig's INF): row
	   5's ARAnyM rig takes "QUITSTEP out of the AES" as the clean quit
	   (--expect, common 915b6cd7; a bus error under MiNT shows only as an
	   XaAES alert) */
	strlcpy_(path, "QUITSTEP ", sizeof(path));
	strlcpy_(path + 9, what ? what : "EChat quits", sizeof(path) - 10);
	strcat(path, "\n");
	nf_debug(path);
	if (!log_on)
		return;
	strlcpy_(path, home_dir, sizeof(path));
	strlcpy_(path + strlen(path), "ECHAT.LOG", sizeof(path) - strlen(path));
	fh = what ? Fopen(path, 1) : -1;
	if (fh < 0)
		fh = Fcreate(path, 0);
	if (fh < 0)
		return;
	if (!what)
		what = "EChat quits";
	Fseek(0, (short)fh, 2);
	Fwrite((short)fh, strlen(what), what);
	Fwrite((short)fh, 2, "\r\n");
	Fclose((short)fh);
}
static void say_notice(const char *s);
static char *put_num(char *p, u16 v);

/* ------------------------------------------------------------------ */
/* menu bar (built in code, so no .RSC file is needed)                 */
/* ------------------------------------------------------------------ */

/* the commands of the menu bar (DESIGN 5.2, as far as EChat does them:
   an item with nothing behind it yet is left out, not shown dead) */
enum {
	C_NONE, C_ABOUT, C_QUIT, C_COPY, C_PASTE, C_FONT, C_HELP, C_KEYS, C_SET, C_SIDEBAR, C_LOG
};

/* the menu bar, built by the AERA programs' shared builder
   (common/ui/mbar.c), so no .RSC file is needed */
static const MBAR_ITEM m_desk[] = {
	{ "About EChat...", 0, C_ABOUT },
	{ 0, 0, 0 }
};
/* a one-window program lists Quit alone; ^U still quits (handle_key) */
static const MBAR_ITEM m_file[] = {
	{ "Quit", "^Q", C_QUIT },
	{ 0, 0, 0 }
};
static const MBAR_ITEM m_edit[] = {
	{ "Copy", "^C", C_COPY },
	{ "Paste", "^V", C_PASTE },
	{ 0, 0, 0 }
};
static const MBAR_ITEM m_view[] = {
	/* "Show chat list" while it is hidden (set_sidebar): the same length,
	   so the item's text is changed in place */
	{ "Hide chat list", "\x01^S", C_SIDEBAR },
	{ 0, 0, 0 }
};
static const MBAR_ITEM m_opts[] = {
	{ "Settings...", "^,", C_SET },
	{ "Font...", 0, C_FONT },
	{ "-", 0, 0 },
	{ "Write a log", 0, C_LOG },
	{ 0, 0, 0 }
};
static const MBAR_ITEM m_help[] = {
	{ "EChat help", "Help", C_HELP },
	{ "Keys...", 0, C_KEYS },
	{ 0, 0, 0 }
};
static const MBAR_TITLE bar[] = {
	{ " EChat ", m_desk }, { " File ", m_file }, { " Edit ", m_edit }, { " View ", m_view },
	{ " Options ", m_opts }, { " Help ", m_help }, { 0, 0 }
};
static MBAR mb;

/* Write a log's tick in Options, as log_on has it */
static void log_menu(void)
{
	short o = mbar_object(&mb, C_LOG);
	if (o >= 0)
		menu_icheck(mb.tree, o, log_on);
}

static void set_status(const char *s)
{
	crash_note(s);			/* for CRASH.LOG, should EChat crash */
	strlcpy_(status, s, sizeof(status));
	/* the emulator's console, with NATFEATS=1 in ECHAT.INF (the rigs') */
	nf_debug("ECHAT status ");
	nf_debug(s);
	nf_debug("\n");
	dirty |= D_STATUS;
}


/* ------------------------------------------------------------------ */
/* text buffer and word wrap                                           */
/* ------------------------------------------------------------------ */

#include "textwrap.h"	/* add_line ... rewrap_all */

static short at_bottom(void)
{
	return top_line + rows >= nlines;
}

static void clamp_top(void)
{
	if (top_line > nlines - rows)
		top_line = nlines - rows;
	if (top_line < 0)
		top_line = 0;
}

static void mark_text_from_line(short li)
{
	short r = li - top_line;
	if (r < 0)
		r = 0;
	if (r < text_dirty_row)
		text_dirty_row = r;
	dirty |= D_TEXT;
}

/* only the line's new characters need drawing: it is left to right, with
   no inline code (whose marks take no column), and not bold (whose
   letters reach a pixel into the next one's cell), and not yours (right-
   aligned: it moves left as it grows) */
static short grows_plainly(short li)
{
	LINE *l = &lines[li];
	const char *t = tb + l->off;
	short type = l->kind & L_TYPE;
	return l->role != 'U' && type != L_HEADER && type != L_BOLD && !(l->kind & (L_RTL | L_INL)) &&
	       !memchr(t, MK_INL, l->len) && !bidi_has_rtl(t, l->len);
}

/* the text at the buffer's offsets may be another now: a row whose line
   has the same offset is left as it is only if its text is the same
   (draw_text compared offsets alone, so a cleared chat's "Loading...",
   where the old text's line had been, left that line on the screen:
   10 Nov 2026) */
static u16 row_sum(long off, short len)
{
	const u8 *t = (const u8 *)tb + off;
	u16 h = 0;
	short i;
	for (i = 0; i < len; i++)
		h = (u16)((h << 3 | h >> 13) ^ t[i]);
	return h;
}

/* before the text changes: what each row shows, summed while it is still
   in the buffer (only here, not at each draw: the ST's page scroll) */
static void forget_shown(void)
{
	short r;
	for (r = 0; r < SHOWN_MAX; r++) {
		if (shown[r].off >= 0 && !shown[r].stale && shown[r].off + shown[r].len <= tlen)
			shown[r].sum = row_sum(shown[r].off, shown[r].len);
		else if (shown[r].off >= 0 && !shown[r].stale)
			shown[r].off = -1;	/* not in the buffer: as good as changed */
		shown[r].stale = 1;
	}
}

/* drop the oldest half of the conversation when the buffer fills up */
static void trim_buffer(void)
{
	long cut = tlen / 2;
	while (cut < tlen && tb[cut] != '\n')
		cut++;
	if (cut >= tlen)
		cut = tlen;
	else
		cut++;
	forget_shown();
	memmove(tb, tb + cut, tlen - cut);
	tlen -= cut;
	reply_off = reply_off >= cut ? reply_off - cut : -1;
	rewrap_all();
	top_line = nlines;
	clamp_top();
	text_dirty_row = 0;
	dirty |= D_TEXT;
}

/* the line the streaming reply starts on, else -1 */
static short reply_line(void)
{
	short li = nlines;
	if (reply_off < 0)
		return -1;
	while (li > 0)
		if (lines[--li].off <= reply_off)
			return li;
	return -1;
}

static void append(const char *s, short n)
{
	short follow = at_bottom(), li;

	if (tlen + n + 4 >= tcap || nlines >= maxlines - 50)
		trim_buffer();
	/* text after a pause of 1.5 s (a Claude Code session's next step) is
	   a burst of its own: shown as it comes, the scroll stopping only at
	   its own first line, not the reply's (2 Dec 2026: a session working
	   for minutes stopped scrolling once its reply filled a page). A
	   reply streamed without pauses keeps its start */
	if (reply_off >= 0) {
		long now = tos_ms();
		if (follow && now - reply_at >= 1500)
			reply_off = tlen;
		reply_at = now;
	}
	memcpy(tb + tlen, s, n);
	tlen += n;
	li = wrap_tail();
	if (follow) {
		short old = top_line, rl = reply_line();
		top_line = nlines - rows;
		/* a streaming reply scrolls only until its first line is at the
		   top: the rest fills in below, read from its start (1 Dec 2026),
		   never scrolled back from where you are */
		if (rl >= 0 && top_line > rl)
			top_line = rl > old ? rl : old;
		clamp_top();
		if (top_line > old) {
			/* rows already marked dirty moved up with the scroll */
			short d = top_line - old;
			pending_scroll += d;
			if (text_dirty_row != 0x7fff)
				text_dirty_row = text_dirty_row > d ? text_dirty_row - d : 0;
		}
	}
	mark_text_from_line(li);
}

static void clear_text(void)
{
	forget_shown();
	tlen = 0;
	nlines = 0;
	top_line = 0;
	reply_off = -1;
	text_dirty_row = 0;
	dirty |= D_TEXT;
}

/* a message's header: role 'U' (yours, at the right) or 'A' (theirs),
   then its words (the sender and the time); 'X' a page of EChat's own,
   no header */
static void begin_message(char role, const char *words)
{
	char hdr[2];
	if (tlen > 0) {
		if (tb[tlen - 1] != '\n')
			append("\n", 1);
		append("\n", 1);
	}
	if (role == 'X')
		return;
	hdr_off = tlen;
	hdr[0] = MK_HEADER;
	hdr[1] = role;
	append(hdr, 2);
	if (words)
		append(words, strlen(words));
	append("\n", 1);
}

/* ------------------------------------------------------------------ */
/* drawing                                                             */
/* ------------------------------------------------------------------ */

static short clip[4];			/* current clip rect x1,y1,x2,y2 */

static short row_visible(short y1, short y2)
{
	return y2 >= clip[1] && y1 <= clip[3];
}

/* a solid box: common's scr_fill (the guidelines' Speed) where the CPU
   wins (scr_cpu_wins: TOS's own screen and a 68000), pens 0 and 1, cut to
   text_clip's clip as the VDI's is; other pens, a 68030 (whose TOS fills
   as fast) and NVDI, vr_recfl as before. A solid fill is the same in
   replace and transparent mode, the two used here */
static void fill(short x1, short y1, short x2, short y2, short color)
{
	short p[4];
	p[0] = x1;
	p[1] = y1;
	p[2] = x2;
	p[3] = y2;
	if ((color == 0 || color == 1) && scr_cpu_wins()) {
		scr_fill(vh, p, color);
		return;
	}
	vsf_interior(vh, 1);
	vsf_color(vh, color);
	vr_recfl(vh, p);
}

/* a line one pixel wide: across or down where the CPU wins, a box of it
   (scr_fill, the same pixels as v_pline's solid line); else, and
   slanted, v_pline as before. Never in XOR mode (drag_divider's own) */
static void line(short x1, short y1, short x2, short y2, short color)
{
	short p[4];
	if ((x1 == x2 || y1 == y2) && (color == 0 || color == 1) && scr_cpu_wins()) {
		p[0] = x1 < x2 ? x1 : x2;
		p[1] = y1 < y2 ? y1 : y2;
		p[2] = x1 < x2 ? x2 : x1;
		p[3] = y1 < y2 ? y2 : y1;
		scr_fill(vh, p, color);
		return;
	}
	p[0] = x1;
	p[1] = y1;
	p[2] = x2;
	p[3] = y2;
	vsl_color(vh, color);
	v_pline(vh, 2, p);
}

/* the Atari character set's Hebrew letters: 0xC2-0xDC */
static short is_heb(unsigned char c)
{
	return c >= 0xC2 && c <= 0xDC;
}

static short has_heb(const char *s, short n)
{
	short i;
	for (i = 0; i < n; i++)
		if (is_heb((unsigned char)s[i]))
			return 1;
	return 0;
}

/* Hebrew in a vector font: its own letters by index (NVDI's map mode 0),
 * or the system font's, one centred in each cell; the rest as usual */
static void heb_runs(short x, short y, const char *s, short n)
{
	short i = 0;
	while (i < n) {
		short j = i, heb = is_heb((unsigned char)s[i]);
		while (j < n && is_heb((unsigned char)s[j]) == heb)
			j++;
		if (!heb) {
			v_gtext_n(vh, x + i * cw, y, s + i, j - i);
		} else if (heb_mode == HM_UNICODE) {
			unsigned short w[128];
			short k;
			for (k = i; k < j && k - i < 128; k++)
				w[k - i] = heb_idx[(unsigned char)s[k] - 0xC2];
			vst_map_mode(vh, 0);
			v_gtext_w(vh, x + i * cw, y, w, k - i);
			vst_map_mode(vh, 1);
		} else {
			short keep_cw = cw, keep_ch = ch, dw, dh, k;
			char c[1];
			vst_font(vh, 1);
			vst_height(vh, keep_ch >= 16 ? 13 : 6, &dw, &dh);
			for (k = i; k < j; k++) {
				c[0] = s[k];
				v_gtext_n(vh, x + k * keep_cw + (keep_cw - dw) / 2,
					  y + (keep_ch - dh) / 2, c, 1);
			}
			font_reselect();
		}
		i = j;
	}
}

/* in transparent mode (every bold caller's). Bold is never vst_effects'
   here, where text sits in cells: NVDI widens each letter by a pixel or
   more, out of its cell (EHypView, from a photo, 27 Oct 2026). Black
   bold the fast way, the plain text ORed a pixel to the right (text_fx);
   other bold the plain text struck again a pixel to the right
   (text_bold_strike); the guidelines' Speed, text */
static void text(short x, short y, const char *s, short n, short fx, short color)
{
	short fast = color == 1 && text_fx_fast(fx, 1), bold = fx & 1;
	vst_effects(vh, fx & ~1);
	vst_color(vh, color);
	if (n > 0 && heb_mode != HM_MAP && has_heb(s, n)) {
		if (n > 128)
			n = 128;
		vst_effects(vh, fx);	/* a vector font's, in its own cells */
		heb_runs(x, y, s, n);
		return;
	}
	text_n(vh, x, y, s, n);
	if (fast)
		text_fx(vh, x, y, s, n, fx, color);
	else if (bold)
		text_bold_strike(vh, x, y, s, n);
	if (fast || bold)
		vswr_mode(vh, 2);	/* both may leave it replace */
}

/* text() for plain black text on a ground just filled white (a row of the
   chat, the status line, a field being typed in): on TOS's own screen the
   characters go straight into it (common text_plain, the guidelines'
   Speed); there a cell written whole is what the VDI's transparent text
   leaves on white. Everywhere else, and for any other text, it is text() */
static void text_white(short x, short y, const char *s, short n, short fx, short color)
{
	short st = text_plain_state();

	if (fx || color != 1 || st < 0 || n <= 0 || (x & 7) ||
	    (heb_mode != HM_MAP && has_heb(s, n))) {
		text(x, y, s, n, fx, color);
		return;
	}
	if (st == 0) {		/* the first draw is the VDI's, then checked */
		vst_effects(vh, 0);
		vst_color(vh, 1);
	}
	text_plain(vh, x, y, s, n);
}

/* draw a string that may contain Hebrew in visual order; a right-to-left
 * string is right-aligned to `right` when that's given. Returns the x used. */
static short text_bidi(short x, short y, const char *s, short n, short fx, short color, short right)
{
	static char vis[BIDI_MAX];
	short rtl;
	if (n <= 0 || !bidi_has_rtl(s, n)) {
		text(x, y, s, n, fx, color);
		return x;
	}
	if (n > BIDI_MAX)
		n = BIDI_MAX;
	rtl = bidi_is_rtl(s, n);
	bidi_visual(s, n, rtl, vis);
	if (rtl && right > 0 && right - n * cw > x)
		x = right - n * cw;
	text(x, y, vis, n, fx, color);
	return x;
}

/* the pens of TOS's standard colours (red 2 to dark grey 9), as the
 * sixteen system pens hold them now (guideline 5.2): another palette,
 * NVDI's say, can have them elsewhere. Pens above 15 are never read:
 * others' pictures set them, whatever the VDI's table says */
static short tos_pen[10] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 };

static void pens_init(void)
{
	static const short tos[10][3] = {
		{ 1000, 1000, 1000 }, { 0, 0, 0 }, { 1000, 0, 0 }, { 0, 1000, 0 },
		{ 0, 0, 1000 }, { 0, 1000, 1000 }, { 1000, 1000, 0 }, { 1000, 0, 1000 },
		{ 714, 714, 714 }, { 428, 428, 428 }
	};
	short n = ncolors < 16 ? ncolors : 16, k, p, have[3];

	for (k = 2; k < 10 && k < n; k++) {
		long best = -1;
		for (p = 2; p < n; p++) {	/* not white or black, the background and text */
			long d;
			vq_color(vh, p, have);
			d = (long)(have[0] - tos[k][0]) * (have[0] - tos[k][0]) +
			    (long)(have[1] - tos[k][1]) * (have[1] - tos[k][1]) +
			    (long)(have[2] - tos[k][2]) * (have[2] - tos[k][2]);
			if (best < 0 || d < best || (d == best && p == k)) {
				best = d;
				tos_pen[k] = p;
			}
		}
	}
}

/* the selection bar: the family's one selection colour (theme.c, D42),
   black in monochrome and four colours (theme's colour is 0 there) */
static short sel_pen(void)
{
	return colour ? pen[P_SEL] : 1;
}

static short accent(void)
{
	return ncolors >= 4 ? tos_pen[2] : 1;	/* red where we have colour, else black */
}

/* code blocks in blue, as on claude.ai; four colours have no blue */
static short code_colour(void)
{
	return ncolors >= 16 ? tos_pen[4] : ncolors >= 4 ? tos_pen[3] : 1;
}

/* inline code: red, the standard colours' nearest to claude.ai's
   burgundy, or underlined in black and white */
static short inl_colour(void)
{
	return ncolors >= 4 ? tos_pen[2] : 1;
}

static short inl_fx(void)
{
	return ncolors >= 4 ? 0 : 8;
}

/* n / d on the 68000's own divide, for a quotient under 65,536 (a long
 * divide is a library call: ~2 ms a pixel of the usage ring on an ST) */
static inline unsigned short divu16(unsigned long n, unsigned short d)
{
	__asm__("divu.w %2,%0" : "=d"(n) : "0"(n), "dm"(d));
	return (unsigned short)n;
}

/* a*b on the 68000's own 16-bit multiply */
#define MULU16(a, b) ((unsigned long)(unsigned short)(a) * (unsigned short)(b))

/* degrees clockwise from 12 o'clock to the point (x, y), y pointing up;
 * a close integer approximation of atan2, good to about a degree. For
 * the ring's points (|x|, |y| under 64): every product and quotient fits
 * the 68000's 16-bit multiply and divide */
static short cw_angle(short x, short y)
{
	unsigned short ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
	short a;
	if (!ax && !ay)
		return 0;
	if (ax <= ay)
		a = divu16(MULU16(45 * ax, ay) + (MULU16(ax, ay - ax) << 4), MULU16(ay, ay));
	else
		a = 90 - divu16(MULU16(45 * ay, ax) + (MULU16(ay, ax - ay) << 4), MULU16(ax, ax));
	if (x >= 0)
		return y >= 0 ? a : 180 - a;
	return y < 0 ? 180 + a : 360 - a;
}

/* bitmaps for ring(): the filled part and the track, one bit per pixel */
#define MK_W 4				/* words per row: up to 64 pixels */
#define MK_H 64
static unsigned short mk_fill[MK_W * MK_H], mk_track[MK_W * MK_H];

/* copy a one-bit bitmap to the screen in `color`: mode 1 (replace) also
 * paints its 0 bits white, mode 2 (transparent) leaves them alone */
static void blit_mask(unsigned short *m, short w, short h, short x, short y,
		      short mode, short color)
{
	MFDB src, dst;
	short pxy[8], colors[2];
	memset(&src, 0, sizeof(src));
	memset(&dst, 0, sizeof(dst));
	src.fd_addr = m;
	src.fd_w = MK_W * 16;
	src.fd_h = h;
	src.fd_wdwidth = MK_W;
	src.fd_nplanes = 1;
	pxy[0] = 0;
	pxy[1] = 0;
	pxy[2] = w - 1;
	pxy[3] = h - 1;
	pxy[4] = x;
	pxy[5] = y;
	pxy[6] = x + w - 1;
	pxy[7] = y + h - 1;
	colors[0] = color;
	colors[1] = 0;
	vrt_cpyfm(vh, mode, pxy, &src, &dst, colors);
}

/* a ring (or with thick >= rx, a disc) centred on cx,cy, rx pixels wide
 * and ry tall (pixels aren't square in medium resolution). The first pct
 * percent, clockwise from the top, is filled with colour fc; the rest is
 * the track: solid colour tc, or with `outline` a dotted pattern that
 * looks grey, for screens with too few colours for a real grey. It is worked out off screen
 * and copied over in one go; `opaque` also repaints the background of its
 * box white, so it replaces an older ring without first being erased. */
/* the shapes ring() worked out last, kept: the status line's ring and dot
 * and the list's dots come back the same at every redraw, and working one
 * out is ~130 ms on an 8 MHz ST (the start's first redraw; 13 Nov
 * 2026: the start made faster) */
enum { RING_KEEP = 4 };
static struct {
	short rx, ry, thick, pct, outline, track;	/* rx 0: empty */
	unsigned short fill[MK_W * MK_H], trk[MK_W * MK_H];
} ring_kept[RING_KEEP];
static short ring_next;

static void ring(short cx, short cy, short rx, short ry, short thick, short pct,
		 short fc, short tc, short outline, short opaque)
{
	/* every sum fits 16 bits (rx, ry under 64: x*x + y*y under 8,192),
	   so the 68000 works them in its own registers; x*x by running sums */
	short ri = rx - thick;
	short ro2 = rx * rx + rx, ri2 = ri > 0 ? ri * ri - ri : -1, lim = pct * 36;
	short dy, x, w = 2 * rx + 1, h = 2 * ry + 1, track = 0, k;
	if (rx < 1 || ry < 1 || w > MK_W * 16 || h > MK_H)
		return;
	for (k = 0; k < RING_KEEP; k++)
		if (ring_kept[k].rx == rx && ring_kept[k].ry == ry && ring_kept[k].thick == thick &&
		    ring_kept[k].pct == pct && ring_kept[k].outline == outline)
			break;
	if (k < RING_KEEP) {
		track = ring_kept[k].track;
		memcpy(mk_fill, ring_kept[k].fill, h * MK_W * 2);
		memcpy(mk_track, ring_kept[k].trk, h * MK_W * 2);
		goto drawn;
	}
	memset(mk_fill, 0, sizeof(mk_fill));
	memset(mk_track, 0, sizeof(mk_track));
	for (dy = -ry; dy <= ry; dy++) {
		short y = (long)dy * rx / ry;	/* in the units of x */
		short d2 = rx * rx + y * y;	/* x*x + y*y, x from -rx */
		unsigned short *rf = mk_fill + (dy + ry) * MK_W;
		unsigned short *rt = mk_track + (dy + ry) * MK_W;
		for (x = -rx; x <= rx; d2 += 2 * x + 1, x++) {
			short bx = x + rx;
			if (d2 > ro2 || d2 <= ri2)
				continue;
			/* a whole ring needs no angle: under 64 pixels every point's
			   is below 360 (tests: the same masks as the angle gives) */
			if (pct >= 100 || (pct > 0 && cw_angle(x, -y) * 10 < lim))
				rf[bx >> 4] |= 0x8000 >> (bx & 15);
			else if (!outline || ((x + dy) & 1)) {	/* outline: a dotted grey */
				rt[bx >> 4] |= 0x8000 >> (bx & 15);
				track = 1;
			}
		}
	}
	k = ring_next;
	ring_next = (ring_next + 1) % RING_KEEP;
	ring_kept[k].rx = rx;
	ring_kept[k].ry = ry;
	ring_kept[k].thick = thick;
	ring_kept[k].pct = pct;
	ring_kept[k].outline = outline;
	ring_kept[k].track = track;
	memcpy(ring_kept[k].fill, mk_fill, h * MK_W * 2);
	memcpy(ring_kept[k].trk, mk_track, h * MK_W * 2);
drawn:
	if (opaque && track) {
		blit_mask(mk_track, w, h, cx - rx, cy - ry, 1, tc);
		blit_mask(mk_fill, w, h, cx - rx, cy - ry, 2, fc);
	} else if (opaque) {
		blit_mask(mk_fill, w, h, cx - rx, cy - ry, 1, fc);
	} else {
		if (track)
			blit_mask(mk_track, w, h, cx - rx, cy - ry, 2, tc);
		blit_mask(mk_fill, w, h, cx - rx, cy - ry, 2, fc);
	}
}

/* the list's own scroll bar (guideline 5.1): AES objects from
   common/ui/panebar.c at the sidebar's right, from the line under the
   list's heading down to the status lines; the rows end left of it */
static PANEBAR lbar;

static void layout(void)
{
	short min_sb = 18 * cw, max_sb = 30 * cw, r;

	for (r = 0; r < SHOWN_MAX; r++)		/* the pane moves: all of it drawn */
		shown[r].off = -1;

	if (sb_hidden) {
		sb_w = -1;		/* the chat from the window's left edge */
	} else if (sb_user) {
		sb_w = sb_user;
		if (sb_w > ww - 34 * cw)
			sb_w = ww - 34 * cw;
		if (sb_w < 14 * cw)
			sb_w = 14 * cw;
	} else {
		sb_w = ww * 3 / 10;
		if (sb_w < min_sb)
			sb_w = min_sb;
		if (sb_w > max_sb)
			sb_w = max_sb;
		if (ww < 56 * cw)
			sb_w = 16 * cw;
		sb_w -= sb_w % cw;
	}

	row_h = ch + (ch >= 16 ? 4 : 2);
	title_h = ch + (ch >= 16 ? 8 : 4);
	input_h = ch + (ch >= 16 ? 10 : 6);

	px = wx + sb_w + 1;
	pw = ww - sb_w - 1;

	tx = on_byte(px + cw, px);
	tw = px + pw - cw - tx;
	sx = on_byte(wx + cw, wx);
	ty = wy + title_h + 2;
	th = wh - title_h - input_h - 4;
	cols = tw / cw;
	rows = th / ch;
	if (cols < 10)
		cols = 10;
	if (rows < 1)
		rows = 1;

	/* the list's heading on the title's row, its rows under it, two
	   lines each (DESIGN 5.1) */
	lrow_h = 2 * ch + (ch >= 16 ? 6 : 3);
	list_y = wy + title_h + 3;
	status_y = wy + wh - 2 * row_h;	/* two lines, as ClaudeST's status area */
	list_rows = (status_y - 2 - list_y) / lrow_h;
	if (list_rows < 1)
		list_rows = 1;
	/* the bar's own frame is the lines the list meets: the sidebar's
	   edge, the line over the list and the one over the status (the
	   guidelines, 5.7: one line, never two side by side) */
	lbar.r.w = pb_width();
	lbar.r.x = wx + sb_w + 1 - lbar.r.w;
	lbar.r.y = wy + title_h;
	lbar.r.h = status_y - 2 - lbar.r.y + 1;
#ifdef AES_PROFILE
	{
		/* where the list's bar is, for the speed rig's clicks */
		char b[48];
		snprintf(b, sizeof(b), "LISTBAR %d %d %d %d\n", lbar.r.x, lbar.r.y, lbar.r.w, lbar.r.h);
		nf_debug(b);
	}
#endif
}

static PANEBAR *list_bar(void)
{
	lbar.total = nitems;
	lbar.shown = list_rows;
	lbar.top = list_top;
	return &lbar;
}

/* The status area at the bottom of the sidebar (ClaudeST's): a dot for
 * the connection (green or red; filled or hollow in monochrome) and the
 * network's words ("Online"). With `full` the area has just been cleared;
 * otherwise it is updated in place, without erasing it first: the dot is
 * copied over its old picture, the text written in replace mode, padded
 * to its full width, and only the strips between them filled. The second
 * line is empty for now (ClaudeST's usage bar went with Claude.ai). */
static short st_dtx = -1, st_wend = -1;	/* where the status line's words start and end */

/* the status line's words alone, in replace mode, padded to their end */
static void draw_status_words(void)
{
	char t[80];
	short n, k;
	if (sb_hidden || st_dtx < 0)
		return;
	n = (st_wend - st_dtx) / cw;
	if (n > (short)sizeof(t) - 1)
		n = sizeof(t) - 1;
	if (n <= 0)
		return;
	k = strlen(status);
	if (k > n)
		k = n;
	memcpy(t, status, k);
	memset(t + k, ' ', n - k);
	vswr_mode(vh, 1);
	text_white(st_dtx, status_y + (row_h - ch) / 2, t, n, 0, 1);
	vswr_mode(vh, 2);
}

static void draw_status(short full)
{
	if (sb_hidden)		/* it is in the sidebar */
		return;
	static short last_sb = -1;
	short x = sx, right = wx + sb_w - 4, n, k, dtx, y2 = status_y + row_h;
	short bottom = wy + wh - 1, edge = wx + sb_w - 1;
	/* pixels are twice as tall as wide where the system font is 8x8 */
	short sq = sys_ch >= 16 ? 1 : 2;
	short dry = ch / 3 / sq, drx = ch / 3;
	char t[80];

	if (dry < 1)
		dry = 1;
	dtx = on_byte(x + 2 * drx + cw / 2, x + 2 * drx);	/* the connection's words */
	st_dtx = dtx;
	st_wend = right;
	if (st_wend < dtx)
		st_wend = dtx;
	if (!full && sb_w != last_sb)	/* the layout moved */
		fill(wx, status_y - 1, edge, bottom, 0);
	else if (!full) {
		/* the strips the drawing below doesn't paint */
		short wend = dtx + (st_wend - dtx) / cw * cw;
		if (x > wx + 1)
			fill(wx + 1, status_y - 1, x - 1, bottom, 0);
		fill(x, status_y - 1, edge, status_y - 1, 0);
		fill(x, status_y, dtx - 1, y2 - 1, 0);		/* round the dot */
		if (wend <= edge)
			fill(wend, status_y, edge, y2 - 1, 0);
		fill(x, y2, edge, bottom, 0);
	}
	last_sb = sb_w;
	if (ncolors >= 4)
		ring(x + drx, status_y + row_h / 2, drx, dry, drx, 100,
		     online ? tos_pen[3] : tos_pen[2], 0, 0, 1);
	else
		ring(x + drx, status_y + row_h / 2, drx, dry, online ? drx : 2, 100,
		     1, 0, 0, 1);

	vswr_mode(vh, 1);		/* replace: each character paints its cell */
	n = (st_wend - dtx) / cw;
	if (n > (short)sizeof(t) - 1)
		n = sizeof(t) - 1;
	if (n > 0) {
		k = strlen(status);
		if (k > n)
			k = n;
		memcpy(t, status, k);
		memset(t + k, ' ', n - k);
		text_white(dtx, status_y + (row_h - ch) / 2, t, n, 0, 1);
	}
	vswr_mode(vh, 2);
}

/* a chat-list row's words, in its two lines (DESIGN 5.1): the name in
   bold and the time at the right, then the last message and the unread
   count. sel: the row is chosen, its words white on the selection's
   colour (fg 0); fast, on TOS's own screen in monochrome, they are drawn
   black and the row turned over after (ClaudeST's way, scr_xor) */
static void draw_item_words(ITEM *it, short x, short y, short lr, short fg)
{
	short lmaxc = (lr + 1 - x) / cw, wn = strlen(it->when), n, un = 0, k;
	short y1 = y + (lrow_h - 2 * ch) / 2 - 1, y2 = y1 + ch;
	char u[8];

	if (wn > lmaxc / 2)
		wn = 0;
	n = strlen(it->label);
	k = lmaxc - (wn ? wn + 1 : 0) - (it->pinned ? 2 : 0);
	if (n > k)
		n = k > 0 ? k : 0;
	text_bidi(x, y1, it->label, n, 1, fg, lr - 1 - (wn ? (wn + 1) * cw : 0) - (it->pinned ? 2 * cw : 0));
	if (wn)
		text(lr + 1 - wn * cw, y1, it->when, wn, 0, fg);
	if (it->pinned) {
		/* a small filled diamond: pinned (ClaudeST's) */
		short cx = lr + 1 - (wn ? wn + 1 : 0) * cw - cw + 3, cy = y1 + ch / 2, j;
		for (j = 0; j <= 3; j++) {
			line(cx - 3 + j, cy - j, cx + 3 - j, cy - j, fg ? accent() : 0);
			line(cx - 3 + j, cy + j, cx + 3 - j, cy + j, fg ? accent() : 0);
		}
	}
	if (it->unread > 0) {
		u[0] = '(';
		strcpy(put_num(u + 1, (u16)(it->unread > 9999 ? 9999 : it->unread)), ")");
		un = strlen(u);
		if (un > lmaxc / 2)
			un = 0;
	}
	n = strlen(it->preview);
	k = lmaxc - (un ? un + 1 : 0);
	if (n > k)
		n = k > 0 ? k : 0;
	text_bidi(x, y2, it->preview, n, it->muted ? 2 : 0, fg, lr - 1 - (un ? (un + 1) * cw : 0));
	if (un)
		text(lr + 1 - un * cw, y2, u, un, it->muted ? 2 : 1, fg);
}

static void draw_sidebar(void)
{
	if (sb_hidden)
		return;

	short i, y;
	short x = sx, lr = lbar.r.x - 3, lmaxc = (lr + 1 - x) / cw;	/* the rows' right */

	/* white but under the list's bar, which objc_draw paints whole:
	   blanked first, the bar flashed as it scrolled */
	fill(wx, wy, lbar.r.x - 1, wy + wh - 1, 0);
	fill(lbar.r.x, wy, wx + sb_w - 1, lbar.r.y - 1, 0);
	fill(lbar.r.x, lbar.r.y + lbar.r.h, wx + sb_w - 1, wy + wh - 1, 0);
	line(wx + sb_w, wy, wx + sb_w, wy + wh - 1, 1);

	/* the list's heading, on the title's row, where ClaudeST has its
	   brand */
	if (row_visible(wy, wy + title_h)) {
		short n = strlen(list_title);
		if (n > lmaxc)
			n = lmaxc;
		text(x, wy + (title_h - ch) / 2, list_title, n, 1, 1);
		line(wx, wy + title_h, wx + sb_w - 1, wy + title_h, 1);
	}

	/* the chats, two lines a row */
	for (i = 0; i < list_rows && list_top + i < nitems; i++) {
		ITEM *it = &items[list_top + i];
		y = list_y + i * lrow_h;
		if (!row_visible(y - 2, y + lrow_h - 2))	/* the cursor's frame too */
			continue;
		{
			short cur = cur_id[0] && !strcmp(it->id, cur_id);
			short target = list_top + i == menu_target;
			short sel = menu_target >= 0 ? target : cur;
			short box[4];
			box[0] = wx + 4;
			box[1] = y - 1;
			box[2] = lr;
			box[3] = y + lrow_h - 3;
			if (!colour && text_plain_state() > 0) {
				/* on TOS's own screen: the words in black on the white
				   just filled, then a selected row turned over (common
				   scr_xor), the same pixels as a black box and white
				   words, which TOS's VDI draws the slow way (5.8: a
				   press shown at once) */
				draw_item_words(it, x, y, lr, 1);
				if (sel)
					scr_xor(vh, box);
			} else {
				if (sel)
					fill(box[0], box[1], box[2], box[3], sel_pen());
				draw_item_words(it, x, y, lr, sel ? 0 : 1);
			}
			if (!sel && cur) {
				/* the open chat, while another item is targeted */
				line(box[0], box[1], box[2], box[1], 1);
				line(box[2], box[1], box[2], box[3], 1);
				line(box[2], box[3], box[0], box[3], 1);
				line(box[0], box[3], box[0], box[1], 1);
			}
			/* a dot in the left margin for an unread chat (ClaudeST's
			   "updated since last read" dot, blue) */
			if (it->unread > 0) {
				short ry = sys_ch >= 16 ? 2 : 1, dx = wx + (cw + 2) / 2, dy = y + lrow_h / 2 - 1;
				short colour = ncolors >= 16;
				ring(dx, dy, 2, ry, 2, 100, sel ? 0 : colour ? tos_pen[4] : accent(), 0, 0, 0);
			}
		}
		if (list_top + i == lcur) {
			short x1 = wx + 3, x2 = lr + 1, y1 = y - 2, y2 = y + lrow_h - 2;
			line(x1, y1, x2, y1, 1);
			line(x2, y1, x2, y2, 1);
			line(x2, y2, x1, y2, 1);
			line(x1, y2, x1, y1, 1);
		}
	}
	if (nitems == 0) {
		const char *e = online ? "No chats yet" : "Not connected";
		short n = strlen(e);
		if (n > lmaxc)
			n = lmaxc;
		y = list_y;
		text(x, y + (row_h - ch) / 2 - 1, e, n, 2, 1);
	}

	/* what of the bar and the status the clip holds: a row drawn alone
	   (a scroll's, the cursor's) draws neither */
	if (clip[2] >= lbar.r.x && row_visible(lbar.r.y, lbar.r.y + lbar.r.h - 1)) {
		GRECT c;
		c.x = clip[0];
		c.y = clip[1];
		c.w = clip[2] - clip[0] + 1;
		c.h = clip[3] - clip[1] + 1;
		pb_draw(list_bar(), &c);
	}
	if (row_visible(status_y - 2, wy + wh - 1)) {
		line(wx, status_y - 2, wx + sb_w - 1, status_y - 2, 1);
		draw_status(1);
	}
}

static void text_font_as(short id, short w, short h);

static void draw_title(void)
{
	short n = strlen(chat_title), maxc = pw / cw - 2, xr = px + pw;
	short ty0 = wy + (title_h - ch) / 2;

	fill(px, wy, px + pw - 1, wy + title_h, 0);
	title_cut = n > maxc;
	title_xr = xr;
	if (n > maxc)
		n = maxc;
	text_bidi(tx, ty0, chat_title, n, 1, 1, 0);
	{
		/* a passing notice, right-aligned, in grey */
		const char *t = notice[0] ? notice : 0;
		short tl = t ? strlen(t) : 0;
		if (t && tl <= maxc - n - 1)	/* whole, or not at all */
			text(xr - (tl + 1) * cw, ty0, t, tl, 2, 1);
	}
	line(px, wy + title_h, px + pw - 1, wy + title_h, 1);
}


/* row r of the chat (line li) at y: from column col on when it only grew,
   else the whole row, its ground first */
static void draw_row(short r, short li, short y, short col)
{
	short x;
	LINE *l;

	if (col) {
		/* the line grew or lost its end: only from col on */
		l = &lines[li];
		x = tx + col * cw;
		fill(x, y, px + pw - 1, y + ch - 1, 0);
		text_white(x, y, tb + l->off + col, l->len - col,
		     (l->kind & L_TYPE) == L_GREY ? 2 : 0, (l->kind & L_TYPE) == L_CODE ? code_colour() : 1);
		return;
	}
	fill(px, y, px + pw - 1, y + ch - 1, 0);
	if (li >= nlines)
		return;
	l = &lines[li];
	x = tx;
	if ((l->kind & L_TYPE) == L_HEADER) {
		/* the header's words after its mark and role: the sender and the
		   time ("You" and the time for yours, at the right) */
		const char *name = tb + l->off + 2;
		short n = l->len - 2;
		if (n < 0)
			n = 0;
		if (n > cols)
			n = cols;
		if (l->role == 'U')	/* yours at the right, over the bar */
			x = tx + cols * cw - n * cw;
		text_bidi(x, y, name, n, 1, 1, 0);
		return;
	}
	if (l->role == 'U') {
		/* yours right-aligned (30 Nov 2026): the bar at the right, the text
		   ending three cells before it, the column the wrap left free */
		short bx = tx + cols * cw - cw / 2 - 2, k, vis = l->len;
		line(bx, y, bx, y + ch - 1, accent());
		line(bx + 1, y, bx + 1, y + ch - 1, accent());
		for (k = 0; k < l->len; k++)	/* inline code's marks take no cell */
			if (tb[l->off + k] == MK_INL)
				vis--;
		x = tx + (cols - 3) * cw - vis * cw;
	}
	{
		short fx = (l->kind & L_TYPE) == L_BOLD ? 1 : (l->kind & L_TYPE) == L_GREY ? 2 : 0;
		short rtl = (l->kind & L_RTL) != 0;
		short colour = (l->kind & L_TYPE) == L_CODE ? code_colour() : 1;
		const char *t = tb + l->off;
		short n = l->len, i, k, inl = (l->kind & L_INL) != 0;
		static char plain[BIDI_MAX];
		if (inl || memchr(t, MK_INL, n)) {
			if (rtl || bidi_has_rtl(t, n)) {	/* Hebrew: no marks */
				for (i = k = 0; i < n && k < BIDI_MAX; i++)
					if (t[i] != MK_INL)
						plain[k++] = t[i];
				t = plain;
				n = k;
			} else {			/* runs, inline code in red */
				/* the plain runs first, which text_white may write
				   whole cells of, then the code over them: its
				   underline reaches into the next cell */
				const char *t0 = t;
				short n0 = n, x0 = x, inl0 = inl, pass;
				for (pass = 0; pass < 2; pass++) {
					t = t0;
					n = n0;
					x = x0;
					inl = inl0;
					for (i = 0; i <= n; i++) {
						if (i < n && t[i] != MK_INL)
							continue;
						if (i > 0 && inl == pass)
							text_white(x, y, t, i, inl ? inl_fx() : fx, inl ? inl_colour() : colour);
						x += i * cw;
						if (i < n) {
							inl = !inl;
							t += i + 1;
							n -= i + 1;
							i = -1;
						}
					}
				}
				if (l->role == 'K')
					line(tx + cw / 2, y, tx + cw / 2, y + ch - 1, 1);
				return;
			}
		}
		if (rtl || bidi_has_rtl(t, n)) {
			static char vis[BIDI_MAX];
			if (n > BIDI_MAX)
				n = BIDI_MAX;
			bidi_visual(t, n, rtl, vis);
			if (rtl)	/* right-aligned, like dir="rtl" */
				x = tx + (l->role == 'U' ? cols - 3 : cols) * cw - n * cw;
			text_white(x, y, vis, n, fx, colour);
		} else {
			text_white(x, y, t, n, fx, colour);
		}
	}
	if (l->role == 'K')	/* after the text, which may write its cells whole */
		line(tx + cw / 2, y, tx + cw / 2, y + ch - 1, 1);
}

static void draw_text(short from_row)
{
	short r, y;

	if (from_row < 0)
		from_row = 0;
	if (from_row == 0)
		fill(px, wy + title_h + 1, px + pw - 1, ty - 1, 0);
	/* clear and draw row by row so streaming text doesn't flicker */
	for (r = from_row; r < rows; r++) {
		short li = top_line + r, whole, col = 0, again = 0;
		y = ty + r * ch;
		if (!row_visible(y, y + ch))
			continue;
		/* the clip takes the whole row: then it shows what is drawn now */
		whole = clip[0] <= px && clip[2] >= px + pw - 1 && clip[1] <= y && clip[3] >= y + ch - 1;
		if (text_diff && whole && r < SHOWN_MAX) {
			short stale = shown[r].stale;
			if (li >= nlines ? shown[r].off == -2 :
			    shown[r].off == lines[li].off && shown[r].len == lines[li].len &&
			    shown[r].kind == lines[li].kind && shown[r].role == lines[li].role &&
			    (!stale || shown[r].sum == row_sum(lines[li].off, lines[li].len))) {
				shown[r].stale = 0;
				continue;		/* as it is on the screen */
			}
			if (!stale && li < nlines && shown[r].off == lines[li].off && shown[r].kind == lines[li].kind &&
			    shown[r].role == lines[li].role && grows_plainly(li))
				col = shown[r].len < lines[li].len ? shown[r].len : lines[li].len;
			/* the same line drawn again whole where it was (its words
			   wrapped anew): what would flicker */
			again = !stale && !col && li < nlines && shown[r].off == lines[li].off;
		}
		if (r < SHOWN_MAX) {
			shown[r].off = !whole ? -1 : li < nlines ? lines[li].off : -2;
			shown[r].stale = 0;
			if (li < nlines) {
				shown[r].len = lines[li].len;
				shown[r].kind = lines[li].kind;
				shown[r].role = lines[li].role;
			}
		}
		{
			/* a line drawn again in place while the reply comes: off
			   the screen and shown at once, no flicker (common offdraw;
			   on TOS's own screen only, else on it as before). Not a
			   row that only grew (drawn from its end, over white) or
			   that shows another line now (a scroll, the end) */
			short off = again && off_begin(vh, px, y, pw, ch);
			if (off) {
				short piece[4];
				piece[0] = px;
				piece[1] = y;
				piece[2] = px + pw - 1;
				piece[3] = y + ch - 1;
				text_clip(vh, piece);
			}
			draw_row(r, li, y, col);
			if (off) {
				off_end();
				text_clip(vh, clip);
			}
		}
	}
	y = ty + rows * ch;
	if (row_visible(y, wy + wh - input_h - 1))
		fill(px, y, px + pw - 1, wy + wh - input_h - 1, 0);
}

/* move the text area up by n lines on screen (down for n < 0), if the
   window is fully visible */
static short blit_scroll(short n)
{
	short r[4], pxy[8], k = n < 0 ? -n : n;

	if (n == 0 || k >= rows)
		return 0;
	wind_get(win, WF_FIRSTXYWH, &r[0], &r[1], &r[2], &r[3]);
	if (r[0] != wx || r[1] != wy || r[2] != ww || r[3] != wh ||
	    wx < 0 || wy < 0 || wx + ww > scr_w || wy + wh > scr_h)
		return 0;
	pxy[0] = px;
	pxy[1] = ty + (n > 0 ? k * ch : 0);
	pxy[2] = px + pw - 1;
	pxy[3] = pxy[1] + (rows - k) * ch - 1;
	pxy[4] = px;
	pxy[5] = ty + (n > 0 ? 0 : k * ch);
	pxy[6] = px + pw - 1;
	pxy[7] = pxy[5] + (rows - k) * ch - 1;
	wind_update(BEG_UPDATE);
	graf_mouse(M_OFF, 0);
	text_noclip(vh);
	scr_rows(vh, pxy);	/* by the CPU on TOS's own screen, else vro_cpyfm */
	graf_mouse(M_ON, 0);
	wind_update(END_UPDATE);
	{
		/* what the rows show moved with them; the rows left behind
		   show what they did, which is no line's now */
		short r, m = rows < SHOWN_MAX ? rows : SHOWN_MAX;
		if (n > 0) {
			for (r = 0; r < m; r++)
				if (r + k < m)
					shown[r] = shown[r + k];
				else
					shown[r].off = -1;
		} else {
			for (r = m - 1; r >= 0; r--)
				if (r - k >= 0)
					shown[r] = shown[r - k];
				else
					shown[r].off = -1;
		}
	}
	return 1;
}

/* ---- a one-line text editor, shared by the reply line and dialogs ---- */


static short is_space(char c)
{
	return c == ' ';
}

/* Handles a key for the text in buf (len characters, cursor at *cur).
 * Returns 1 if the key was used. Arrows move the cursor (with Shift: to
 * the start/end; with Control: by word), in screen direction when the
 * text is Hebrew. Backspace/Delete remove, other keys insert. */
static short field_clip(int what, char *buf, short *len, short *cur, short max);
static void reply_clip(int what);

static short edit_key(char *buf, short *len, short *cur, short max, short kstate, short kr)
{
	u8 ascii = kr & 0xff, scan = (kr >> 8) & 0xff, c;
	short shift = key_shift(kstate, kr);	/* also typed while busy (gem.h) */
	short ctrl = key_ctrl(kstate, kr) || scan == 0x73 || scan == 0x74;
	short dir = 0;

	if (scan == 0x4b || scan == 0x73)
		dir = -1;
	else if (scan == 0x4d || scan == 0x74)
		dir = 1;
	if (dir) {
		if (bidi_is_rtl(buf, *len))	/* Hebrew: left goes forward */
			dir = -dir;
		if (shift)
			*cur = dir < 0 ? 0 : *len;
		else if (ctrl) {
			short p = *cur;
			if (dir < 0) {
				while (p > 0 && is_space(buf[p - 1]))
					p--;
				while (p > 0 && !is_space(buf[p - 1]))
					p--;
			} else {
				while (p < *len && !is_space(buf[p]))
					p++;
				while (p < *len && is_space(buf[p]))
					p++;
			}
			*cur = p;
		} else {
			*cur += dir;
			if (*cur < 0)
				*cur = 0;
			if (*cur > *len)
				*cur = *len;
		}
		return 1;
	}
	if (ascii == 0x08) {			/* Backspace */
		if (*cur > 0) {
			memmove(buf + *cur - 1, buf + *cur, *len - *cur);
			(*len)--;
			(*cur)--;
		}
		return 1;
	}
	if (ascii == 0x7f || scan == 0x53) {	/* Delete */
		if (*cur < *len) {
			memmove(buf + *cur, buf + *cur + 1, *len - *cur - 1);
			(*len)--;
		}
		return 1;
	}
	c = key_char(kstate, kr);	/* common's: the Hebrew layout's letter, or the key's own */
	if (c < 32 || c == 127)
		c = 0;
	if (c) {
		if (*len < max) {
			memmove(buf + *cur + 1, buf + *cur, *len - *cur);
			buf[*cur] = c;
			(*len)++;
			(*cur)++;
		}
		return 1;
	}
	return 0;
}

/* Draws the editable text in the area from x (cols characters wide) and
 * the cursor; scrolls *start to keep the cursor visible. Hebrew text is
 * shown right to left and right-aligned. */
static void edit_draw(const char *buf, short len, short cur, short *start,
		      short x, short y, short cols)
{
	static char vis[BIDI_MAX];
	static short pos[BIDI_MAX];
	static u8 odd[BIDI_MAX];
	short n, c, rtl, x0, xc;

	if (cols > BIDI_MAX)
		cols = BIDI_MAX;
	if (cur < *start)
		*start = cur;
	if (cur > *start + cols - 1)
		*start = cur - (cols - 1);
	if (*start > 0 && len - *start < cols - 1)
		*start = len - (cols - 1) > 0 ? len - (cols - 1) : 0;
	n = len - *start;
	if (n > cols)
		n = cols;
	c = cur - *start;

	if (n == 0) {
		fill(x, y, x + 1, y + ch - 1, 1);
		return;
	}
	rtl = bidi_is_rtl(buf, len);
	if (!rtl && !bidi_has_rtl(buf + *start, n)) {
		text_white(x, y, buf + *start, n, 0, 1);
		xc = x + c * cw;
	} else {
		bidi_visual_map(buf + *start, n, rtl, vis, pos, odd);
		x0 = rtl ? x + cols * cw - n * cw : x;
		text(x0, y, vis, n, 0, 1);
		/* the cursor sits before character c, on its leading side */
		if (c < n)
			xc = x0 + (odd[c] ? pos[c] + 1 : pos[c]) * cw;
		else
			xc = x0 + (odd[n - 1] ? pos[n - 1] : pos[n - 1] + 1) * cw;
	}
	if (xc > x)
		xc--;
	fill(xc, y, xc + 1, y + ch - 1, 1);
}

static void draw_input(void)
{
	short y = wy + wh - input_h;
	short x1 = px + cw / 2, x2 = px + pw - cw / 2 - 1;
	short y1 = y + 2, y2 = wy + wh - 3;
	const char *prompt = "> ";
	short pl = strlen(prompt);
	short avail = (x2 - x1) / cw - pl - 2 - (hebrew_kbd ? 3 : 0);
	short tyy = y1 + (y2 - y1 - ch) / 2 + 1;
	short tx0 = on_byte(x1 + cw / 2, x1);

	fill(px, y, px + pw - 1, wy + wh - 1, 0);
	line(px, y, px + pw - 1, y, 1);
	line(x1, y1, x2, y1, 1);
	line(x2, y1, x2, y2, 1);
	line(x2, y2, x1, y2, 1);
	line(x1, y2, x1, y1, 1);
	text(tx0, tyy, prompt, pl, 1, 1);
	if (inlen == 0) {
		const char *ph = cur_id[0] ? "Write a message..." : "Pick a chat on the left";
		short n = strlen(ph);
		if (n > avail)
			n = avail;
		text(tx0 + pl * cw, tyy, ph, n, 2, 1);
		fill(tx0 + pl * cw, tyy, tx0 + pl * cw + 1, tyy + ch - 1, 1);
	} else {
		edit_draw(input, inlen, in_cur, &in_start, tx0 + pl * cw, tyy,
			  avail + 1);
	}
	/* the keyboard types Hebrew: the family's badge at the field's right
	   end (common's hebrew_badge_right, guideline 5.3; nothing while off) */
	hebrew_badge_right(vh, x1 + 1, y1 + 1, x2 - x1 - 1, y2 - y1 - 1, 1);
}

static short rc_intersect(const short *a, short *b)
{
	/* a, b: x,y,w,h. result in b */
	short x1 = a[0] > b[0] ? a[0] : b[0];
	short y1 = a[1] > b[1] ? a[1] : b[1];
	short x2 = (a[0] + a[2] < b[0] + b[2]) ? a[0] + a[2] : b[0] + b[2];
	short y2 = (a[1] + a[3] < b[1] + b[3]) ? a[1] + a[3] : b[1] + b[3];
	b[0] = x1;
	b[1] = y1;
	b[2] = x2 - x1;
	b[3] = y2 - y1;
	return x2 > x1 && y2 > y1;
}

/* redraw the parts in mask that intersect area, honouring the rect list */
static short tip_covers(short x, short y, short w, short h);
static void hide_tip(void);

/* the areas (x, y, w, h each) of the window drawn again, in one turn of
   the AES's (wind_update, the pointer, the font, the window's rectangles
   once): two list rows of a press cost an 8 MHz ST some 23 ms less than
   one redraw each */
static void redraw_areas(short mask, short (*areas)[4], short na);

static void redraw(short mask, short ax, short ay, short aw, short ah)
{
	short a[1][4];
	a[0][0] = ax;
	a[0][1] = ay;
	a[0][2] = aw;
	a[0][3] = ah;
	redraw_areas(mask, a, 1);
}

static void redraw_areas(short mask, short (*areas)[4], short na)
{
	short r[4], area[4], scr[4], k, n = 0;
	short text_from = mask & D_TEXT ? text_dirty_row : 0;
	short keep_id = cur_font_id, keep_pt = cur_font_pt, keep_cw = cw, keep_ch = ch;

	if (win < 0 || win_icon)
		return;
	scr[0] = 0;
	scr[1] = 0;
	scr[2] = scr_w;
	scr[3] = scr_h;
	for (k = 0; k < na; k++) {
		if (tip_covers(areas[k][0], areas[k][1], areas[k][2], areas[k][3]))
			hide_tip();	/* put back first: what is drawn now is newer */
		if (rc_intersect(scr, areas[k]))
			n++;
		else
			areas[k][2] = areas[k][3] = 0;
	}
	if (!n)
		return;

	wind_update(BEG_UPDATE);
	graf_mouse(M_OFF, 0);
	/* the window's own font, whatever the VDI was left with: the font
	   selector's sample, or the font being measured. Under NVDI another
	   id is another font (it drew the status line in Symbol) */
	set_font(font_id, font_pt);
	vswr_mode(vh, 2);	/* transparent text over our own fills */
	vsf_perimeter(vh, 0);
	vst_alignment(vh, 0, 5);
	wind_get(win, WF_FIRSTXYWH, &r[0], &r[1], &r[2], &r[3]);
	while (r[2] && r[3]) {
		for (k = 0; k < na; k++) {
			if (!areas[k][2])
				continue;
			area[0] = r[0];
			area[1] = r[1];
			area[2] = r[2];
			area[3] = r[3];
			if (!rc_intersect(areas[k], area))
				continue;
			clip[0] = area[0];
			clip[1] = area[1];
			clip[2] = area[0] + area[2] - 1;
			clip[3] = area[1] + area[3] - 1;
			text_clip(vh, clip);
			if (mask & (D_SIDEBAR | D_LIST))
				draw_sidebar();
			else if (mask & D_WORDS)
				draw_status_words();
			else if (mask & D_STATUS) {
				/* the status drawn again in place (its ring, the
				   connection's words): off the screen and shown at
				   once (common offdraw), else on it as before */
				short off = clip[3] - clip[1] < OFF_ROWS &&
					    off_begin(vh, clip[0], clip[1], clip[2] - clip[0] + 1, clip[3] - clip[1] + 1);
				draw_status(0);
				if (off) {
					off_end();
					text_clip(vh, clip);
				}
			}
			if (mask & D_TITLE)
				draw_title();
			if (mask & D_TEXT)
				draw_text(text_from);
			if (mask & D_INPUT)
				draw_input();
		}
		wind_get(win, WF_NEXTXYWH, &r[0], &r[1], &r[2], &r[3]);
	}
	text_noclip(vh);
	set_font(keep_id, keep_pt);	/* and back to what the caller had */
	cw = keep_cw;
	ch = keep_ch;
	graf_mouse(M_ON, 0);
	wind_update(END_UPDATE);
}

static void update_slider(void)
{
	short size = 1000, pos = 0;
	if (nlines > rows) {
		size = (short)((long)rows * 1000 / nlines);
		pos = (short)((long)top_line * 1000 / (nlines - rows));
	}
	if (size < 30)
		size = 30;
	if (size != last_slider_size) {
		wind_set(win, WF_VSLSIZE, size, 0, 0, 0);
		last_slider_size = size;
	}
	if (pos != last_slider_pos) {
		wind_set(win, WF_VSLIDE, pos, 0, 0, 0);
		last_slider_pos = pos;
	}
}

static void icon_window(GRECT *area);

static void flush_dirty(void)
{
	if (win_icon) {
		/* nothing of it shows: all of it is drawn when it comes back */
		pending_scroll = 0;
		dirty = 0;
		text_dirty_row = 0x7fff;
		icon_window(0);
		return;
	}
	if (pending_scroll) {
		if (text_dirty_row > 0 && blit_scroll(pending_scroll)) {
			short keep = rows - pending_scroll - 1;
			if (keep < text_dirty_row)
				text_dirty_row = keep < 0 ? 0 : keep;
		} else {
			text_dirty_row = 0;
		}
		pending_scroll = 0;
		dirty |= D_TEXT;
	}
	if (!dirty)
		return;
	if (dirty & D_WHOLE) {
		text_dirty_row = 0;
		redraw(D_ALL, wx, wy, ww, wh);
	} else {
		/* the list only: the status area has its own update below */
		if (sb_hidden)
			dirty &= ~(D_SIDEBAR | D_LIST | D_STATUS | D_WORDS);
		if (dirty & D_SIDEBAR)
			redraw(D_SIDEBAR, wx, wy, sb_w, status_y - 2 - wy);
		else if (dirty & D_LIST)
			redraw(D_LIST, wx, list_y - 2, sb_w, status_y - list_y);
		if (dirty & D_STATUS)
			redraw(D_STATUS, wx, status_y - 1, sb_w, wy + wh - status_y + 1);
		else if ((dirty & D_WORDS) && st_dtx >= 0)
			redraw(D_WORDS, st_dtx, status_y, st_wend - st_dtx, row_h);
		if (dirty & D_TITLE)
			redraw(D_TITLE, px, wy, pw, title_h + 1);
		if (dirty & D_TEXT) {
			short r0 = text_dirty_row < rows ? text_dirty_row : rows;
			short y0 = ty + r0 * ch;
			text_diff = 1;
			redraw(D_TEXT, px, y0, pw, wy + wh - input_h - y0);
			text_diff = 0;
		}
		if (dirty & D_INPUT)
			redraw(D_INPUT, px, wy + wh - input_h, pw, input_h);
	}
	if (dirty & D_TEXT)
		slider_due = 1;
	dirty = 0;
	text_dirty_row = 0x7fff;
}

/* ------------------------------------------------------------------ */
/* the network: src/net/net.h (what ClaudeST's bridge protocol was)    */
/* ------------------------------------------------------------------ */

static void redraw_item_row(short i);
static void icon_window(GRECT *area);
static short text_dialog(const char *title, const char *ok_label, char *buf, short max);
static short ask_pending;		/* the network's sign-in question (ECN_ASK_...) */
static char ask_hint[ECN_NAME];

/* the network's UTF-8 in the Atari's characters (common's charset.c: its
   Hebrew at 0xC2-0xDC, what bidi.c and the fonts take), at most size - 1;
   line breaks kept where keep_lines, else spaces; other control characters
   left out (the text buffer's marks are below 32) */
static void to_atari(const char *utf8, char *out, short size, short keep_lines)
{
	long n = 0, i;
	short k = 0;
	char *a = cs_to_atari(utf8, (long)strlen(utf8), CS_UTF8, &n);
	if (!a) {
		*out = 0;
		return;
	}
	for (i = 0; i < n && k < size - 1; i++) {
		u8 c = (u8)a[i];
		if (c == '\n' && keep_lines)
			out[k++] = '\n';
		else if (c == '\n' || c == '\t')
			out[k++] = ' ';
		else if (c >= 32)
			out[k++] = (char)c;
	}
	out[k] = 0;
	free(a);
}

/* a Unix time as the list shows it (DESIGN 5.1): the time today, the
   day's name this week, else the date; "" for none */
static void when_text(int64_t t, char *out, short size, short time_only)
{
	DT d;
	long day, today;
	if (t <= 0) {
		*out = 0;
		return;
	}
	ct_split((CTIME)(t / 60) + echat_tz_minutes, &d);
	day = ct_days((CTIME)(t / 60) + echat_tz_minutes);
	today = ct_days((CTIME)(echat_host.now() / 60) + echat_tz_minutes);
	if (time_only || day == today)
		snprintf(out, size, "%02d:%02d", d.hour, d.min);
	else if (day < today && day > today - 7)
		snprintf(out, size, "%s", wday_short[d.wday]);
	else
		snprintf(out, size, "%d/%d", d.day, d.mon);
}

static short find_item(const char *id)
{
	short i;
	for (i = 0; i < nitems; i++)
		if (!strcmp(items[i].id, id))
			return i;
	return -1;
}

/* a chat row, new or changed (ECN_EV_CHAT): changed in place, a new one
   at the list's end */
static void take_chat(const ECN_CHAT *c)
{
	short i = find_item(c->id);
	ITEM *it;
	if (i < 0) {
		if (nitems >= MAXITEMS)
			return;
		i = nitems++;
		dirty |= D_LIST;
	}
	it = &items[i];
	strlcpy_(it->id, c->id, sizeof(it->id));
	to_atari(c->title, it->label, sizeof(it->label), 0);
	to_atari(c->preview, it->preview, sizeof(it->preview), 0);
	when_text(c->time, it->when, sizeof(it->when), 0);
	it->unread = c->unread;
	it->pinned = (c->flags & ECN_CHAT_PINNED) != 0;
	it->muted = (c->flags & ECN_CHAT_MUTED) != 0;
	it->heading = 0;
	if (!strcmp(it->id, cur_id) && strcmp(chat_title, it->label)) {
		strlcpy_(chat_title, it->label, sizeof(chat_title));
		dirty |= D_TITLE;
	}
	if (!(dirty & (D_LIST | D_SIDEBAR)))
		redraw_item_row(i);
}

/* a message of the open chat (ECN_EV_MESSAGE): a header over each run of
   one sender's (theirs at the left, yours at the right, as ClaudeST has
   Claude's and yours), then its text; a service line, a photo's place or
   what can't be shown, in grey */
static void add_message(const ECN_MSG *m)
{
	static char t[2048];
	char from[ECN_NAME + 2], hdr[ECN_NAME + 16], when[8];
	char role = m->flags & ECN_MSG_OUT ? 'U' : 'A';
	if (loading_shown) {		/* "Loading..." until the first */
		loading_shown = 0;
		clear_text();
		last_from[0] = 0;
	}
	if (m->flags & ECN_MSG_SERVICE) {
		char g = MK_GREY;
		to_atari(m->text ? m->text : "", t, sizeof(t), 0);
		if (tlen > 0 && tb[tlen - 1] != '\n')
			append("\n", 1);
		append("\n", 1);
		append(&g, 1);
		append(t, strlen(t));
		append("\n", 1);
		last_from[0] = 0;
		return;
	}
	from[0] = role;
	if (role == 'U')
		strcpy(from + 1, "You");
	else
		to_atari(m->sender[0] ? m->sender : chat_title, from + 1, sizeof(from) - 1, 0);
	if (strcmp(from, last_from)) {
		when_text(m->time, when, sizeof(when), 1);
		snprintf(hdr, sizeof(hdr), "%s  %s", from + 1, when);
		begin_message(role, hdr);
		strcpy(last_from, from);
	} else if (tlen > 0 && tb[tlen - 1] != '\n')
		append("\n", 1);
	if (m->kind != ECN_KIND_TEXT) {
		char g = MK_GREY;
		const char *w = m->kind == ECN_KIND_PHOTO ? "[Photo]" : m->what ? m->what : "";
		to_atari(w, t, sizeof(t), 0);
		append(&g, 1);
		append(t, strlen(t));
		append("\n", 1);
	}
	if (m->text && m->text[0]) {
		to_atari(m->text, t, sizeof(t), 1);
		append(t, strlen(t));
		append("\n", 1);
	}
}

/* what the network said happened */
static void net_event(const ECN_EVENT *ev)
{
	char t[sizeof(ev->text)];
	switch (ev->type) {
	case ECN_EV_STATUS:		/* the connection's words, the dot green when online */
		to_atari(ev->text, t, sizeof(t), 0);
		online = !strncmp(t, "Online", 6);
		set_status(t);
		dirty |= D_LIST;	/* "Not connected" or "No chats yet" */
		if (win_icon)
			icon_window(0);
		break;
	case ECN_EV_ERROR:		/* the family's alert */
		to_atari(ev->text, t, sizeof(t), 0);
		flush_dirty();
		nf_debug("ECHAT alert ");
		nf_debug(t);
		nf_debug("\n");
		alert(1, "[1][%s][ OK ]", t);	/* wrapped, Hebrew in order */
		break;
	case ECN_EV_SIGNIN:
		if (ev->ask == ECN_ASK_NONE) {	/* signed in: the chats */
			set_status("Signed in");
			if (acct)
				net->list(acct, 0, 50);
		} else {
			/* asked from the main loop, not from inside the network's
			   turn (which a press or a dialog may be in) */
			ask_pending = ev->ask;
			to_atari(ev->hint, ask_hint, sizeof(ask_hint), 0);
		}
		break;
	case ECN_EV_CHAT:
		take_chat(&ev->chat);
		break;
	case ECN_EV_MESSAGE:
		if (cur_id[0] && !strcmp(ev->msg.chat, cur_id))
			add_message(&ev->msg);
		break;
	}
}

/* the network's sign-in question (DESIGN 5.4), for now in ClaudeST's
   text box, a step at a time: its title says what is asked. The family's
   sign-in dialogs (the country, the code's resend, the QR code) come
   later. Cancel leaves EChat signed out until the next start */
static void ask_sign_in(void)
{
	char a[80], *u;
	long n;
	short ask = ask_pending;
	const char *title = ask == ECN_ASK_PHONE ? "Sign in: your phone number, +country first" :
			    ask == ECN_ASK_CODE ? "Sign in: the code Telegram sent" :
			    ask == ECN_ASK_PASSWORD ? "Sign in: your password" :
			    ask == ECN_ASK_NAME ? "Sign up: your name (First Last)" : 0;
	ask_pending = 0;
	if (!title || !acct) {
		set_status("Can't sign in here yet");
		return;
	}
	a[0] = 0;
	flush_dirty();
	if (!text_dialog(title, ask == ECN_ASK_NAME ? "Sign up" : "Next", a, sizeof(a)) || !a[0]) {
		set_status("Not signed in");
		return;
	}
	u = atari_to_utf8(a, strlen(a), &n);
	if (!u || net->sign_in(acct, ask, u) != ECN_OK)
		set_status("Not signed in");
	free(u);
}

/* a turn's work for the network: a slice of its work (20 ms, the
   guidelines' Speed), then what happened (ClaudeST's poll_link) */
static void net_turn(void)
{
	static short in_turn;
	ECN_EVENT ev;
	if (!acct || in_turn)
		return;
	in_turn = 1;
	net->step(acct, 20);
	while (net->poll(acct, &ev))
		net_event(&ev);
	in_turn = 0;
}

static void inf_path(char *out, short size, const char *name);

/* the network started, once, after the window's first draw: TCP/IP,
   TLS.OVL's crypto (asked once and kept: while it is missing every call
   would search the disk again), the key file, the settings, then the
   account (Telegram's) */
static void net_begin(void)
{
	char err[120], path[160];
	net_started = 1;
	net = ecn_find("telegram");
	if (!net)
		return;
	if (!net_init()) {
		set_status("Offline: no TCP/IP stack");
		return;
	}
	set_status("Loading TLS.OVL...");
	flush_dirty();
	inf_path(tls_ovl_path, sizeof(tls_ovl_path), "TLS.OVL");
	tls_ovl_dsp(0, use_dsp);
	err[0] = 0;
	graf_mouse(BUSYBEE, 0);
	crypto_ok = tls_ovl_load(err, sizeof(err)) && echat_crypto_ready();
	graf_mouse(ARROW, 0);
	if (!crypto_ok) {
		set_status("Offline");
		flush_dirty();
		if (err[0] && !strstr(err, "missing"))
			alert(1, "[1][%s][ OK ]", err);
		else
			alert(1, "[1][EChat needs TLS.OVL 1.28 or later|beside ECHAT.PRG: copy it from|EChat's release.][ OK ]");
		return;
	}
	inf_path(path, sizeof(path), "ECHAT.KEY");
	secret_init(path);
	strlcpy_(echat_dir, home_dir, sizeof(echat_dir));
	echat_set("transport", set_transport);
	echat_set("test", set_test ? "1" : "0");
	echat_set("server", set_server);
	acct = net->create(&echat_host);
	if (!acct) {
		set_status("Offline: no memory");
		return;
	}
	net->start(acct);
}

/* ---- settings: ECHAT.INF next to the program (ClaudeST's INF code) ---- */


/* the AERA INF format (the guidelines, 6.1): "; notes", [SECTION] lines
 * and NAME=value, names in capitals but read in any case. Lines it
 * doesn't know are kept and written back as they were. */
#define INF_KEEP 1024
static char inf_keep[INF_KEEP];
static short inf_keep_len;

static void inf_path(char *out, short size, const char *name)
{
	strlcpy_(out, home_dir, size);
	strlcpy_(out + strlen(out), name, size - strlen(out));
}

/* NAME=... in l: 1, with *v at the value */
static short inf_key(const char *l, const char *name, const char **v)
{
	while (*name) {
		char c = *l++;
		if (c >= 'a' && c <= 'z')
			c -= 32;
		if (c != *name++)
			return 0;
	}
	while (*l == ' ' || *l == '\t')
		l++;
	if (*l++ != '=')
		return 0;
	while (*l == ' ' || *l == '\t')
		l++;
	*v = l;
	return 1;
}

static short nf_read;	/* NATFEATS= was in the file: a rig's, kept */
/* WINDOW=x,y,w,h: the place kept, w 0 when none; the place the window
   opened at, to see at the quit whether it moved */
static short place_x, place_y, place_w, place_h;
static short open_x, open_y, open_w, open_h;

static u16 inf_num(const char **v)
{
	u16 n = 0;
	while (**v == ' ' || **v == ',')
		(*v)++;
	while (**v >= '0' && **v <= '9')
		n = n * 10 + (*(*v)++ - '0');
	return n;
}

/* one NAME=value line: 1 if EChat knows the name */
static short inf_setting(const char *l)
{
	const char *v;
	if (inf_key(l, "FONT", &v)) {
		/* FONT=name,points: the name's id is found at the start
		   (font_apply) */
		const char *c = strrchr(v, ',');
		short n = c ? c - v : (short)strlen(v);
		if (n > (short)sizeof(font_name) - 1)
			n = sizeof(font_name) - 1;
		memcpy(font_name, v, n);
		font_name[n] = 0;
		if (!strcmp(font_name, "System font"))
			font_name[0] = 0;
		font_id = font_name[0] ? 0 : 1;		/* found by name at the start */
		font_pt = 0;
		if (c) {
			v = c + 1;
			font_pt = inf_num(&v);
		}
	} else if (inf_key(l, "LOG", &v)) {
		log_on = inf_num(&v) != 0;
	} else if (inf_key(l, "NATFEATS", &v)) {
		/* the emulator's console, for the test rigs only (common's
		   nf.S): written back only when read */
		nf_on = inf_num(&v) != 0;
		nf_read = 1;
	} else if (inf_key(l, "PANES", &v)) {
		sb_user = inf_num(&v);	/* the chat list's width */
	} else if (inf_key(l, "WINDOW", &v)) {
		place_x = inf_num(&v);
		place_y = inf_num(&v);
		place_w = inf_num(&v);
		place_h = inf_num(&v);
	} else if (inf_key(l, "TRANSPORT", &v)) {
		strlcpy_(set_transport, v, sizeof(set_transport));
	} else if (inf_key(l, "TEST", &v)) {
		set_test = inf_num(&v) != 0;
	} else if (inf_key(l, "SERVER", &v)) {
		strlcpy_(set_server, v, sizeof(set_server));
	} else if (inf_key(l, "DSP", &v)) {
		use_dsp = inf_num(&v) != 0;
	} else
		return 0;
	return 1;
}

static void inf_line(const char *l)
{
	short n;
	if (*l == ';' || *l == '[')
		return;			/* notes and sections are written afresh */
	if (inf_setting(l))
		return;
	if (strchr(l, '=')) {		/* someone else's setting: keep it */
		n = strlen(l);
		if (inf_keep_len + n + 2 < INF_KEEP) {
			memcpy(inf_keep + inf_keep_len, l, n);
			inf_keep_len += n;
			inf_keep[inf_keep_len++] = '\r';
			inf_keep[inf_keep_len++] = '\n';
		}
	}
}

static long inf_open(void)
{
	char path[160];
	long fd;
	inf_path(path, sizeof(path), "echat.inf");
	fd = Fopen(path, 0);
	if (fd < 0) {			/* a save cut short after the old file went */
		inf_path(path, sizeof(path), "echat.in$");
		fd = Fopen(path, 0);
	}
	return fd;
}

static void load_config(void)
{
	char buf[2048], *p, *l;
	long fd = inf_open();
	long n;
	if (fd < 0)
		return;
	n = Fread((short)fd, sizeof(buf) - 1, buf);
	Fclose((short)fd);
	if (n <= 0)
		return;
	buf[n] = 0;
	inf_keep_len = 0;
	for (l = p = buf; ; p++) {
		if (*p == '\r' || *p == '\n' || *p == 0) {
			char end = *p;
			*p = 0;
			while (*l == ' ' || *l == '\t')
				l++;
			if (*l)
				inf_line(l);
			if (!end)
				break;
			l = p + 1;
		}
	}
}

static char *put_num(char *p, u16 v)
{
	short d = 10000, started = 0;
	for (; d; d /= 10) {
		if (v / d || started || d == 1) {
			*p++ = '0' + v / d;
			started = 1;
		}
		v %= d;
	}
	return p;
}

static char *inf_put(char *p, const char *note, const char *name, const char *val)
{
	strcpy(p, "; ");
	strcat(p, note);
	strcat(p, "\r\n");
	strcat(p, name);
	strcat(p, "=");
	strcat(p, val);
	strcat(p, "\r\n\r\n");
	return p + strlen(p);
}

static char *inf_put_num(char *p, const char *note, const char *name, u16 v)
{
	char n[8];
	*put_num(n, v) = 0;
	return inf_put(p, note, name, n);
}

/* name (next to the program) in one write: NAME.IN$ first, then renamed,
   so a reset in between never leaves half a file (the guidelines, 2.3) */
static void safe_save(const char *name, const char *tmpname, const char *data, long len)
{
	char path[160], tmp[160];
	long fd;
	inf_path(path, sizeof(path), name);
	inf_path(tmp, sizeof(tmp), tmpname);
	fd = Fcreate(tmp, 0);
	if (fd >= 0) {
		long n = Fwrite((short)fd, len, data);
		Fclose((short)fd);
		if (n == len) {
			Fdelete(path);
			if (Frename(tmp, path) == 0)
				return;
		}
		Fdelete(tmp);
	}
	fd = Fcreate(path, 0);		/* no room for both: as before */
	if (fd >= 0) {
		Fwrite((short)fd, len, data);
		Fclose((short)fd);
	}
}

static char inf_text[2048 + INF_KEEP];

/* the INF's whole text for the settings as they are now */
static short config_text(void)
{
	char v[72], *p = inf_text, *text = inf_text;

	strcpy(p, "; EChat settings, written by ECHAT.PRG. Lines starting with ; are notes.\r\n"
		  "; Most of these are set in Options > Settings; see the guide.\r\n"
		  "; 1 means on, 0 means off.\r\n\r\n[OPTIONS]\r\n\r\n");
	p += strlen(p);
	{
		char *q = v;
		strcpy(q, font_id != 1 && font_name[0] ? font_name : "System font");
		q += strlen(q);
		*q++ = ',';
		*put_num(q, font_pt) = 0;
	}
	p = inf_put(p, "text font: its name (System font, or a GDOS font's), size in points (system font: 0, 8 small, 16 large)",
		    "FONT", v);
	p = inf_put_num(p, "write ECHAT.LOG at the quit: 1 on, 0 off (Options > Write a log)", "LOG", log_on);
	p = inf_put_num(p, "the chat list's width in pixels, 0 = EChat's choice (drag its edge)", "PANES", sb_user);
	if (place_w) {
		char *q = v;
		q = put_num(q, place_x);
		*q++ = ',';
		q = put_num(q, place_y);
		*q++ = ',';
		q = put_num(q, place_w);
		*q++ = ',';
		*put_num(q, place_h) = 0;
		p = inf_put(p, "the window's place and size: x,y,w,h (moved or sized, kept at the quit)", "WINDOW", v);
	}
	p = inf_put_num(p, "the DSP for the key exchange: 1 on, 0 off (Settings > Connection)", "DSP", use_dsp);
	strcpy(p, "[NETWORK]\r\n\r\n");
	p += strlen(p);
	p = inf_put(p, "how EChat reaches Telegram: tcp, or http (port 80 only), empty = tcp", "TRANSPORT",
		    set_transport);
	p = inf_put_num(p, "Telegram's test data centres instead of its own (for testing): 1 on, 0 off", "TEST",
			(u16)set_test);
	p = inf_put(p, "a stand-in server's address instead of Telegram's, for testing; empty = Telegram's", "SERVER",
		    set_server);
	if (nf_read)
		p = inf_put_num(p, "the emulator's console, for the test rigs (1 on)", "NATFEATS", (u16)nf_on);
	if (inf_keep_len) {
		strcpy(p, "; settings this version of EChat doesn't use, kept as they were\r\n");
		p += strlen(p);
		memcpy(p, inf_keep, inf_keep_len);
		p += inf_keep_len;
	}
	*p = 0;
	return p - text;
}

/* the values ECHAT.INF's text is made from, as read at the start or last
   written: a save with the same values writes nothing (the guidelines,
   6.1: the INF is written only when a setting changed) */
typedef struct {
	long nf;
	u16 pt, sys, log, panes, nf_read, dsp, test;
	short px, py, pw, ph;
	char font[sizeof(font_name)], transport[sizeof(set_transport)], server[sizeof(set_server)];
} INF_VALUES;
static INF_VALUES inf_was;
static short inf_was_set;	/* 0: write at the next save */

static void config_values(INF_VALUES *c)
{
	memset(c, 0, sizeof(*c));
	c->sys = font_id == 1 || !font_name[0];
	if (!c->sys)
		strcpy(c->font, font_name);
	c->pt = font_pt;
	c->log = log_on;
	c->panes = sb_user;
	c->nf_read = nf_read;
	c->nf = nf_read ? nf_on : 0;
	c->dsp = use_dsp;
	c->test = set_test;
	strcpy(c->transport, set_transport);
	strcpy(c->server, set_server);
	if (place_w) {
		c->px = place_x;
		c->py = place_y;
		c->pw = place_w;
		c->ph = place_h;
	}
}

/* the settings as read are the file's: a save of the same writes nothing */
static void config_read(void)
{
	config_values(&inf_was);
	inf_was_set = 1;
}

static void save_config(void)
{
	INF_VALUES now;
	short n;
	config_values(&now);
	if (inf_was_set && !memcmp(&now, &inf_was, sizeof(now)))
		return;		/* nothing changed: no open, no write */
	n = config_text();
	safe_save("echat.inf", "echat.in$", inf_text, n);
	inf_was = now;
	inf_was_set = 1;
}

/* ------------------------------------------------------------------ */
/* user actions                                                        */
/* ------------------------------------------------------------------ */

static void set_window_name(void)
{
	static char name[] = " EChat ";
	wind_set_str(win, WF_NAME, name);
}

/* Return in the reply line: the text to the open chat. While the network
   can't send yet (ECN_E_NOTYET) the text stays where it is */
static void submit(void)
{
	char *u;
	long n;
	int r;
	input[inlen] = 0;
	if (!inlen)
		return;
	if (!cur_id[0]) {
		say_notice("Pick a chat first");
		return;
	}
	u = atari_to_utf8(input, inlen, &n);
	r = acct && u ? net->send_text(acct, cur_id, "", u) : ECN_E_STATE;
	free(u);
	if (r != ECN_OK) {
		say_notice(r == ECN_E_NOTYET ? "Sending comes later" : "Not sent");
		return;
	}
	inlen = in_cur = in_start = 0;
	input[0] = 0;
	dirty |= D_INPUT;
}

/* a chat chosen in the list: its messages asked for (open), the pane
   emptied until they come */
static void open_item(short i)
{
	ITEM *it = &items[i];
	int r;
	if (it->heading)
		return;
	strlcpy_(cur_id, it->id, sizeof(cur_id));
	strlcpy_(chat_title, it->label, sizeof(chat_title));
	clear_text();
	last_from[0] = 0;
	r = acct ? net->open(acct, it->id, "", 40) : ECN_E_STATE;
	begin_message('X', 0);
	if (r == ECN_OK) {
		append("Loading...", 10);
		loading_shown = 1;
	} else {
		static const char later[] = "This version of EChat can't show the messages yet.";
		append(later, sizeof(later) - 1);
		loading_shown = 1;	/* gone when messages come all the same */
	}
	dirty |= D_LIST | D_TITLE | D_INPUT;
}

static void update_slider(void);

static void scroll_text(short delta)
{
	short old = top_line, d;
	top_line += delta;
	clamp_top();
	d = top_line - old;
	if (!d)
		return;
	/* what stays on the screen moves; only the rows that come in are
	   drawn (the clip leaves the others alone) */
	if (!pending_scroll && !(dirty & D_TEXT) && blit_scroll(d)) {
		short k = d > 0 ? d : -d;
		text_dirty_row = 0;
		redraw(D_TEXT, px, d > 0 ? ty + (rows - k) * ch : ty, pw, k * ch);
		text_dirty_row = 0x7fff;
		slider_due = 1;
		return;
	}
	text_dirty_row = 0;
	dirty |= D_TEXT;
}

static void list_scrolled(short old);

static void scroll_list(short delta)
{
	short old = list_top;
	list_top += delta;
	if (list_top > nitems - list_rows)
		list_top = nitems - list_rows;
	if (list_top < 0)
		list_top = 0;
	list_scrolled(old);
}

static void about(void);
static void keys_dialog(void);

/* ------------------------------------------------------------------ */
/* popup menus                                                         */
/* ------------------------------------------------------------------ */

static void wait_release(void)
{
	short mx, my, mb, ks, m[8], i;
	AEVENT e;
	for (;;) {
		graf_mkstate(&mx, &my, &mb, &ks);
		if (!(mb & 3))
			break;
		evnt_multi_(MU_TIMER, 0, 0, 0, 10, m, &e);
	}
	/* and a click the AES still holds, such as the one that chose the
	   menu item: a list under the pointer would take it as a choice, and
	   back in the window it lands where it was made, which after a new
	   font can be another sidebar row. 0x101, one click: waiting for two,
	   a zero timer comes first and the click is left to the main loop */
	for (i = 0; i < 4; i++) {
		evnt_multi_(MU_BUTTON | MU_TIMER, 0x101, 3, 0, 0, m, &e);
		if (!(e.which & MU_BUTTON))
			break;
	}
}

/* what a popup covered, repainted at once (unless popup.c put it back) */
static short popup_done(short r)
{
	short saved = text_dirty_row;
	if (popup_put_back)	/* the screen under it is back as it was */
		return r;
	text_dirty_row = 0;
	redraw(D_ALL, popup_area.x, popup_area.y, popup_area.w, popup_area.h);
	text_dirty_row = saved;
	return r;
}

/* list and right-click menus: the AERA programs' shared popup
 * (common/ui/popup.c), above the row it is for when there is no room
 * below. Labels are words: popup_m adds the margin (D15) */
static short menu_popup(short x, short y, short alt_y, const char *const *lab, short n)
{
	text_noclip(vh);	/* popup.c clips by vs_clip, not text.c */
	return popup_done(popup_m_alt(x, y, alt_y, lab, n));
}

/* ------------------------------------------------------------------ */
/* a small GEM-style dialog with one text field                        */
/* ------------------------------------------------------------------ */

static void toggle_hebrew(void);

static short dlg_x, dlg_y, dlg_w, dlg_h, fld_x, fld_y, fld_w, fld_cols;
static short btn_y, btn_h, ok_x, cancel_x, btn_w;

/* The own dialogs' AES objects (the guidelines, 5.6: "Buttons are the
 * AES's"; a tester, 27 Oct 2026): the box, its exit buttons and its
 * choices are a tree the AES draws (objc_draw), in its look, 3D where it
 * has one (dlg_3d); the text and the fields go over it with the VDI. A
 * dialog's place() builds it where the parts are now (own_begin,
 * own_add); its paint draws it first (own_frame). */
enum { OWN_MAX = 12 };
static OBJECT own_t[OWN_MAX];
static short own_ax[OWN_MAX], own_ay[OWN_MAX], own_n;
static short own_c[4];			/* the clip the paint keeps to */
static short own_band_h;		/* the title band's height */
static const char *own_band_name;

/* the dialog's tree, and the name its title band shows (D22, CONTROLS 1:
   a black band, row 0, the full width, white words a cell in, as the
   family's G_BOXTEXT te_color 0x1071 looks). In a window of the AES's
   the window's title says it: the band lies above the window (own_open's
   head), so it is never seen there */
static void own_begin_named(const char *name)
{
	memset(own_t, 0, sizeof(own_t));
	own_t[0].ob_next = own_t[0].ob_head = own_t[0].ob_tail = -1;
	own_t[0].ob_type = G_BOX;
	own_n = 1;
	own_band_name = name;
}

/* a button at x, y on the screen: an exit button, or a choice (RBUTTON) */
static short own_add(short x, short y, short w, short h, short flags, const char *label)
{
	short i = own_n++;
	OBJECT *o = &own_t[i];
	o->ob_next = 0;
	o->ob_head = o->ob_tail = -1;
	o->ob_type = G_BUTTON;
	o->ob_flags = SELECTABLE | flags;
	o->ob_spec = (long)label;
	o->ob_width = w;
	o->ob_height = h;
	own_ax[i] = x;
	own_ay[i] = y;
	if (own_t[0].ob_head < 0)
		own_t[0].ob_head = i;
	else
		own_t[i - 1].ob_next = i;
	own_t[0].ob_tail = i;
	return i;
}

/* object i and what is in it, within the paint's clip */
static void own_draw(short i)
{
	objc_draw(own_t, i, 8, own_c[0], own_c[1], own_c[2] - own_c[0] + 1, own_c[3] - own_c[1] + 1);
}

/* x1..x2, y1..y2 as the box has it: the AES's ground, never white
   (the guidelines, 5.6) */
static void own_clear(short x1, short y1, short x2, short y2)
{
	if (x1 < own_c[0])
		x1 = own_c[0];
	if (y1 < own_c[1])
		y1 = own_c[1];
	if (x2 > own_c[2])
		x2 = own_c[2];
	if (y2 > own_c[3])
		y2 = own_c[3];
	if (x1 <= x2 && y1 <= y2)
		objc_draw(own_t, 0, 8, x1, y1, x2 - x1 + 1, y2 - y1 + 1);
}

static void dlg_field(const char *buf, short len, short cur, short *start)
{
	short ty_ = fld_y + 3;

	fill(fld_x + 1, fld_y + 1, fld_x + fld_w - 2, fld_y + ch + 4, 0);
	edit_draw(buf, len, cur, start, fld_x + cw / 2, ty_, fld_cols - 1);
	/* beside the field: the family's badge while the keyboard types
	   Hebrew (common's hebrew_badge_right), the box's ground either way */
	own_clear(fld_x + fld_w + cw / 2 - 2, fld_y + 1, fld_x + fld_w + 3 * cw, fld_y + ch + 4);
	hebrew_badge_right(vh, fld_x + fld_w + cw / 2 - 2, fld_y + 1, 2 * cw + 2 + cw / 2, ch + 4, 1);
}

/* EChat's own dialogs (the text box, Keys: ClaudeST's, copied), drawn with the
 * VDI: over the screen on TOS and EmuTOS, as they always were; in a window
 * of the AES's where it runs several programs at once (MiNT, MagiC: the
 * guidelines, 3.5), with the dialog's name, a mover and a closer (as Esc).
 * A dialog gives its place() (its parts' places from dlg_x, dlg_y: a
 * window can be moved) and its paint(framed): all of it, framed with its
 * shadow over the screen, on white in a window, whose frame is the AES's.
 * In a window its heading, own_head high, would say the window's name
 * again (dlg_band's rule): the window starts below it, so dlg_y is
 * own_head above the window and the heading is never drawn. */
static void (*own_place)(void);
static void (*own_paint)(short framed);
static short own_win;			/* 1: the open one is in a window */
static short own_head;
static short own_clipr[4];

static void own_gem(void)
{
	vswr_mode(vh, 2);
	vsf_perimeter(vh, 0);
	vst_alignment(vh, 0, 5);
}

/* a piece of the dialog's window drawn again (dialog.c asks) */
static void own_piece(short x, short y, short w, short h)
{
	short c[4], d;
	dlg_area(&dlg_x, &dlg_y, &d, &d);
	dlg_y -= own_head;
	own_place();
	own_gem();
	c[0] = x;
	c[1] = y;
	c[2] = x + w - 1;
	c[3] = y + h - 1;
	text_clip(vh, c);
	memcpy(own_c, c, sizeof(own_c));
	own_paint(0);
}

/* the dialog (dlg_w by dlg_h at dlg_x, dlg_y) shown: the mouse is off on
   return over the screen, on in a window */
/* head: how far down the heading reaches (ch / 2 + 2 and its text) */
static void *own_under;		/* the screen under it (dlg_under), on TOS */

static void own_open(const char *name, short head, void (*place)(void), void (*paint)(short framed))
{
	own_band_h = head;
	own_place = place;
	own_paint = paint;
	own_win = 0;
	own_head = 0;
	if (dlg_windowed()) {
		short w = dlg_w, h = dlg_h - head;
		own_head = head;
		dlg_name(name);
		dlg_open_area(own_piece, &dlg_x, &dlg_y, &w, &h);	/* and drawn */
		if (dlg_in_window()) {
			own_win = 1;
			dlg_y -= head;
			place();
			return;
		}
		dlg_close();		/* no window to be had: as on TOS */
		own_head = 0;
	}
	/* on 16 pixels across, so its text is on a byte (the guidelines'
	   Speed: TOS 1.04 draws it 7 times as fast) */
	dlg_x = (dlg_x + 8) & ~15;
	if (dlg_x + dlg_w + 4 > scr_w)
		dlg_x -= 16;
	if (dlg_x < 0)
		dlg_x = 0;
	place();
	wind_update(BEG_UPDATE);
	wind_update(3);		/* BEG_MCTRL */
	form_dial(FMD_START, dlg_x, dlg_y, dlg_w + 3, dlg_h + 3);
	own_under = dlg_under(dlg_x, dlg_y, dlg_w, dlg_h);
	graf_mouse(M_OFF, 0);
	own_gem();
	own_clipr[0] = 0;
	own_clipr[1] = 0;
	own_clipr[2] = scr_w - 1;
	own_clipr[3] = scr_h - 1;
	text_clip(vh, own_clipr);
	memcpy(own_c, own_clipr, sizeof(own_c));
	paint(1);
}

/* a left press at mx, my: on one of the dialog's buttons (EXIT), it is
   shown pressed while the pointer is over it, and acts only when let go
   over it (C7, the guidelines' 5.8: buttons on the release); the button,
   or -1 (let go elsewhere, or the press was on no button) */
static short own_cut(void);

static short own_press(short mx, short my)
{
	short i, in = 1, x, y, b, k, m[8];
	AEVENT e;
	for (i = 1; i < own_n; i++)
		if ((own_t[i].ob_flags & EXIT) && mx >= own_ax[i] && mx < own_ax[i] + own_t[i].ob_width &&
		    my >= own_ay[i] && my < own_ay[i] + own_t[i].ob_height)
			break;
	if (i >= own_n)
		return -1;
	for (;;) {
		short want = in ? SELECTED : 0;
		if ((own_t[i].ob_state & SELECTED) != want) {
			own_t[i].ob_state = (own_t[i].ob_state & ~SELECTED) | want;
			graf_mouse(M_OFF, 0);
			if (own_cut())
				own_draw(i);
			graf_mouse(M_ON, 0);
		}
		graf_mkstate(&x, &y, &b, &k);
		if (!(b & 1))
			break;
		in = x >= own_ax[i] && x < own_ax[i] + own_t[i].ob_width &&
		     y >= own_ay[i] && y < own_ay[i] + own_t[i].ob_height;
		evnt_multi_(MU_TIMER, 0, 0, 0, 20, m, &e);
	}
	if (in) {		/* what it does is drawn next: the button as it was */
		own_t[i].ob_state &= ~SELECTED;
		return i;
	}
	return -1;
}

/* after each event: where a moved window has its parts now */
static void own_moved(void)
{
	short d;
	if (own_win) {
		dlg_area(&dlg_x, &dlg_y, &d, &d);
		dlg_y -= own_head;
		own_place();
	}
}

/* before the dialog's loop draws part of it: 1, clipped to what of it
   may be drawn now; 0 when nothing (in a window behind another program's:
   the AES has it drawn when it shows) */
static short own_cut(void)
{
	short x = dlg_x, y = dlg_y + own_head, w = dlg_w, h = dlg_h - own_head, c[4];
	if (!own_win)
		return 1;		/* the screen, as at the start */
	if (!dlg_cut(&x, &y, &w, &h))
		return 0;
	own_gem();
	c[0] = x;
	c[1] = y;
	c[2] = x + w - 1;
	c[3] = y + h - 1;
	text_clip(vh, c);
	memcpy(own_c, c, sizeof(own_c));
	return 1;
}

/* the dialog put away, the window under it drawn again */
static void own_close(void)
{
	if (own_win) {
		dlg_close();	/* the AES asks for what was under it */
		own_win = 0;
		return;
	}
	text_noclip(vh);
	if (own_under) {
		/* what it covered, put back as it was: nothing under it is drawn
		   again (what changed meanwhile is dirty, and drawn after) */
		dlg_under_back(own_under);
		own_under = 0;
		wind_update(2);
		wind_update(END_UPDATE);
		return;
	}
	wind_update(2);
	wind_update(END_UPDATE);
	{
		short saved = text_dirty_row;
		text_dirty_row = 0;
		redraw(D_ALL, dlg_x, dlg_y, dlg_w + 3, dlg_h + 3);
		text_dirty_row = saved;
	}
	form_dial(FMD_FINISH, dlg_x, dlg_y, dlg_w + 3, dlg_h + 3);
}

/* the box and its buttons, drawn by the AES: over the screen with a
   form's outline, a line round it; in a window, whose frame is the
   AES's, none */
static void own_frame(short framed)
{
	OBJECT *r = own_t;
	short i, k = framed ? 3 : 0;
	r->ob_x = dlg_x + k;
	r->ob_y = dlg_y + k;
	r->ob_width = dlg_w - 2 * k;
	r->ob_height = dlg_h - 2 * k;
	r->ob_state = framed ? OUTLINED : 0;
	r->ob_spec = framed ? 0x00011100L : 0x00001100L;	/* white inside */
	for (i = 1; i < own_n; i++) {
		own_t[i].ob_x = own_ax[i] - r->ob_x;
		own_t[i].ob_y = own_ay[i] - r->ob_y;
	}

	own_t[own_n - 1].ob_flags |= LASTOB;
	dlg_3d(own_t);
	own_draw(0);
	{
		/* the band, the box's top row: its words in black on white,
		   then the row turned over (as a selected list row: on TOS's
		   screen the CPU's, where the AES's white-on-black G_BOXTEXT
		   cost Settings 20 ms on an ST) */
		short box[4], n = strlen(own_band_name);
		box[0] = r->ob_x;
		box[1] = r->ob_y;
		box[2] = r->ob_x + r->ob_width - 1;
		box[3] = r->ob_y + own_band_h - 1;
		if (n > r->ob_width / cw - 2)
			n = r->ob_width / cw - 2;
		fill(box[0], box[1], box[2], box[3], 0);
		text_white((box[0] + cw + 7) & ~7, box[1], own_band_name, n, 0, 1);
		scr_xor(vh, box);
		own_gem();	/* scr_xor leaves the writing mode as replace */
	}
}

/* the text box's state, for its paint */
static const char *td_title, *td_ok;
static char td_edit[128];
static short td_len, td_cur, td_start, td_tl;

static void td_place(void)
{
	fld_x = dlg_x + 2 * cw;
	fld_y = dlg_y + 2 * ch + 2;
	btn_y = dlg_y + dlg_h - btn_h - ch;
	ok_x = dlg_x + dlg_w - 2 * cw - btn_w;
	cancel_x = ok_x - btn_w - 2 * cw;
	own_begin_named(td_title);
	own_add(cancel_x, btn_y, btn_w, btn_h, EXIT, "Cancel");
	own_add(ok_x, btn_y, btn_w, btn_h, EXIT | DEFAULT, td_ok);
}

static void td_paint(short framed)
{
	own_frame(framed);
	/* the field */
	line(fld_x, fld_y, fld_x + fld_w - 1, fld_y, 1);
	line(fld_x + fld_w - 1, fld_y, fld_x + fld_w - 1, fld_y + ch + 5, 1);
	line(fld_x + fld_w - 1, fld_y + ch + 5, fld_x, fld_y + ch + 5, 1);
	line(fld_x, fld_y + ch + 5, fld_x, fld_y, 1);
	dlg_field(td_edit, td_len, td_cur, &td_start);
}

/* Asks for a line of text. buf holds the starting text and receives the
 * result (up to max-1 characters). Returns 1 for OK, 0 for Cancel.
 * Keys: typing, Backspace, Esc empties the field, Clr/Home to its start
 * (Shift+Clr/Home to its end; C14), F10 Hebrew,
 * Return OK, Undo (and the window's closer) Cancel (the guidelines, 3.5).
 * Mouse: the buttons. */
static short text_dialog(const char *title, const char *ok_label, char *buf, short max)
{
	short res = -1, m[8];
	AEVENT e;

	if (max > (short)sizeof(td_edit))
		max = sizeof(td_edit);
	strlcpy_(td_edit, buf, max);
	td_len = strlen(td_edit);
	td_cur = td_len;
	td_start = 0;
	td_title = title;
	td_tl = strlen(title);
	td_ok = ok_label;

	fld_cols = 44;
	if (fld_cols > ww / cw - 10)
		fld_cols = ww / cw - 10;
	fld_w = fld_cols * cw;
	btn_w = 10 * cw;
	btn_h = ch + 6;
	dlg_w = fld_w + 8 * cw;
	dlg_h = 3 * ch + btn_h + ch * 3;
	/* centred (CONTROLS 1: the dialog is always centred) */
	dlg_x = wx + (ww - dlg_w) / 2;
	dlg_y = wy + (wh - dlg_h) / 2;

	own_open(title, ch, td_place, td_paint);
	if (!own_win)
		graf_mouse(M_ON, 0);
	wait_release();

	while (res < 0) {
		dlg_evnt(MU_KEYBD | MU_BUTTON, 0x101, 3, 0, 0, m, &e);
		own_moved();
		if (e.which & MU_KEYBD) {
			u8 sc = e.kreturn >> 8, as = e.kreturn & 0xff;
			short changed = 1;
			if (as == 0x0d)
				res = 1;
			else if (dlg_cancel_key(e.kreturn, 1))	/* Undo, the closer */
				res = 0;
			else if (as == 0x1b)		/* Esc: empty it */
				td_len = td_cur = td_start = 0;
			else if (sc == 0x47) {		/* Clr/Home: its start, with Shift its end */
				td_cur = key_shift(e.kstate, e.kreturn) ? td_len : 0;
				changed = 1;
			}
			else if (sc == 0x44)
				toggle_hebrew();
			else if (clip_key(e.kreturn))
				changed = field_clip(clip_key(e.kreturn), td_edit, &td_len, &td_cur, max - 1);
			else
				changed = edit_key(td_edit, &td_len, &td_cur, max - 1, e.kstate, e.kreturn);
			if (changed && res < 0) {
				graf_mouse(M_OFF, 0);
				if (own_cut())
					dlg_field(td_edit, td_len, td_cur, &td_start);
				graf_mouse(M_ON, 0);
			}
		}
		if (e.which & MU_BUTTON) {
			short b = own_press(e.mx, e.my);
			if (b >= 0)
				res = own_ax[b] == ok_x;
			wait_release();
		}
	}
	own_close();
	dirty |= D_INPUT;	/* the HE badge may have changed */
	td_edit[td_len] = 0;
	if (res == 1)
		strlcpy_(buf, td_edit, max);
	return res;
}

/* Help > Keys..., and the Help key's button when no help viewer runs:
 * EChat's keys, as in ClaudeST, ECal and EContact. Any key or click
 * closes it. */
static const char *const keys_k[][2] = {
	{ "Return", "send what you typed" },
	{ "Tab, Return", "pick and open a chat" },
	{ "Insert", "the chat's menu (or right-click)" },
	{ "Shift+^S", "hide or show the chat list" },
	{ "F10", "Hebrew keyboard on or off" },
	{ "\x01 \x02", "scroll the chat; Shift: a page" },
	{ "Clr/Home", "the top; Shift: the end" },
	{ "Shift+Del", "clear the reply line" },
	{ "^C ^X ^V", "copy, cut, paste" },
	{ "^,", "settings" },
	{ "Help", "the user guide" },
	{ "^U  ^Q", "close the window: quit" },
};
enum { KEYS_N = sizeof(keys_k) / sizeof(keys_k[0]), KEYCOL = 13 };
static short keys_lh;

static void keys_place(void)
{
	btn_y = dlg_y + dlg_h - btn_h - ch / 2 - 2;
	ok_x = dlg_x + (dlg_w - btn_w) / 2;
	own_begin_named("EChat's keys");
	own_add(ok_x, btn_y, btn_w, btn_h, EXIT | DEFAULT, "OK");
}

static void keys_paint(short framed)
{
	short lh = keys_lh, i, y, x0 = dlg_x + 2 * cw;
	short cols = dlg_w / cw - 4 - KEYCOL;		/* room for the words */
	own_frame(framed);
	y = dlg_y + ch + 3 + lh / 2;	/* below the band */
	for (i = 0; i < KEYS_N && y + lh <= btn_y; i++, y += lh) {
		short n = strlen(keys_k[i][1]);
		text(x0, y, keys_k[i][0], strlen(keys_k[i][0]), 1, 1);
		text(x0 + KEYCOL * cw, y, keys_k[i][1], n < cols ? n : cols, 0, 1);
	}
}

static void keys_dialog(void)
{
	short m[8], done = 0;
	AEVENT e;

	keys_lh = ch + (ch >= 16 ? 2 : 0);
	btn_w = 10 * cw;
	btn_h = ch + 6;
	dlg_w = (KEYCOL + 36) * cw;
	if (dlg_w > ww - 2 * cw)
		dlg_w = ww - 2 * cw;
	dlg_h = ch + keys_lh * (KEYS_N + 2) + btn_h + ch;
	if (dlg_h > wh - 4) {		/* a low window: no space between rows */
		keys_lh = ch;
		dlg_h = ch + keys_lh * (KEYS_N + 2) + btn_h + ch;
	}
	if (dlg_h > wh - 4)
		dlg_h = wh - 4;
	dlg_x = wx + (ww - dlg_w) / 2;
	dlg_y = wy + (wh - dlg_h) / 2;

	own_open("EChat's keys", ch, keys_place, keys_paint);
	if (!own_win)
		graf_mouse(M_ON, 0);
	wait_release();

	while (!done) {
		dlg_evnt(MU_KEYBD | MU_BUTTON, 0x101, 3, 0, 0, m, &e);
		if (e.which & MU_KEYBD)
			done = 1;
		if ((e.which & MU_BUTTON) && own_press(e.mx, e.my) >= 0)
			done = 1;	/* its OK, let go over it */
		if (e.which & MU_BUTTON)
			wait_release();
	}
	own_close();
}

/* ------------------------------------------------------------------ */
/* the text font (Options > Font), as in EMail and ECal                */
/* ------------------------------------------------------------------ */
/*
 * Options > Font... is the family's Font dialog (common/ui/fontsel.c):
 * the system font and the fixed-width GDOS fonts, by family, style and
 * size. EChat (ClaudeST's code) lays text out in character cells, so only those are
 * listed; each font is measured once and the answer kept in
 * ECHAT.FNT.
 *
 * Where the system and bitmap fonts keep their Hebrew letters (the
 * Atari character set, or the ISO-8859-8 or DOS 862 places, as Israeli
 * system fonts and many GDOS fonts have them) is set in Options >
 * Settings. A vector font (Speedo, TrueType, Type 1) is asked through
 * NVDI for its Hebrew letters by Unicode (fontsel_hebrew); when it has
 * none, they are drawn in the system font in the same cells.
 */

static short probed_id = -1;

static void on_resize(void);

/* a vector font: its Hebrew letters by Unicode through NVDI, else the
   system font draws them */
static void probe_hebrew(short id)
{
	static short probed_mode, probed_why;
	short why = HW_NONE;
	if (id == 1) {
		heb_mode = HM_MAP;
		heb_why = HW_NONE;
		return;
	}
	if (id == probed_id) {
		heb_mode = probed_mode;
		heb_why = probed_why;
		return;
	}
	probed_id = id;
	/* a bitmap font draws the Atari codes itself; a vector font (or one
	   whose kind the VDI doesn't say) is asked for its Hebrew letters */
	heb_mode = fontsel_hebrew(id, 0, heb_idx, &why);
	heb_why = heb_mode == HM_SYSTEM ? why : HW_NONE;
	probed_mode = heb_mode;
	probed_why = heb_why;
}

/* common's text_font, only when the font is another: each call checks the
 * system font's form again and turns the CPU's text and fills off until a
 * first line has been drawn by the VDI and compared, and every redraw sets
 * the window's font (an 8 MHz ST: the sidebar's fills went to the VDI,
 * ~70 ms of each whole redraw; 13 Nov 2026: the start made faster) */
static short tf_id = -1, tf_w, tf_h;

static void text_font_as(short id, short w, short h)
{
	if (id == tf_id && w == tf_w && h == tf_h)
		return;
	tf_id = id;
	tf_w = w;
	tf_h = h;
	text_font(vh, id, w, h);
}

/* set the font; cw/ch become its cell size. 0 if it isn't there */
static short set_font(short id, short pt)
{
	short w, h;
	if (id == 1) {
		vst_font(vh, 1);
		vst_height(vh, pt == 8 ? 6 : pt == 16 ? 13 : (sys_ch >= 16 ? 13 : 6), &w, &h);
	} else {
		if (vst_font(vh, id) != id)
			return 0;
		vst_point(vh, pt, &w, &h);
	}
	if (w < 4 || h < 6)
		return 0;
	cw = w;
	ch = h;
	vst_alignment(vh, 0, 5);
	text_font_as(id, w, h);
	cur_font_id = id;
	cur_font_pt = pt;
	probe_hebrew(id);
	return 1;
}

/* back to the text font after drawing in another */
static void font_reselect(void)
{
	short keep_cw = cw, keep_ch = ch;
	set_font(cur_font_id, cur_font_pt);
	cw = keep_cw;
	ch = keep_ch;
}

/* a loaded font's name (vqt_name's, its padding cut): id's, into out
   (33 bytes); or, with out's name given and id 0, the id that has it */
static short font_lookup(short id, char *out)
{
	short i, n = 1 + (gdos_fonts > 0 ? gdos_fonts : 0);
	char nm[34];
	for (i = 1; i <= n; i++) {
		short k, fid = vqt_name(vh, i, nm);
		nm[32] = 0;
		for (k = strlen(nm); k > 0 && nm[k - 1] == ' '; k--)
			nm[k - 1] = 0;
		if (id ? fid == id : !strcmp(nm, out)) {
			if (id)
				strcpy(out, nm);
			return fid;
		}
	}
	return 0;
}

/* the chosen font, or the system font if it's gone */
static void font_apply(void)
{
	if (font_id != 1 && gdos_fonts < 0)
		gdos_fonts = vq_gdos() ? vst_load_fonts(vh, 0) : 0;
	if (font_id == 0)		/* FONT=name,points: its id now */
		font_id = font_name[0] ? font_lookup(0, font_name) : 1;
	else if (font_id != 1 && !font_name[0])	/* FONT=id,points (before 2.5) */
		font_lookup(font_id, font_name);
	if (!font_id || !set_font(font_id, font_pt)) {
		font_id = 1;
		font_pt = 0;
		set_font(1, 0);
	}
}

/* the system font at the AES's size, for the dialog's own text */
static void use_sys(void)
{
	set_font(1, sys_ch >= 16 ? 16 : 8);
	cw = sys_cw;
	ch = sys_ch;
}

/* ---- what the shared popup and About box draw with (common/ui/gemui.h;
 * ui/ui.h gives them these names) ---- */

void ec_ui_fill(GRECT *r, short color)
{
	if (r->w <= 0 || r->h <= 0)
		return;
	vswr_mode(vh, 1);
	vsf_perimeter(vh, 0);
	fill(r->x, r->y, r->x + r->w - 1, r->y + r->h - 1, color);
}

void ec_ui_line_col(short x1, short y1, short x2, short y2, short color)
{
	vswr_mode(vh, 1);
	line(x1, y1, x2, y2, color);
}

void ec_ui_hline(short x1, short x2, short y)
{
	ec_ui_line_col(x1, y, x2, y, 1);
}

void ec_ui_frame(GRECT *r, short color)
{
	short p[10];
	p[0] = p[6] = p[8] = r->x;
	p[1] = p[3] = p[9] = r->y;
	p[2] = p[4] = r->x + r->w - 1;
	p[5] = p[7] = r->y + r->h - 1;
	vswr_mode(vh, 1);
	vsl_color(vh, color);
	v_pline(vh, 5, p);
}

/* bold, white on black, or light for what can't be used; at most cols
   characters; Hebrew as text() draws it */
void ec_ui_text_at(short x, short y, const char *s, long n, short cols, short flags)
{
	if (n > cols)
		n = cols;
	vswr_mode(vh, 2);
	text(x, y, s, (short)n, (flags & 1) ? 1 : (flags & 128) ? 2 : 0, (flags & 2) ? 0 : 1);
	vst_effects(vh, 0);
}

void ec_ui_clip_on(GRECT *r)
{
	short p[4];
	p[0] = r->x;
	p[1] = r->y;
	p[2] = r->x + r->w - 1;
	p[3] = r->y + r->h - 1;
	text_clip(vh, p);
}

void ec_ui_clip_off(void)
{
	text_noclip(vh);
}

/* ST RAM for a bitmap to blit: the screen can't be fed from TT RAM */
void *ec_ui_st_ram(long n)
{
	static unsigned short fallback[256];
	static void *buf;
	if (!buf) {
		void *p = Mxalloc(sizeof(fallback), 0);
		buf = (long)p > 0 ? p : fallback;
	}
	return n <= (long)sizeof(fallback) ? buf : 0;
}

/* the system font for the shared popup and About box, then the text font
   (and its cell) back */
static short sys_depth, sys_saved_id, sys_saved_pt, sys_saved_cw, sys_saved_ch;

void ec_ui_font_sys_push(void)
{
	if (sys_depth++)
		return;
	sys_saved_id = cur_font_id;
	sys_saved_pt = cur_font_pt;
	sys_saved_cw = cw;
	sys_saved_ch = ch;
	use_sys();
}

void ec_ui_font_sys_pop(void)
{
	if (!sys_depth || --sys_depth)
		return;
	set_font(sys_saved_id, sys_saved_pt);
	cw = sys_saved_cw;
	ch = sys_saved_ch;
}

/* Options > Font...: the family's Font dialog (common/ui/fontsel.c, the
   guidelines 5.3). It lists the system font and the fixed-width GDOS
   fonts, measured once and kept in ECHAT.FNT; OK gives take_font the
   font, which the window takes and ECHAT.INF keeps */
static void take_font(fontsel *fs)
{
	font_id = fs->id;
	font_pt = fs->pt;
	strlcpy_(font_name, fs->id != 1 ? fs->font : "", sizeof(font_name));
	font_apply();
	save_config();
	on_resize();		/* lay out again, wrap the text anew */
}

static void font_menu(void)
{
	static fontsel fs;
	static char fnt[160];
	inf_path(fnt, sizeof(fnt), "echat.fnt");
	memset(&fs, 0, sizeof(fs));
	fs.app = "EChat";
	fs.fnt = fnt;
	fs.id = font_id;
	fs.pt = font_pt;
	fs.gdos = gdos_fonts < 0 ? FS_UNLOADED : gdos_fonts;
	fs.apply = take_font;
	flush_dirty();
	fontsel_run(&fs);
	if (fs.gdos >= 0)
		gdos_fonts = fs.gdos;
}

/* The help: EHypView or ST-Guide (as an accessory or a program) shows
 * ECHAT.HYP from EChat's own folder (common/ui/help.c). Without a viewer,
 * an alert says how to get one and offers the keys. */

static void help(void)
{
	if (help_key(home_dir, "echat.hyp", 0, "Keys"))
		keys_dialog();
}

/* the About box: the AERA programs' shared one (common/ui/aboutbox.c),
 * with its status lines in the family's words (the guidelines, 1.3): how
 * EChat is connected, what it holds, then the memory; the fine print says
 * it is unofficial (Telegram's API terms, 2.2) */
static void about(void)
{
	static char conn[64], chats[32], mem[64];
	ABOUT a = { "EChat", APP_VERSION, "Telegram chats and photos, unofficial", { conn, chats, mem },
		    { "Unofficial client using the Telegram API,",
		      "not affiliated with Telegram or Atari.",
		      "Atari is a trademark of Atari Interactive." },
		    icon_bits, icon16_px, icon16_rgb, icon256_px, icon256_rgb };
	about_net_line(conn, sizeof(conn), net_started && acct ? net_stack() : "none", ABOUT_DIRECT,
		       online ? ABOUT_ONLINE : ABOUT_OFFLINE);
	if (nitems) {
		*put_num(chats, (u16)nitems) = 0;
		strcat(chats, nitems == 1 ? " chat" : " chats");
	} else
		a.status[1] = mem, a.status[2] = 0;
	about_mem_line(mem, sizeof(mem));
	about_show(&a);
}

static void open_item(short i);

/* a chat-list row's top */
static short item_row_y(short i)
{
	return list_y + (i - list_top) * lrow_h;
}

static void redraw_item_row(short i)
{
	/* up to the list's bar, not over it: a row's redraw drew the bar
	   (objc_draw) again each time */
	if (i >= list_top && i < list_top + list_rows && i < nitems)
		redraw(D_SIDEBAR, wx, item_row_y(i) - 2, lbar.r.x - wx, lrow_h + 1);
}

/* the list's rows moved n rows on the screen, as blit_scroll moves the
   text's; 0 when they can't be (covered, or more than the rows shown) */
static short list_blit(short n)
{
	short r[4], pxy[8], k = n < 0 ? -n : n, y0 = list_y - 2;

	if (n == 0 || k >= list_rows)
		return 0;
	wind_get(win, WF_FIRSTXYWH, &r[0], &r[1], &r[2], &r[3]);
	if (r[0] != wx || r[1] != wy || r[2] != ww || r[3] != wh ||
	    wx < 0 || wy < 0 || wx + ww > scr_w || wy + wh > scr_h)
		return 0;
	pxy[0] = pxy[4] = wx;
	pxy[2] = pxy[6] = lbar.r.x - 1;
	pxy[1] = y0 + (n > 0 ? k * lrow_h : 0);
	pxy[3] = pxy[1] + (list_rows - k) * lrow_h - 1;
	pxy[5] = y0 + (n > 0 ? 0 : k * lrow_h);
	pxy[7] = pxy[5] + (list_rows - k) * lrow_h - 1;
	wind_update(BEG_UPDATE);
	graf_mouse(M_OFF, 0);
	text_noclip(vh);
	scr_rows(vh, pxy);	/* by the CPU on TOS's own screen, else vro_cpyfm */
	graf_mouse(M_ON, 0);
	wind_update(END_UPDATE);
	return 1;
}

/* list_top moved from old: the rows that stay are moved, the rows that
   come in and the bar's slider drawn (the guidelines' Speed: "To scroll,
   move what stays on the screen"); the whole list where that can't be */
static void list_scrolled(short old)
{
	short n = list_top - old, k = n < 0 ? -n : n, y0 = list_y - 2;
	GRECT m;
	if (n == 0)
		return;
	lbar.top = list_top;
	if ((dirty & (D_LIST | D_SIDEBAR)) || !list_blit(n)) {
		dirty |= D_LIST;
		return;
	}
	/* the keyboard cursor's frame ends on the line below its row's: the
	   rows that come in with that line, and the line at the other end of
	   what moved, whose frame went or came */
	if (n > 0) {
		redraw(D_LIST, wx, y0 + (list_rows - k) * lrow_h, lbar.r.x - wx, k * lrow_h + 1);
		redraw(D_LIST, wx, y0, lbar.r.x - wx, 1);
	} else {
		redraw(D_LIST, wx, y0, lbar.r.x - wx, k * lrow_h + 1);
		redraw(D_LIST, wx, y0 + list_rows * lrow_h, lbar.r.x - wx, 1);
	}
	m = pb_moved(&lbar, old);
	redraw(D_LIST, m.x, m.y, m.w, m.h);
}

static short current_item(void)
{
	short i;
	for (i = 0; i < nitems; i++)
		if (cur_id[0] && !strcmp(items[i].id, cur_id))
			return i;
	return -1;
}

/* highlight (or un-highlight, i = -1) the item a menu acts on, repainting
 * only the rows that change so it shows up instantly */
static void set_menu_target(short i)
{
	short old = menu_target, cur = current_item(), rows3[3], a[3][4], n = 0, k, j;
	flush_dirty();
	menu_target = i;
	/* the rows that change, drawn in one redraw (5.8: a press shown at once) */
	rows3[0] = old;
	rows3[1] = i;
	rows3[2] = cur != old && cur != i ? cur : -1;
	for (k = 0; k < 3; k++) {
		j = rows3[k];
		if (j < list_top || j >= list_top + list_rows || j >= nitems || (k == 1 && j == old))
			continue;
		a[n][0] = wx;
		a[n][1] = item_row_y(j) - 2;
		a[n][2] = lbar.r.x - wx;
		a[n][3] = lrow_h + 1;
		n++;
	}
	if (n)
		redraw_areas(D_SIDEBAR, a, n);
}

/* the right-click menu on a chat (DESIGN 5.2): Open, the double-click's
   action, first; Mark as read, Mute and Pin come with what they do */
static void context_menu(short i, short x, short y)
{
	static const char *chat_menu[1] = { "Open" };
	short r, y0, y1;

	(void)y;
	if (items[i].heading)
		return;
	if (i < list_top)
		list_top = i;
	if (i >= list_top + list_rows)
		list_top = i - list_rows + 1;
	y0 = item_row_y(i);
	y1 = y0 + lrow_h;
	set_menu_target(i);		/* highlight the item before the menu opens */
	r = menu_popup(x, y1, y0, chat_menu, 1);
	set_menu_target(-1);
	if (r == 0)
		open_item(i);
}

static short list_hit(short mx, short my)
{
	short r;
	if (mx < wx || mx >= lbar.r.x || my < list_y || my >= status_y - 2)
		return -1;
	r = (my - list_y) / lrow_h;
	if (r >= list_rows || list_top + r >= nitems || items[list_top + r].heading)
		return -1;		/* headings can't be clicked */
	return list_top + r;
}

/* ------------------------------------------------------------------ */
/* tooltips: the full text of a cut-off list item or title, shown when  */
/* the mouse rests on it                                               */
/* ------------------------------------------------------------------ */

static short tip_on, tip_x, tip_y, tip_w, tip_h;
static short tip_mx = -1, tip_my = -1, tip_done;
static u32 tip_still;			/* tos_ms when the pointer came to rest */

/* the cut-off text under (mx, my), or 0 */
static const char *tip_text(short mx, short my, short *ty)
{
	short maxc = (lbar.r.x - 2 - (wx + cw)) / cw, i;
	if (mx < lbar.r.x) {
		i = list_hit(mx, my);
		if (i >= 0) {
			/* the name, cut for the time beside it (draw_item_words) */
			ITEM *it = &items[i];
			short wn = strlen(it->when);
			*ty = item_row_y(i) + lrow_h - row_h;
			return (short)strlen(it->label) > maxc - (wn ? wn + 1 : 0) - (it->pinned ? 2 : 0)
				? it->label : 0;
		}
		return 0;
	}
	if (my >= wy && my < wy + title_h && mx >= px && mx < title_xr && title_cut) {
		*ty = wy;
		return chat_title;
	}
	return 0;
}

/* the screen under the tip, kept as it showed and put back as it was:
   one copy, where drawing the window under it again took an 8 MHz ST
   some 300 ms, and the AES's redraw after form_dial as much again (a list
   row pressed with a tip up, 5.8's 50 ms) */
static void *tip_mem;
static MFDB tip_under;

static void tip_copy(short back)
{
	short p[8];
	MFDB scr;
	memset(&scr, 0, sizeof(scr));
	p[0] = back ? 0 : tip_x;
	p[1] = back ? 0 : tip_y;
	p[2] = p[0] + tip_w + 2;
	p[3] = p[1] + tip_h + 2;
	p[4] = back ? tip_x : 0;
	p[5] = back ? tip_y : 0;
	p[6] = p[4] + tip_w + 2;
	p[7] = p[5] + tip_h + 2;
	vro_cpyfm(vh, 3, p, back ? &tip_under : &scr, back ? &scr : &tip_under);
}

/* is any of x, y, w, h under the tip? */
static short tip_covers(short x, short y, short w, short h)
{
	return tip_on && x < tip_x + tip_w + 3 && x + w > tip_x && y < tip_y + tip_h + 3 && y + h > tip_y;
}

static void hide_tip(void)
{
	short saved;
	if (!tip_on)
		return;
	tip_on = 0;
	if (tip_mem) {
		wind_update(BEG_UPDATE);
		graf_mouse(M_OFF, 0);
		tip_copy(1);
		graf_mouse(M_ON, 0);
		wind_update(END_UPDATE);
		free(tip_mem);
		tip_mem = 0;
		return;
	}
	saved = text_dirty_row;
	text_dirty_row = 0;
	redraw(D_ALL, tip_x, tip_y, tip_w + 3, tip_h + 3);
	text_dirty_row = saved;
	form_dial(FMD_FINISH, tip_x, tip_y, tip_w + 3, tip_h + 3);
}

static void show_tip(short mx, const char *t, short ty)
{
	short n = strlen(t), maxn = scr_w / cw - 4, clipr[4], top, wtop, d;
	wind_get(0, WF_TOP, &wtop, &d, &d, &d);
	if (wtop != win)
		return;		/* a desk accessory is in front */
	if (n > maxn)
		n = maxn;
	tip_w = (n + 1) * cw;
	tip_h = ch + 4;
	tip_x = mx - cw;
	if (tip_x + tip_w + 3 > scr_w)
		tip_x = scr_w - tip_w - 3;
	if (tip_x < 0)
		tip_x = 0;
	tip_y = ty + row_h;		/* just below the text, or above it */
	if (ty == wy)
		tip_y = wy + title_h + 2;
	if (tip_y + tip_h + 3 > scr_h)
		tip_y = ty - tip_h - 3;
	top = tip_y;
	wind_update(BEG_UPDATE);
	form_dial(FMD_START, tip_x, top, tip_w + 3, tip_h + 3);
	graf_mouse(M_OFF, 0);
	clipr[0] = 0;
	clipr[1] = 0;
	clipr[2] = scr_w - 1;
	clipr[3] = scr_h - 1;
	text_clip(vh, clipr);
	{
		/* what the tip covers, to put back (hide_tip); without the
		   memory, the window drawn again as before */
		short w16 = (tip_w + 3 + 15) & ~15;
		tip_y = top;
		tip_under.fd_w = w16;
		tip_under.fd_h = tip_h + 3;
		tip_under.fd_wdwidth = w16 / 16;
		tip_under.fd_stand = 0;
		tip_under.fd_nplanes = planes;
		tip_under.fd_r1 = tip_under.fd_r2 = tip_under.fd_r3 = 0;
		tip_mem = malloc((long)w16 / 8 * planes * (tip_h + 3));
		tip_under.fd_addr = tip_mem;
		if (tip_mem)
			tip_copy(0);
	}
	vswr_mode(vh, 1);
	fill(tip_x + 2, top + 2, tip_x + tip_w + 1, top + tip_h + 1, 1);	/* shadow */
	fill(tip_x, top, tip_x + tip_w - 1, top + tip_h - 1, 0);
	line(tip_x, top, tip_x + tip_w - 1, top, 1);
	line(tip_x + tip_w - 1, top, tip_x + tip_w - 1, top + tip_h - 1, 1);
	line(tip_x + tip_w - 1, top + tip_h - 1, tip_x, top + tip_h - 1, 1);
	line(tip_x, top + tip_h - 1, tip_x, top, 1);
	text_bidi(tip_x + cw / 2, top + 2, t, n, 0, 1, 0);
	text_noclip(vh);
	graf_mouse(M_ON, 0);
	wind_update(END_UPDATE);
	tip_on = 1;
}

/* called every turn of the main loop: show a tip after the family's
   TIP_DELAY at rest (common tooltip.h, D18: 700 ms, timed by the clock,
   not by turns of the loop). The box is ClaudeST's: what it covers is
   kept and put back, where common's has the window drawn again (300 ms
   on an ST: a row pressed with a tip up, 5.8) */
static void tip_poll(short events)
{
	short mx, my, mb, ks, ty;
	const char *t;
	if (win_icon)
		return;
	graf_mkstate(&mx, &my, &mb, &ks);
	if (mx != tip_mx || my != tip_my || (events & (MU_KEYBD | MU_BUTTON)) || mb) {
		hide_tip();
		tip_mx = mx;
		tip_my = my;
		tip_still = tos_ms();
		tip_done = 0;
		return;
	}
	if (tip_on || tip_done || tos_ms() - tip_still < TIP_DELAY)
		return;
	tip_done = 1;			/* once per resting place */
	t = tip_text(mx, my, &ty);
	if (t) {
		/* BubbleGEM's first, when it runs (D18): a Hebrew title in the
		   order it is seen, as EChat's box draws it (text_bidi) */
		static char vis[BIDI_MAX + 1];
		short n = strlen(t);
		const char *b = t;
		if (bidi_has_rtl(t, n)) {
			if (n > BIDI_MAX)
				n = BIDI_MAX;
			bidi_visual(t, n, bidi_is_rtl(t, n), vis);
			vis[n] = 0;
			b = vis;
		}
		if (!tip_bubble(b, mx, my))
			show_tip(mx, t, ty);
	}
}


static void handle_rclick(short mx, short my)
{
	short i = list_hit(mx, my);
	if (i >= 0)
		context_menu(i, mx, my);
}

/* ------------------------------------------------------------------ */
/* the draggable divider between sidebar and conversation              */
/* ------------------------------------------------------------------ */

static short divider_x(void)
{
	return wx + sb_w;
}

static void set_divider_watch(void)
{
	if (sb_hidden)		/* no divider: a box no pointer reaches */
		evnt_set_m1(0, -8, -8, 1, 1);
	else
		evnt_set_m1(over_divider, divider_x() - 2, wy, 5, wh);
}

/* the divider's two columns turned over (common scr_xor: by the CPU on
   TOS's own screen, else the VDI's XOR fill, the same pixels as the two
   XOR lines before), cut to the window by text_clip */
static void xor_divider(short x)
{
	short p[4];
	p[0] = x;
	p[1] = wy;
	p[2] = x + 1;
	p[3] = wy + wh - 1;
	scr_xor(vh, p);
}

static void on_resize(void);

static void drag_divider(void)
{
	short mx, my, mb, ks, x, last = -1, m[8], clipr[4];
	short minx = wx + 14 * cw, maxx = wx + ww - 34 * cw;
	AEVENT e;

	wind_update(BEG_UPDATE);
	wind_update(3);
	graf_mouse(FLAT_HAND, 0);
	clipr[0] = wx;
	clipr[1] = wy;
	clipr[2] = wx + ww - 1;
	clipr[3] = wy + wh - 1;
	text_clip(vh, clipr);
	vswr_mode(vh, 3);		/* XOR */
	vsl_color(vh, 1);
	do {
		graf_mkstate(&mx, &my, &mb, &ks);
		x = mx < minx ? minx : mx > maxx ? maxx : mx;
		if (x != last) {
			graf_mouse(M_OFF, 0);
			if (last >= 0)
				xor_divider(last);
			xor_divider(x);
			graf_mouse(M_ON, 0);
			last = x;
		}
		evnt_multi_(MU_TIMER, 0, 0, 0, 10, m, &e);
	} while (mb & 1);
	graf_mouse(M_OFF, 0);
	xor_divider(last);
	graf_mouse(M_ON, 0);
	vswr_mode(vh, 2);
	text_noclip(vh);
	wind_update(2);
	wind_update(END_UPDATE);
	if (last - wx != sb_w) {
		sb_user = last - wx;
		on_resize();
		save_config();
	}
	over_divider = 0;
	graf_mouse(ARROW, 0);
	set_divider_watch();
}

/* the list bar's scrolling (pb_click): the rows and the bar drawn now */
static int list_bar_scroll(long n)
{
	short old = list_top;
	scroll_list((short)n);	/* lbar.top too, drawn or not */
	if (list_top == old)
		return 0;
	flush_dirty();
	return 1;
}

static int list_bar_goto(long t)
{
	return list_bar_scroll(t - list_top);
}

static void handle_msg(short *msg);

/* a list's press (the guidelines' 5.8, 1 Nov 2026): the row is
   shown selected on the press, and what it does waits for the release.
   common's press_track waits for it, the network served and messages handled
   meanwhile; 1 if it came up over x1..x2, y1..y2 (moved while held is a
   drag, which EChat's rows don't take: nothing) */
static short press_old = -1;	/* the list row chosen before a press, still drawn so */

/* press_track's turns: the row chosen before the press drawn unchosen in
   the first (5.8, guidelines 1bad614: an 8 MHz ST draws the pressed row in
   the press's own turn, some 48 ms, and the old one in the next), then the
   link served */
static void press_idle(void)
{
	if (press_old >= 0) {
		short o = press_old;
		press_old = -1;
		redraw_item_row(o);
	}
	net_turn();
}

static short released_in(short mx, short my, short x1, short y1, short x2, short y2)
{
	GRECT r;
	short dx, dy, in;
	r.x = x1;
	r.y = y1;
	r.w = x2 - x1 + 1;
	r.h = y2 - y1 + 1;
	in = press_track(&r, mx, my, press_idle, handle_msg, &dx, &dy) == PRESS_IN;
	press_idle();		/* let go at once: the old row before the action */
	return in;
}

static void handle_click(short mx, short my)
{
	short i;
	if (mx < wx || my < wy || mx >= wx + ww || my >= wy + wh)
		return;
	if (pb_part(list_bar(), mx, my) != PB_NONE) {
		pb_click(&lbar, mx, my, list_bar_scroll, list_bar_goto);
		return;
	}
	if (!sb_hidden && mx >= divider_x() - 2 && mx <= divider_x() + 2) {
		drag_divider();
		return;
	}
	if (mx < wx + sb_w) {
		if (my >= list_y && my < status_y - 2) {
			short r = (my - list_y) / lrow_h;
			i = list_top + r;
			if (i < nitems && r < list_rows && !items[i].heading) {
				short y = item_row_y(i);	/* as the press found it */
				short cur = current_item();
				/* selected at once, on the press: this row in this turn,
				   the one chosen before it in the next (press_idle) */
				flush_dirty();
				menu_target = i;
				redraw_item_row(i);
				press_old = cur != i ? cur : -1;
				if (released_in(mx, my, wx, y, lbar.r.x - 1, y + lrow_h - 1))
					open_item(i);	/* on the release over it */
				set_menu_target(-1);
			}
		}
		return;
	}
	if (my >= ty && my < ty + th) {
		/* click in upper/lower half of the text pages it */
		scroll_text(my < ty + th / 2 ? -(rows - 1) : rows - 1);
	}
}

/* the Hebrew keyboard switched (common's set_hebrew_kbd calls it): the
   typing field's badge. It always starts off and isn't kept in the INF:
   F10 only (guideline 5.3, 8 Nov 2026); an old HEBREW= line is
   ignored and goes at the next save. */
static void hebrew_changed(void)
{
	dirty |= D_INPUT;
}

static void toggle_hebrew(void)
{
	set_hebrew_kbd(!hebrew_kbd);
}

/* ST RAM for common's bitmaps (gemui.h: the Hebrew badge), taken once */
void *st_ram(long n)
{
	static void *p;
	if (n > 1024)
		return 0;
	if (!p) {
		p = (void *)Mxalloc(1024, 0);
		if ((long)p == -32 || (long)p <= 0)
			p = (void *)Malloc(1024);
		if ((long)p <= 0)
			p = 0;
	}
	return p;
}

static void move_cursor(short d)
{
	short start, was = lcur, top = list_top;
	if (nitems == 0)
		return;
	lcur = lcur < 0 ? (d > 0 ? list_top : list_top + list_rows - 1) : lcur + d;
	if (lcur >= nitems)
		lcur = nitems - 1;
	if (lcur < 0)
		lcur = 0;
	/* step over date headings; at either end, turn back */
	start = lcur;
	while (lcur >= 0 && lcur < nitems && items[lcur].heading)
		lcur += d > 0 ? 1 : -1;
	if (lcur < 0 || lcur >= nitems) {
		for (lcur = start; lcur >= 0 && lcur < nitems && items[lcur].heading; )
			lcur += d > 0 ? -1 : 1;
		if (lcur < 0 || lcur >= nitems) {
			lcur = -1;		/* nothing but headings */
			return;
		}
	}
	if (lcur < list_top)
		list_top = lcur;
	if (lcur >= list_top + list_rows)
		list_top = lcur - list_rows + 1;
	list_scrolled(top);	/* the list moved, or marked to be drawn */
	if (dirty & D_LIST)
		return;
	/* the rows the cursor left and came to; moved, it came to a row
	   that came in, drawn already */
	redraw_item_row(was);
	if (list_top == top)
		redraw_item_row(lcur);
}

/* Options > Settings... (^,): the family's dialog (common/ui/settings.c;
 * the guidelines, 6.1; ClaudeST's use of it): the list of pages at the
 * left, Cancel and OK at the bottom right. EChat's pages as DESIGN 5.5
 * has them, as far as what they set is there: Connection's "Use the DSP
 * for the key exchange" (TLS.OVL's DSP). General, Notices and Account
 * come with what they set. */
static short sd_dsp;

static void sd_connection(SETTINGS *s, short x, short y, void *user)
{
	(void)y; (void)user;
	set_tick(s, x, set_y(s, 0), "Use the DSP for the key exchange", &sd_dsp);
}

static void settings_uncovered(short x, short y, short w, short h)
{
	redraw(D_ALL, x, y, w, h);
}

static void settings_open(void)
{
	static const SET_PAGE pages[] = {
		{ "Connection", sd_connection }
	};
	SET_DEF d;
	short ok;

	sd_dsp = use_dsp;
	memset(&d, 0, sizeof(d));
	d.title = "Settings";
	d.pages = pages;
	d.npages = 1;
	d.height = 9;
	d.first = 0;
	settings_uncover = settings_uncovered;
	ok = settings_dialog(&d);
#ifdef AES_PROFILE
	{
		char b[24];
		snprintf(b, sizeof(b), "SETCROWDED %d\n", settings_crowded);
		nf_debug(b);
	}
#endif
	if (!ok)
		return;
	use_dsp = sd_dsp;
	tls_ovl_dsp(0, use_dsp);	/* the next key exchange's */
	save_config();
}

static void set_sidebar(short hide);

/* Esc in the window (the guidelines, 3.5): the reply is never emptied by
   it (Shift+Delete does that); it lets go of the chat picked in the
   list */
static void esc_key(void)
{
	if (lcur >= 0) {
		lcur = -1;
		dirty |= D_LIST;
	}
}

static void handle_key(short kstate, short kr)
{
	u8 ascii = kr & 0xff;
	u8 scan = (kr >> 8) & 0xff;
	short shift = key_shift(kstate, kr);	/* also typed while busy (gem.h) */

	if (crash_test(scan))		/* test builds only: F1-F4 crash on purpose */
		return;
	switch (scan) {
	case 0x48: scroll_text(shift ? -(rows - 1) : -1); return;	/* up */
	case 0x50: scroll_text(shift ? rows - 1 : 1); return;		/* down */
	case 0x47: scroll_text(shift ? 32000 : -32000); return;		/* Clr/Home */
	case 0x62: help(); return;					/* Help */
	case 0x61: return;	/* Undo: undoes nothing yet (3.2: as ^Z, not Esc) */
	case 0x52:						/* Insert: the chat's menu */
		if (sb_hidden)
			return;
		{
			/* under the selected row, at its left; with nothing
			   selected in view, the list's first chat */
			short i = lcur;
			if (i < 0 && cur_id[0])	/* the chat open, if listed */
				i = find_item(cur_id);
			if (i < list_top || i >= nitems || i >= list_top + list_rows)
				for (i = list_top; i < nitems && i < list_top + list_rows && items[i].heading; i++)
					;
			if (i >= list_top && i < nitems && i < list_top + list_rows)
				context_menu(i, wx + 4, 0);	/* opens under the row */
		}
		return;
	case 0x0f: move_cursor(shift ? -1 : 1); return;			/* Tab */
	case 0x44: toggle_hebrew(); return;				/* F10 */
	}
	if (key_ctrl(kstate, kr) && scan == 0x33) {	/* ^, (0x0c, kstate 0 if typed while busy) */
		settings_open();
		return;
	}
	if (scan == 0x53 && shift) {		/* Shift+Delete clears the reply line */
		inlen = in_cur = in_start = 0;
		dirty |= D_INPUT;
		return;
	}
	if (clip_key(kr)) {
		reply_clip(clip_key(kr));
		return;
	}
	switch (ascii) {
	case 0x13: set_sidebar(!sb_hidden); return;	/* Shift+^S (^S alone: the Shift lost while busy) */
	case 0x11: quit = 1; return;		/* ^Q */
	case 0x15: quit = 1; return;		/* ^U: closes the one window (3.2) */
	case 0x17: return;			/* ^W: the next window; there is one */
	case 0x0d:				/* Return / Enter */
		if (inlen == 0 && lcur >= 0 && lcur < nitems) {
			short i = lcur;
			lcur = -1;
			dirty |= D_LIST;
			open_item(i);
		} else {
			submit();
		}
		return;
	case 0x1b:				/* Esc */
		esc_key();
		return;
	}
	/* editing keys and typing (key_char handles the Hebrew layout) */
	if (edit_key(input, &inlen, &in_cur, INMAX, kstate, kr))
		dirty |= D_INPUT;
}

/* ------------------------------------------------------------------ */
/* window management                                                   */
/* ------------------------------------------------------------------ */

#define WKIND (NAME | CLOSER | FULLER | MOVER | SIZER | UPARROW | DNARROW | VSLIDE)

/* the chat list hidden or shown (Shift+^S): the
   chat takes the window's width, the text wrapped anew, as a resize does;
   the menu item says what it will do next */
static void set_sidebar(short hide)
{
	short o = mbar_object(&mb, C_SIDEBAR);
	if (hide == sb_hidden)
		return;
	sb_hidden = hide;
	if (o >= 0) {
		char *t = strstr((char *)mb.tree[o].ob_spec, hide ? "Hide" : "Show");
		if (t)
			memcpy(t, hide ? "Show" : "Hide", 4);
	}
	if (tip_on)
		hide_tip();
	over_divider = 0;
	graf_mouse(ARROW, 0);
	on_resize();
}

static void on_resize(void)
{
	short at_end;
	if (win_icon)		/* laid out when it comes back */
		return;
	wind_get(win, WF_WORKXYWH, &wx, &wy, &ww, &wh);
	at_end = at_bottom();
	layout();
	rewrap_all();
	if (at_end)
		top_line = nlines - rows;
	clamp_top();
	last_slider_pos = last_slider_size = -1;
	update_slider();
	set_divider_watch();
	dirty |= D_ALL | D_WHOLE;
}

/* the window's work area on a multiple of 8 across (the guidelines'
   Speed: text on the 8-pixel grid; common's wind_x8), narrower by what it
   moved where it would reach past the desk's right edge */
static void x8_box(short *x, short y, short *w, short h)
{
	short x8 = wind_x8(icon_kind(WKIND), *x, y, *w, h);
	if (x8 + *w > desk_x + desk_w)
		*w = desk_x + desk_w - x8;
	*x = x8;
}

static void set_curr(short x, short y, short w, short h)
{
	short minw = 48 * cw, minh = 14 * ch;
	if (w < minw)
		w = minw;
	if (h < minh)
		h = minh;
	x8_box(&x, y, &w, h);
	wind_set(win, WF_CURRXYWH, x, y, w, h);
	on_resize();
}

/* ---- the clipboard (common/ui/clip.c) ---- */

static void say_notice(const char *s)
{
	strlcpy_(notice, s, sizeof(notice));
	notice_until = ticks + 125;
	dirty |= D_TITLE;
}

/* text into a field at the cursor: a reply is one line, so line breaks
   and tabs become spaces and control characters stay out; 0 when not
   all of it fitted */
static int field_paste(char *buf, short *len, short *cur, short max, const char *t)
{
	for (; *t; t++) {
		u8 c = (u8)*t;
		if (c == '\n' || c == '\t')
			c = ' ';
		if (c < 32 || (c == ' ' && *cur > 0 && buf[*cur - 1] == ' '))
			continue;
		if (*len >= max)
			return 0;
		memmove(buf + *cur + 1, buf + *cur, *len - *cur);
		buf[(*cur)++] = (char)c;
		(*len)++;
	}
	return 1;
}

/* ^C ^X ^V on a field with nothing selected: all of it */
static short field_clip(int what, char *buf, short *len, short *cur, short max)
{
	char t[INMAX + 1];
	if (what == CLIP_PASTE) {
		clip_get(t, sizeof(t));
		if (!field_paste(buf, len, cur, max, t))
			say_notice("Only the start fits");
		return 1;
	}
	if (!*len || !clip_put(buf, *len) || what != CLIP_CUT)
		return 0;
	*len = *cur = 0;
	return 1;
}


/* ^C ^X ^V in the reply line */
static void reply_clip(int what)
{
	if (field_clip(what, input, &inlen, &in_cur, INMAX)) {
		in_start = 0;
		dirty |= D_INPUT;
		if (what == CLIP_COPY)
			say_notice("Copied to the clipboard.");
	}
}

/* VA_START (common/ui/av.c), from the desktop or another program: the
   window comes to the front (files are sent with Send photo, later) */
static void av_start(const char *s)
{
	(void)s;
	wind_set(win, WF_TOP, 0, 0, 0, 0);
}

/* the iconified window (common/ui/iconify.c): the icon, and under it
   whether the network is there. From a redraw message, area; from EChat
   itself (0), only when that changed */
static void icon_window(GRECT *area)
{
	static const char *shown = "-";
	const char *s = online ? "" : "offline";
	if (!area && s == shown)
		return;
	shown = s;
	icon_redraw(win, area, icon_bits, icon16_px, s);
}

static void handle_msg(short *msg)
{
	switch (msg[0]) {
	case MN_SELECTED:
		switch (mbar_command(&mb, msg[4])) {
		case C_ABOUT: about(); break;
		case C_SIDEBAR: set_sidebar(!sb_hidden); break;
		case C_FONT: font_menu(); break;
		case C_HELP: help(); break;
		case C_KEYS: keys_dialog(); break;
		case C_SET: settings_open(); break;
		case C_LOG: log_on = !log_on; log_menu(); save_config(); break;
		case C_COPY: reply_clip(CLIP_COPY); break;
		case C_PASTE: reply_clip(CLIP_PASTE); break;
		case C_QUIT: quit = 1; break;
		}
		menu_tnormal(mb.tree, msg[3], 1);
		break;
	case WM_REDRAW:
		if (msg[3] == win && win_icon) {
			GRECT a;
			a.x = msg[4];
			a.y = msg[5];
			a.w = msg[6];
			a.h = msg[7];
			icon_window(&a);
		} else if (msg[3] == win && (dirty & D_WHOLE)) {
			/* the whole window is to be drawn this turn (flush_dirty,
			   below): the area with it, once. The start drew its window
			   twice, for the AES's redraw and for D_ALL (an 8 MHz ST:
			   ~260 ms; 13 Nov 2026: the start made faster) */
		} else if (msg[3] == win) {
			short saved = text_dirty_row;
			text_dirty_row = 0;
			redraw(D_ALL, msg[4], msg[5], msg[6], msg[7]);
			text_dirty_row = saved;
			if (pending_scroll) {
				/* the screen no longer matches the pre-scroll state */
				pending_scroll = 0;
				text_dirty_row = 0;
				dirty |= D_TEXT;
			}
		}
		break;
	case WM_ICONIFY:
	case WM_ALLICONIFY:
		if (win_icon)
			break;
		hide_tip();
		over_divider = 0;
		graf_mouse(ARROW, 0);
		win_icon = 1;
		wind_get(win, WF_CURRXYWH, &norm_x, &norm_y, &norm_w, &norm_h);
		wind_set(win, WF_ICONIFY, msg[4], msg[5], msg[6], msg[7]);
		break;
	case WM_UNICONIFY:
		if (!win_icon)
			break;
		wind_set(win, WF_UNICONIFY, msg[4], msg[5], msg[6], msg[7]);
		win_icon = 0;
		on_resize();
		break;
	case WM_TOPPED:
		wind_set(win, WF_TOP, 0, 0, 0, 0);
		break;
	case WM_BOTTOMED:
		wind_set(win, WF_BOTTOM, 0, 0, 0, 0);
		break;
	case WM_CLOSED:
	case AP_TERM:
		quit = 1;
		break;
	case WM_FULLED: {
		short cx, cy, cw_, ch_, fx, fy, fw, fh;
		if (win_icon)
			break;
		wind_get(win, WF_CURRXYWH, &cx, &cy, &cw_, &ch_);
		wind_get(win, WF_FULLXYWH, &fx, &fy, &fw, &fh);
		x8_box(&fx, fy, &fw, fh);	/* full, as set_curr makes it */
		if (cx == fx && cy == fy && cw_ == fw && ch_ == fh)
			wind_get(win, WF_PREVXYWH, &fx, &fy, &fw, &fh);
		set_curr(fx, fy, fw, fh);
		break;
	}
	case WM_SIZED:
	case WM_MOVED:
		if (win_icon)	/* the icon goes where it is put, as it is */
			wind_set(win, WF_CURRXYWH, msg[4], msg[5], msg[6], msg[7]);
		else
			set_curr(msg[4], msg[5], msg[6], msg[7]);
		break;
	case WM_ARROWED: {
		/* the pane under the pointer (a wheel, on AESes that send it
		   so), else the text, whose the window's sliders are (D37) */
		ARROW_PANE panes[1];
		short n = 0, page;
#ifdef AES_PROFILE
		{
			/* each WM_ARROWED handed to the program, and the button then:
			   a hold the machine saw as a click gives one with the button
			   up, one dropped by common's gem_emu.c one with it down (the
			   arrowed check, 5 Dec 2026) */
			char b[40];
			short ax, ay, ab, ak;
			graf_mkstate(&ax, &ay, &ab, &ak);
			snprintf(b, sizeof(b), "ARROWED %d %d %ld\n", msg[4], ab & 1, tos_ms());
			nf_debug(b);
		}
#endif
		if (!sb_hidden && nitems > list_rows) {
			panes[0].r.x = wx;
			panes[0].r.y = list_y;
			panes[0].r.w = sb_w;
			panes[0].r.h = status_y - 2 - list_y;
			panes[0].id = 1;
			n = 1;
		}
		if (arrow_target(panes, n, 0)) {
			page = list_rows > 1 ? list_rows - 1 : 1;
			switch (msg[4]) {
			case 0: scroll_list(-page); break;
			case 1: scroll_list(page); break;
			case 2: scroll_list(-1); break;
			case 3: scroll_list(1); break;
			}
			break;
		}
		switch (msg[4]) {
		case 0: scroll_text(-(rows - 1)); break;
		case 1: scroll_text(rows - 1); break;
		case 2: scroll_text(-1); break;
		case 3: scroll_text(1); break;
		}
		break;
	}
	case WM_VSLID:
		if (nlines > rows) {
			short want = (short)((long)msg[4] * (nlines - rows) / 1000);
			scroll_text(want - top_line);
		}
		break;
	default: {
		const char *va;
		DROP d;
		/* dropped: text goes into the reply line */
		switch (dd_message(msg, DD_WANT_TEXT, &d)) {
		case DD_TEXT:
			wind_set(win, WF_TOP, 0, 0, 0, 0);
			if (!field_paste(input, &inlen, &in_cur, INMAX, d.data))
				say_notice("Only the start fits");
			dirty |= D_INPUT;
			break;
		case DD_NONE:
			if (av_message(msg, &va) == AV_START)
				av_start(va);
		}
		dd_done(&d);
		break;
	}
	}
}

/* ------------------------------------------------------------------ */
/* main                                                                */
/* ------------------------------------------------------------------ */

static long phystop_get(void)
{
	volatile long *p;	/* phystop ($42E), the top of ST RAM; through a */
	__asm__("" : "=a"(p) : "0"(0x42EL));	/* register: GCC won't take a constant address */
	return *p;
}

/* the text buffer: 96 KB, else 48, else 24. On a 1 MB machine 24 KB
   from the start (ClaudeST's, decided 26 Nov 2026): the 1 MB ST beside an
   accessory had too little left for GEM; a full buffer drops its oldest
   half (trim_buffer) */
static short alloc_buffers(void)
{
	long sizes[3] = { 98304L, 49152L, 24576L };
	short i = Supexec(phystop_get) <= 0x100000L ? 2 : 0;
	for (; i < 3; i++) {
		tcap = sizes[i];
		maxlines = (short)(tcap / 16);
		tb = Malloc(tcap + (long)maxlines * sizeof(LINE));
		if ((long)tb > 0) {
			lines = (LINE *)(tb + tcap);
			return 1;
		}
	}
	return 0;
}

/* EChat crashed and CRASH.LOG is written (common/atari/crash.c): say
   so and leave GEM tidy */
static void crash_quit(const char *what)
{
	char a[200];
	graf_mouse(ARROW, 0);
	snprintf(a, sizeof(a), "[3][EChat has crashed|(%s).|What happened is in|CRASH.LOG, next to ECHAT.PRG.][ Quit ]", what);
	form_alert(1, a);
	if (win > 0) {
		wind_close(win);
		wind_delete(win);
	}
	if (mb.tree)
		menu_bar(mb.tree, 0);
	v_clsvwk(vh);
	appl_exit();
}

/* while a dialog is in a window (MiNT, MagiC: the guidelines, 3.5), the
   AES's requests to draw EChat's own window, handled as ever */
static void dialog_redraw(const short *msg)
{
	short m[8], i;
	for (i = 0; i < 8; i++)
		m[i] = msg[i];
	handle_msg(m);
}

/* Which machine (common's cpucheck.c, cpucheck_cf.S; the guidelines, 7.4:
   two packages, the same file names, each build names the other package).
   The standard ECHAT.PRG runs on any 68000 or better; on a FireBee
   (_CF_) it sends the user to the FireBee package. The FireBee's
   ECHAT.PRG (ColdFire code) runs only where _CF_ is, and sends any other
   machine to the standard package. An alert's lines are 30 characters at most (TOS cuts
   them there). Then app_main, what main() was */
const long cpu_need = 0;
#ifdef __mcoldfire__
const char cpu_alert[] = "[3][ECHAT.PRG is for the|FireBee. On an ST, a TT or a|Falcon, install EChat's|standard package.][ Quit ]";
#else
const char cpu_alert[] = "[3][EChat cannot run on|this machine.][ Quit ]";	/* never: cpu_need is 0 */
const char cpu_cf_alert[] = "[3][ECHAT.PRG is for the ST,|TT and Falcon. On the FireBee,|install EChat's FireBee|package.][ Quit ]";
#endif

int app_main(void)
{
	static char about_ready;
	static long last_user;
	short work_out[57], dx, dy, dw, dh, wbox, hbox;
	short msg[8];
	AEVENT ev;

	/* the heap holds what EChat uses (its menu, a few KB), not a
	   quarter of what is free: the rest is GEM's, NVDI's and the
	   accessories' (a 4 MB Falcon under NVDI, a 1 MB ST). What a dialog's
	   screen or a copy took goes back once it is let go (heap_trim, below) */
	heap_grain = 16384;
	hebrew_kbd_hook = hebrew_changed;	/* F10 only (guideline 5.3): the badge */
	apid = appl_init();
	if (apid < 0)
		return 1;
	key_state_init();	/* Shift typed during the long start keeps its state (gem.h) */
	tip_init(0);		/* BubbleGEM's text buffer (tip_bubble); the box is ClaudeST's */
	phys = graf_handle(&cw, &ch, &wbox, &hbox);
	dlg_title = "EChat";		/* dialogs in a window (3.5) */
	dlg_redraw_hook = dialog_redraw;
	sys_cw = ec_gl_wchar = cw;
	sys_ch = ec_gl_hchar = ch;
	/* our folder, for ECHAT.INF, the font list and the help: the
	   program's own, not the current one, which TOS leaves at the
	   desktop's when another program starts us (guidelines 6.1) */
	strlcpy_(home_dir, app_dir(), sizeof(home_dir));
	pf_size_open = pf_handle_size;	/* futil.c's pf_load: open, then ask */
	load_config();
	config_read();		/* the settings as the file has them */
	crash_install(home_dir, "EChat", APP_VERSION);
	crash_cleanup = crash_quit;
	help_init();			/* memory the help viewer may read */
	av_init("ECHAT");		/* the desktop's AV server, if there is one */
	vh = v_opnvwk_(phys, work_out);
	if (!vh) {		/* NVDI out of memory: once more, after a moment */
		evnt_timer_(500);
		vh = v_opnvwk_(phys, work_out);
	}
	if (!vh) {		/* never draw with handle 0 (rule 2.1) */
		alert(1, "[3][EChat can't open its screen: the VDI has no memory for it. "
		      "%ld KB were free; the accessories hold the rest.][ Quit ]",
		      (long)Malloc(-1L) / 1024);
		appl_exit();
		return 1;
	}
	scr_w = work_out[0] + 1;
	scr_h = work_out[1] + 1;
	ncolors = work_out[13];
	pens_init();
	if (!screen_check("EChat", scr_w)) {	/* not in ST low */
		v_clsvwk(vh);
		appl_exit();
		return 1;
	}

	if (!alloc_buffers()) {
		alert(1, "[3][EChat: not enough memory.][ Quit ]");
		v_clsvwk(vh);
		appl_exit();
		return 1;
	}

	if (mbar_build(&mb, bar, sys_cw, sys_ch, scr_w, scr_h)) {
		alert(1, "[3][EChat: not enough memory.][ Quit ]");
		v_clsvwk(vh);
		appl_exit();
		return 1;
	}
	log_menu();
	menu_bar(mb.tree, 1);
	graf_mouse(ARROW, 0);

	wind_get(0, WF_WORKXYWH, &dx, &dy, &dw, &dh);
	desk_x = dx;
	desk_y = dy;
	desk_w = dw;
	desk_h = dh;
	vq_extnd(vh, 1, work_out);
	pb_vdi(vh);		/* the list's bar: its slider's move by the VDI (common's fast way) */
	planes = work_out[4];
	theme_init(ncolors >= 16, 0, 0);	/* the family's selection colour (D42): after planes */
	win = wind_create(icon_kind(WKIND), dx, dy, dw, dh);
	/* the place kept in WINDOW=, if it is on this screen and not under
	   the smallest size; else the whole desk (D39, D43) */
	if (place_w >= 48 * cw && place_h >= 14 * ch && place_x >= dx && place_y >= dy &&
	    (long)place_x + place_w <= (long)dx + dw && (long)place_y + place_h <= (long)dy + dh) {
		dx = place_x;
		dy = place_y;
		dw = place_w;
		dh = place_h;
	}
	x8_box(&dx, dy, &dw, dh);
	open_x = dx;
	open_y = dy;
	open_w = dw;
	open_h = dh;
	if (win < 0) {
		alert(1, "[3][EChat: no window available.][ Quit ]");
		menu_bar(mb.tree, 0);
		v_clsvwk(vh);
		appl_exit();
		return 1;
	}
	set_window_name();
	/* the slider as the empty pane has it, set while the window is shut:
	   the AES draws it with the frame, not again a turn later (an 8 MHz
	   ST; 13 Nov 2026: the start made faster) */
	wind_set(win, WF_VSLSIZE, 1000, 0, 0, 0);
	wind_set(win, WF_VSLIDE, 0, 0, 0, 0);
	last_slider_size = 1000;
	last_slider_pos = 0;
	wind_open(win, dx, dy, dw, dh);
	wind_get(win, WF_WORKXYWH, &wx, &wy, &ww, &wh);
	font_apply();		/* the text font saved in ECHAT.INF */
	layout();
	set_divider_watch();

	begin_message('X', 0);
	{
		static const char hi[] = "Welcome to EChat. Your chats appear on the left once "
			"EChat is connected and signed in to Telegram.";
		append(hi, sizeof(hi) - 1);
	}

	dirty = D_ALL | D_WHOLE;
	if (crash_previous()) {
		flush_dirty();
		crash_offer("EChat", "next to ECHAT.PRG");
	}

	while (!quit) {
		/* 0x101/3/0: wake on any button press, left or right */
		evnt_multi_(MU_KEYBD | MU_BUTTON | MU_MESAG | MU_TIMER | (win_icon ? 0 : MU_M1),
			    0x101, 3, 0, 40, msg, &ev);
		if (win_icon)	/* an icon takes no keys or clicks */
			ev.which &= ~(MU_KEYBD | MU_BUTTON);
		ticks++;
		if (ev.which & (MU_KEYBD | MU_BUTTON | MU_MESAG))
			last_user = ticks;
		if ((ev.which & MU_TIMER) && !about_ready && net_started && !dirty && ticks - last_user > 75) {
			/* the About box's 256-colour icon map, made while idle
			   (common a769b86): its first opening finds it made. Not
			   on the first timer event, which is still the start's (20
			   ms slower on Falcon-4:256 with NVDI), nor soon after a key
			   or click (the next one waited 30 ms): online, nothing to
			   draw, and 3 s with nothing from the user */
			ABOUT a;
			memset(&a, 0, sizeof(a));
			a.icon256 = icon256_px;
			a.icon256_rgb = icon256_rgb;
			about_prepare(&a);
			about_ready = 1;
		}
		heap_trim();	/* what a dialog or a copy let go, back to GEMDOS */
		tip_poll(ev.which);
		if (ev.which & MU_MESAG)
			handle_msg(msg);
		if (ev.which & MU_KEYBD)
			handle_key(ev.kstate, ev.kreturn);
		if (ev.which & MU_M1) {
			/* hand cursor over the divider */
			over_divider = !over_divider;
			graf_mouse(over_divider ? FLAT_HAND : ARROW, 0);
			set_divider_watch();
		}
		if (ev.which & MU_BUTTON) {
			if (ev.mbutton & 2)
				handle_rclick(ev.mx, ev.my);
			else
				handle_click(ev.mx, ev.my);
			/* act on the press: keep drawing and receiving while the
			 * button is still down, so one press acts only once */
			for (;;) {
				short bx, by, bb, bk, m2[8];
				AEVENT e2;
				flush_dirty();
				graf_mkstate(&bx, &by, &bb, &bk);
				if (!(bb & 3))
					break;
				evnt_multi_(MU_TIMER, 0, 0, 0, 20, m2, &e2);
				net_turn();
			}
		}
		if (!net_started && !dirty)
			net_begin();	/* once the window is drawn */
		net_turn();
		if (ask_pending)
			ask_sign_in();
		if (notice[0] && ticks > notice_until) {
			notice[0] = 0;
			dirty |= D_TITLE;
		}
		if (dirty && tip_on)
			hide_tip();	/* keep the tip from being drawn over */
		{
			short drew = dirty || pending_scroll;
			flush_dirty();
			/* the AES redraws the slider (45 ms on an ST): not in the
			   pass that scrolled or drew, nor while a key is in */
			if (slider_due && !drew && !(ev.which & (MU_KEYBD | MU_BUTTON))) {
				slider_due = 0;
				update_slider();
			}
		}
	}

	quit_step(0);
	/* the four longest stretches between event calls (common's gem.c):
	   where a real machine waits (the guidelines' Speed) */
	quit_step(aes_slowest());
	if (acct) {
		net->stop(acct);
		net->destroy(acct);
		acct = 0;
	}
	quit_step("the network's connection closed");
	{
		/* moved or sized: the place kept (WINDOW=, written only then: 6.1) */
		short x, y, w, h;
		if (win_icon) {
			x = norm_x;
			y = norm_y;
			w = norm_w;
			h = norm_h;
		} else
			wind_get(win, WF_CURRXYWH, &x, &y, &w, &h);
		if (x != open_x || y != open_y || w != open_w || h != open_h) {
			place_x = x;
			place_y = y;
			place_w = w;
			place_h = h;
			save_config();
		}
	}
	wind_close(win);
	wind_delete(win);
	quit_step("window closed");
	menu_bar(mb.tree, 0);
	av_exit();
	theme_exit();
	quit_step("colours, menu bar and AV given back");
	v_clsvwk(vh);
	quit_step("VDI given back");
	Mfree(tb);
	crash_remove();
	{
		char l[160];
		strlcpy_(l, "crash catcher off; hooked over it: ", sizeof(l));
		strlcpy_(l + strlen(l), crash_over()[0] ? crash_over() : "nothing", sizeof(l) - strlen(l));
		quit_step(l);
	}
	appl_exit();
	quit_step("out of the AES");
	return 0;
}
