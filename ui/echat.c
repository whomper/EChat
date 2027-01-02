/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * EChat - the window: chats on your Atari (ST, STE, TT, Falcon and
 * FireBee), through the services this build has (src/net/nets.c).
 *
 * A single GEM window, ClaudeST's (its st/claudest.c, copied: the family's
 * window, never drawn from words; decided 9 Nov 2026): the chat list on the
 * left, the open chat on the right with the reply line underneath, the
 * family's status bar across the foot (common's statbar.c). Its menus, About box, Font dialog,
 * Settings, Hebrew, help, iconify and keys are ClaudeST's and common's.
 * ClaudeST's bridge (its line protocol to the Gateway) is replaced by
 * EChat's services: the window knows only src/net/net.h. It runs every
 * service of ecn_nets[] that ECHAT.INF switches on ([SERVICES]), each one
 * account lent the Atari's ECN_HOST (atari/echat_host.c), a slice of each
 * one's work on every event turn. No service is named here: their names,
 * words and settings are their own.
 */
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "tos.h"
#include "gem.h"
#include "bidi.h"
#include "crash.h"
#include "conn.h"
#include "help.h"
#include "av.h"
#include "alert.h"
#include "mbar.h"
#include "grect.h"
#include "popup.h"
#include "aboutbox.h"
#include "aboutline.h"
#include "iconify.h"
#include "winset.h"
#include "clip.h"
#include "dd.h"
#include "bigbuf.h"
#include "fontsel.h"
#include "dialog.h"
#include "panebar.h"
#include "plat.h"
#include "util.h"
#include "futil.h"
#include "text.h"
#include "offdraw.h"
#include "click.h"
#include "hebkey.h"
#include "notify.h"
#include "filepick.h"
#include "progbar.h"
#include "statbar.h"
#include "bell.h"

/* a line for the rigs on the emulator's console (NATFEATS=1 in ECHAT.INF;
   nothing otherwise), as ClaudeST's QUITSTEP lines */
static char nf_buf[256];
#define NF_LINE(...) do { if (nf_on) { snprintf(nf_buf, sizeof(nf_buf), __VA_ARGS__); nf_debug(nf_buf); } } while (0)
#include "arrowed.h"
#include "theme.h"
#include "tooltip.h"
#include "dlgbuild.h"
#include "settings.h"
#include "keepview.h"
#include "field.h"
#include "charset.h"
#include "ctime.h"
#include "tz.h"
#include "secret.h"
#include "net.h"
#include "echat_host.h"
#include "country.h"
#include "find.h"
#include "qr.h"
#include "qrdraw.h"
#include "pic.h"
#include "scrfmt.h"
#include "scrpens.h"
#include "pic_ovl.h"
#include "icons.h"
#include "icons_gem.h"
#include "dspjpeg.h"
#include "coro.h"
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
extern char tls_roots_cache[200];
extern char conn_cacert[200];
extern int tls_tz_minutes;		/* its clock's zone (tls_ovl.c) */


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
/* Write a log (Options, LOG= in ECHAT.INF): ECHAT.LOG (set_logging),
   only when on; off until the user checks it (the guidelines,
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
/* the service rail (DESIGN 15, layout A): a column of the services' squares at the window's left,
   on color screens wide enough, while two or more services are on; the list starts at lstx */
#define RAIL_W 46
static short rail_w, lstx;
#define rail_y(k) ((short)(wy + 8 + (k) * 42))
static short title_h, input_h, row_h;
static short lrow_h;			/* a chat-list row: two lines (DESIGN 5.1) */
static short tx, ty, tw, th;		/* text area */
static short bub_cols;			/* a bubble's text columns: some 78% of the pane, less its padding */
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
/* the family's status bar across the window's foot, under both panes
   (common's statbar.c; decided 14 Dec 2026): status_y its top line, where
   the panes end */
static short status_y;
static STATBAR sbar;

/* conversation text: paragraphs separated by '\n'.
 * "\x10R" starts a message header line (R = role: 'U' yours, 'A' theirs,
 * then the sender and the time), "\x11" a bold line. */
#define MK_HEADER 0x10
#define MK_BOLD   0x11
#define MK_GREY   0x12		/* a service line ("Avi joined"), a photo's place */
#define HEAD_FX   8		/* a date heading with too few colors for gray: underlined */
#define MK_CODE   0x13		/* a line of a code block, in blue */
#define MK_INL    0x14		/* starts or ends inline code, in red */
#define MK_CENTRE 0x15		/* a centered paragraph: a day's heading, a service line */
#define MK_ROLE   0x16		/* a message's paragraph: its role ('A' theirs, 'U' yours) follows */
#define MK_PHOTO  0x17		/* a row of a photo's box: the row's number + 0x20 follows */
#define MK_GAP    0x18		/* a gap between bubbles: its height in pixels follows (L_GAP) */
#define TIMEW     9		/* a message's time at its last line's end: "10:42 \x08\x08" */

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
#define L_PHOTO  5		/* a row of a photo's box (MK_PHOTO) */
#define L_GAP    6		/* a gap between bubbles (MK_GAP): its len is its height in pixels */
#define L_TYPE   0x0f
#define L_INL    0x20		/* the line starts inside inline code */
#define L_RTL    0x40		/* line of a right-to-left (Hebrew) paragraph */
#define L_CENTRE 0x80		/* centered (MK_CENTRE) */

static LINE *lines;
static short nlines, maxlines;
static short top_line;
static long reply_off = -1;	/* the streaming reply's "Claude" line in tb, else -1;
				   later the start of its newest burst (append) */
static long reply_at;		/* tos_ms() of its last text */
static long hdr_off;		/* begin_message's last header in tb */
static short last_slider_pos = -1, last_slider_size = -1;
static short slider_due;	/* the slider is set in a pass that draws nothing else */

/* the chat list (DESIGN 5.1): the services' chat rows (ECN_EV_CHAT), each
   drawn as two lines, the bold name and the time, then the last message
   and the unread count; pinned chats first, then the newest. A row is its
   service's and its id (ids are unique only within a service) */
typedef struct {
	char id[ECN_ID];
	short svc;			/* the service it came from (svc[]) */
	char label[ECN_NAME];		/* the chat's name, in the Atari's characters */
	char preview[ECN_NAME];		/* its last message, a line */
	char when[8];			/* "10:42", "Tue", "12/11" */
	int64_t time;			/* of its last message: the list's order */
	short unread;
	char pinned, muted, group;
	char channel, readonly;		/* a broadcast channel; one the account can't write in */
	char sup;			/* a supergroup (net.h's ECN_CHAT_SUPER): left as a channel is */
	char noticed;			/* told (bell, BGEM.NG) since it was last read (5.6) */
	char heading;			/* a heading row (DESIGN 15: a category's or "direct messages"), made by
					   order_items at each resort; not a chat, not clicked as one */
	char changed;			/* taken since the list was last put in order (resort) */
	char folded;			/* a heading: its category is folded */
	u8 gi, ci;			/* a service with servers: its guild (1 up; 0 none: direct messages) and
					   category (1 up; 0 none), indexes into gdt[] and cat[] */
	short seq;			/* the order the service gave its rows in (a guild's channels) */
	short agg;			/* a heading: the unread count of its rows */
	unsigned long icon;		/* its picture's version, hashed (net.h's ECN_CHAT.icon), 0 none (docs/DESIGN-ICONS.md) */
} ITEM;

/* the rows, in a block that grows a step at a time as older chats come
   (some 210 bytes a row): up to MAXITEMS, the oldest chats past it not
   asked for (a 4 MB Falcon's memory) */
#define MAXITEMS 500
#define ITEMS_STEP 50
static ITEM *items;
static short items_max;
static short nitems, list_top;
/* the list as shown (DESIGN 15, layout A): items[] holds every service's
   rows and the headings; order_items puts the ones that show first, in the
   order they show (the active service's, in its guild's tree: direct
   messages, then categories, folded ones' rows left out), the headings among
   them: items[0..nvis) is the list, the rest are rows not shown now (another
   service's, another guild's, a folded category's) and nitems the whole */
static short nvis, nheads;
/* pictures for chats and servers (docs/DESIGN-ICONS.md): the Settings check box (PICTURES= in ECHAT.INF), and whether
   this screen can show them (icons_gem_init) */
static short opt_pictures = 1, pic_ok;
#define pic_show() (pic_ok && opt_pictures && icons_on())
static void pic_view(void);
#define MAXGD 24
#define MAXCAT 96
static struct {
	short svc;
	char name[ECN_NAME];
	unsigned long used;		/* gd_clock when it was last picked (the picker lists the latest first) */
	char gid[24];			/* the guild's id and the hash of its icon's version (ECN_CHAT.gid, gicon), for its picture */
	unsigned long icon;
} gdt[MAXGD];
static short ngd;			/* guilds seen: a row's gi is the index + 1 */
static struct {
	u8 gi;
	char name[ECN_NAME];
	char folded;
} cat[MAXCAT];
static short ncat;
static unsigned long gd_clock;
static short seq_next;
static short act_svc;			/* the service the list and the pane belong to (the rail's chosen square) */
static KEEP_VIEW keep;			/* the view kept between starts (keepview.h): ECHAT.INF's LAST_SERVICE, LAST_CHANNEL */
static short keep_pending;		/* the channel kept is to be found among the rows when they come */
static short keep_open_due;		/* it came: shown and opened in the next turn that the list is in order */
static void keep_note_svc(void);
static void keep_note_chan(short sv, const char *id);
static void keep_row(short sv, short i);
static void keep_user(void);
static void keep_turn(void);
static char last_chat[ECHAT_SLOTS][ECN_ID];	/* each service's chat last open (kept while another service shows) */
static short view_top[ECHAT_SLOTS];	/* and its list's top row */
static short sel_gi[ECHAT_SLOTS];		/* each service's guild shown (gi), 0 until its first row */
static short svc_tree[ECHAT_SLOTS];		/* a service whose rows come in guilds: a tree and a server picker */
static short lcur = -1;			/* keyboard cursor in the list */
static short menu_target = -1;		/* item the open popup menu acts on */
static short list_hold;			/* a press or a menu on the list: its rows don't move */
static short resort_due;		/* a row changed: the list put in order when nothing holds it */
static char notice[64];			/* a passing message (in gray, the header's right) */
static long notice_until;
static short title_cut;			/* the chat title didn't fit */
static short title_xr;			/* where the title area ends */
static char list_title[48] = "Chats";
static char cur_id[ECN_ID];		/* the open chat: its id */
static short cur_svc = -1;		/* and its service */
static short cur_group;			/* a group: senders' names over their runs */
static short cur_channel, cur_readonly;	/* a channel; one the account can't write in (its reply line grayed) */
static char chat_title[ECN_NAME];
static char status[96] = "Starting...";
static short online;
static WINSET wins;			/* the main window and the photo viewer (common's winset.c: ^W) */
static short win_icon;			/* shown as EChat's icon (WM_ICONIFY) */
static short norm_x, norm_y, norm_w, norm_h;	/* where it was before */

/* the open chat's messages (DESIGN 5.1), in the order of their ids (older
   ones loaded later go above), one of each id: tb is made from them
   (render_pane) */
typedef struct {
	char id[ECN_ID], reply_to[ECN_ID];
	char from[ECN_NAME];		/* the sender, Atari characters; "" yours */
	int64_t time;
	unsigned flags;			/* ECN_MSG_... */
	short pw, ph;			/* ECN_KIND_PHOTO: the photo's size as sent ('m') */
	short kind;			/* ECN_KIND_... */
	char what[24];			/* ECN_KIND_OTHER: what it is ("Sticker", "Voice message") */
	char *text;			/* Atari characters (malloc), 0 none */
	unsigned char *thumb;		/* ECN_KIND_PHOTO: its tiny blurred JPEG (malloc), 0 none */
	short thumb_len;
	long beg, end;			/* its paragraphs in tb, as last made */
	/* its bubble (DESIGN 5.1), as render_pane laid it out: its edges'
	   x, its text's, its edge's pen and width */
	short bx1, bx2, btx, bpen, bew;
	char haslink;			/* its text holds a link (link_any): drawn and clicked as one */
} MSG;
#define MAXMSG 160
static MSG msgs[MAXMSG];
static short nmsg;
static char read_upto[ECN_ID];		/* the other side read up to (ECN_EV_READ) */
static short pane_due;			/* the messages changed: tb made again */
static short new_in;			/* messages of the open chat this turn */
static char marked[ECN_ID];
static char older_asked[ECN_ID];	/* its older messages asked for, before this one */		/* mark_read sent up to */
/* a long chat (DESIGN 3.3): MAXMSG of its messages kept. Scrolled up,
   pages of older ones come on top until its start (chat_start: a page that
   came short); kept full, the newest end goes (newer_cut) and comes again
   as the user scrolls back down, after the newest kept (newer_asked, a page
   on its way: newer_wait, 2 once it has come); a message that comes past
   the end that went is left out (newer_missed: asked again) */
static short chat_start, newer_cut, newer_wait, newer_missed;
static char jump_id[ECN_ID];		/* a link to a message: the message to show at the top (open_item_msg) */
/* a channel's sponsored message (Telegram's terms 3.3; ECN_EV_AD): one, in
   a box after the newest post, marked "Sponsored"; told to the service once
   it has been drawn on the screen (drawn, then viewed) and when clicked */
static struct {
	short on, drawn, viewed;
	char id[ECN_ID];
	char title[ECN_NAME], text[256], button[40], info[160], url[160];
} ad;
static void more_chats(void);
static void newer_msgs(void);
static void draw_ad_row(short li, short y);
static void ad_click(void);
static char newer_asked[ECN_ID];
/* replying (5.1): to this message of the open chat, its sender's name */
static char reply_id[ECN_ID], reply_name[ECN_NAME];
static short reply_x0 = -1;		/* where the reply bar's x is, for a click */

/* input line */
#define INMAX 1000
static char input[INMAX + 1];
static short inlen;
static short in_cur, in_start;		/* cursor and scroll position in input */
/* the reply line as rows (DESIGN 5.1): wrapped at the field's width and at
   Shift+Return's line breaks, up to 4 rows shown (in_rows), scrolled to
   the cursor's (in_top); in_ls[k] and in_le[k] each row's start and end */
#define IN_ROWS 4
#define IN_LINES 64
static short in_ls[IN_LINES], in_le[IN_LINES], in_nl = 1, in_rows = 1, in_top;
/* Tab: the keys go to the chat list (Up, Down, Return) or the reply line */
static short focus_list;
static short send_x0 = -1, send_y0, send_x1, send_y1;	/* the Send button, as drawn */
/* typing in Hebrew (SI-1452): common's hebkey.c, the family's one
   keyboard (hebrew_kbd, key_char, set_hebrew_kbd; guideline 1.2) */

/* dirty regions */
#define D_SIDEBAR 1
#define D_TITLE   2
#define D_TEXT    4
#define D_INPUT   8
#define D_STATUS  16		/* the status bar, all of it */
#define D_LIST    32		/* the list only, not the heading above it */
#define D_WORDS   64		/* the status bar's words and ribbon: what changed (statbar_text) */
/* the whole window, its frame, header and status too: uncovered, resized
   or new. D_ALL alone is its five parts, each in its own area: a new chat
   or another area of the sidebar (F2: an ST's 320 ms whole, the status
   and header unchanged; the guidelines' Speed, 300 ms) */
#define D_WHOLE   128
#define D_RAIL    256		/* the service rail */
#define D_ALL     (31 | D_RAIL)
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
	u16 meta;		/* row_meta: what it showed that isn't its text */
	u8 pic;			/* a photo's row whose picture changed (it came): only the
				   box's inside drawn again (ph_rows_dirty) */
	short y, h;		/* where it was drawn, from the pane's top, and how high (the
				   rows aren't all a character high: a bubble's gaps) */
} shown[SHOWN_MAX];
static short text_diff;			/* draw_text: rows as shown are left alone */
static short pending_scroll;		/* lines auto-scrolled since last redraw */
#define MSG_REDRAW_TAG "message redraw"	/* (tests/hatari/speed.py's REDRAW_TAG) */
static short scroll_diff;		/* render_pane's scroll: blitted, then every row compared */

/* the services (src/net/nets.c's ecn_nets[]): each one switched on in
   ECHAT.INF's [SERVICES] runs one account; its section ([NAME]) holds its
   settings, handed to echat_set before its create (net.h's names: the
   keys in lower case); echat_host.c keeps a table per service (slot i is
   service i's, echat_hosts[i] its ECN_HOST) */
#define NSVC ECHAT_SLOTS
static short list_end[NSVC], more_due;	/* (the chat list's pages: more_chats) */
#define SVC_SETS 8
static struct {
	const ECN_NET *net;
	ECN *acct;
	short on;			/* switched on ([SERVICES] NAME=1) */
	short dsp;			/* Settings > its page: the DSP for the key exchange */
	short gateway;			/* through the Gateway (phase 1b): 0 for now */
	short kind;			/* ECN_CAP_ACCOUNTS: 0 a bot's account, 1 the person's own (Settings, [NAME] ACCOUNT=) */
	short online, signed_in;
	char status[64];		/* its own words, Atari characters */
	char why[64];			/* its last error, until it is online (Account...) */
	short nset;
	char key[SVC_SETS][16], val[SVC_SETS][64];	/* its INF section, as read */
} svc[NSVC];
static short nsvc;			/* the services this build has */
/* a service reached only through the Gateway and linked to a phone by a QR code (Signal: DESIGN 16): no phone
   number, no "Direct", no DSP; its own words for the link, its pairing secret and its failures */
static short svc_linked(short i)
{
	return !(svc[i].net->caps & ECN_CAP_DIRECT) && (svc[i].net->caps & ECN_CAP_GATEWAY);
}

/* a setting of service i's INF section ("SERVER"), "" where it has none; set: made or changed (8 at most) */
static const char *svc_val(short i, const char *key)
{
	short k;
	for (k = 0; k < svc[i].nset; k++)
		if (!strcmp(svc[i].key[k], key))
			return svc[i].val[k];
	return "";
}

static void svc_set_val(short i, const char *key, const char *v)
{
	short k;
	for (k = 0; k < svc[i].nset && strcmp(svc[i].key[k], key); k++)
		;
	if (k == svc[i].nset) {
		if (k >= SVC_SETS)
			return;
		svc[i].nset++;
		strlcpy_(svc[i].key[k], key, sizeof(svc[i].key[k]));
	}
	strlcpy_(svc[i].val[k], v, sizeof(svc[i].val[k]));
}
static short last_svc = -1;		/* the one that spoke last (the status line) */
static long ticks;			/* turns of the event loop */
static short net_started;		/* net_begin ran (after the first draw) */
static short crypto_ok;			/* TLS.OVL 1.28's crypto: asked once, kept (G 7.4) */
static short secret_done;
/* a pause a service asked for (ECN_EV_WAIT): its words on the status
   line until then */
static char wait_text[96];
static unsigned long wait_until;
/* the time zone: TZ= in ECHAT.INF (an IANA name, "Europe/London"), else
   the environment's TZ, else UTC (common's tz.c) */
static char tz_name[40];
static const TZONE *zone;
/* "Loading..." shown until the open chat's first message */
static short loading_shown;

static void save_config(void);
static short config_due;	/* ECHAT.INF to be written in an idle turn */
static char home_dir[128];		/* ECHAT.PRG's own folder (app_dir) */

/* ECHAT.LOG, the family's log (common's conn.c, EMail's way; the
   guidelines' 6.5): written as it happens, its file closed within a
   second (conn_log_idle, from gem.c's event wait), capped at 256 KB and
   rolled over to ECHAT.OLD; only with Write a log on. What it holds:
   EChat's start, the quit's steps, the longest waits, job times, and the
   services' own lines (connections, DCs, waits, errors): never a
   message, a name, a phone number, a code, a key or a path (tests/log) */
static void elog(const char *s)
{
	conn_log("EChat", " -- ", s, (long)strlen(s));
}

/* Write a log switched (or read from ECHAT.INF): the log's file named or
   not, and its first lines */
static void set_logging(void)
{
	conn_log_flush();
	if (log_on) {
		char t[160];
		short v = aes_version(), a = -1, b = -1, c = -1, d = -1;
		strlcpy_(conn_logfile, home_dir, sizeof(conn_logfile));
		strlcpy_(conn_logfile + strlen(conn_logfile), "echat.log", sizeof(conn_logfile) - strlen(conn_logfile));
		snprintf(t, sizeof(t), "EChat %s", APP_VERSION);
		conn_log_start(t);
		if ((v >= 0x0400 || get_cookie(0x3F414749L)) && !appl_getinfo(13, &a, &b, &c, &d))
			a = b = c = d = -1;	/* (asked only where it exists: ?AGI or AES 4) */
		snprintf(t, sizeof(t), "AES %04x, appl_getinfo(13) %d %d %d %d, %d planes, %d colors, NVDI %s",
			 (unsigned)v, a, b, c, d, planes, ncolors, get_cookie(0x4E564449L) ? "yes" : "no");
		elog(t);
		/* the machine as the programs see it (a tester's FireBee or Vampire V4SA: which TLS file and which pq copy follow
		   from these four; no name, no address) */
		snprintf(t, sizeof(t), "machine _MCH %lx, _CPU %ld, _CF_ %s, 68080 %s, _SND %lx, screen %dx%d",
			 (unsigned long)get_cookie(0x5F4D4348L), (long)get_cookie(0x5F435055L),
			 get_cookie(0x5F43465FL) ? "yes" : "no", cpu_is_080() ? "yes" : "no",
			 (unsigned long)get_cookie(0x5F534E44L), (int)scr_w, (int)scr_h);
		elog(t);
	} else
		conn_logfile[0] = 0;
}

/* each step of the quit into the log at once, so a quit that bombs
   leaves the last step it reached (the hub, 10 Nov 2026: EFTP and EMail
   bombed at quit, a program that hooked a vector over the crash
   catcher; EMail's quit_step) */
static void quit_step(const char *what)
{
	char l[160];
	/* the emulator's console too, only with NATFEATS=1 (a rig's INF): row
	   5's ARAnyM rig takes "QUITSTEP out of the AES" as the clean quit
	   (--expect, common 915b6cd7; a bus error under MiNT shows only as an
	   XaAES alert) */
	strlcpy_(l, "QUITSTEP ", sizeof(l));
	strlcpy_(l + 9, what, sizeof(l) - 10);
	strcat(l, "\n");
	nf_debug(l);
	conn_log("EChat", " -- quit: ", what, (long)strlen(what));
}
static void say_notice(const char *s);
static void chat_gone(short sv, const char *id);
static void newer_msgs(void);
static void link_event(short sv, const ECN_EVENT *ev);
static void chat_delete_open(void);
static void chat_delete(short i);
static void chat_leave(short i);
static void chat_leave_open(void);
static void find_dialog(void);
static char *put_num(char *p, u16 v);

/* ------------------------------------------------------------------ */
/* menu bar (built in code, so no .RSC file is needed)                 */
/* ------------------------------------------------------------------ */

/* the commands of the menu bar (DESIGN 5.2, as far as EChat does them:
   an item with nothing behind it yet is left out, not shown dead) */
enum {
	C_NONE, C_ABOUT, C_QUIT, C_COPY, C_PASTE, C_FONT, C_HELP, C_KEYS, C_SET, C_SIDEBAR, C_LOG,
	C_REPLY, C_READ, C_MUTE, C_ACCOUNT, C_PIN, C_SENDPH, C_SAVEPH, C_CLOSE, C_NEXTWIN, C_CUT,
	C_DELETE, C_LEAVE, C_FIND, C_SVCNEXT, C_SVC0, C_SVC1, C_SVC2, C_SVC3
};

/* the menu bar, built by the AERA programs' shared builder
   (common/ui/mbar.c), so no .RSC file is needed */
static const MBAR_ITEM m_desk[] = {
	{ "About EChat...", 0, C_ABOUT },
	{ 0, 0, 0 }
};
/* File (DESIGN 5.2): Send photo... grayed while the open chat's service
   can't send photos, Save photo as... while no photo is in the viewer;
   Close window and Next window, as EMail's, since the viewer is a second
   window (MENUS 1.5), Next window grayed while it isn't open
   (file_menu_update). Close window on the chat's window quits */
static const MBAR_ITEM m_file[] = {
	{ "Send photo...", "^T", C_SENDPH },
	{ "Save photo as...", "^S", C_SAVEPH },
	{ "-", 0, 0 },
	{ "Close window", "^U", C_CLOSE },
	{ "Next window", "^W", C_NEXTWIN },
	{ "Quit", "^Q", C_QUIT },
	{ 0, 0, 0 }
};
/* Edit: the reply line's (MENUS 1.5), ^X as the keys have it */
static const MBAR_ITEM m_edit[] = {
	{ "Cut", "^X", C_CUT },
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
/* the Chat menu (DESIGN 5.2) as far as the services do it: Mute and Pin
   to top checked as the open chat is, grayed while its service has no
   set_chat (chat_menu_update) */
static const MBAR_ITEM m_chat[] = {
	{ "Reply", "^R", C_REPLY },
	{ "Mark as read", "^M", C_READ },
	{ "Mute", 0, C_MUTE },
	{ "Pin to top", 0, C_PIN },
	{ "-", 0, 0 },
	{ "Delete chat...", 0, C_DELETE },
	{ "Leave...", 0, C_LEAVE },
	{ "-", 0, 0 },
	{ "Find people and groups...", "\x01^F", C_FIND },
	{ 0, 0, 0 }
};
static const MBAR_ITEM m_opts[] = {
	{ "Account...", 0, C_ACCOUNT },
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
	{ " Chat ", m_chat }, { " Options ", m_opts }, { " Help ", m_help }, { 0, 0 }
};
static MBAR mb;
static short n_on(void);

/* the Service menu (DESIGN 15: the only way to another service on monochrome and small screens,
   where there is no rail): a line for each service that is on, checked as it is shown, with its
   Alt key; Next service; Add a service... (Settings). Only while two or more are on, between Chat
   and Options, so one service alone has the menu bar 0.7 had */
static MBAR_ITEM m_svc[ECHAT_SLOTS + 5];
static char m_svc_key[ECHAT_SLOTS][8];
static MBAR_TITLE bar_dyn[sizeof(bar) / sizeof(bar[0]) + 1];

/* the rigs: where a menu item's title and the item are on the screen
   ("ECHAT menu account title x y item x y"): the item's drop-down box is
   the n-th, as its title is the n-th of the bar */
static void nf_menu_at(int cmd, const char *name)
{
	OBJECT *t = mb.tree;
	short o = mbar_object(&mb, cmd), box, k, ti, bx, by, ix, iy, n = 0;
	if (o < 0 || !nf_on)
		return;
	for (box = o; t[box].ob_next >= 0 && t[t[box].ob_next].ob_tail != box; box = t[box].ob_next)
		;
	box = t[box].ob_next;			/* its parent: the drop-down box */
	for (k = t[t[0].ob_tail].ob_head; k != box && k > 0 && k != t[0].ob_tail; k = t[k].ob_next)
		n++;
	for (ti = t[t[t[0].ob_head].ob_head].ob_head; n > 0 && ti > 0; n--)
		ti = t[ti].ob_next;
	objc_offset(t, ti, &bx, &by);
	objc_offset(t, o, &ix, &iy);
	NF_LINE("ECHAT menu %s title %d %d item %d %d\n", name, bx + t[ti].ob_width / 2, by + t[ti].ob_height / 2,
		ix + 2 * sys_cw, iy + t[o].ob_height / 2);
}

/* Write a log's check mark in Options, as log_on has it */
static void log_menu(void)
{
	short o = mbar_object(&mb, C_LOG);
	if (o >= 0)
		menu_icheck(mb.tree, o, log_on);
}

static void chat_menu_update(void);
static void file_menu_update(void);

/* the menu bar (made again when the number of services on changes); live: the AES has it */
static short menu_make(short live)
{
	short i, n = 0, k = 0, t = 0, multi = n_on() >= 2;
	if (live && mb.tree) {
		menu_bar(mb.tree, 0);
		mbar_free(&mb);
		mb.tree = 0;
	}
	if (multi) {
		for (i = 0; i < nsvc; i++)
			if (svc[i].on) {
				snprintf(m_svc_key[k], sizeof(m_svc_key[k]), "Alt+%d", k + 1);
				m_svc[n].text = svc[i].net->title;
				m_svc[n].key = m_svc_key[k];
				m_svc[n++].cmd = C_SVC0 + i;
				k++;
			}
		m_svc[n].text = "-";
		m_svc[n].key = 0;
		m_svc[n++].cmd = 0;
		m_svc[n].text = "Next service";
		m_svc[n].key = "Alt+Tab";
		m_svc[n++].cmd = C_SVCNEXT;
		m_svc[n].text = "Add a service...";
		m_svc[n].key = 0;
		m_svc[n++].cmd = C_SET;
		m_svc[n].text = 0;
		m_svc[n].key = 0;
		m_svc[n].cmd = 0;
	}
	for (i = 0; bar[i].title; i++) {
		bar_dyn[t++] = bar[i];
		if (multi && !strcmp(bar[i].title, " Chat ")) {
			bar_dyn[t].title = " Service ";
			bar_dyn[t++].items = m_svc;
		}
	}
	bar_dyn[t].title = 0;
	bar_dyn[t].items = 0;
	if (mbar_build(&mb, bar_dyn, sys_cw, sys_ch, scr_w, scr_h))
		return -1;
	if (live) {
		short o;
		log_menu();
		chat_menu_update();
		file_menu_update();
		o = mbar_object(&mb, C_SIDEBAR);
		if (o >= 0 && sb_hidden) {
			char *tx = strstr((char *)mb.tree[o].ob_spec, "Hide");
			if (tx)
				memcpy(tx, "Show", 4);
		}
		menu_bar(mb.tree, 1);
	}
	return 0;
}

/* the Service menu's check mark on the service shown */
static void svc_menu_tick(void)
{
	short i;
	for (i = 0; i < nsvc; i++) {
		short o = mbar_object(&mb, C_SVC0 + i);
		if (o >= 0)
			menu_icheck(mb.tree, o, i == act_svc);
	}
}

/* the status line's words: the service that spoke last, its title with
   them where several are on; a pause asked for, while it lasts; none on,
   where to switch one on */
static void status_update(void);
static void status_bar(void);

static void status_words(const char *s)
{
	crash_note(s);			/* for CRASH.LOG, should EChat crash */
	strlcpy_(status, s, sizeof(status));
	/* the emulator's console, with NATFEATS=1 in ECHAT.INF (the rigs') */
	nf_debug("ECHAT status ");
	nf_debug(s);
	nf_debug("\n");
}

static void set_status(const char *s)
{
	status_words(s);
	dirty |= D_WORDS;
}


/* ------------------------------------------------------------------ */
/* text buffer and word wrap                                           */
/* ------------------------------------------------------------------ */

#include "textwrap.h"	/* add_line ... rewrap_all */

/* the chat's lines are a character high (ch), but for the gaps between
   bubbles (L_GAP: a few pixels): each row's place from the top of the
   pane (ry, for top_line), how many fit (rows) */
#define RY_MAX 128
static short ry[RY_MAX + 1];

static short line_h(short li)
{
	return li < nlines && (lines[li].kind & L_TYPE) == L_GAP ? lines[li].len : ch;
}

/* the rows from top_line that fit the pane, and their places (ry) */
static void pane_fit(void)
{
	short r = 0, y = 0, h;
	while (r < RY_MAX && (h = line_h(top_line + r)) > 0 && y + h <= th) {
		ry[r++] = y;
		y += h;
	}
	if (!r) {		/* (a pane lower than a line: one, cut) */
		ry[0] = 0;
		r = 1;
		y = ch;
	}
	ry[r] = y;
	rows = r;
}

/* the first line of the pane when it shows the chat's end */
static short top_end(void)
{
	short li = nlines, y = 0;
	while (li > 0 && y + line_h(li - 1) <= th && nlines - li < RY_MAX)
		y += line_h(--li);
	return li;
}

/* the row at the pane's y, else -1 */
static short row_at(short y)
{
	short r;
	if (y < ty)
		return -1;
	for (r = 0; r < rows; r++)
		if (y < ty + ry[r + 1])
			return r;
	return -1;
}

static short at_bottom(void)
{
	return top_line >= top_end();
}

static void clamp_top(void)
{
	short e = top_end();
	if (top_line > e)
		top_line = e;
	if (top_line < 0)
		top_line = 0;
	pane_fit();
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
	return l->role != 'U' && l->role != 'A' && type != L_HEADER && type != L_BOLD && type != L_GAP &&
	       !(l->kind & (L_RTL | L_INL)) &&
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
		top_line = top_end();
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
	pane_fit();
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

/* the VDI's attributes as last set, while the chat's pane is drawn
   (draw_text sets vc_on and forgets them at its start and end: other code
   sets them as it likes): each fill, line and text set its attributes
   again, the same as they were, a VDI call each */
static short vc_on, vc_fint = -1, vc_fcol = -1, vc_lcol = -1, vc_tfx = -1, vc_tcol = -1;

static void vc_forget(void)
{
	vc_fint = vc_fcol = vc_lcol = vc_tfx = vc_tcol = -1;
}

static void vc_fill(short color)
{
	if (!vc_on || vc_fint != 1) {
		vsf_interior(vh, 1);
		vc_fint = 1;
	}
	if (!vc_on || vc_fcol != color) {
		vsf_color(vh, color);
		vc_fcol = color;
	}
}

static void vc_line(short color)
{
	if (!vc_on || vc_lcol != color) {
		vsl_color(vh, color);
		vc_lcol = color;
	}
}

static void vc_text(short fx, short color)
{
	if (!vc_on || vc_tfx != fx) {
		vst_effects(vh, fx);
		vc_tfx = fx;
	}
	if (!vc_on || vc_tcol != color) {
		vst_color(vh, color);
		vc_tcol = color;
	}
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
	vc_fill(color);
	vr_recfl(vh, p);
}

/* fill() inside a redraw (redraw_areas: clip[] is the VDI's clip now),
   nothing where the box is wholly outside the clip */
static void fill_in(short x1, short y1, short x2, short y2, short color)
{
	if (x2 < clip[0] || x1 > clip[2] || y2 < clip[1] || y1 > clip[3])
		return;
	fill(x1, y1, x2, y2, color);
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
	vc_line(color);
	v_pline(vh, 2, p);
}

/* a box's outline one pixel wide, (x1, y1) to (x2, y1), (x2, y2), (x1, y2)
   and back: four lines where the CPU wins (line's scr_fill), else one
   polyline of TOS's for the four (each line a call that waits on a
   Falcon's blitter) */
static void frame(short x1, short y1, short x2, short y2, short color)
{
	short p[10];
	if ((color == 0 || color == 1) && scr_cpu_wins()) {
		line(x1, y1, x2, y1, color);
		line(x2, y1, x2, y2, color);
		line(x2, y2, x1, y2, color);
		line(x1, y2, x1, y1, color);
		return;
	}
	p[0] = p[6] = p[8] = x1;
	p[1] = p[3] = p[9] = y1;
	p[2] = p[4] = x2;
	p[5] = p[7] = y2;
	vc_line(color);
	v_pline(vh, 5, p);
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
 * or the system font's, one centered in each cell; the rest as usual */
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
/* what was the VDI's light effect (fx 2: grayed, dim, muted) is the
   family's gray: theme.c's P_DIM where the screen has 16 colors or
   more; with fewer, the text thinned to a dark gray as ClaudeST's
   (d4edac0d9): drawn, then the VDI's fill pattern 2 over its cells in
   white, transparent. Never the VDI's dotted light text, which is hard
   to read (decided 14 Dec 2026) */
static void text(short x, short y, const char *s, short n, short fx, short color)
{
	short fast, bold;
	if (fx & 2) {
		fx &= ~2;
		if (color == 1 && ncolors >= 16)
			color = pen[P_DIM];
		else if (color == 1 && n > 0) {
			short p[4];
			text(x, y, s, n, fx, color);
			p[0] = x;
			p[1] = y;
			p[2] = x + n * cw - 1;
			p[3] = y + ch - 1;
			vswr_mode(vh, 2);
			vsf_interior(vh, 2);	/* FIS_PATTERN */
			vsf_style(vh, 2);
			vsf_color(vh, 0);
			vr_recfl(vh, p);
			vsf_interior(vh, 1);
			vc_fint = 1;
			vc_fcol = 0;
			return;
		}
	}
	fast = color == 1 && text_fx_fast(fx, 1);
	bold = fx & 1;
	vc_text(fx & ~1, color);
	if (n > 0 && heb_mode != HM_MAP && has_heb(s, n)) {
		if (n > 128)
			n = 128;
		vst_effects(vh, fx);	/* a vector font's, in its own cells */
		vc_forget();
		heb_runs(x, y, s, n);
		return;
	}
	text_n(vh, x, y, s, n);
	if (fast) {
		text_fx(vh, x, y, s, n, fx, color);
		vc_lcol = -1;	/* its underline sets the line's color */
	} else if (bold)
		text_bold_strike(vh, x, y, s, n);
	if (fast || bold)
		vswr_mode(vh, 2);	/* both may leave it replace */
}

/* text() for plain black text on a ground just filled white (a row of the
   chat, the status line, a field being typed in): on TOS's own screen the
   characters go straight into it (common text_plain, the guidelines'
   Speed); there a cell written whole is what the VDI's transparent text
   leaves on white. Bold on it as text() puts it (text_fx, where it can:
   the list's names, the chat's title, a bold line). Everywhere else, and
   for any other text, it is text() */
static short row_grey;			/* draw_row: the row's ground is a bubble's gray, not white */

/* the cells x..x + w - 1 of row y (ch high) ORed with a bubble's ground
   pen g's planes (vro_cpyfm S_OR_D from a form of them, made once a pen:
   vr_trnfm): black text just written whole by text_plain, its cells'
   ground white, is then black on the bubble's gray, the same pixels as
   the gray filled and the text drawn on it transparent, which TOS's VDI
   draws the slow way (5.1, decided 16 Dec 2026: theirs gray too). Only
   where pen 1 is every plane set and pen 0 none (the VDI's own order);
   0 where it can't */
static MFDB gor[2];			/* the forms, for two pens (theirs and yours) */
static short gor_pen[2] = { -1, -1 }, gor_w[2];

static short ground_or(short x, short y, short w, short g)
{
	short pxy[8], cx1 = x, cx2 = x + w - 1, cy1 = y, cy2 = y + ch - 1, f;
	MFDB scr;
	if (planes < 1 || planes > 8 || scr_pen_reg(1, planes) != (1 << planes) - 1 || scr_pen_reg(0, planes) != 0)
		return 0;
	f = gor_pen[1] == g ? 1 : 0;
	if (g != gor_pen[f] || w > gor_w[f] || gor[f].fd_h != ch) {
		/* made: each plane all ones or all zeros (the standard form, a
		   plane after another), then the screen's own (vr_trnfm) */
		MFDB std;
		short wdw = (short)((scr_w + 31) / 16), k, reg = (short)scr_pen_reg(g, planes);
		long plane = (long)wdw * ch * 2;
		unsigned char *b;
		if (gor_pen[f] >= 0 && gor_pen[f] != g)
			f = !f;		/* (the other entry) */
		free(gor[f].fd_addr);
		gor[f].fd_addr = 0;
		gor_pen[f] = -1;
		b = (unsigned char *)malloc((size_t)plane * planes * 2);
		if (!b)
			return 0;
		for (k = 0; k < planes; k++)
			memset(b + plane * planes + plane * k, (reg >> k) & 1 ? 0xFF : 0, (size_t)plane);
		memset(&std, 0, sizeof(std));
		std.fd_addr = b + plane * planes;
		std.fd_w = (short)(wdw * 16);
		std.fd_h = ch;
		std.fd_wdwidth = wdw;
		std.fd_stand = 1;
		std.fd_nplanes = planes;
		gor[f] = std;
		gor[f].fd_addr = b;
		gor[f].fd_stand = 0;
		vr_trnfm(vh, &std, &gor[f]);	/* (the standard form after it in the same block) */
		gor_pen[f] = g;
		gor_w[f] = (short)(wdw * 16);
	}
	if (cx1 < clip[0])
		cx1 = clip[0];
	if (cx2 > clip[2])
		cx2 = clip[2];
	if (cy1 < clip[1])
		cy1 = clip[1];
	if (cy2 > clip[3])
		cy2 = clip[3];
	if (cx1 > cx2 || cy1 > cy2)
		return 1;
	memset(&scr, 0, sizeof(scr));
	pxy[0] = cx1 - x;
	pxy[1] = cy1 - y;
	pxy[2] = cx2 - x;
	pxy[3] = cy2 - y;
	pxy[4] = cx1;
	pxy[5] = cy1;
	pxy[6] = cx2;
	pxy[7] = cy2;
	vro_cpyfm(vh, 7, pxy, &gor[f], &scr);	/* S_OR_D */
	return 1;
}

static short row_ground;		/* draw_row: the bubble's ground pen, with row_grey */
static short bub_pen[2] = { 8, 8 }, bub_ink = 1;	/* the bubbles' grounds and gray (bubble_pens) */
static void text_white(short x, short y, const char *s, short n, short fx, short color);

/* a bubble's time, check marks or quoted words in its gray (bub_ink): black ones
   as its words (text_white) */
static void ink_text(short x, short y, const char *s, short n)
{
	if (bub_ink == 1)
		text_white(x, y, s, n, 0, 1);
	else
		text(x, y, s, n, 0, bub_ink);
}

static void text_white(short x, short y, const char *s, short n, short fx, short color)
{
	short st = text_plain_state();

	if (row_grey && (st <= 0 || (fx && (fx != 1 || !text_fx_fast(1, 1))) || color != 1 || n <= 0 || (x & 7) ||
			 (heb_mode != HM_MAP && has_heb(s, n)) || !ground_or(x, y, 0, row_ground))) {
		text(x, y, s, n, fx, color);	/* (its cells written whole would be white) */
		return;
	}
	if ((fx && (fx != 1 || !text_fx_fast(1, 1))) || color != 1 || st < 0 || n <= 0 || (x & 7) ||
	    (heb_mode != HM_MAP && has_heb(s, n))) {
		text(x, y, s, n, fx, color);
		return;
	}
	if (st == 0) {		/* the first draw is the VDI's, then checked */
		vc_text(0, 1);
	}
	text_plain(vh, x, y, s, n);
	if (fx) {
		/* text_fx draws a character again by the VDI where TOS's bold
		   smears into the clip's first column: in black, plain, as
		   text() has them */
		vc_text(0, 1);
		text_fx(vh, x, y, s, n, 1, 1);	/* (a TT's own TOS: struck twice, common's text_self_or_bad) */
		vswr_mode(vh, 2);	/* as text(): text_fx may leave it replace */
	}
	if (row_grey)
		ground_or(x, y, n * cw + (fx ? 1 : 0), row_ground);
}

/* draw a string that may contain Hebrew in visual order; a right-to-left
 * string is right-aligned to `right` when that's given. Returns the x used.
 * white: on a ground just filled white, by text_white */
static short text_bidi_on(short x, short y, const char *s, short n, short fx, short color, short right, short white)
{
	static char vis[BIDI_MAX];
	short rtl;
	if (n <= 0 || !bidi_has_rtl(s, n)) {
		if (white)
			text_white(x, y, s, n, fx, color);
		else
			text(x, y, s, n, fx, color);
		return x;
	}
	if (n > BIDI_MAX)
		n = BIDI_MAX;
	rtl = bidi_is_rtl(s, n);
	bidi_visual(s, n, rtl, vis);
	if (rtl && right > 0 && right - n * cw > x)
		x = right - n * cw;
	if (white)
		text_white(x, y, vis, n, fx, color);
	else
		text(x, y, vis, n, fx, color);
	return x;
}

static short text_bidi(short x, short y, const char *s, short n, short fx, short color, short right)
{
	return text_bidi_on(x, y, s, n, fx, color, right, 0);
}

/* the pens of TOS's standard colors (red 2 to dark gray 9), as the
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

/* EChat's own colors (5.1, decided 16 Dec 2026), after the family's six
   (theme.h; the guidelines 5.2): theme_init gives each a pen, with 256
   colors pens 16 up set to the RGB here (put back at exit and in
   crash_quit), with 16 the screen's own pen nearest want16 (a TT's 9 to 14
   are light where a Falcon's are dark). The family's blue (P_SEL) is also
   the unread badge, Send, a reply's quote bar and an avatar; the read
   check marks' green an avatar too. Pane to ink are for 256 colors only */
enum {
	P_TICK = P_BASE,	/* the read check marks; an avatar */
	P_AV_RED, P_AV_MAG, P_AV_CYAN, P_AV_OLIVE,	/* the avatars' other four */
	P_PANE,			/* the chat pane's ground (256) */
	P_THEIRS, P_YOURS,	/* the bubbles' grounds (256) */
	P_DAY,			/* a day heading's pill (256) */
	P_INK,			/* the times and quoted words in a bubble (256) */
	P_END
};

static const THEME_ROLE echat_roles[P_END - P_BASE] = {
	{ {   0, 533,   0 }, {   0, 667,   0 }, 1, 1 },	/* P_TICK: #008800 */
	{ { 733, 110, 110 }, { 667,   0,   0 }, 1, 1 },	/* P_AV_RED */
	{ { 600, 100, 600 }, { 667,   0, 667 }, 1, 1 },	/* P_AV_MAG */
	{ {   0, 467, 533 }, {   0, 667, 667 }, 1, 1 },	/* P_AV_CYAN */
	{ { 533, 467,   0 }, { 667, 667,   0 }, 1, 1 },	/* P_AV_OLIVE */
	{ { 863, 902, 949 }, { 1000, 1000, 1000 }, 0, 0 },	/* P_PANE: #DCE6F2 */
	{ { 1000, 1000, 1000 }, { 1000, 1000, 1000 }, 0, 0 },	/* P_THEIRS: white */
	{ { 784, 902, 788 }, { 733, 733, 733 }, 0, 0 },	/* P_YOURS: #C8E6C9 */
	{ { 400, 467, 580 }, { 533, 533, 533 }, 1, 0 },	/* P_DAY: #66778F, white on it 4.6:1 */
	{ { 333, 333, 333 }, {   0,   0,   0 }, 1, 0 },	/* P_INK: #555555, 5.3:1 on yours */
};

/* the chat pane's ground: P_PANE with 256 colors, else white (pane_tint) */
static short pane_pen;

/* the bubbles' grounds (5.1): theirs [0] and yours [1], and the gray of
   their times, check marks and quoted lines. With 16 colors both VDI 8, the
   palest there is, and the times black (VDI 9 on it can't be read). With
   256 (decided 16 Dec 2026) theirs white and yours pale green on the pane's
   pale blue-gray, the times #555555: the theme's pens (above) */
/* (bub_pen, bub_ink: above, with text_white) */

/* a color's relative luminance (WCAG's), x 10000, from the VDI's 0..1000:
   a channel's curve at every 100, straight between */
static long grey_lum(short v)
{
	static const short l[11] = { 0, 100, 331, 732, 1329, 2140, 3185, 4480, 6038, 7874, 10000 };
	short i = v / 100;
	if (v <= 0)
		return 0;
	if (i >= 10)
		return 10000;
	return l[i] + (long)(l[i + 1] - l[i]) * (v - i * 100) / 100;
}

static long pen_lum(short p)
{
	short c[3];
	vq_color(vh, p, c);
	return (2126L * grey_lum(c[0]) + 7152L * grey_lum(c[1]) + 722L * grey_lum(c[2])) / 10000;
}

/* white against pen p: 3:1 or more (WCAG's for marks and large letters) */
static short reads_on_white(short p)
{
	return (10000L + 500) * 10 >= (pen_lum(p) + 500) * 30;
}

/* the theme's roles for EChat (after planes): with 16 colors a role that
   must be read on white (the check marks) or carry white letters (the avatars)
   but whose pen is too light for it (3:1: a Falcon's dark cyan and dark
   yellow are 2.8 and 2.5, a TT's green 1.4) takes black, P_TEXT (the dark
   gray reads under white letters, but a sender's name in it not on a
   bubble's gray); the check marks keep their two marks, an avatar its letter
   (5.2: never color alone) */
void statbar_colours(short ground, short ink_pen) __attribute__((weak));

static void echat_theme(void)
{
	short i;
	theme_init(ncolors >= 16, echat_roles, P_END - P_BASE);
	/* the status bar blue with white words (decided 16 Dec 2026), where common has statbar_colours
	   (the patch in the notes; weak, so until then the bar keeps the family's gray) */
	if (statbar_colours)
		statbar_colours(colour ? pen[P_SEL] : -1, 0);
	pane_pen = 0;
	bub_pen[0] = bub_pen[1] = tos_pen[8];
	bub_ink = 1;
	if (!colour)
		return;
	if (ncolors >= 256 && planes == 8) {	/* (past 8 planes the pens are not set: the 16 colors' look) */
		pane_pen = pen[P_PANE];
		bub_pen[0] = pen[P_THEIRS];
		bub_pen[1] = pen[P_YOURS];
		bub_ink = pen[P_INK];
	} else if (planes < 8)
		for (i = P_TICK; i <= P_AV_OLIVE; i++)
			if (!reads_on_white(pen[i]))
				pen[i] = pen[P_TEXT];
	NF_LINE("ECHAT pens sel %d tick %d av %d %d %d %d pane %d bubbles %d %d ink %d day %d\n", pen[P_SEL], pen[P_TICK],
		pen[P_AV_RED], pen[P_AV_MAG], pen[P_AV_CYAN], pen[P_AV_OLIVE], pane_pen, bub_pen[0], bub_pen[1], bub_ink,
		pen[P_DAY]);
}

/* the six colors of the avatars and of a group's senders (5.1): the
   family's blue and the check marks' green among them */
static short av_pen(unsigned short k)
{
	static const unsigned char r[6] = { P_AV_RED, P_TICK, P_SEL, P_AV_CYAN, P_AV_MAG, P_AV_OLIVE };
	return pen[r[k % 6]];
}

/* the selection bar: the family's one selection color (theme.c, D42),
   black in monochrome and four colors (theme's color is 0 there) */
static short sel_pen(void)
{
	return colour ? pen[P_SEL] : 1;
}

static short accent(void)
{
	return ncolors >= 4 ? tos_pen[2] : 1;	/* red where we have color, else black */
}

/* code blocks in blue, as on claude.ai; four colors have no blue */
static short code_colour(void)
{
	return ncolors >= 16 ? tos_pen[4] : ncolors >= 4 ? tos_pen[3] : 1;
}

/* inline code: red, the standard colors' nearest to claude.ai's
   burgundy, or underlined in black and white */
static short inl_colour(void)
{
	return ncolors >= 4 ? tos_pen[2] : 1;
}

static short inl_fx(void)
{
	return ncolors >= 4 ? 0 : 8;
}

/* bitmaps for ring(): the filled part and the track, one bit per pixel */
#define MK_W 4				/* words per row: up to 64 pixels */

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

/* a round shape filled in pen p, w x h at x, y: its ends half circles (a
   circle when w == h; a pill when wider), 5.1's avatars, unread badges and
   day headings (decided 16 Dec 2026). One raster copy of TOS's or NVDI's,
   transparent, from a one-bit mask made by the CPU and kept for the next
   of the same size: a VDI call each, as a box is, where the VDI's rounded
   box is a polygon of many. With s (n letters) and on TOS's own screen
   (text_sys_form), the letters cut out of it, centered: the ground under
   it shows through them (white letters on a white row, the blue's on the
   chosen row), the shape and its words one call; 1 then, else 0 (the
   caller draws the words) */
#define SH_W 20				/* words per row: up to 320 pixels */
#define SH_H 40
static unsigned short sh_mask[SH_W * SH_H], sh_cut[SH_W * SH_H];
/* the ends' insets by row, for the three heights in use (avatar, badge,
   pill), worked out once: the 68000's multiply is a short's, and a row's
   mask is words set whole, not a pixel at a time (a chat opened, 0.7's
   profile: the first version's per-pixel mask and long multiplies were
   40 ms of it) */
static struct { short h; unsigned char in[SH_H]; } sh_in[3];
static short sh_next;

static const unsigned char *shape_insets(short h)
{
	short i, j;
	for (i = 0; i < 3; i++)
		if (sh_in[i].h == h)
			return sh_in[i].in;
	i = sh_next;
	sh_next = (short)((sh_next + 1) % 3);
	sh_in[i].h = h;
	for (j = 0; j < h; j++) {
		short dy = (short)(2 * j + 1 - h), q = (short)(h * h - dy * dy), sq = 0;	/* (half pixels: the radius h / 2) */
		while ((short)((sq + 1) * (sq + 1)) <= q)
			sq++;			/* the half chord */
		sh_in[i].in[j] = (unsigned char)((h - sq + 1) / 2);	/* the end's inset this row */
	}
	return sh_in[i].in;
}

/* the avatars' masks, kept: a letter's disc is the same each time a row is
   drawn (a chat opened redraws the list's ten rows), 24 of up to 32 x 24 */
#define AV_SLOTS 24
static struct { short w, h; char c; unsigned short m[24 * 2]; } av_cache[AV_SLOTS];
static short av_next;

static short blit_shape(short x, short y, short w, short h, short p, const char *s, short n)
{
	MFDB src, dst;
	short pxy[8], colors[2], cut, j, words, stride, hit = 0;
	unsigned short *buf;
	const unsigned char *in, *f = s && n > 0 && ch == 16 ? text_sys_form(16) : 0;
	if (w > SH_W * 16)
		w = SH_W * 16;
	if (h > SH_H)
		h = SH_H;
	if (w < h)
		w = h;
	if (w <= 0 || h <= 0)
		return 0;
	cut = f && n * 8 <= w && h >= 16;	/* the letters cut out as the shape is made: one buffer */
	buf = cut ? sh_cut : sh_mask;
	words = stride = (short)((w + 15) >> 4);	/* its rows packed: the VDI is given only what it copies */
	if (cut && n == 1 && w <= 32 && h <= 24) {
		short i;
		for (i = 0; i < AV_SLOTS && !hit; i++)
			if (av_cache[i].w == w && av_cache[i].h == h && av_cache[i].c == *s) {
				buf = av_cache[i].m;
				hit = 1;
			}
		if (!hit) {
			i = av_next;
			av_next = (short)((av_next + 1) % AV_SLOTS);
			av_cache[i].w = w;
			av_cache[i].h = h;
			av_cache[i].c = *s;
			buf = av_cache[i].m;
		}
	}
	if (!hit) {
		in = shape_insets(h);
		for (j = 0; j < h; j++) {
			unsigned short *m = buf + j * stride;
			short a = in[j], e = (short)(w - 1 - in[j]), wa = (short)(a >> 4), we = (short)(e >> 4), k;
			for (k = 0; k < words; k++)
				m[k] = 0;
			if (wa == we)
				m[wa] = (unsigned short)((0xFFFFu >> (a & 15)) & (0xFFFFu << (15 - (e & 15))));
			else {
				m[wa] = (unsigned short)(0xFFFFu >> (a & 15));
				for (k = (short)(wa + 1); k < we; k++)
					m[k] = 0xFFFF;
				m[we] = (unsigned short)(0xFFFFu << (15 - (e & 15)));
			}
		}
		if (cut) {
			/* the letters' pixels out of it, a glyph's byte against the row's words at once */
			short k, lx = (short)((w - n * 8) / 2), ly = (short)((h - 16) / 2);
			for (j = 0; j < 16; j++) {
				unsigned short *m = buf + (ly + j) * stride;
				for (k = 0; k < n; k++) {
					unsigned short g = f[j * 256 + (u8)s[k]];
					short at = (short)(lx + k * 8), sh = (short)(8 - (at & 15));
					if (!g)
						continue;
					if (sh >= 0)
						m[at >> 4] &= (unsigned short)~(g << sh);
					else {
						m[at >> 4] &= (unsigned short)~(g >> -sh);
						m[(at >> 4) + 1] &= (unsigned short)~(g << (16 + sh));
					}
				}
			}
		}
	}
	memset(&src, 0, sizeof(src));
	memset(&dst, 0, sizeof(dst));
	src.fd_addr = buf;
	src.fd_w = words * 16;
	src.fd_h = h;
	src.fd_wdwidth = words;
	src.fd_nplanes = 1;
	pxy[0] = 0;
	pxy[1] = 0;
	pxy[2] = w - 1;
	pxy[3] = h - 1;
	pxy[4] = x;
	pxy[5] = y;
	pxy[6] = x + w - 1;
	pxy[7] = y + h - 1;
	colors[0] = p;
	colors[1] = 0;
	vrt_cpyfm(vh, 2, pxy, &src, &dst, colors);
	return cut;
}

/* the list's own scroll bar (guideline 5.1): AES objects from
   common/ui/panebar.c at the sidebar's right, from the line under the
   list's heading down to the status lines; the rows end left of it */
static PANEBAR lbar;

/* the status bar placed at the window's foot: drawn whole by the next
   redraw, the words and ribbon as they are then */
static void place_bar(void)
{
	statbar_place(&sbar, win, wx, status_y, ww);
}

static short n_on(void)
{
	short i, n = 0;
	for (i = 0; i < nsvc; i++)
		n += svc[i].on;
	return n;
}

static void layout(void)
{
	short min_sb = 18 * cw, max_sb = 30 * cw, r, av, wl;

	for (r = 0; r < SHOWN_MAX; r++)		/* the pane moves: all of it drawn */
		shown[r].off = -1;
	/* the rail: color screens of 640 pixels or more, with two services on; none on monochrome and
	   small screens, where the Service menu does its work */
	rail_w = colour && ncolors >= 16 && ww >= 60 * cw && n_on() >= 2 ? RAIL_W : 0;
	lstx = wx + rail_w;
	wl = ww - rail_w;		/* the width the list and the chat share */

	/* the list's rows two lines each (DESIGN 5.1); in color an avatar
	   before them (draw_sidebar), the list that much wider */
	lrow_h = 2 * ch + (ch >= 16 ? 6 : 3);
	av = colour ? on_byte(lstx + lrow_h, lstx + cw) - on_byte(lstx + cw, lstx) : 0;
	min_sb += av;
	max_sb += av;

	if (sb_hidden) {
		sb_w = -1;		/* the chat from the window's left edge */
	} else if (sb_user) {
		sb_w = sb_user;
		if (sb_w > wl - 34 * cw)
			sb_w = wl - 34 * cw;
		if (sb_w < 14 * cw)
			sb_w = 14 * cw;
	} else {
		sb_w = wl * 3 / 10 + av;
		if (sb_w < min_sb)
			sb_w = min_sb;
		if (sb_w > max_sb)
			sb_w = max_sb;
		if (ww < 56 * cw)
			sb_w = 16 * cw;
		sb_w -= sb_w % cw;
		if (colour && ((lstx + sb_w + 1 - pb_width()) & 15) + pb_width() > 32)
			sb_w += cw;	/* the list's bar over two 16-pixel groups of the screen, not three: panebar's quick way (the avatars moved it) */
	}

	row_h = ch + (ch >= 16 ? 4 : 2);
	title_h = ch + (ch >= 16 ? 8 : 4);
	input_h = in_rows * ch + (ch >= 16 ? 10 : 6) + (reply_id[0] ? ch + 2 : 0);	/* "Reply to" over it (5.1) */

	px = lstx + sb_w + 1;
	pw = wl - sb_w - 1;

	tx = on_byte(px + cw, px);
	tw = px + pw - cw - tx;
	sx = on_byte(lstx + cw, lstx);
	ty = wy + title_h + 2;
	status_y = wy + wh - statbar_height();	/* the status bar's top line */
	place_bar();
	th = status_y - wy - title_h - input_h - 4;
	cols = tw / cw;
	if (cols < 10)
		cols = 10;
	bub_cols = (short)(((long)pw * 78 / 100 - 16) / cw);
	if (bub_cols < 8)
		bub_cols = 8;
	pane_fit();
	NF_LINE("ECHAT pane %d %d %d %d\n", px, ty, pw, th);	/* (the window rig's: the chat's pane) */
	if (nf_on) {		/* (the rig's: the rail's squares, and where the list's rows are) */
		short i, k = 0;
		NF_LINE("ECHAT rail %d\n", rail_w);
		for (i = 0; rail_w && i < nsvc; i++)
			if (svc[i].on) {
				NF_LINE("ECHAT rail square %s %d %d 34 34\n", svc[i].net->name, wx + (RAIL_W - 34) / 2, rail_y(k));
				k++;
			}
	}

	/* the list's heading on the title's row, its rows under it */
	list_y = wy + title_h + 3;
	list_rows = (status_y - list_y) / lrow_h;
	if (list_rows < 1)
		list_rows = 1;
	/* the bar's own frame is the lines the list meets: the sidebar's
	   edge, the line over the list and the status bar's top line (the
	   guidelines, 5.7: one line, never two side by side) */
	NF_LINE("ECHAT list at %d %d %d %d\n", lstx, list_y, sb_w, lrow_h);	/* (the rig's: where the rows are) */
	lbar.r.w = pb_width();
	lbar.r.x = lstx + sb_w + 1 - lbar.r.w;
	lbar.r.y = wy + title_h;
	lbar.r.h = status_y - lbar.r.y + 1;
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
	lbar.total = nvis;
	lbar.shown = list_rows;
	lbar.top = list_top;
	return &lbar;
}

/* gray words (DESIGN 5.1: times, service lines, the muted mark): the
   family's P_DIM where the screen has 16 colors or more, else thinned
   to a dark gray (text()'s fx 2) */
static void grey_text(short x, short y, const char *s, short n)
{
	text(x, y, s, n, 2, 1);
}

/* a count on a round badge ending at xr (the list's unread badge): its width */
static char *put_num(char *p, u16 v);
static short draw_badge(short xr, short y, long n, short ground)
{
	char u[8];
	short un, bw, bx;
	*put_num(u, (u16)(n > 9999 ? 9999 : n)) = 0;
	un = (short)strlen(u);
	bw = (short)(un * cw + cw);
	if (bw < ch)
		bw = ch;
	bx = (short)(xr + 1 - bw);
	if (!blit_shape(bx, y, bw, ch, ground, u, un))
		text(bx + (bw - un * cw) / 2, y, u, un, 0, 0);
	return bw;
}

/* a small triangle, 7 wide: pointing down (open: a category, the picker) or right (folded), its
   top left at x, y */
static void tri(short x, short y, short down, short pen_)
{
	short j;
	for (j = 0; j < 4; j++) {
		if (down)
			line(x + j, y + j, x + 6 - j, y + j, pen_);
		else
			line(x + j, y + j, x + j, y + 6 - j, pen_);
	}
}

/* the list's heading's words: white on the blue in color, black on white in monochrome */
static void head_text(short x, short y, const char *s_, short n)
{
	if (colour)
		text(x, y, s_, n, 1, 0);
	else
		text_white(x, y, s_, n, 1, 1);
}

static short svc_unread(short sv);

/* the heading's words: the guild shown (a service with servers), else the service's own name where
   several are on, else "Chats" (0.7's) */
static const char *list_head(void)
{
	if (act_svc >= 0 && act_svc < nsvc && svc_tree[act_svc] && sel_gi[act_svc] > 0)
		return gdt[sel_gi[act_svc] - 1].name;
	if (n_on() >= 2 && act_svc >= 0 && act_svc < nsvc)
		return svc[act_svc].net->title;
	return list_title;
}

/* the list shown has changed (scrolled, put in another order, another service or server): the pictures wanted are
   asked for again for the rows now in view and the title bar, and the wants that are not repeated are dropped
   (icons_view), so that a scrolled-past picture is never fetched, and one in view waits its turn however long it is */
static void pic_view(void)
{
	short i, gi;
	if (!pic_show())
		return;
	icons_view();
	for (i = 0; i < list_rows && list_top + i < nvis; i++) {
		const ITEM *it = &items[list_top + i];
		if (!it->heading && it->icon && lrow_h - 12 >= ICON_ROW)
			icons_get(it->svc, ICON_CHAT, it->id, it->icon, ICON_ROW, i);
	}
	gi = act_svc >= 0 && act_svc < nsvc && svc_tree[act_svc] ? sel_gi[act_svc] : 0;
	if (gi > 0 && gdt[gi - 1].icon && gdt[gi - 1].gid[0])
		icons_get(act_svc, ICON_SERVER, gdt[gi - 1].gid, gdt[gi - 1].icon, ICON_HEAD, -1);
}

/* a tree's heading row (a category's or "direct messages"): a triangle, its name in bold, its
   unread count on a badge while it is folded, on a gray band; y as an item's */
static void draw_head_row(const ITEM *it, short x, short y, short lr)
{
	short y0 = y - 1, y1 = y + lrow_h - 3, ty = y0 + (y1 - y0 + 1 - ch) / 2, n = (short)strlen(it->label), k;
	short maxc = (lr + 1 - x) / cw - 3;
	fill(lstx + 1, y0, lr, y1, colour ? tos_pen[8] : 0);
	line(lstx + 1, y1, lr, y1, 1);
	tri(x + 1, y0 + (y1 - y0 - 3) / 2, !it->folded, 1);
	if (it->folded && it->agg > 0)
		maxc -= (short)((it->agg > 99 ? 4 : it->agg > 9 ? 3 : 2) + 1);
	k = n > maxc ? (maxc > 0 ? maxc : 0) : n;
	text(x + 10, ty, it->label, k, 1, 1);
	if (it->folded && it->agg > 0)
		draw_badge(lr - 2, ty, it->agg, colour ? pen[P_SEL] : 1);
}

/* a chat-list row's words, in its two lines (DESIGN 5.1): the name in
   bold and the time at the right, ClaudeST's diamond for a pinned chat
   before it; then the last message, the muted mark (the Atari's bell,
   0x0A) and the unread count. fg 0: the row is chosen, white on the
   selection's color; fast, on TOS's own screen in monochrome, black and
   the row turned over after (ClaudeST's way, scr_xor) */
static void draw_item_words(ITEM *it, short x, short y, short lr, short fg)
{
	short lmaxc = (lr + 1 - x) / cw, wn = strlen(it->when), n, un = 0, uc = 0, bw = 0, k, mn = it->muted ? 2 : 0;
	short y1 = y + (lrow_h - 2 * ch) / 2 - 1, y2 = y1 + ch;
	char u[8];

	if (wn > lmaxc / 2)
		wn = 0;
	/* each line only where the clip holds some of it: a scroll's frame
	   line or the bar's slider beside a row draws none of its words */
	if (!row_visible(y1, y1 + ch - 1))
		goto second;
	n = strlen(it->label);
	k = lmaxc - (wn ? wn + 1 : 0) - (it->pinned ? 2 : 0);
	if (n > k)
		n = k > 0 ? k : 0;
	text_bidi_on(x, y1, it->label, n, 1, fg, lr - 1 - (wn ? (wn + 1) * cw : 0) - (it->pinned ? 2 * cw : 0), fg);
	if (wn) {
		if (fg)
			grey_text(lr + 1 - wn * cw, y1, it->when, wn);
		else
			text(lr + 1 - wn * cw, y1, it->when, wn, 0, 0);
	}
	if (it->pinned) {
		/* DESIGN 5.1's star: pinned. The system font has no star, so it is
		   drawn, a row of pixels at a time (every other row in ST medium) */
		static const signed char star[9][4] = {
			{ 0, 0, 1, 0 }, { -1, 1, 1, 0 }, { -1, 1, 1, 0 }, { -4, 4, 1, 0 }, { -3, 3, 1, 0 },
			{ -2, 2, 1, 0 }, { -2, 2, 1, 0 }, { -3, -1, 1, 3 }, { -4, -3, 3, 4 }
		};
		short cx = lr + 1 - (wn ? wn + 1 : 0) * cw - cw + 3, cy = y1 + ch / 2, j, step = ch < 12 ? 2 : 1;
		short pen = fg ? accent() : 0;
		if (scr_cpu_wins()) {
			for (j = 0; j < 9; j += step) {
				short yy = cy + (j - 4) / step;
				line(cx + star[j][0], yy, cx + star[j][1], yy, pen);
				if (star[j][3])
					line(cx + star[j][2], yy, cx + star[j][3], yy, pen);
			}
		} else {
			/* the same rows as a bitmap put in transparent, one call of
			   TOS's for the star's eleven lines (each waits on a
			   Falcon's blitter) */
			static unsigned short m[9 * MK_W];
			short n = 0, d;
			memset(m, 0, sizeof(m));
			for (j = 0; j < 9; j += step, n++) {
				for (d = star[j][0]; d <= star[j][1]; d++)
					m[n * MK_W] |= (unsigned short)(0x8000u >> (d + 4));
				if (star[j][3])
					for (d = star[j][2]; d <= star[j][3]; d++)
						m[n * MK_W] |= (unsigned short)(0x8000u >> (d + 4));
			}
			blit_mask(m, 9, n, cx - 4, cy - 4 / step, 2, pen);
		}
	}
second:
	if (!row_visible(y2, y2 + ch - 1))
		return;
	if (it->unread > 0) {
		/* "(3)", bold; in color the count alone on a badge (below) */
		u[0] = '(';
		strcpy(put_num(u + 1, (u16)(it->unread > 9999 ? 9999 : it->unread)), ")");
		un = strlen(u);
		if (colour) {
			memmove(u, u + 1, --un);
			u[--un] = 0;
			bw = un * cw + cw;	/* (half a cell each side) */
			if (bw < ch)
				bw = ch;
		}
		uc = colour ? (bw + cw - 1) / cw : un;
		if (uc > lmaxc / 2)
			un = uc = 0;
	}
	n = strlen(it->preview);
	k = lmaxc - (uc ? uc + 1 : 0) - mn;
	if (n > k)
		n = k > 0 ? k : 0;
	text_bidi_on(x, y2, it->preview, n, it->muted ? 2 : 0, fg, lr - 1 - (uc ? (uc + 1) * cw : 0) - mn * cw, fg);
	if (it->muted) {
		short mx = lr + 1 - (uc ? uc + 1 : 0) * cw - 2 * cw;
		if (fg)
			grey_text(mx, y2, "\x0a", 1);
		else
			text(mx, y2, "\x0a", 1, 0, 0);
	}
	if (un && colour) {
		/* the unread count on a round badge (5.1, decided 16 Dec 2026):
		   white on the family's blue (gray while muted); on the chosen
		   row, the blue's on white */
		short bx = lr + 1 - bw, ground = !fg ? 0 : it->muted ? pen[P_DIM] : pen[P_SEL];
		if (!blit_shape(bx, y2, bw, ch, ground, u, un))
			text(bx + (bw - un * cw) / 2, y2, u, un, 0, !fg ? (it->muted ? pen[P_DIM] : pen[P_SEL]) : 0);
	} else if (un) {
		if (fg)
			text_white(lr + 1 - un * cw, y2, u, un, it->muted ? 2 : 1, fg);
		else
			text(lr + 1 - un * cw, y2, u, un, it->muted ? 2 : 1, fg);
	}
}

static void draw_sidebar(void)
{
	if (sb_hidden)
		return;

	short i, y;
	short x = sx, lr = lbar.r.x - 3, lmaxc = (lr + 1 - x) / cw;	/* the rows' right */
	/* in color a round avatar before each row (5.1, decided 16 Dec
	   2026), its words after it */
	short ad = lrow_h - 12, ax = lstx + 6, wx0 = colour ? on_byte(lstx + lrow_h, sx) : sx;

	/* white but under the list's bar, which objc_draw paints whole:
	   blanked first, the bar flashed as it scrolled. What the clip
	   doesn't touch isn't given to the VDI (a row's redraw: the boxes
	   beside the bar and the edge's line, each a call of TOS's for
	   nothing). In color the heading's row the family's blue (5.1,
	   decided 16 Dec 2026), across the bar's column: the same fills */
	if (colour) {
		fill_in(lstx, wy, lstx + sb_w - 1, wy + title_h - 1, pen[P_SEL]);
		fill_in(lstx, wy + title_h, lbar.r.x - 1, status_y - 1, 0);
	} else {
		fill_in(lstx, wy, lbar.r.x - 1, status_y - 1, 0);
		fill_in(lbar.r.x, wy, lstx + sb_w - 1, lbar.r.y - 1, 0);
	}
	fill_in(lbar.r.x, lbar.r.y + lbar.r.h, lstx + sb_w - 1, status_y - 1, 0);
	if (clip[0] <= lstx + sb_w && clip[2] >= lstx + sb_w)
		line(lstx + sb_w, wy, lstx + sb_w, status_y - 1, 1);

	/* the list's heading, on the title's row, where ClaudeST has its
	   brand: white on the blue in color */
	if (row_visible(wy, wy + title_h)) {
		const char *hd = list_head();
		short n = strlen(hd), right = 0, tw_ = 0;
		short ty_ = wy + (title_h - ch) / 2;
		char rt[12];
		/* the right: where several services are on and there is no rail, the service's letter and
		   its unread count ("D 5": DESIGN 15's Mono board); a triangle where the heading opens
		   a choice (a service with servers: its servers; else, with several on, the services) */
		if (n_on() >= 2 && act_svc >= 0) {
			short un = svc_unread(act_svc);
			char *q = rt;
			if (!rail_w) {
				*q++ = svc[act_svc].net->title[0];
				if (un > 0) {
					*q++ = ' ';
					q = put_num(q, (u16)(un > 999 ? 999 : un));
				}
			}
			*q = 0;
			tw_ = (short)strlen(rt);
			right = (short)(8 + (tw_ ? tw_ * cw + cw : 0));
		} else if (act_svc >= 0 && svc_tree[act_svc])
			right = 8;
		if (n > lmaxc - (right ? right / cw + 1 : 0))
			n = lmaxc - (right ? right / cw + 1 : 0);
		if (n < 0)
			n = 0;
		{
			/* a server's icon before its name (a service with servers, DESIGN-ICONS.md): 16 pixels in the 3
			   characters' place; the name is cut that much shorter when it needs the room */
			const void *gp = 0;
			short gi = act_svc >= 0 && act_svc < nsvc && svc_tree[act_svc] ? sel_gi[act_svc] : 0;
			if (gi > 0 && gdt[gi - 1].icon && gdt[gi - 1].gid[0] && title_h >= ICON_HEAD + 2 && lmaxc >= 12 && pic_show())
				gp = icons_get(act_svc, ICON_SERVER, gdt[gi - 1].gid, gdt[gi - 1].icon, ICON_HEAD, -1);
			if (gp) {
				short room = (short)(lmaxc - (right ? right / cw + 1 : 0) - 3);
				icons_gem_draw(gp, ICON_HEAD, x + (3 * cw - ICON_HEAD) / 2, wy + (title_h - ICON_HEAD) / 2);
				head_text((short)(x + 3 * cw), ty_, hd, n > room ? (room > 0 ? room : 0) : n);
			} else
				head_text(x, ty_, hd, n);
		}
		if (tw_)
			head_text(lbar.r.x - 3 - 8 - tw_ * cw - cw / 2, ty_, rt, tw_);
		if (right >= 8)
			tri(lbar.r.x - 3 - 7, wy + (title_h - 4) / 2, 1, colour ? 0 : 1);
		line(lstx, wy + title_h, lstx + sb_w - 1, wy + title_h, 1);
	}

	/* the chats, two lines a row; none where the clip is right of them
	   (the bar's slider moved) */
	for (i = 0; i < list_rows && list_top + i < nvis && clip[0] <= lr + 1; i++) {
		ITEM *it = &items[list_top + i];
		y = list_y + i * lrow_h;
		if (!row_visible(y - 2, y + lrow_h - 2))	/* the cursor's frame too */
			continue;
		if (it->heading) {
			if (!row_visible(y - 2, y + lrow_h - 2))
				continue;
			draw_head_row(it, x, y, lr);
			continue;
		}
		{
			short cur = cur_id[0] && it->svc == cur_svc && !strcmp(it->id, cur_id);
			short target = list_top + i == menu_target;
			short sel = menu_target >= 0 ? target : cur;
			short box[4];
			box[0] = lstx + 4;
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
				if (sel) {
					scr_xor(vh, box);
					vc_forget();
				}
			} else {
				if (sel)
					fill(box[0], box[1], box[2], box[3], sel_pen());
				if (colour && row_visible(y + (lrow_h - ad) / 2 - 2, y + (lrow_h + ad) / 2 - 2)) {
					/* the avatar: the chat's first letter, white on one
					   of six colors by its id (the chosen row's white
					   with a blue letter); never the color alone, its
					   letter tells it (5.2) */
					const char *c = it->id;
					unsigned short hsh = 0;
					short ay = y + (lrow_h - ad) / 2 - 2;
					char l;
					while (*c)
						hsh = (unsigned short)(hsh * 31 + (u8)*c++);
					c = it->label;
					while (*c == ' ')
						c++;
					l = *c ? *c : '?';
					if (l >= 'a' && l <= 'z')
						l = (char)(l - 'a' + 'A');
					/* the chat's own small picture, where it has one and it is in (DESIGN-ICONS.md): in place of the
					   letter, the disc's white ring round it on a chosen row; the letter until it is */
					const void *pic = it->icon && ad >= ICON_ROW && pic_show() ?
							  icons_get(it->svc, ICON_CHAT, it->id, it->icon, ICON_ROW, i) : 0;
					if (pic) {
						if (sel)
							blit_shape(ax, ay, ad, ad, 0, 0, 0);
						icons_gem_draw(pic, ICON_ROW, ax + (ad - ICON_ROW) / 2, ay + (ad - ICON_ROW) / 2);
					} else if (!blit_shape(ax, ay, ad, ad, sel ? 0 : av_pen(hsh), &l, 1))
						text(ax + (ad - cw) / 2, ay + (ad - ch) / 2, &l, 1, 0, sel ? pen[P_SEL] : 0);
				}
				draw_item_words(it, wx0, y, lr, sel ? 0 : 1);
			}
			if (!sel && cur) {
				/* the open chat, while another item is targeted */
				frame(box[0], box[1], box[2], box[3], 1);
			}
			/* an unread chat: a bar at its left edge (5.1), the
			   family's blue (theme's selection color), black in
			   monochrome; white over a chosen row */
			if (it->unread > 0)
				fill(lstx + 1, y - 1, lstx + 3, y + lrow_h - 3, sel ? 0 : colour ? pen[P_SEL] : 1);
		}
		if (list_top + i == lcur) {
			short x1 = lstx + 3, x2 = lr + 1, y1 = y - 2, y2 = y + lrow_h - 2;
			frame(x1, y1, x2, y2, 1);
		}
	}
	if (nvis == 0) {
		const char *e = online ? "No chats yet" : "Not connected";
		short n = strlen(e);
		if (n > lmaxc)
			n = lmaxc;
		y = list_y;
		text(x, y + (row_h - ch) / 2 - 1, e, n, 2, 1);
	}

	/* what of the bar the clip holds: a row drawn alone (a scroll's,
	   the cursor's) draws none of it */
	if (clip[2] >= lbar.r.x && row_visible(lbar.r.y, lbar.r.y + lbar.r.h - 1)) {
		GRECT c;
		c.x = clip[0];
		c.y = clip[1];
		c.w = clip[2] - clip[0] + 1;
		c.h = clip[3] - clip[1] + 1;
		pb_draw(list_bar(), &c);
	}
}

/* the service rail (DESIGN 15, layout A): a square for each service that is on, its first letter in
   white on the service's color (never the color alone), the active one in a heavy frame, its
   unread count on a red badge at the square's corner. Drawn under redraw's clip */
static short sq_pen(short i)
{
	return i == 0 ? pen[P_SEL] : i == 1 ? pen[P_AV_MAG] : av_pen((unsigned short)i);
}

/* the rail's unread count: white on a red box with a black edge, at a square's corner (a round
   badge's letters are cut out of it, so they'd be the square's color) */
static void rail_badge(short xr, short y, long n)
{
	char u[8];
	short un, bw, bx;
	*put_num(u, (u16)(n > 9999 ? 9999 : n)) = 0;
	un = (short)strlen(u);
	bw = (short)(un * cw + 6);
	if (bw < ch + 2)
		bw = (short)(ch + 2);
	bx = (short)(xr + 1 - bw);
	fill(bx, y, xr, y + ch + 1, accent());
	frame(bx, y, xr, y + ch + 1, 1);
	text(bx + (bw - un * cw) / 2, y + 1, u, un, 0, 0);
}

static void draw_rail(void)
{
	short i, k = 0, x = (short)(wx + (RAIL_W - 34) / 2);
	if (!rail_w)
		return;
	fill_in(wx, wy, wx + RAIL_W - 2, status_y - 1, tos_pen[8]);
	if (clip[2] >= wx + RAIL_W - 1 && clip[0] <= wx + RAIL_W - 1)
		line(wx + RAIL_W - 1, wy, wx + RAIL_W - 1, status_y - 1, 1);
	for (i = 0; i < nsvc; i++) {
		short y, un, act;
		char l;
		if (!svc[i].on)
			continue;
		y = rail_y(k++);
		if (!row_visible(y - 6, y + 34))
			continue;
		act = i == act_svc;
		fill(x, y, x + 33, y + 33, sq_pen(i));
		frame(x, y, x + 33, y + 33, 1);
		if (act) {
			frame(x + 1, y + 1, x + 32, y + 32, 1);
			frame(x + 2, y + 2, x + 31, y + 31, 1);
		}
		l = svc[i].net->title[0];
		if (l >= 'a' && l <= 'z')
			l = (char)(l - 32);
		text(x + (34 - cw) / 2, y + (34 - ch) / 2, &l, 1, 1, 0);
		un = svc_unread(i);
		if (un > 0)
			rail_badge(wx + RAIL_W - 3, y - 4, un);
	}
}

static void text_font_as(short id, short w, short h);

static void draw_title(void)
{
	short n = strlen(chat_title), maxc = pw / cw - 2, xr = px + pw;
	short ty0 = wy + (title_h - ch) / 2, badge = hebrew_kbd ? 4 : 0;
	const char *t = notice[0] ? notice : !cur_id[0] ? 0 : cur_group ? "group" : cur_channel ? "channel" : 0;
	short tl = t ? strlen(t) : 0;

	/* in color the family's blue, the words white (5.1, decided 16 Dec
	   2026): as the list's heading */
	fill(px, wy, px + pw - 1, wy + title_h, colour ? pen[P_SEL] : 0);
	maxc -= badge;
	title_cut = n > maxc;
	title_xr = xr - badge * cw;
	if (n > maxc)
		n = maxc;
	/* a passing notice that would not fit beside the title takes the room from it (all of it when under 6
	   letters would be left): it is there for a few seconds, the chat's name is in the list and its tooltip */
	if (notice[0] && tl > maxc - n - 1 && tl < maxc) {
		n = maxc - tl - 1;
		if (n < 6)
			n = 0;
		title_cut = 1;
	}
	text_bidi_on(tx, ty0, chat_title, n, 1, colour ? 0 : 1, 0, !colour);
	/* a passing notice, else "group" or "channel", right-aligned in gray
	   (in color white, not bold): whole, or not at all */
	if (t && tl <= maxc - n - 1) {
		if (colour)
			text(title_xr - (tl + 1) * cw, ty0, t, tl, 0, 0);
		else
			grey_text(title_xr - (tl + 1) * cw, ty0, t, tl);
	}
	/* the keyboard types Hebrew: the family's badge at the right end of
	   the window's info line, here the chat's header (5.8; common's
	   hebrew_badge_right; nothing while it is off) */
	hebrew_badge_right(vh, px + 1, wy + 1, pw - 2, title_h - 2, colour ? 0 : 1);
	line(px, wy + title_h, px + pw - 1, wy + title_h, 1);
}

/* the message whose paragraphs hold tb's offset off, else -1 */
static short msg_at_last;		/* (the last found: a row asks for its message a few times) */

static short msg_at(long off)
{
	short lo = 0, hi = nmsg - 1;
	if (msg_at_last < nmsg && off >= msgs[msg_at_last].beg) {
		/* (the rows asked down the pane: this one's, the gap after it,
		   or the next one's) */
		if (off < msgs[msg_at_last].end)
			return msg_at_last;
		if (msg_at_last + 1 < nmsg && off < msgs[msg_at_last + 1].beg)
			return -1;
		if (msg_at_last + 1 < nmsg && off < msgs[msg_at_last + 1].end)
			return ++msg_at_last;
	}
	while (lo <= hi) {
		short m = (lo + hi) / 2;
		if (off < msgs[m].beg)
			hi = m - 1;
		else if (off >= msgs[m].end)
			lo = m + 1;
		else
			return msg_at_last = m;
	}
	return -1;
}

static int id_cmp(const char *a, const char *b);

/* a message's last line: its time at the right in gray (5.1), and yours
   checked: \x08 (the Atari's check mark) sent, two read */
static void draw_photo_row(short li, short y);
static void ph_flush(void);
static short ph_defer;

static void draw_time(short li, short y)
{
	short m = msg_at(lines[li].off), n, read = 0;
	char t[TIMEW + 1];
	DT d;
	if (m < 0 || (li + 1 < nlines && lines[li + 1].off < msgs[m].end))
		return;
	ct_split(zone ? tz_to_local(zone, (CTIME)(msgs[m].time / 60)) : (CTIME)(msgs[m].time / 60), &d);
	snprintf(t, sizeof(t), "%02d:%02d", d.hour, d.min);
	if (msgs[m].flags & ECN_MSG_OUT) {
		read = !(msgs[m].flags & ECN_MSG_SENDING) &&
		       ((msgs[m].flags & ECN_MSG_READ) || (read_upto[0] && id_cmp(msgs[m].id, read_upto) <= 0));
		strcat(t, msgs[m].flags & ECN_MSG_SENDING ? "" : read ? " \x08\x08" : " \x08");
	}
	n = strlen(t);
	if (msgs[m].bx2 > msgs[m].bx1 && ncolors >= 16 && read && colour) {
		/* read: the two check marks green (5.1, decided 16 Dec 2026), the
		   time in the bubble's gray; sent's one check mark as the time */
		ink_text(msgs[m].bx2 - 7 - n * cw, y, t, n - 2);
		text(msgs[m].bx2 - 7 - 2 * cw, y, t + n - 2, 2, 0, pen[P_TICK]);
	} else if (msgs[m].bx2 > msgs[m].bx1 && ncolors >= 16)	/* in its bubble, at the bottom right, its gray (bub_ink) */
		ink_text(msgs[m].bx2 - 7 - n * cw, y, t, n);
	else if (msgs[m].bx2 > msgs[m].bx1)
		grey_text(msgs[m].bx2 - 7 - n * cw, y, t, n);
	else
		grey_text(tx + (cols - TIMEW) * cw, y, t, n);
}

/* what a row shows beyond its text (draw_text's diff): whose message it
   is (a photo's box is the same text for every photo), and on its last
   line the time and the check marks draw_time draws; 0 for a row of no message */
static u16 row_meta(short li)
{
	short m;
	const char *c;
	u16 h;
	if (li < nlines && (lines[li].kind & L_TYPE) == L_GAP) {
		/* a gap: the bubbles above and below it, whose edges it holds */
		short k;
		h = 7;
		for (k = -1; k <= 1; k += 2)
			if (li + k >= 0 && li + k < nlines && (m = msg_at(lines[li + k].off)) >= 0)
				h = (u16)((h << 5 | h >> 11) ^ msgs[m].bx1 ^ (msgs[m].bx2 << 2) ^ msgs[m].bpen ^
					  (msgs[m].flags & ECN_MSG_OUT) ^ (k << 9));
		return h;
	}
	if (li >= nlines || (m = msg_at(lines[li].off)) < 0)
		return 0;
	h = 1;
	for (c = msgs[m].id; *c; c++)
		h = (u16)((h << 3 | h >> 13) ^ (u8)*c);
	h = (u16)((h << 4 | h >> 12) ^ msgs[m].bx1 ^ (msgs[m].bx2 << 3) ^ msgs[m].bpen);
	if (li + 1 >= nlines || lines[li + 1].off >= msgs[m].end) {
		short read = (msgs[m].flags & ECN_MSG_READ) || (read_upto[0] && id_cmp(msgs[m].id, read_upto) <= 0);
		h = (u16)((h << 5 | h >> 11) ^ (u16)(msgs[m].time / 60) ^ (u16)((msgs[m].time / 60) >> 16));
		h = (u16)((h << 3 | h >> 13) ^ (msgs[m].flags & (ECN_MSG_OUT | ECN_MSG_SENDING)) ^ (read ? 0x80 : 0x40));
	}
	return h ? h : 1;
}

/* a group's sender's color (5.1): one of six by the name, the same name
   always the same; black where there are too few (and underlined) */
static short sender_pen(const char *name, short n)
{
	unsigned short h = 0;
	if (!colour)
		return 1;
	while (n-- > 0)
		h = (unsigned short)(h * 31 + (u8)*name++);
	return av_pen(h);
}

/* a message's bubble (5.1, decided 15 and 16 Dec 2026), the part of it
   between the screen's lines ya and yb, from top to bot (the gaps' lines
   hold its ends; a text row's are past them). In color both sides'
   filled gray with no edge (bub_pen: bubble_ground); with fewer colors
   white with a black edge rounded at its corners, and yours a 2-pixel
   shadow at the right and the bottom. No text is ever drawn over a
   pattern */
/* a box of a bubble's: black and white as fill() does them (the CPU's
   on TOS's own screen), a color by the VDI with its attributes set once a
   band (bubble_band: each fill() set them again, two more traps a box) */
static short bf_pen;
static void photo_size(const MSG *m, short *w, short *h);
/* a photo's box in the band (bubble_band): its ground not filled under the
   picture, which covers it (yours' gray, 260 pixels a row wasted) */
static short hole_x1, hole_x2, hole_y1, hole_y2 = -1;

static void bf_box(short x1, short y1, short x2, short y2, short pen)
{
	short p[4];
	if (x1 > x2 || y1 > y2)
		return;
	if (pen == 0 || pen == 1) {
		fill(x1, y1, x2, y2, pen);
		bf_pen = -1;		/* (fill sets the VDI's attributes its own way) */
		return;
	}
	vc_fill(pen);
	bf_pen = pen;
	p[0] = x1;
	p[1] = y1;
	p[2] = x2;
	p[3] = y2;
	vr_recfl(vh, p);
}

/* a bubble in color (5.1, decided 16 Dec 2026): its ground alone, no
   edge, from top to bot, a pixel off each end of its first and last rows
   for its corners; around its photo's box (hole_*), which the photo
   covers. The rows ya..yb of it */
static void bubble_ground(short m, short ya, short yb, short top, short bot)
{
	short x1 = msgs[m].bx1, x2 = msgs[m].bx2, g = bub_pen[(msgs[m].flags & ECN_MSG_OUT) != 0], a, b;
	bf_pen = -1;
	if (top >= ya && top <= yb)
		bf_box(x1 + 1, top, x2 - 1, top, g);
	a = ya > top + 1 ? ya : top + 1;
	b = yb < bot - 1 ? yb : bot - 1;
	if (a <= b && hole_y2 >= a && hole_y1 <= b) {
		short ha = hole_y1 > a ? hole_y1 : a, hb = hole_y2 < b ? hole_y2 : b;
		bf_box(x1, a, x2, ha - 1, g);
		bf_box(x1, hb + 1, x2, b, g);
		bf_box(x1, ha, hole_x1 - 1, hb, g);
		bf_box(hole_x2 + 1, ha, x2, hb, g);
	} else if (a <= b)
		bf_box(x1, a, x2, b, g);
	if (bot >= ya && bot <= yb)
		bf_box(x1 + 1, bot, x2 - 1, bot, g);
}

static void bubble_band(short m, short ya, short yb, short top, short bot)
{
	short x1 = msgs[m].bx1, x2 = msgs[m].bx2, ew = msgs[m].bew, ep = msgs[m].bpen;
	short mine = (msgs[m].flags & ECN_MSG_OUT) != 0, a, b;
	if (ncolors >= 16) {
		bubble_ground(m, ya, yb, top, bot);
		return;
	}
	bf_pen = -1;
	if (mine) {		/* the shadow: right, then bottom */
		a = ya > top + 2 ? ya : top + 2;
		b = yb < bot + 2 ? yb : bot + 2;
		if (a <= b)
			bf_box(x2 + 1, a, x2 + 2, b, 1);
		a = ya > bot + 1 ? ya : bot + 1;
		if (a <= b)
			bf_box(x1 + 2, a, x2 + 2, b, 1);
	}
	if ((top >= ya && top <= yb) || (bot >= ya && bot <= yb)) {
		/* an end (in a gap's band): its edge one polyline round its
		   corners (the VDI's diagonal step is the corner's pixel) */
		short e, pts[12], t = top >= ya && top <= yb, ye = t ? (yb < bot ? yb : bot) : (ya > top ? ya : top);
		short ed = t ? top : bot, s1 = t ? 1 : -1;	/* the edge's line, and inward */
		vc_line(ep);
		for (e = 0; e < ew; e++) {
			pts[0] = x1 + e;
			pts[1] = ye;
			pts[2] = x1 + e;
			pts[3] = ed + s1 * (2 + e);
			pts[4] = x1 + 2 + e;
			pts[5] = ed + s1 * e;
			pts[6] = x2 - 2 - e;
			pts[7] = ed + s1 * e;
			pts[8] = x2 - e;
			pts[9] = ed + s1 * (2 + e);
			pts[10] = x2 - e;
			pts[11] = ye;
			v_pline(vh, 6, pts);
		}
		return;
	}
	/* the inside: the sides */
	a = ya > top + 2 ? ya : top + 2;
	b = yb < bot - 2 ? yb : bot - 2;
	if (a > b)
		return;
	bf_box(x1, a, x1 + ew - 1, b, ep);
	bf_box(x2 - ew + 1, a, x2, b, ep);
}

/* the message whose bubble line li is in, else -1 */
static short bubble_of(short li)
{
	short m;
	if (li < 0 || li >= nlines || (lines[li].role != 'A' && lines[li].role != 'U') ||
	    (lines[li].kind & (L_TYPE | L_CENTRE)) == L_GAP || (lines[li].kind & L_CENTRE))
		return -1;
	m = msg_at(lines[li].off);
	return m >= 0 && msgs[m].bx2 > msgs[m].bx1 ? m : -1;
}

/* a gap between bubbles (L_GAP, h pixels at y): the bottom of the bubble
   above (its padding, 4 pixels with its edge) and the top of the one below */
static void draw_gap(short li, short y, short h, short done)
{
	short m = bubble_of(li - 1);
	if (m >= 0 && !(done & 1))
		bubble_band(m, y, y + h - 1, -32000, y + 3);
	m = bubble_of(li + 1);
	if (m >= 0 && !(done & 2))
		bubble_band(m, y, y + h - 1, y + h - 4, 32000);
}

/* a whole bubble, from top to bot (its edge's lines), at once (draw_text,
   when all its rows and its gaps are drawn whole): its outline one closed
   polyline, its ground and shadow a few boxes (each row's part of it was
   some of the VDI's fills each: a window drawn whole, 25 ms more of a
   stock Falcon's than without bubbles) */
static void bubble_whole(short m, short top, short bot)
{
	short x1 = msgs[m].bx1, x2 = msgs[m].bx2, ew = msgs[m].bew, e, pts[18];
	short mine = (msgs[m].flags & ECN_MSG_OUT) != 0;
	if (ncolors >= 16) {
		bubble_ground(m, top, bot, top, bot);
		return;
	}
	bf_pen = -1;
	if (mine) {
		bf_box(x2 + 1, top + 2, x2 + 2, bot + 2, 1);
		bf_box(x1 + 2, bot + 1, x2, bot + 2, 1);
	}
	vc_line(msgs[m].bpen);
	for (e = 0; e < ew; e++) {
		pts[0] = x1 + e, pts[1] = top + 2 + e;
		pts[2] = x1 + 2 + e, pts[3] = top + e;
		pts[4] = x2 - 2 - e, pts[5] = top + e;
		pts[6] = x2 - e, pts[7] = top + 2 + e;
		pts[8] = x2 - e, pts[9] = bot - 2 - e;
		pts[10] = x2 - 2 - e, pts[11] = bot - e;
		pts[12] = x1 + 2 + e, pts[13] = bot - e;
		pts[14] = x1 + e, pts[15] = bot - 2 - e;
		pts[16] = x1 + e, pts[17] = top + 2 + e;
		v_pline(vh, 9, pts);
	}
}

/* ---- links in messages (DESIGN 5.1): a web address (http, https), a t.me link, @name, drawn
   underlined in blue and followed by a click. Found in the text a message's paragraph holds, on
   the tokens the spaces make, so a link wrapped over lines is one link ---- */

/* the first link in s[from..n): its span [*a, *b), 1; or 0 */
static short link_ok(const char *t, long n)
{
	long k;
	if (n > 8 && (t[0] | 0x20) == 'h' && (t[1] | 0x20) == 't' && (t[2] | 0x20) == 't' && (t[3] | 0x20) == 'p' &&
	    (t[4] == ':' || ((t[4] | 0x20) == 's' && t[5] == ':')) && memchr(t, '/', 8))
		return 1;
	if (n > 5 && (t[0] | 0x20) == 't' && t[1] == '.' && (t[2] | 0x20) == 'm' && (t[3] | 0x20) == 'e' && t[4] == '/')
		return 1;
	if (t[0] == '@' && n >= 6 && n <= 33) {	/* @name: letters, digits, "_" */
		for (k = 1; k < n; k++)
			if (!((t[k] >= 'a' && t[k] <= 'z') || (t[k] >= 'A' && t[k] <= 'Z') || (t[k] >= '0' && t[k] <= '9') ||
			      t[k] == '_'))
				return 0;
		return 1;
	}
	return 0;
}

static short link_next(const char *s, long n, long from, long *a, long *b)
{
	long i = from;
	while (i < n) {
		long st, e;
		while (i < n && (s[i] == ' ' || (unsigned char)s[i] < 0x20))
			i++;
		st = i;
		while (i < n && s[i] != ' ' && (unsigned char)s[i] >= 0x20)
			i++;
		e = i;
		while (st < e && strchr("([<\"'", s[st]))	/* opening marks stay out of it */
			st++;
		while (e > st && strchr(".,;:!?)]>\"'", s[e - 1]))	/* and the sentence's closing ones */
			e--;
		if (e > st && link_ok(s + st, e - st)) {
			*a = st;
			*b = e;
			return 1;
		}
	}
	return 0;
}

static short link_any(const char *s, long n)
{
	long a, b;
	return link_next(s, n, 0, &a, &b);
}

/* the paragraph a line is in, as tb's offsets (after its two marks: MK_ROLE and the role) */
static void link_para(short li, long *ps, long *pe)
{
	long p = lines[li].off;
	while (p > 0 && tb[p - 1] != '\n')
		p--;
	if (p + 1 < tlen && tb[p] == MK_ROLE)
		p += 2;
	*ps = p;
	*pe = para_end(lines[li].off);
}

/* the link of line li (a message's text, left to right) that holds column col (-1: any): its
   columns on the line [*ca, *cb) and its whole text's tb offsets [*a, *b); 1, or 0 */
static short line_links(short li, short *ca, short *cb, short *nth, long *a, long *b)
{
	LINE *l = &lines[li];
	long ps, pe, from, x, y;
	short k = 0;
	link_para(li, &ps, &pe);
	for (from = ps; link_next(tb + 0, pe, from, &x, &y); from = y) {
		long lo = x > l->off ? x : l->off, hi = y < l->off + l->len ? y : l->off + l->len;
		if (x < ps)
			continue;
		if (lo < hi) {
			if (k == *nth) {
				*ca = (short)(lo - l->off);
				*cb = (short)(hi - l->off);
				*a = x;
				*b = y;
				(*nth)++;
				return 1;
			}
			k++;
		}
	}
	return 0;
}

/* a line's links drawn over its words: underlined, blue where there is color */
static void draw_links(short li, short x, short y, short fx)
{
	short ca, cb, nth = 0;
	long a, b;
	while (line_links(li, &ca, &cb, &nth, &a, &b)) {
		text(x + ca * cw, y, tb + lines[li].off + ca, cb - ca, fx | 8, code_colour());
		if (nf_on) {	/* the rigs: where it is, said again only when it moved */
			static long last[8];
			long sig = ((long)y << 16) | (unsigned short)(x + ca * cw);
			if (nth <= 8 && last[nth - 1] != sig) {
				last[nth - 1] = sig;
				NF_LINE("ECHAT link at %d %d %d %.40s\n", x + ca * cw, y, (cb - ca) * cw, tb + lines[li].off + ca);
			}
		}
	}
}

static void link_follow(const char *url);

/* the link under the pointer in the chat's text: followed; 0 when there is none */
static short link_click(short mx, short my)
{
	short r = row_at(my), li, m, col, ca, cb, nth = 0;
	long a, b;
	char url[200];
	if (r < 0)
		return 0;
	li = top_line + r;
	if (li >= nlines || (lines[li].kind & (L_TYPE | L_RTL)) != L_TEXT || (m = msg_at(lines[li].off)) < 0 ||
	    !msgs[m].haslink)
		return 0;
	col = (mx - msgs[m].btx) / cw;
	if (mx < msgs[m].btx || col >= lines[li].len)
		return 0;
	while (line_links(li, &ca, &cb, &nth, &a, &b))
		if (col >= ca && col < cb) {
			if (b - a >= (long)sizeof(url))
				b = a + (long)sizeof(url) - 1;
			memcpy(url, tb + a, (size_t)(b - a));
			url[b - a] = 0;
			link_follow(url);
			return 1;
		}
	return 0;
}

/* a row of the sponsored message's box (5.1): framed, on the light gray
   of a photo's place (white with fewer colors), its words a column in;
   the box's first and last rows hold its top and bottom edges */
static void draw_ad_row(short li, short y)
{
	LINE *l = &lines[li];
	short x1 = tx + cw / 2, x2 = tx + (cols - TIMEW - 1) * cw - cw / 2;
	short first = li == 0 || lines[li - 1].role != 'S', last = li + 1 >= nlines || lines[li + 1].role != 'S';
	short y1 = first ? y + ch / 2 : y, y2 = last ? y + ch / 2 : y + ch - 1, n = l->len, type = l->kind & L_TYPE;
	if (ncolors >= 16 && y2 - (last ? 1 : 0) >= y1 + (first ? 1 : 0))
		fill(x1 + 1, y1 + (first ? 1 : 0), x2 - 1, y2 - (last ? 1 : 0), tos_pen[8]);	/* light gray */
	line(x1, y1, x1, y2, 1);
	line(x2, y1, x2, y2, 1);
	if (first)
		line(x1, y1, x2, y1, 1);
	if (last)
		line(x1, y2, x2, y2, 1);
	if (n > cols - TIMEW - 3)
		n = cols - TIMEW - 3;
	if (n > BIDI_MAX)
		n = BIDI_MAX;
	if (n > 0) {
		/* Hebrew as a message's words (bidi.c): a right-to-left line in
		   display order, right-aligned in the box; the button's brackets
		   stay as the window's words go, its name inside them in its own
		   order (decided 16 Dec 2026) */
		static char vis[BIDI_MAX];
		const char *t = tb + l->off;
		short x = tx + cw, fx = type == L_BOLD ? 1 : type == L_GREY ? 2 : 0, rtl = (l->kind & L_RTL) != 0;
		if (type == L_BOLD && n == l->len && n > 4 && t[0] == '[' && t[1] == ' ' && t[n - 2] == ' ' && t[n - 1] == ']' &&
		    bidi_has_rtl(t + 2, n - 4)) {
			vis[0] = '[';
			vis[1] = ' ';
			bidi_visual(t + 2, n - 4, bidi_is_rtl(t + 2, n - 4), vis + 2);
			vis[n - 2] = ' ';
			vis[n - 1] = ']';
			t = vis;
		} else if (rtl || bidi_has_rtl(t, n)) {
			bidi_visual(t, n, rtl, vis);
			t = vis;
			if (rtl) {
				x = tx + cw + (cols - TIMEW - 3 - n) * cw;
				NF_LINE("ECHAT ad rtl %d %d\n", x + n * cw, y);	/* (the rig's check: its right end) */
			}
		}
		text(x, y, t, n, fx, 1);
	}
	if (!ad.drawn && ad.on) {
		ad.drawn = 1;	/* (told to the service after the drawing: net_turn) */
		NF_LINE("ECHAT ad shown %s\n", ad.id);
	}
	if (li > 0 && lines[li - 1].role == 'S' && (li < 2 || lines[li - 2].role != 'S'))
		NF_LINE("ECHAT ad at %d %d\n", (x1 + x2) / 2, y + ch / 2);	/* ("Sponsored": the rigs' click) */
}

/* the row's ground already filled white with its neighbors' (draw_text):
   draw_row doesn't fill it again */
static short row_filled;
static short row_hgt;			/* the row's height (draw_text's: a gap's is a few pixels) */
static unsigned char band_done[SHOWN_MAX], prefill[SHOWN_MAX];
static short row_msg[SHOWN_MAX];		/* draw_text: each row's bubble's message (bubble_of), once a draw */
static u16 row_meta_of[SHOWN_MAX];		/* and its row_meta, where row_how worked it out */
static unsigned char row_meta_known[SHOWN_MAX];	/* draw_text drew the row's part of its bubble with its neighbors':
						   a gap's, 1 the bubble above it, 2 the one below */

/* row r of the chat (line li) at y: from column col on when it only grew,
   else the whole row, its ground first */
static void draw_row_in(short r, short li, short y, short col);

static void draw_row(short r, short li, short y, short col)
{
	draw_row_in(r, li, y, col);
	row_grey = 0;
}

static void draw_row_in(short r, short li, short y, short col)
{
	short x, m = -1;
	LINE *l;

	if (pane_pen) {		/* (the pane's tint: text_white ORs it in) */
		row_grey = 1;
		row_ground = pane_pen;
	}
	if (col) {
		/* the line grew or lost its end: only from col on */
		l = &lines[li];
		x = tx + col * cw;
		fill(x, y, px + pw - 1, y + ch - 1, pane_pen);
		text_white(x, y, tb + l->off + col, l->len - col,
		     (l->kind & L_TYPE) == L_GREY ? 2 : 0, (l->kind & L_TYPE) == L_CODE ? code_colour() : 1);
		return;
	}
	if (!row_filled)
		fill(px, y, px + pw - 1, y + row_hgt - 1, pane_pen);
	if (li >= nlines)
		return;
	l = &lines[li];
	x = tx;
	if ((l->kind & L_TYPE) == L_GAP) {
		draw_gap(li, y, row_hgt, r < SHOWN_MAX ? band_done[r] : 0);
		return;
	}
	if (l->role == 'S') {
		draw_ad_row(li, y);
		return;
	}
	m = r < SHOWN_MAX && r < rows ? row_msg[r] : bubble_of(li);
	if (m >= 0 && (r >= SHOWN_MAX || !band_done[r])) {
		/* a line of a message's bubble: its sides and ground, its words a
		   padding in */
		if ((l->kind & L_TYPE) == L_PHOTO) {	/* its photo's box: the picture over the ground */
			short w, h, top = y - (short)((u8)tb[l->off] - 0x20) * ch;
			photo_size(&msgs[m], &w, &h);
			hole_x1 = msgs[m].btx;
			hole_x2 = msgs[m].btx + w + 1;
			hole_y1 = top;
			hole_y2 = top + h + 1;
		}
		bubble_band(m, y, y + ch - 1, -32000, 32000);
		hole_y2 = -1;
	}
	if (m >= 0) {
		x = msgs[m].btx;
		row_grey = ncolors >= 16;
		row_ground = bub_pen[(msgs[m].flags & ECN_MSG_OUT) != 0];
	}
	if ((l->kind & L_TYPE) == L_HEADER) {
		/* a group's sender, at the top of their run's first bubble
		   (5.1): bold, in one of six colors by the name, underlined
		   where there are too few */
		const char *name = tb + l->off + 2;
		short n = l->len - 2, maxn = m >= 0 ? bub_cols : cols;
		if (n < 0)
			n = 0;
		if (n > maxn)
			n = maxn;
		text_bidi(x, y, name, n, ncolors >= 16 ? 1 : 1 | 8, m >= 0 && msgs[m].bew == 2 ? msgs[m].bpen : sender_pen(name, n), 0);
		return;
	}
	if ((l->kind & L_TYPE) == L_PHOTO) {
		draw_photo_row(li, y);
		draw_time(li, y);
		return;
	}
	if (l->kind & L_CENTRE) {
		/* a day's heading, a service line: centered, in gray; with 256
		   colors a day's heading white on a pill (decided 16 Dec 2026) */
		short n = l->len > cols ? cols : l->len, x0 = tx + (cols - n) / 2 * cw;
		if (pane_pen && n > 0 && msg_at(l->off) < 0) {
			blit_shape(x0 - cw, y, (n + 2) * cw, ch, pen[P_DAY], 0, 0);
			text(x0, y, tb + l->off, n, 0, 0);
		} else
			grey_text(x0, y, tb + l->off, n);
		return;
	}
	draw_time(li, y);
	if (m >= 0 && (l->kind & L_TYPE) == L_GREY && l->len && tb[l->off] == '\x03')
		fill(x - 5, y, x - 4, y + ch - 1, colour ? pen[P_SEL] : 1);	/* a quote's bar: the family's blue (decided 16 Dec 2026) */
	if (l->role == 'U' && m < 0) {
		/* yours right-aligned (5.1; ClaudeST's 30 Nov 2026), before the
		   time's columns */
		short k, vis = l->len;
		for (k = 0; k < l->len; k++)	/* inline code's marks take no cell */
			if (tb[l->off + k] == MK_INL)
				vis--;
		x = tx + (cols - TIMEW - 1) * cw - vis * cw;
	}
	if ((l->kind & L_TYPE) == L_GREY && ncolors >= 16 && !bidi_has_rtl(tb + l->off, l->len)) {
		if (m >= 0 && l->len && tb[l->off] == '\x03') {
			/* a reply's quoted line in its bubble: the arrow dark
			   gray, the words in the bubble's gray (black with 16
			   colors: 5.1, decided 16 Dec 2026) */
			text(x, y, tb + l->off, 1, 0, tos_pen[9]);
			ink_text(x + cw, y, tb + l->off + 1, l->len - 1);
		} else if (m >= 0)
			ink_text(x, y, tb + l->off, l->len);
		else
			grey_text(x, y, tb + l->off, l->len);	/* a quoted line, a photo's place */
		return;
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
			if (rtl && m >= 0)	/* right-aligned in its bubble, like dir="rtl" */
				x = msgs[m].bx2 - 7 - n * cw;
			else if (rtl)		/* right-aligned, like dir="rtl" */
				x = tx + (l->role == 'U' || l->role == 'A' ? cols - TIMEW - 1 : cols) * cw - n * cw;
			text_white(x, y, vis, n, fx, colour);
		} else {
			text_white(x, y, t, n, fx, colour);
			if (m >= 0 && msgs[m].haslink && (l->kind & L_TYPE) == L_TEXT)
				draw_links(li, x, y, fx);
		}
	}
	if (l->role == 'K')	/* after the text, which may write its cells whole */
		line(tx + cw / 2, y, tx + cw / 2, y + ch - 1, 1);
}

/* how draw_text draws a row: not at all (outside the clip, or as it is
   on the screen), from a column on, whole, or whole off the screen; a
   photo's box's inside only (its picture came); whole on a ground that is
   white already (the row showed nothing) */
enum { RW_NONE, RW_COL, RW_WHOLE, RW_AGAIN, RW_PIC, RW_WHITE };

/* row r, whose clip takes all of it, against what it shows (shown[r]):
   how it is drawn now (col: from where, RW_COL). white: a row that showed
   nothing may be drawn without its ground (draw_text's plan: no row draws
   into another) */
/* the pane's pixels y to y + h - 1 (from its top) showed nothing: every
   row drawn over them was white (shown[]'s places) */
static short ww_from;	/* was_white's first entry to look at (draw_text: 0, the rows asked in order down) */

static short was_white(short y, short h)
{
	short q, covered = 0;
	while (ww_from < SHOWN_MAX && (shown[ww_from].h <= 0 || shown[ww_from].y + shown[ww_from].h <= y))
		ww_from++;	/* (ends above this row: above the next too) */
	for (q = ww_from; q < SHOWN_MAX; q++) {
		if (shown[q].h > 0 && shown[q].y >= y + h)
			break;		/* (the rows are in order down the pane) */
		if (shown[q].h <= 0 || shown[q].y + shown[q].h <= y)
			continue;
		if (shown[q].off != -2)
			return 0;
		covered += (shown[q].y + shown[q].h < y + h ? shown[q].y + shown[q].h : y + h) -
			   (shown[q].y > y ? shown[q].y : y);
	}
	return covered >= h;
}

static short row_how(short r, short li, short *col, short white)
{
	short stale = shown[r].stale;
	u16 meta = row_meta(li);
	*col = 0;
	if (r < SHOWN_MAX) {
		row_meta_of[r] = meta;
		row_meta_known[r] = 1;
	}
	if (shown[r].y != ry[r] || shown[r].h != ry[r + 1] - ry[r])
		/* another place: drawn whole, its ground too, unless what was
		   there showed nothing (the rows after "Loading...") */
		return white && was_white(ry[r], ry[r + 1] - ry[r]) ? RW_WHITE : RW_WHOLE;
	if (li >= nlines ? shown[r].off == -2 :
	    shown[r].off == lines[li].off && shown[r].len == lines[li].len &&
	    shown[r].kind == lines[li].kind && shown[r].role == lines[li].role && shown[r].meta == meta &&
	    (!stale || shown[r].sum == row_sum(lines[li].off, lines[li].len)))
		return li < nlines && shown[r].pic && (lines[li].kind & L_TYPE) == L_PHOTO ? RW_PIC : RW_NONE;
	if (!stale && li < nlines && shown[r].off == lines[li].off && shown[r].kind == lines[li].kind &&
	    shown[r].role == lines[li].role && shown[r].meta == meta && grows_plainly(li)) {
		*col = shown[r].len < lines[li].len ? shown[r].len : lines[li].len;
		if (*col)
			return RW_COL;
	}
	if (!stale && li < nlines && shown[r].off == lines[li].off)
		return RW_AGAIN;
	return white && shown[r].off == -2 ? RW_WHITE : RW_WHOLE;
}

/* rows a to b - 1 filled white from y1 (the first's top, or above it) to
   the last's bottom, but for each row's part skx1..skx2 (draw_text: your
   bubble's, its edge and gray drawn over all of it) and the rows white
   already (a chat's messages come after "Loading...": in 256 colors
   under NVDI their bubbles' rows were filled white again, 16 ms of a
   stock Falcon's for a chat with a photo); runs of rows alike one fill
   (or two, beside the bubble) */
static short skx1[SHOWN_MAX], skx2[SHOWN_MAX];
static unsigned char is_white[SHOWN_MAX];	/* the row's place white already (RW_WHITE): not filled */

static void white_rows(short a, short b, short y1)
{
	if (a < b && (skx2[a] >= 0 || is_white[a]) && y1 < ty + ry[a]) {
		fill(px, y1, px + pw - 1, ty + ry[a] - 1, pane_pen);	/* (the gap above the first row, all of it) */
		y1 = ty + ry[a];
	}
	while (a < b) {
		short q = a + 1, x1 = skx1[a], x2 = skx2[a], y2;
		if (is_white[a]) {
			y1 = ty + ry[++a];
			continue;
		}
		while (q < b && !is_white[q] && skx2[q] == x2 && (x2 < 0 || skx1[q] == x1))
			q++;
		y2 = ty + ry[q] - 1;
		if (y1 <= y2) {
			if (x2 < 0)
				fill(px, y1, px + pw - 1, y2, pane_pen);
			else {
				if (x1 > px)
					fill(px, y1, x1 - 1, y2, pane_pen);
				if (x2 < px + pw - 1)
					fill(x2 + 1, y1, px + pw - 1, y2, pane_pen);
			}
		}
		a = q;
		y1 = ty + ry[q];
	}
}

static void draw_text(short from_row)
{
	static unsigned char how[SHOWN_MAX];
	static short how_col[SHOWN_MAX];
	short r, y, band = -1, plan;

	if (from_row < 0)
		from_row = 0;
	vc_forget();
	vc_on = 1;
	if (pending_scroll) {
		/* drawn before the scroll's turn (a window's redraw, the photo's
		   decode in between): the scroll given up, the rows drawn where
		   they are now, each row compared at its place (shown[]'s y), the
		   rest in the next turn (it moved the new rows' pixels again: a
		   piece of a photo left above it, 15 Dec 2026) */
		pending_scroll = 0;
		scroll_diff = 0;
		text_dirty_row = 0;
		dirty |= D_TEXT;
	}
	/* what each row needs, worked out first (it reads only its own row's
	   shown[]): the grounds of the rows drawn whole, and the gap over the
	   first, then filled as bands, one fill for each run of them rather
	   than one a row (on a 68030 each is TOS's fill: the VDI waits on the
	   blitter). Only with the system font on TOS's own screen, where
	   nothing a row draws reaches into the next */
	plan = rows <= SHOWN_MAX && text_plain_state() > 0;
	ww_from = 0;
	for (r = 0; r < SHOWN_MAX; r++)
		row_meta_known[r] = 0;
	for (r = from_row; r < rows && r < SHOWN_MAX; r++) {
		short li = top_line + r, whole, rh = ry[r + 1] - ry[r];
		y = ty + ry[r];
		how[r] = RW_NONE;
		how_col[r] = 0;
		row_msg[r] = -1;
		if (!row_visible(y, y + rh))
			continue;
		row_msg[r] = bubble_of(li);
		whole = clip[0] <= px && clip[2] >= px + pw - 1 && clip[1] <= y && clip[3] >= y + rh - 1;
		how[r] = RW_WHOLE;
		/* (the system font's rows don't reach into each other, under
		   NVDI too: a row that showed nothing is white, its ground not
		   filled again; a chat's messages come after "Loading..." were
		   60 ms of a stock Falcon's in 256 colors under NVDI with each
		   row's ground filled) */
		if (text_diff && whole)
			how[r] = (unsigned char)row_how(r, li, &how_col[r], plan || cur_font_id == 1);
	}
	/* a bubble's rows drawn whole together: its sides and ground once for
	   them all, not a row at a time (each a few of the VDI's fills: some
	   40 ms of a stock Falcon's in 16 colors for a chat with a photo); a
	   bubble drawn whole with both its gaps, at once (bubble_whole). Rows
	   whose ground isn't filled with the others' (plan) have theirs filled
	   first, all of them, then the bubbles drawn */
	{
		static short sa[SHOWN_MAX], sb[SHOWN_MAX], sm[SHOWN_MAX], hx1[SHOWN_MAX], hx2[SHOWN_MAX], hy1[SHOWN_MAX],
			     hy2[SHOWN_MAX];
		static unsigned char sw[SHOWN_MAX];
		short ns = 0, k;
		for (r = 0; r < SHOWN_MAX; r++)
			band_done[r] = prefill[r] = 0;
#define RW_FULL(q) ((q) < rows && (q) < SHOWN_MAX && (q) >= from_row && !how_col[q] && \
		    (how[q] == RW_WHOLE || how[q] == RW_WHITE))
		for (r = from_row; r < rows && r < SHOWN_MAX; ) {
			short m = row_msg[r], b;
			if (m < 0 || !RW_FULL(r)) {
				r++;
				continue;
			}
			sa[ns] = r;
			sm[ns] = m;
			hy2[ns] = -1;
			for (b = r; RW_FULL(b) && row_msg[b] == m; b++) {
				LINE *l = &lines[top_line + b];
				if ((l->kind & L_TYPE) == L_PHOTO && hy2[ns] < 0) {	/* its photo's box: no ground under it */
					short w, h, top = ty + ry[b] - (short)((u8)tb[l->off] - 0x20) * ch;
					photo_size(&msgs[m], &w, &h);
					hx1[ns] = msgs[m].btx;
					hx2[ns] = msgs[m].btx + w + 1;
					hy1[ns] = top;
					hy2[ns] = top + h + 1;
				}
			}
			sb[ns] = b;
			/* whole: its gap above and below drawn whole too */
			sw[ns] = r > from_row && (lines[top_line + r - 1].kind & L_TYPE) == L_GAP && RW_FULL(r - 1) &&
				 top_line + b < nlines && (lines[top_line + b].kind & L_TYPE) == L_GAP && RW_FULL(b);
			ns++;
			r = b;
		}
		/* the white under the rows: in plan, one fill for each run of
		   rows drawn whole; else each bubble's rows' (and their gaps').
		   Not under your bubble's rows in color, whose edge and gray
		   cover them, and its photo's box the hole in the gray (a
		   68030's fills are TOS's, each pixel the blitter's: there it
		   was filled twice, white then gray). On TOS's own screen a tall
		   one only, four rows or more: a fill more for a short one cost
		   more than its white (a page of a pen pal's letters, 2 ms more
		   of a stock Falcon's in 16 colors); NVDI's fills cost their
		   pixels alone */
		for (r = 0; r < SHOWN_MAX; r++) {
			skx2[r] = -1;
			is_white[r] = r >= from_row && r < rows && how[r] == RW_WHITE;
		}
		for (k = 0; k < ns; k++)
			if (ncolors >= 16 && (!plan || ry[sb[k]] - ry[sa[k]] >= 4 * ch))
				for (r = sa[k]; r < sb[k]; r++) {
					skx1[r] = msgs[sm[k]].bx1;
					skx2[r] = msgs[sm[k]].bx2;
				}
		if (plan) {
			short top = from_row == 0 ? wy + title_h + 1 : -1;
			for (r = from_row; r <= rows; r++) {
				if (r < rows && how[r] == RW_WHOLE) {
					if (band < 0)
						band = r;
					continue;
				}
				if (band >= 0)
					white_rows(band, r, band == 0 && top >= 0 ? top : ty + ry[band]);
				else if (top >= 0 && r == 0 && top <= ty - 1)	/* the gap alone */
					fill(px, top, px + pw - 1, ty - 1, pane_pen);
				band = -1;
				top = -1;
			}
		} else if (from_row == 0)
			fill(px, wy + title_h + 1, px + pw - 1, ty - 1, pane_pen);
		for (k = 0; !plan && k < ns; k++) {	/* the grounds first */
			short a = sw[k] ? sa[k] - 1 : sa[k], b = sw[k] ? sb[k] + 1 : sb[k];
			white_rows(a, b, ty + ry[a]);
			while (a < b) {
				prefill[a] = 1;
				is_white[a++] = 1;	/* (a gap between two bubbles: filled with the first) */
			}
		}
		for (k = 0; k < ns; k++) {
			short a = sa[k], b = sb[k];
			hole_x1 = hx1[k], hole_x2 = hx2[k], hole_y1 = hy1[k], hole_y2 = hy2[k];
			if (sw[k]) {
				bubble_whole(sm[k], ty + ry[a] - 4, ty + ry[b] + 3);
				band_done[a - 1] |= 2;
				band_done[b] |= 1;
			} else
				bubble_band(sm[k], ty + ry[a], ty + ry[b] - 1, -32000, 32000);
			while (a < b)
				band_done[a++] = 1;
		}
		hole_y2 = -1;
	}
	/* clear and draw row by row so streaming text doesn't flicker */
	for (r = from_row; r < rows; r++) {
		short li = top_line + r, whole, col = 0, again = 0, h = RW_WHOLE, rh = ry[r + 1] - ry[r];
		y = ty + ry[r];
		if (!row_visible(y, y + rh))
			continue;
		/* the clip takes the whole row: then it shows what is drawn now */
		whole = clip[0] <= px && clip[2] >= px + pw - 1 && clip[1] <= y && clip[3] >= y + rh - 1;
		if (r < SHOWN_MAX) {
			h = how[r];
			col = how_col[r];
		}
		if (h == RW_NONE || h == RW_PIC) {
			if (h == RW_PIC) {	/* its picture came: the box's inside, nothing else */
				ph_defer = 1;
				draw_photo_row(li, y);
				ph_defer = 0;
				shown[r].pic = 0;
			}
			if (r < SHOWN_MAX)
				shown[r].stale = 0;
			continue;		/* as it is on the screen */
		}
		/* the same line drawn again whole where it was (its words
		   wrapped anew): what would flicker */
		again = h == RW_AGAIN;
		if (r < SHOWN_MAX) {
			shown[r].off = !whole ? -1 : li < nlines ? lines[li].off : -2;
			shown[r].stale = 0;
			shown[r].pic = 0;
			shown[r].y = ry[r];
			shown[r].h = rh;
			shown[r].meta = row_meta_known[r] ? row_meta_of[r] : row_meta(li);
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
			short off;
			if (again)
				ph_flush();	/* (what is pending goes to the screen, not off it) */
			off = again && off_begin(vh, px, y, pw, rh);
			if (off) {
				short piece[4];
				piece[0] = px;
				piece[1] = y;
				piece[2] = px + pw - 1;
				piece[3] = y + rh - 1;
				text_clip(vh, piece);
			}
			row_filled = (plan && !col && !again) || h == RW_WHITE || (r < SHOWN_MAX && prefill[r] && !again);
			ph_defer = !off;
			row_hgt = rh;
			draw_row(r, li, y, col);
			ph_defer = 0;
			row_filled = 0;
			if (off) {
				off_end();
				text_clip(vh, clip);
			}
		}
	}
	ph_flush();
	y = ty + ry[rows];
	if (row_visible(y, status_y - input_h - 1))
		fill(px, y, px + pw - 1, status_y - input_h - 1, pane_pen);
	vc_on = 0;
	vc_forget();
}

/* move the text area up by n lines on screen (down for n < 0), if the
   window is fully visible; top_line has moved already. The lines are of
   their own heights (a bubble's gap is a few pixels): what moves is the
   rows that stay whole, by the height of the lines that went or came.
   blit_kept: how many rows (from the top, or after the new ones) show
   what they did; blit_y0..blit_y1 and blit_y2..: the bands to draw */
static short blit_kept, blit_y0, blit_y1, blit_y2;

static short blit_scroll(short n)
{
	short r[4], pxy[8], k = n < 0 ? -n : n, old = top_line - n, shift = 0, moved, mh, i, y, h;
	short oy[RY_MAX + 1], orows;

	if (n == 0 || k >= RY_MAX)
		return 0;
	/* the rows as they were */
	for (orows = 0, y = 0; orows < RY_MAX && y + (h = line_h(old + orows)) <= th; orows++) {
		oy[orows] = y;
		y += h;
	}
	oy[orows] = y;
	if (k >= orows)
		return 0;
	for (i = 0; i < k; i++)
		shift += line_h(n > 0 ? old + i : top_line + i);
	if (n > 0) {
		moved = orows - k;
		/* (not the rows at the end that showed nothing, whose places are
		   drawn anyway: a fill is half a move's time; a photo sent's rows
		   were 70 ms of a stock Falcon's in 16 colors, its scroll 21) */
		if (scroll_diff && orows <= SHOWN_MAX)
			while (moved > 0 && shown[k + moved - 1].off == -2)
				moved--;
		mh = oy[k + moved] - oy[k];
	} else {
		for (moved = 0; moved < orows && oy[moved + 1] + shift <= th; moved++)
			;
		if (scroll_diff && orows <= SHOWN_MAX)
			while (moved > 0 && shown[moved - 1].off == -2)
				moved--;
		mh = oy[moved];
	}
	wind_get(win, WF_FIRSTXYWH, &r[0], &r[1], &r[2], &r[3]);
	if (r[0] != wx || r[1] != wy || r[2] != ww || r[3] != wh ||
	    wx < 0 || wy < 0 || wx + ww > scr_w || wy + wh > scr_h)
		return 0;
	blit_kept = moved;
	blit_y0 = n > 0 ? ty + mh : ty;
	blit_y1 = n > 0 ? ty + th : ty + shift;
	blit_y2 = n > 0 ? ty + th : ty + shift + mh;
	if (moved) {
		pxy[0] = px;
		pxy[1] = ty + (n > 0 ? shift : 0);
		pxy[2] = px + pw - 1;
		pxy[3] = pxy[1] + mh - 1;
		pxy[4] = px;
		pxy[5] = ty + (n > 0 ? 0 : shift);
		pxy[6] = px + pw - 1;
		pxy[7] = pxy[5] + mh - 1;
		wind_update(BEG_UPDATE);
		graf_mouse(M_OFF, 0);
		text_noclip(vh);
		scr_rows(vh, pxy);	/* by the CPU on TOS's own screen, else vro_cpyfm */
		graf_mouse(M_ON, 0);
		wind_update(END_UPDATE);
	}
	{
		/* what the rows show moved with them; the others are drawn
		   whole (their places are another row's now) */
		short q, m = SHOWN_MAX;
		if (n > 0) {
			for (q = 0; q < m; q++)
				if (q < moved && q + k < m) {
					shown[q] = shown[q + k];
					shown[q].y -= shift;
				} else
					shown[q].off = -1;
		} else {
			for (q = m - 1; q >= 0; q--)
				if (q >= k && q < k + moved) {
					shown[q] = shown[q - k];
					shown[q].y += shift;
				} else
					shown[q].off = -1;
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

/* one row of the reply line, its characters from buf (n of them) at x,
   cols wide, with the cursor before character c (-1: not on this row);
   Hebrew right to left and right-aligned (edit_draw's way) */
static void edit_row(const char *buf, short n, short c, short x, short y, short cols)
{
	static char vis[BIDI_MAX];
	static short pos[BIDI_MAX];
	static u8 odd[BIDI_MAX];
	short x0, xc = x, rtl;
	if (n > cols)
		n = cols;
	if (n > BIDI_MAX)
		n = BIDI_MAX;
	if (n > 0) {
		rtl = bidi_is_rtl(buf, n);
		if (!rtl && !bidi_has_rtl(buf, n)) {
			text_white(x, y, buf, n, 0, 1);
			xc = x + c * cw;
		} else {
			bidi_visual_map(buf, n, rtl, vis, pos, odd);
			x0 = rtl ? x + cols * cw - n * cw : x;
			text(x0, y, vis, n, 0, 1);
			if (c >= 0 && c < n)
				xc = x0 + (odd[c] ? pos[c] + 1 : pos[c]) * cw;
			else if (c >= 0)
				xc = x0 + (odd[n - 1] ? pos[n - 1] : pos[n - 1] + 1) * cw;
		}
	}
	if (c < 0)
		return;
	if (xc > x)
		xc--;
	fill(xc, y, xc + 1, y + ch - 1, 1);
}

/* the field's text columns (draw_input's sums), the Send button at its right */
static short in_cols(void)
{
	short x1 = px + cw / 2, x2 = px + pw - cw / 2 - 1 - 7 * cw;
	short n = (x2 - x1) / cw - 2 - 2;
	return n < 4 ? 4 : n;
}

/* the reply line wrapped at cols: a row ends at a line break (Shift+
   Return), else at the last space that fits, else where it is full */
static void in_wrap(short cols)
{
	short p = 0;
	in_nl = 0;
	for (;;) {
		short st = p, e = p, brk = -1;
		while (e < inlen && input[e] != '\n' && e - st < cols) {
			if (input[e] == ' ')
				brk = e;
			e++;
		}
		in_ls[in_nl] = st;
		if (e >= inlen || in_nl == IN_LINES - 1) {
			in_le[in_nl] = e < inlen ? e : inlen;
			in_nl++;
			break;
		}
		if (input[e] == '\n') {
			in_le[in_nl++] = e;
			p = e + 1;
		} else if (brk > st) {
			in_le[in_nl++] = brk + 1;
			p = brk + 1;
		} else {
			in_le[in_nl++] = e;
			p = e;
		}
	}
}

/* the row the cursor is on */
static short in_cur_row(void)
{
	short k;
	for (k = in_nl - 1; k > 0 && in_ls[k] > in_cur; k--)
		;
	return k;
}

static void update_slider(void);

/* after the reply line changed: wrapped again, and the window laid out
   again when it needs another number of rows (1 to 4); the chat above it
   keeps its end in view */
static void in_fit(void)
{
	short nr, at_end, r;
	in_wrap(in_cols());
	nr = in_nl < 1 ? 1 : in_nl > IN_ROWS ? IN_ROWS : in_nl;
	if (nr == in_rows)
		return;
	at_end = at_bottom();
	in_rows = nr;
	layout();
	if (at_end)
		top_line = top_end();
	clamp_top();
	last_slider_pos = last_slider_size = -1;
	update_slider();
	for (r = 0; r < SHOWN_MAX; r++)
		shown[r].off = -1;
	text_dirty_row = 0;
	dirty |= D_TEXT | D_INPUT;
	NF_LINE("ECHAT reply rows %d\n", in_rows);
}

static void draw_input(void)
{
	short y = status_y - input_h;
	short x1 = px + cw / 2, x2 = px + pw - cw / 2 - 1 - 7 * cw;
	short y1 = y + 2, y2 = status_y - 3;
	const char *prompt = "> ";
	short ry = y;
	short pl = strlen(prompt);
	short avail = in_cols();
	short tyy, k, cr;
	short tx0 = on_byte(x1 + cw / 2, x1);

	fill(px, y, px + pw - 1, status_y - 1, 0);
	line(px, y, px + pw - 1, y, 1);
	if (reply_id[0]) {
		/* "Reply to Dana x" over the field (5.1): a click on the x, or
		   Esc in an empty field, drops it */
		char r[ECN_NAME + 12];
		short n, maxn = (x2 - x1) / cw - 3;
		snprintf(r, sizeof(r), "Reply to %s", reply_name);
		n = strlen(r);
		if (n > maxn)
			n = maxn;
		if (n <= BIDI_MAX && bidi_has_rtl(r, n)) {	/* a Hebrew name in display order */
			static char vis[BIDI_MAX];
			bidi_visual(r, n, 0, vis);
			memcpy(r, vis, (size_t)n);
		}
		grey_text(on_byte(x1 + cw / 2, x1), ry + 2, r, n);
		reply_x0 = on_byte(x1 + cw / 2, x1) + (n + 1) * cw;
		text(reply_x0, ry + 2, "x", 1, 1, 1);
		y1 += ch + 2;
	} else
		reply_x0 = -1;
	tyy = y1 + (y2 - y1 - in_rows * ch) / 2 + 1;
	frame(x1, y1, x2, y2, 1);
	/* the Send button (DESIGN 5.1), the family's framed button, its foot
	   on the field's */
	send_x0 = x2 + cw;
	send_x1 = px + pw - cw / 2 - 1;
	send_y1 = y2;
	send_y0 = y2 - ch - (ch >= 16 ? 6 : 3);
	if (send_y0 < y1)
		send_y0 = y1;
	{
		/* in color, while there is something to send, the family's
		   blue with the word white (decided 16 Dec 2026): a box where
		   the frame was; grayed as ever while there isn't */
		short can = inlen && cur_id[0] && !cur_readonly, blue = can && colour;
		if (blue)
			fill(send_x0, send_y0, send_x1, send_y1, pen[P_SEL]);
		else
			frame(send_x0, send_y0, send_x1, send_y1, 1);
		text(on_byte(send_x0 + (send_x1 - send_x0 + 1 - 4 * cw) / 2, send_x0),
		     send_y0 + (send_y1 - send_y0 + 1 - ch) / 2, "Send", 4, blue ? 0 : can ? 1 : 2, blue ? 0 : 1);
	}
	text(tx0, tyy, prompt, pl, cur_id[0] && cur_readonly ? 2 : 1, 1);
	if (inlen == 0 || (cur_id[0] && cur_readonly)) {
		/* a channel the account only reads: its words in gray, no cursor */
		const char *ph = !cur_id[0] ? "Pick a chat on the left" : cur_readonly ? "Only the channel's admins can post." :
				 "Write a message...";
		short n = strlen(ph);
		if (n > avail)
			n = avail;
		text(tx0 + pl * cw, tyy, ph, n, 2, 1);
		if (!focus_list && !(cur_id[0] && cur_readonly))
			fill(tx0 + pl * cw, tyy, tx0 + pl * cw + 1, tyy + ch - 1, 1);
		return;
	}
	cr = in_cur_row();
	if (cr < in_top)
		in_top = cr;
	if (cr >= in_top + in_rows)
		in_top = cr - in_rows + 1;
	if (in_top > in_nl - in_rows)
		in_top = in_nl - in_rows > 0 ? in_nl - in_rows : 0;
	for (k = in_top; k < in_nl && k < in_top + in_rows; k++) {
		short n = in_le[k] - in_ls[k];
		if (n > 0 && input[in_ls[k] + n - 1] == ' ' && k < in_nl - 1)
			n--;		/* the space it was wrapped at */
		edit_row(input + in_ls[k], n, k == cr && !focus_list ? in_cur - in_ls[k] : -1,
			 tx0 + pl * cw, tyy + (k - in_top) * ch, avail + 1);
	}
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

/* redraw the parts in mask that intersect area, honoring the rect list */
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
			if ((mask & D_RAIL) && rail_w)
				draw_rail();
			if (mask & (D_SIDEBAR | D_LIST))
				draw_sidebar();
			if ((mask & D_STATUS) && clip[3] >= status_y) {
				GRECT c;
				c.x = clip[0];
				c.y = clip[1];
				c.w = clip[2] - clip[0] + 1;
				c.h = clip[3] - clip[1] + 1;
				statbar_draw(&sbar, &c);	/* (it leaves the clip as it was) */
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
		scroll_diff = 0;
		dirty = 0;
		text_dirty_row = 0x7fff;
		icon_window(0);
		return;
	}
	if (pending_scroll) {
		if (scroll_diff)	/* a message come: the pane's redraw, drawn whole (the speed rig's line of its own) */
			aes_profile_tag(MSG_REDRAW_TAG);
		if ((text_dirty_row > 0 || scroll_diff) && blit_scroll(pending_scroll)) {
			short keep = blit_kept - 1;
			if (scroll_diff)
				text_dirty_row = 0;	/* each row compared (draw_text's diff) */
			else if (keep < text_dirty_row)
				text_dirty_row = keep < 0 ? 0 : keep;
		} else {
			text_dirty_row = 0;
		}
		pending_scroll = 0;
		scroll_diff = 0;
		dirty |= D_TEXT;
	}
	if (dirty & D_INPUT)
		in_fit();	/* the reply line's rows, before anything is drawn */
	if (!dirty)
		return;
	/* the status bar's words and ribbon first, the letters that changed
	   and the ribbon's new part (common's statbar_text, statbar_progress):
	   what is drawn whole below draws them as they are now */
	if (dirty & D_WORDS) {
		if (dirty & (D_WHOLE | D_STATUS))
			place_bar();	/* (drawn whole below: the words only kept) */
		status_bar();
	}
	if (dirty & D_WHOLE) {
		text_dirty_row = 0;
		redraw(D_ALL, wx, wy, ww, wh);
	} else {
		if (sb_hidden)
			dirty &= ~(D_SIDEBAR | D_LIST);
		if ((dirty & D_RAIL) && rail_w)
			redraw(D_RAIL, wx, wy, rail_w, status_y - wy);
		if (dirty & D_SIDEBAR)
			redraw(D_SIDEBAR, lstx, wy, sb_w, status_y - wy);
		else if (dirty & D_LIST)
			redraw(D_LIST, lstx, list_y - 2, sb_w, status_y - list_y + 2);
		if (dirty & D_STATUS)
			redraw(D_STATUS, wx, status_y, ww, wy + wh - status_y);
		if (dirty & D_TITLE)
			redraw(D_TITLE, px, wy, pw, title_h + 1);
		if (dirty & D_TEXT) {
			short r0 = text_dirty_row < rows ? text_dirty_row : rows;
			short y0 = ty + ry[r0];
			text_diff = 1;
			redraw(D_TEXT, px, y0, pw, status_y - input_h - y0);
			text_diff = 0;
		}
		if (dirty & D_INPUT)
			redraw(D_INPUT, px, status_y - input_h, pw, input_h);
	}
	if (dirty & D_TEXT)
		slider_due = 1;
	dirty = 0;
	text_dirty_row = 0x7fff;
}

/* ------------------------------------------------------------------ */
/* the services: src/net/net.h (what ClaudeST's bridge protocol was)   */
/* ------------------------------------------------------------------ */

static void redraw_item_row(short i);
static void icon_window(GRECT *area);
static void on_resize(void);
static void inf_path(char *out, short size, const char *name);
static short ask_pending;		/* a service's sign-in question (ECN_ASK_...) */
static short ask_svc = -1;		/* which service asks */
/* QR sign-in (5.4): the code's text (ECN_ASK_QR's, "tg://login?token=..."),
   the dialog's state while it is up, and the services whose QR sign-in
   was dropped (Cancel, the phone number instead): their fresh tokens,
   every 30 s until the service hears otherwise, open no dialog */
static char qr_text[sizeof(((ECN_EVENT *)0)->text)];
static short qr_open = -1;		/* the service whose QR dialog is up, else -1 */
static short pw_open = -1;		/* the service whose check is shown, else -1 */
static short qr_new;			/* a fresh token came: the code drawn again */
static short qr_end;			/* signed in, or another question: the dialog closes */
static short qr_off[NSVC];
static short qr_secs;			/* the token's life (ev.seconds) */
static unsigned long qr_at;		/* when it came */
/* when the code was last sent (a code question with its hint, or "Send it
   again"): the button counts down the rest of 60 s (dlg_countdown) */
static unsigned long code_sent_at;
static char ask_hint[ECN_NAME];


static const char *const ask_word[] = { "none", "phone", "code", "password", "qr", "user", "server", "name", "token" };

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

/* a Unix time on the local clock, in minutes (ctime.h's CTIME): the zone's
   own offset at that moment, summer time with it */
static CTIME local_ct(int64_t t)
{
	CTIME u = (CTIME)(t / 60);
	return zone ? tz_to_local(zone, u) : u;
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
	{
		/* the local time once, and today's day once a second: a turn of
		   the start's rows asked the zone three times a row */
		static unsigned long at;
		static long today_was;
		CTIME l = local_ct(t);
		ct_split(l, &d);
		day = ct_days(l);
		if (!at || pf_ms() - at >= 1000) {
			today_was = ct_days(local_ct(echat_host.now()));
			at = pf_ms() | 1;
		}
		today = today_was;
	}
	if (time_only || day == today)
		snprintf(out, size, "%02d:%02d", d.hour, d.min);
	else if (day < today && day > today - 7)
		snprintf(out, size, "%s", wday_short[d.wday]);
	else
		snprintf(out, size, "%d/%d", d.day, d.mon);
}

/* a day's heading in the chat (5.1): "Today", "Yesterday", else the date */
static void day_words(int64_t t, char *out, short size)
{
	DT d;
	long day = ct_days(local_ct(t)), today = ct_days(local_ct(echat_host.now()));
	ct_split(local_ct(t), &d);
	if (day == today)
		snprintf(out, size, "Today");
	else if (day == today - 1)
		snprintf(out, size, "Yesterday");
	else
		snprintf(out, size, "%d %s %d", d.day, month_names[d.mon - 1], d.year);
}

/* ---- the chat list ---- */

static short find_item(short sv, const char *id)
{
	short i;
	for (i = 0; i < nitems; i++)
		if (items[i].svc == sv && !strcmp(items[i].id, id))
			return i;
	return -1;
}

static short opt_muted;			/* (Settings > Notices: also counted for muted chats; set below) */
static char dm_fold[ECHAT_SLOTS];	/* a service's direct messages folded */
static char gfold[MAXGD];		/* a guild's channels without a category folded */

/* a row the list doesn't show now: another service's; in a service with servers another guild's,
   or one of a folded group (direct messages, a category, a guild's uncategorized) */
static short hidden_row(const ITEM *a)
{
	if (a->svc != act_svc)
		return 1;
	if (!svc_tree[a->svc])
		return 0;
	if (!a->gi)
		return dm_fold[a->svc];
	if (a->gi != sel_gi[a->svc])
		return 1;
	return a->ci ? cat[a->ci - 1].folded : gfold[a->gi - 1];
}

/* the list's order (5.1): pinned chats first, then the newest; a service with servers: its direct
   messages (newest first), then its guild's channels by category (the order the categories came
   in) and as the service gave them. The rows shown come before the rest */
static short item_before(const ITEM *a, const ITEM *b)
{
	short ha = hidden_row(a), hb = hidden_row(b);
	if (ha != hb)
		return hb;
	if (a->svc != b->svc)
		return a->svc < b->svc;
	if (svc_tree[a->svc]) {
		if ((a->gi != 0) != (b->gi != 0))
			return a->gi == 0;
		if (!a->gi)
			return a->time > b->time;
		if (a->gi != b->gi)
			return a->gi < b->gi;
		if (a->ci != b->ci)
			return a->ci < b->ci;
		return a->seq < b->seq;
	}
	if (a->pinned != b->pinned)
		return a->pinned;
	return a->time > b->time;
}

/* the heading rows' room: items grown (up to MAXITEMS and these) to hold n rows; 0 if it can't */
#define HEAD_ROOM (MAXCAT + 2)
static short items_grow(short n)
{
	while (items_max < n) {
		ITEM *more = realloc(items, sizeof(ITEM) * (size_t)(items_max + ITEMS_STEP));
		if (!more)
			return 0;
		items = more;
		items_max += ITEMS_STEP;
	}
	return 1;
}

/* the rows in order, the rows shown first and their headings among them (DESIGN 15): the old
   headings taken out, the rows sorted, and for the active service with servers a heading made for
   each group of its rows (direct messages, a guild's uncategorized, each category: its name, its
   unread count) and put in its place by one pass from the end. nvis rows are the list's */
static void order_items(void)
{
	static ITEM t, h;
	static struct {
		char id[ECN_ID];
		short agg;
		char folded;
	} oldh[HEAD_ROOM];
	static struct {
		short key;
		u8 gi, ci;
	} hk[HEAD_ROOM];
	static short gcnt[HEAD_ROOM], gunr[HEAD_ROOM];
	short i, j, nold = 0, nh = 0, nv;
	for (i = j = 0; i < nitems; i++) {
		if (items[i].heading) {
			if (nold < HEAD_ROOM) {
				strlcpy_(oldh[nold].id, items[i].id, ECN_ID);
				oldh[nold].agg = items[i].agg;
				oldh[nold++].folded = items[i].folded;
			}
			continue;
		}
		if (j != i)
			items[j] = items[i];
		j++;
	}
	nitems = j;
	nheads = 0;
	for (i = 1; i < nitems; i++) {
		if (!item_before(&items[i], &items[i - 1]))
			continue;
		t = items[i];
		for (j = i; j > 0 && item_before(&t, &items[j - 1]); j--)
			items[j] = items[j - 1];
		items[j] = t;
	}
	for (nv = 0; nv < nitems && !hidden_row(&items[nv]); nv++)
		;
	nvis = nv;
	if (act_svc < 0 || act_svc >= nsvc || !svc_tree[act_svc])
		return;
	/* the groups of the active service's rows in its guild, and their unread counts */
	memset(gcnt, 0, sizeof(gcnt));
	memset(gunr, 0, sizeof(gunr));
	for (i = 0; i < nitems; i++) {
		const ITEM *it = &items[i];
		short k;
		if (it->svc != act_svc || (it->gi && it->gi != sel_gi[act_svc]))
			continue;
		k = it->gi ? 1 + it->ci : 0;
		gcnt[k]++;
		if (!it->muted || opt_muted)
			gunr[k] += it->unread;
	}
	for (i = 0; i < HEAD_ROOM && nh < HEAD_ROOM; i++)
		if (gcnt[i]) {
			hk[nh].key = i;
			hk[nh].gi = i ? (u8)sel_gi[act_svc] : 0;
			hk[nh++].ci = i > 1 ? (u8)(i - 1) : 0;
		}
	if (!nh || !items_grow(nitems + nh))
		return;
	memmove(&items[nv + nh], &items[nv], (size_t)(nitems - nv) * sizeof(ITEM));
	for (i = nv - 1, j = nh - 1; i >= 0 || j >= 0;) {
		short at = (short)(i + j + 1);
		if (j >= 0 && (i < 0 || (items[i].gi ? 1 + items[i].ci : 0) < hk[j].key)) {
			short k = hk[j].key;
			const char *nm = !k ? "Direct messages" : k == 1 ? "Channels" : cat[hk[j].ci - 1].name;
			short m;
			memset(&h, 0, sizeof(h));
			h.heading = 1;
			h.svc = act_svc;
			h.gi = hk[j].gi;
			h.ci = hk[j].ci;
			h.id[0] = 1;
			*put_num(h.id + 1, (u16)k) = 0;
			for (m = 0; nm[m] && m < ECN_NAME - 1; m++)
				h.label[m] = nm[m] >= 'a' && nm[m] <= 'z' ? (char)(nm[m] - 32) : nm[m];
			h.folded = !k ? dm_fold[act_svc] : k == 1 ? gfold[sel_gi[act_svc] - 1] : cat[hk[j].ci - 1].folded;
			h.agg = gunr[k];
			h.changed = 1;
			for (m = 0; m < nold; m++)
				if (!strcmp(oldh[m].id, h.id) && oldh[m].agg == h.agg && oldh[m].folded == h.folded)
					h.changed = 0;
			items[at] = h;
			j--;
		} else {
			items[at] = items[i];
			i--;
		}
	}
	nitems += nh;
	nheads = nh;
	nvis = (short)(nv + nh);
}

/* the rows put in order, the keyboard's cursor kept on its chat; only
   when nothing holds the list (a press, a menu: list_hold). Then only
   the rows shown that changed are drawn (a row taken, another chat in its
   place, the cursor's frame gone or come), with the bar when the count
   changed: a turn of rows below those shown draws nothing but the bar
   (the start's turns of rows drew the whole list each, some 95 ms on a
   stock Falcon) */
static short item_row_y(short i);
#define RS_MAX 48			/* the rows shown it follows; more: the whole list */
static short rs_count = -1;		/* nvis when the list was last drawn in order */
static short rs_bar;			/* the count the bar's slider was drawn for, while it is due (+1) */
/* the whole list to be drawn in a turn without rows (the start's first
   rows came in three turns, each drawing the list whole after 17 rows'
   work: 190 ms), or the fourth turn of them: the turns waited, from 1 */
static short list_due, rs_rows;

/* the rig's: the rows of the list as they are now (their headings among them), said again only when
   they change */
static void say_view(void)
{
	static unsigned long last;
	unsigned long h = 5381;
	short i, k;
	if (!nf_on || !(n_on() >= 2 || svc_tree[act_svc]))
		return;
	for (i = 0; i < nvis; i++) {
		const char *c = items[i].label;
		for (; *c; c++)
			h = h * 33 + (u8)*c;
		h = h * 33 + (unsigned)items[i].unread + (unsigned)items[i].agg * 7 + (unsigned)items[i].folded * 3 + (unsigned)items[i].heading;
	}
	h = h * 33 + (unsigned)act_svc * 11 + (unsigned)nvis;
	if (h == last)
		return;
	last = h;
	NF_LINE("ECHAT view %s %d rows\n", svc[act_svc].net->name, nvis);
	for (i = 0, k = nvis < 40 ? nvis : 40; i < k; i++) {
		const ITEM *it = &items[i];
		if (it->heading)
			NF_LINE("ECHAT view %d head %s %s %d\n", i, it->folded ? "folded" : "open", it->label, it->agg);
		else
			NF_LINE("ECHAT view %d row %s %d\n", i, it->label, it->unread);
	}
}

static void resort(void)
{
	static struct {
		short svc;
		char id[ECN_ID];
	} was[RS_MAX];
	char lid[ECN_ID];
	short lsv = -1, i, j, n = 0, shown = list_rows < RS_MAX ? list_rows : 0, oldcur = lcur;
	short a[RS_MAX + 1][4];
	for (i = 0; i < shown; i++) {
		j = list_top + i;
		was[i].svc = j < nvis ? items[j].svc : -1;
		strcpy(was[i].id, j < nvis ? items[j].id : "");
	}
	if (lcur >= 0 && lcur < nvis) {
		strcpy(lid, items[lcur].id);
		lsv = items[lcur].svc;
	}
	order_items();
	if (lsv >= 0)
		lcur = find_item(lsv, lid);
	if (lcur >= nvis)
		lcur = -1;
	if (list_top > 0 && list_top >= nvis)
		list_top = nvis > 0 ? nvis - 1 : 0;
	say_view();
	pic_view();
	resort_due = 0;
	rs_rows = 1;
	if (!shown || rs_count < 0 || list_due || (dirty & (D_LIST | D_SIDEBAR | D_WHOLE)) || sb_hidden) {
		for (i = 0; i < nvis; i++)
			items[i].changed = 0;
		rs_count = nvis;
		rs_bar = 0;
		if (!(dirty & (D_LIST | D_SIDEBAR | D_WHOLE)) && !list_due)
			list_due = 1;	/* the whole list once the rows stop coming (ui_turn) */
		return;
	}
	for (i = 0; i < shown; i++) {
		ITEM *it;
		j = list_top + i;
		it = j < nvis ? &items[j] : 0;
		if (it ? it->changed || it->svc != was[i].svc || strcmp(it->id, was[i].id) ||
			 (lcur != oldcur && (j == lcur || j == oldcur)) : was[i].svc >= 0) {
			a[n][0] = lstx;
			a[n][1] = item_row_y(j) - 2;
			a[n][2] = lbar.r.x - lstx;
			a[n][3] = lrow_h + 1;
			n++;
		}
	}
	for (i = 0; i < nvis; i++)
		items[i].changed = 0;
	if (n > shown / 2) {
		rs_count = nvis;
		rs_bar = 0;
		list_due = 1;
		return;
	}
	if (nvis != rs_count && !rs_bar)
		rs_bar = rs_count + 1;	/* the bar's slider once the rows stop coming (resort_bar) */
	rs_count = nvis;
	if (n)
		redraw_areas(D_LIST, a, n);
}

/* the list bar's slider, as long as the count now says, in a turn of
   its own once the rows stop coming (each turn of the start's rows drew it
   again, 30 to 45 ms of a stock Falcon's under NVDI): only what the
   slider covered before and covers now, its edge with it (pb_moved's
   margins) */
static void resort_bar(void)
{
	PANEBAR o;
	short a[1][4], ty, th, sy, sh, ny, nh, e = win_look_3d() ? 3 : 1, y1, y2;
	o = *list_bar();
	o.total = rs_bar - 1;
	rs_bar = 0;
	if (list_due || (dirty & (D_LIST | D_SIDEBAR | D_WHOLE)))
		return;			/* (drawn whole with the list) */
	pb_slider(&o, &ty, &th, &sy, &sh);
	pb_slider(&lbar, &ty, &th, &ny, &nh);
	if (sy == ny && sh == nh)
		return;
	y1 = (sy < ny ? sy : ny) - e;
	y2 = (sy + sh > ny + nh ? sy + sh : ny + nh) + e;
	if (y1 < lbar.r.y)
		y1 = lbar.r.y;
	if (y2 > lbar.r.y + lbar.r.h)
		y2 = lbar.r.y + lbar.r.h;
	a[0][0] = lbar.r.x;
	a[0][1] = y1;
	a[0][2] = lbar.r.w;
	a[0][3] = y2 - y1;
	redraw_areas(D_LIST, a, 1);
}

/* a chat row, new or changed (ECN_EV_CHAT): it takes its place in the
   order at the next turn that nothing holds the list (resort) */
static void new_msg_notice(short i);
static void title_count(void);

/* a guild's index (1 up) by its name in service sv, made on its first row; 0: no room */
static short gd_find(short sv, const char *name)
{
	short i;
	for (i = 0; i < ngd; i++)
		if (gdt[i].svc == sv && !strcmp(gdt[i].name, name))
			return (short)(i + 1);
	if (ngd >= MAXGD)
		return 0;
	gdt[ngd].svc = sv;
	strlcpy_(gdt[ngd].name, name, sizeof(gdt[ngd].name));
	gdt[ngd].used = 0;
	gdt[ngd].gid[0] = 0;
	gdt[ngd].icon = 0;
	return (short)++ngd;
}

/* a category's index (1 up) by its name in guild gi */
static short cat_find(short gi, const char *name)
{
	short i;
	for (i = 0; i < ncat; i++)
		if (cat[i].gi == gi && !strcmp(cat[i].name, name))
			return (short)(i + 1);
	if (ncat >= MAXCAT)
		return 0;
	cat[ncat].gi = (u8)gi;
	strlcpy_(cat[ncat].name, name, sizeof(cat[ncat].name));
	cat[ncat].folded = 0;
	return (short)++ncat;
}

/* the unread count of service sv's chats, as the window's title counts them (muted ones only with
   Also for muted chats checked): the rail's badge */
static short svc_unread(short sv)
{
	long n = 0;
	short i;
	for (i = 0; i < nitems; i++)
		if (items[i].svc == sv && !items[i].heading && (!items[i].muted || opt_muted))
			n += items[i].unread;
	return (short)(n > 9999 ? 9999 : n);
}

/* the rows of service sv (not its headings) */
static short svc_rows(short sv)
{
	short i, n = 0;
	for (i = 0; i < nitems; i++)
		n += items[i].svc == sv && !items[i].heading;
	return n;
}

static void take_chat(short sv, const ECN_CHAT *c)
{
	short i = find_item(sv, c->id), was = -1;
	ITEM *it;
	char gname[ECN_NAME], cname[ECN_NAME];
	const char *title = c->title;
	if (i < 0) {
		if (nitems - nheads >= MAXITEMS || !items_grow(nitems + 1))
			return;		/* (items grows up to MAXITEMS and the headings' room) */
		i = nitems++;
		items[i].noticed = 0;
		items[i].seq = seq_next++;
	} else
		was = items[i].unread;
	it = &items[i];
	strlcpy_(it->id, c->id, sizeof(it->id));
	it->svc = sv;
	/* a service with servers: the row's guild and category (net.h's guild, category), its title
	   without the guild's name before it ("Studio Atari #hardware": "#hardware") */
	it->gi = it->ci = 0;
	if (c->guild[0]) {
		short gl = (short)strlen(c->guild);
		to_atari(c->guild, gname, sizeof(gname), 0);
		it->gi = (u8)gd_find(sv, gname);
		if (it->gi && c->gid[0]) {		/* (a picture of the server: its id, and its icon's version) */
			strlcpy_(gdt[it->gi - 1].gid, c->gid, sizeof(gdt[0].gid));
			gdt[it->gi - 1].icon = c->gicon[0] ? icons_hash(c->gicon) : 0;
		}
		svc_tree[sv] = 1;
		if (!sel_gi[sv] && it->gi)
			sel_gi[sv] = it->gi;
		if (c->category[0] && it->gi) {
			to_atari(c->category, cname, sizeof(cname), 0);
			it->ci = (u8)cat_find(it->gi, cname);
		}
		if (!strncmp(title, c->guild, (size_t)gl) && title[gl] == ' ' && title[gl + 1])
			title += gl + 1;
	}
	to_atari(title, it->label, sizeof(it->label), 0);
	to_atari(c->preview, it->preview, sizeof(it->preview), 0);
	when_text(c->time, it->when, sizeof(it->when), 0);
	it->time = c->time;
	it->unread = c->unread;
	it->pinned = (c->flags & ECN_CHAT_PINNED) != 0;
	it->muted = (c->flags & ECN_CHAT_MUTED) != 0;
	it->group = (c->flags & ECN_CHAT_GROUP) != 0;
	it->channel = (c->flags & ECN_CHAT_CHANNEL) != 0;
	it->readonly = (c->flags & ECN_CHAT_READONLY) != 0;
	it->sup = (c->flags & ECN_CHAT_SUPER) != 0;
	it->icon = c->icon[0] ? icons_hash(c->icon) : 0;
	it->heading = 0;
	it->changed = 1;
	NF_LINE("ECHAT row %s %s %d %s\n", svc[sv].net->name, it->id, it->unread, it->label);
	if (!it->unread)
		it->noticed = 0;
	else if (was >= 0 && it->unread > was)
		new_msg_notice(i);	/* a new message in it (5.6) */
	title_count();
	keep_row(sv, i);
	if (sv == cur_svc && !strcmp(it->id, cur_id)) {
		if (strcmp(chat_title, it->label) || cur_group != it->group || cur_channel != it->channel) {
			strlcpy_(chat_title, it->label, sizeof(chat_title));
			cur_group = it->group;
			cur_channel = it->channel;
			dirty |= D_TITLE;
		}
		if (cur_readonly != it->readonly) {
			cur_readonly = it->readonly;
			dirty |= D_INPUT;
		}
	}
	resort_due = 1;
}

/* ---- notices of new messages (DESIGN 5.6) ---- */

/* Settings > Notices (BELL=, NOTIFY=, NOTIFY_MUTED= in ECHAT.INF) */
static short opt_bell = 1, opt_notify = 1, opt_muted;
/* the chats a BGEM.NG notice was sent for, by its id - 1: Open finds them */
#define NOTICES 8
static struct {
	short svc;
	char id[ECN_ID];
} notice_of[NOTICES];
static short notice_next;
static char title_now[40] = " EChat ";

/* the window shows chat i: it is open, the window on top and not an icon */
static short chat_shown(short i)
{
	short top, d;
	if (win_icon || items[i].svc != cur_svc || strcmp(items[i].id, cur_id))
		return 0;
	wind_get(0, WF_TOP, &top, &d, &d, &d);
	return top == win;
}

/* the window's title with the unread count (5.6): "EChat (3)", the
   messages of the chats that aren't muted (or of all, with Also for muted
   chats checked); set only when it changes */
static void title_count(void)
{
	char t[40], *p;
	long n = 0;
	short i;
	static short rail_cnt[ECHAT_SLOTS];
	for (i = 0; i < nitems; i++)
		if (!items[i].muted || opt_muted)
			n += items[i].unread;
	/* the rail's badges, where it is shown: drawn again when a count changed */
	if (rail_w)
		for (i = 0; i < nsvc; i++) {
			short u = svc_unread(i);
			if (u != rail_cnt[i]) {
				rail_cnt[i] = u;
				dirty |= D_RAIL;
			}
		}
	strcpy(t, " EChat");
	p = t + strlen(t);
	if (n_on() >= 2 && act_svc >= 0 && act_svc < nsvc) {	/* the service on show (DESIGN 15) */
		*p++ = ':';
		*p++ = ' ';
		strlcpy_(p, svc[act_svc].net->title, 16);
		p += strlen(p);
	}
	if (n > 0) {
		*p++ = ' ';
		*p++ = '(';
		p = put_num(p, (u16)(n > 9999 ? 9999 : n));
		*p++ = ')';
	}
	*p++ = ' ';
	*p = 0;
	if (!strcmp(t, title_now))
		return;
	strcpy(title_now, t);
	if (win > 0)
		wind_set_str(win, WF_NAME, title_now);
	NF_LINE("ECHAT title%s\n", title_now);
}

/* a new message in chat i: the bell, and BGEM.NG's notice where it runs,
   once for each chat until it is read; never for the chat on show, nor
   for a muted one unless Also for muted chats is checked */
static void new_msg_notice(short i)
{
	ITEM *it = &items[i];
	char text[ECN_NAME * 2 + 8], *p;
	short k;
	if ((it->muted && !opt_muted) || it->noticed || chat_shown(i))
		return;
	it->noticed = 1;
	NF_LINE("ECHAT notice %s\n", it->id);
	bell_ring(opt_bell);
	if (!opt_notify)
		return;
	if (it->unread > 1) {
		p = put_num(text, (u16)(it->unread > 9999 ? 9999 : it->unread));
		strcpy(p, " new messages in ");
		strlcpy_(p + strlen(p), it->label, sizeof(text) - (p - text) - 20);
	} else {
		strlcpy_(text, it->label, ECN_NAME);
		strcat(text, ": ");
		strlcpy_(text + strlen(text), it->preview, sizeof(text) - strlen(text));
	}
	k = notice_next;
	notice_next = (notice_next + 1) % NOTICES;
	notice_of[k].svc = it->svc;
	strlcpy_(notice_of[k].id, it->id, sizeof(notice_of[k].id));
	notify_send("New message", text, "Open|Later", (short)(k + 1));
}

static void open_item(short i);

/* BGEM.NG's Open: the window forward, with that chat */
static void notified(short id, short button)
{
	short i;
	if (button != 1 || id < 1 || id > NOTICES)
		return;
	i = find_item(notice_of[id - 1].svc, notice_of[id - 1].id);
	if (win_icon) {
		short m[8];
		memset(m, 0, sizeof(m));
		m[0] = WM_UNICONIFY;
		m[3] = win;
		wind_get(win, WF_UNICONIFY, &m[4], &m[5], &m[6], &m[7]);
		appl_write(apid, 16, m);
	}
	wind_set(win, WF_TOP, 0, 0, 0, 0);
	if (i >= 0)
		open_item(i);
}

/* ---- the open chat's messages ---- */

/* ids are numbers as text (a network's own may be longer): the shorter
   one is the smaller, else as text */
static int id_cmp(const char *a, const char *b)
{
	size_t la = strlen(a), lb = strlen(b);
	if (la != lb)
		return la < lb ? -1 : 1;
	return strcmp(a, b);
}

static short find_msg(const char *id)
{
	short i;
	for (i = 0; i < nmsg; i++)
		if (!strcmp(msgs[i].id, id))
			return i;
	return -1;
}

/* ---- photos in the chat (DESIGN 3.5, 5.1): each in a box of its own
   rows, a one-pixel frame, at most 240 pixels wide (half as high where
   the pixels are twice as tall: ST medium's 240 x 90); a gray ground until
   its bytes come. Asked for (get_photo, the 'm' size) when its box is
   drawn, not for every photo of the history; decoded once at the size
   shown (common's pic.c: TJpgDec at 1/2, 1/4 or 1/8 where it can) and
   made into the screen's own form as the media library's window makes its
   pictures (libgem.c's lp_make: dithered to the pens and blitted a pen at
   a time, or the true color screen's format); a cache of 8 (DESIGN's
   memory table), let go when the chat is left ---- */

#define PH_N 8
enum { PH_FREE, PH_WANT, PH_ASKED, PH_GOT, PH_READY, PH_FAILED, PH_STOPPED };
typedef struct {
	char id[ECN_ID];		/* the message's, in the open chat */
	short st;			/* PH_... */
	short w, h, wpl;		/* its size shown, words a row of its form */
	short sx;			/* the form's first pixel: its column, 0-15 (ph_sx) */
	void *form;			/* the screen's own form (PH_READY) */
	unsigned char *jpg;		/* its bytes, PH_GOT: decoded at the event loop's turn */
	long jlen;
	long used;
	short told;			/* its rig line printed */
	short pens;			/* jpg holds the screen's pens, EWPN (ECN_PHOTO_PENS), not a JPEG */
} PHOTO;
static PHOTO photos[PH_N];
/* the photo viewer's picture (DESIGN 5.3), its id "v:" and the message's */
static PHOTO v_ph;
static long ph_turn;
static short ph_due;			/* photos wanted: asked for at the turn's end */
static PIC_PAL ph_pal;
static short ph_pal_made;
static SCRFMT ph_sf;
static short ph_sf_made, ph_sf_ok;

static const SCRFMT *ph_fmt(void)
{
	if (!ph_sf_made) {
		static short info[272];
		int has = planes > 8 && vq_scrninfo(vh, info);
		ph_sf_made = 1;
		ph_sf_ok = scrfmt_set(&ph_sf, planes, has ? info : 0);
	}
	return ph_sf_ok ? &ph_sf : 0;
}

/* a photo's box (frame inside) for message m: w x h pixels */
static void photo_size(const MSG *m, short *w, short *h)
{
	long pw = m->pw > 0 ? m->pw : 320, ph = m->ph > 0 ? m->ph : 240;
	short maxw = 240, room = (cols - TIMEW - 1) * cw - 4;
	if (maxw > room)
		maxw = room;
	if (maxw < 16)
		maxw = 16;
	if (pw > maxw) {
		ph = ph * maxw / pw;
		pw = maxw;
	}
	if (sys_ch < 16)		/* pixels twice as tall: ST medium */
		ph /= 2;
	*w = (short)pw;
	*h = (short)(ph < 8 ? 8 : ph);
}

/* the rows of the chat a photo's box takes, its frame included */
static short photo_rows(const MSG *m)
{
	short w, h;
	photo_size(m, &w, &h);
	return (short)((h + 2 + ch - 1) / ch);
}

static void ph_drop(PHOTO *p)
{
	free(p->form);
	free(p->jpg);
	memset(p, 0, sizeof(*p));
}

static short ph_busy;			/* a photo is being decoded (ph_work) */
static short ph_stop;			/* ...and is to stop: the chat left, Esc, the quit */
static short ph_gen;			/* raised as the photos are let go (ph_free_all) */

static void viewer_close(void);

static void ph_free_all(void)
{
	short i;
	if (ph_busy)
		ph_stop = 1;	/* (the photo in work ends at the next turns: ph_work) */
	ph_gen++;
	viewer_close();		/* its photo is the chat's */
	for (i = 0; i < PH_N; i++)
		ph_drop(&photos[i]);
	ph_due = 0;
}

/* message id's photo at w x h: found (wanted again at another size), or,
   with want, a place made for it (the one drawn longest ago goes) */
static PHOTO *ph_find(const char *id, short w, short h, short want)
{
	short i, old = 0;
	PHOTO *p;
	for (i = 0; i < PH_N; i++)
		if (photos[i].st != PH_FREE && !strcmp(photos[i].id, id)) {
			p = &photos[i];
			if (want && (p->w != w || p->h != h)) {	/* another size: made again */
				free(p->form);
				p->form = 0;
				free(p->jpg);
				p->jpg = 0;
				p->w = w;
				p->h = h;
				p->st = PH_WANT;
				ph_due = 1;
			}
			p->used = ++ph_turn;
			return p;
		}
	if (!want)
		return 0;
	for (i = 0; i < PH_N; i++) {
		if (photos[i].st == PH_FREE) {
			old = i;
			break;
		}
		if (photos[i].used < photos[old].used)
			old = i;
	}
	p = &photos[old];
	ph_drop(p);
	strlcpy_(p->id, id, sizeof(p->id));
	p->w = w;
	p->h = h;
	p->st = PH_WANT;
	p->used = ++ph_turn;
	ph_due = 1;
	return p;
}

/* the entry of a photo in work: the viewer's ("v:id"), or the chat's
   (a thumbnail's id is "t:id") */
static PHOTO *ph_entry(const char *id)
{
	if (id[0] == 'v' && id[1] == ':')
		return v_ph.st != PH_FREE && !strcmp(v_ph.id, id) ? &v_ph : 0;
	return ph_find(id, 0, 0, 0);
}

static short v_win, v_wx, v_ww;	/* (the viewer's: below) */

/* where the viewer's picture starts on the screen, by its 16-pixel group:
   its form's rows start that many pixels into their first word, so the
   VDI's copy to the screen moves whole words, no shift (NVDI's copy with
   one was some 50 ms of a stock Falcon's for the viewer's 429 x 321 in 256
   colors). 0 where the planes aren't the screen's words (true color);
   a window moved after shifts again. Not the chat's photos: a word more
   a row of each (their boxes start off the group) left a 4 MB Falcon under
   NVDI too little in one piece for the viewer's 429 x 321 */
static short ph_sx(const char *id, short w)
{
	if (planes > 8 || id[0] != 'v' || id[1] != ':' || v_win < 0)
		return 0;
	return (short)((v_wx + (v_ww - w) / 2) & 15);
}

/* the decoded picture into the photo's form, the screen's own: in true
   color each pixel in its format (scrfmt.c, as libgem.c's lp_make); with
   a palette dithered to the screen's registers (scrpens.c) and written
   into the planes, 16 pixels a word, then into the screen's form by the
   VDI (vr_trnfm, once): no pass a pen */
static short ph_make(const char *id, short w, short h, const PIC *p, const unsigned char *pens)
{
	static unsigned long spread[16];	/* a nibble's 4 bits, a byte apart */
	short sx = ph_sx(id, w);
	short wpl = (short)((w + sx + 15) / 16), x, y, b, y0, k;
	/* the band's rows: some 2000 pixels (1500 in 8 planes), a stock
	   Falcon's 11 ms or so with its vr_trnfm, a turn's chance after each
	   (2000 in 8 planes were 15 ms, 4000 in 4 were 22) */
	short px_band = planes > 4 ? 1500 : 2000;
	short step = w >= px_band ? 1 : w * 16 <= px_band ? 16 : (short)(px_band / w);	/* (std: 16 rows at most) */
	short ww = (short)(wpl * 16);		/* the form's row, in pixels */
	long bits = planes <= 8 ? planes : ph_fmt() ? ph_fmt()->bytes * 8 : 16;
	long n = (long)wpl * 2 * h * bits, row0;
	unsigned short *std = 0;
	PHOTO *e;
	if (planes > 8 && !ph_fmt())
		return 0;
	if (planes <= 8 && !pens)
		return 0;
	e = ph_entry(id);		/* still wanted? */
	/* with a palette every word of the form is written (vr_trnfm, a band
	   at a time, the rows' last pixels 0): no clearing first, which was
	   17 ms of a stock Falcon's for the viewer's 572 x 429 in 256 colors */
	if (!e || e->w != w || e->h != h || !(e->form = planes <= 8 ? malloc((size_t)n) : calloc(1, (size_t)n)))
		return 0;
	e->wpl = wpl;
	e->sx = sx;
	if (planes > 8) {
		const SCRFMT *f = ph_fmt();
		for (y = 0; y < h; y++) {
			if ((y & 15) == 15 && pic_poll && !pic_poll())
				return 0;	/* (its form freed with the entry) */
			scrfmt_row(f, p->px + (long)y * w, w, (unsigned char *)e->form + (long)y * wpl * 16 * f->bytes);
		}
		return 1;
	}
	/* with a palette: a band of rows (16, 4 for a wide one) at a time into the planes, 16
	   pixels a word, then into the screen's form by the VDI, the band's
	   rows of it (interleaved planes: a row's words together), a turn's
	   chance between bands (pic_poll's: the entry may go meanwhile) */
	if (!(std = malloc((size_t)wpl * 2 * 16 * planes)))
		return 0;
	if (!spread[1])
		for (b = 1; b < 16; b++)
			spread[b] = (b & 1 ? 1UL : 0) | (b & 2 ? 1UL << 8 : 0) | (b & 4 ? 1UL << 16 : 0) | (b & 8 ? 1UL << 24 : 0);
	for (y0 = 0, row0 = 0; y0 < h; y0 += step) {
		short band = h - y0 < step ? h - y0 : step;
		long plane = (long)wpl * band;		/* words a plane, in the band */
		MFDB src, dst;
		for (y = 0; y < band; y++, row0 += w) {
			const unsigned char *r = pens + row0;
			unsigned short *o = std + y * wpl;
			for (x = 0; x < ww; x += 16, o++) {
				/* each pen's bits spread a byte apart (spread[]), 8
				   pixels shifted in: a plane's 8 bits in each byte of
				   the low nibbles' longs (pens' bits 0-3) and the high
				   ones' (4-7), the first pixel's on top; twice for the
				   16 of a word (a pixel's own bits one at a time took
				   12 us a pixel). A plane's word is then two bytes of
				   them, read as bytes: no shift by a plane's 8s, no
				   long multiply (__mulsi3 on a 68000) for its place,
				   which were half the time of a band of 240 x 8 */
				union {
					unsigned long l[4];	/* low 0-7, low 8-15, high 0-7, high 8-15 */
					unsigned char c[16];
				} u;
				unsigned char pad[16];
				const unsigned char *px = r + x - sx;
				unsigned long lo = 0, hi = 0;
				unsigned short *q = o;
				if (x < sx || w + sx - x < 16) {	/* (the row's first and last groups) */
					for (k = 0; k < 16; k++)
						pad[k] = x + k >= sx && x + k < w + sx ? r[x + k - sx] : 0;
					px = pad;
				}
				for (k = 0; k < 8; k++) {
					unsigned char v = *px++;
					lo = lo << 1 | spread[v & 15];
					hi = hi << 1 | spread[v >> 4];
				}
				u.l[0] = lo;
				u.l[2] = hi;
				lo = hi = 0;
				for (k = 0; k < 8; k++) {
					unsigned char v = *px++;
					lo = lo << 1 | spread[v & 15];
					hi = hi << 1 | spread[v >> 4];
				}
				u.l[1] = lo;
				u.l[3] = hi;
				/* plane b's 8 bits: byte 3 - b of a long (big-endian) */
				for (b = 0; b < planes; b++, q += plane) {
					const unsigned char *c = u.c + (b & 4 ? 8 : 0) + 3 - (b & 3);
					*q = (unsigned short)(c[0] << 8 | c[4]);
				}
			}
		}
		if (pic_poll && !pic_poll()) {
			free(std);
			return 0;
		}
		e = ph_entry(id);
		if (!e || !e->form) {
			free(std);
			return 0;
		}
		memset(&src, 0, sizeof(src));
		memset(&dst, 0, sizeof(dst));
		src.fd_addr = std;
		dst.fd_addr = (unsigned short *)e->form + (long)y0 * wpl * planes;
		src.fd_w = dst.fd_w = (short)(wpl * 16);
		src.fd_h = dst.fd_h = band;
		src.fd_wdwidth = dst.fd_wdwidth = wpl;
		src.fd_nplanes = dst.fd_nplanes = planes;
		src.fd_stand = 1;
		vr_trnfm(vh, &src, &dst);	/* the band into the screen's own form */
	}
	free(std);
	return 1;
}

static void ph_rows_dirty(const char *id);
static void say_notice(const char *s);
static void viewer_take(short sv, const ECN_EVENT *ev);

/* a photo's bytes came (ECN_EV_PHOTO): kept (valid only until the next
   poll) until the event loop's turn decodes them (ph_work) */
static void ph_take(short sv, const ECN_EVENT *ev)
{
	PHOTO *e;
	if (ev->code & ECN_PHOTO_BIG) {	/* the big one: the viewer's (5.3) */
		viewer_take(sv, ev);
		return;
	}
	e = ph_find(ev->msg.id, 0, 0, 0);
	if (!e)
		return;
	free(e->jpg);
	e->jpg = 0;
	if (!ev->data || ev->len <= 0 || !(e->jpg = malloc((size_t)ev->len))) {
		char why[sizeof(ev->text)];
		e->st = PH_FAILED;
		/* why, as a passing notice (DESIGN 5.1's Notices); its box gray,
		   crossed */
		to_atari(ev->data ? "Not enough memory for the photo" : ev->text[0] ? ev->text : "The photo didn't come",
			 why, sizeof(why), 0);
		say_notice(why);
		ph_rows_dirty(e->id);
		NF_LINE("ECHAT photo %s %s failed %s\n", cur_id, e->id, ev->data ? "no memory" : ev->text);
		return;
	}
	memcpy(e->jpg, ev->data, (size_t)ev->len);
	e->jlen = ev->len;
	e->pens = (ev->code & ECN_PHOTO_PENS) != 0;
	e->st = PH_GOT;
}

/* the photo's rows in view, and only they, drawn again */
static void ph_rows_dirty(const char *id)
{
	short r, first = -1;
	for (r = 0; r < rows && top_line + r < nlines; r++) {
		LINE *l = &lines[top_line + r];
		short k = msg_at(l->off);
		if ((l->kind & L_TYPE) == L_PHOTO && k >= 0 && !strcmp(msgs[k].id, id)) {
			/* its inside only (draw_text's RW_PIC); shown[] is the
			   screen's as it is: a scroll still to come (pending_scroll)
			   moves the entry to row r */
			short e = r + pending_scroll;
			if (e >= 0 && e < SHOWN_MAX)
				shown[e].pic = 1;
			if (first < 0)
				first = r;
		}
	}
	if (first >= 0) {
		if (first < text_dirty_row)
			text_dirty_row = first;
		dirty |= D_TEXT;
	}
}

/* ---- the decode on a stack of its own (common's coro.h): pic.c calls
   pic_poll after every block of its JPEG and every row of its scaler,
   PIC.OVL's dither every 4 rows; once PH_SLICE ms have gone ph_poll goes
   back to the main stack (coro_yield), and the event loop resumes the work
   from its idle turn (ph_work). The window's turns are the loop's own,
   never nested in the decode. The chat left, Esc or the quit tell it to
   stop (ph_stop): it gives back what it holds on its way out, and its
   stack is freed once it has ended. The longest stretch without an event
   call while a photo is in work is kept for the rigs' line (the
   guidelines' Speed: AESGAP) ---- */
#define PH_SLICE 10	/* (the turn's own work after it, the services' and the drawing's, some 25 ms) */
#define PH_STACK 8192			/* (a photo's work used 1.5 KB of it: the rigs' "photo stack" line) */
static char *ph_stack;
static unsigned long ph_last, ph_gap;

/* the photo in work, the job's: its bytes and size, taken from its entry */
static struct {
	char id[ECN_ID];
	unsigned char *jpg;
	long jlen;
	short w, h, gen, pens;		/* pens: jpg is the screen's pens (EWPN), not a JPEG */
} ph_in;

/* the photo's decode may hold the DSP (common's dspjpeg.c, its Dsp_Lock)
   from its first block to its last, across the turns it yields: no
   service is stepped meanwhile, so TLS.OVL's modexp (a key exchange) never
   finds the DSP taken and falls back to a long stretch on the 68030
   (net_turn) */
static short ph_dsp_job;
static short ph_net_long;	/* this turn's service step was long: the next one waits (net_turn) */
static short ph_hold;		/* and this turn's photo slice (or a photo's start: its first
				   slice is coro_start's) waits for the next turn; 2 even
				   after a turn that waited (the slider's, a long step's) */
static short ph_held;		/* the last turn's did */
static short ph_drew;		/* this turn drew the pane: no photo started in it (ph_work) */

static void ph_gap_now(void)
{
	unsigned long now = pf_ms();
	if (now - ph_last > ph_gap)
		ph_gap = now - ph_last;
}

static int ph_poll(void)
{
	if (pf_ms() - ph_last >= PH_SLICE) {
		ph_gap_now();
		coro_yield();		/* (ph_resume sets ph_last) */
	}
	return !ph_stop && !quit;
}

/* PIC.OVL (common's atari/pic_ovl.c): loaded, its table of nearest pens
   read from NEAR.DAT beside ECHAT.PRG and the DSP checked, a step a turn,
   once the first photo is to be dithered; 1 the DSP dithers, 0 the CPU
   (no PIC.OVL, an ST, no DSP), -1 not settled yet */
static short ph_ovl = -1;
static char ph_near[160];
static long ph_key;
/* PIC.OVL's load, its first step (about 100 ms of a stock Falcon): a turn
   of its own, as TLS.OVL's (net_begin), in the services' place in the
   event loop's turn (ui_turn), "Loading the picture viewer..." on the
   screen first. 1 asked for by ph_work; 2 done this turn (ph_work then
   leaves the turn as it is: no decode slice in it) */
static short ph_ovl_due, ph_ovl_loaded;
/* the next turn without the services' step (ui_turn): PIC.OVL's steps after
   its load and a photo's first slice (the decoder's set-up) each in a turn
   of their own, not after a packet's work */
static short ph_quiet;

static void ph_ovl_load(void)
{
	char was[sizeof(status)];
	unsigned long t;
	strlcpy_(was, status, sizeof(was));
	set_status("Loading the picture viewer...");
	flush_dirty();
	graf_mouse(BUSYBEE, 0);
	aes_profile_tag("photo PIC.OVL load");	/* (the speed rig's line of its own) */
	t = pf_ms();
	ph_ovl = (short)pic_ovl_step(&ph_pal, ph_near, ph_key);
	NF_LINE("ECHAT photo PIC.OVL load in %lu ms\n", pf_ms() - t);
	graf_mouse(ARROW, 0);
	ph_ovl_loaded = 1;
	ph_ovl_due = 2;
	ph_quiet = 1;		/* (the status line put back, in a turn of its own too) */
	if (!strcmp(status, "Loading the picture viewer..."))
		set_status(was);
}

/* the screen's colors by register (common's scrpens.c, EPDF's way): the
   dither's pens are then the registers, written straight into the planes.
   Made once and kept (its table of nearest pens with it: NEAR.DAT through
   PIC.OVL between starts). In turns of their own, no service stepped in
   them (ph_quiet): the registers read (scr_pens, 256 vq_color and their
   divisions: some 45 ms of a stock Falcon's in 256 colors under NVDI),
   then the palette made (pic_pal_init: 20 ms); together, after a
   packet's work, they were a 95 ms turn. 1 once made */
static unsigned long svc_ms;	/* this turn's services' step took (ui_turn) */

static short ph_pal_ready(void)
{
	static unsigned char rgb[256][3];
	static short stage, n;
	short i;
	if (ph_pal_made)
		return 1;
	/* (16 pens or fewer too: the palette's table of nearest pens cleared,
	   32 KB, and a call sealed by the services in the same turn were
	   55 ms of a stock Falcon's in 16 colors) */
	ph_quiet = 1;	/* (the next turn's step without the services' before it) */
	if (stage == 0 || svc_ms >= 5) {
		stage = stage ? stage : 1;	/* (this turn stepped them: nothing more in it) */
		return 0;
	}
	if (stage == 1) {
		n = (short)scr_pens(vh, planes, rgb);
		stage = 2;
		return 0;
	}
	pic_pal_init(&ph_pal, n > 1 ? n : 2, (const unsigned char (*)[3])rgb);
	ph_pal_made = 1;
	for (ph_key = 0, i = 0; i < ph_pal.n; i++)	/* the palette's sum: its table's key */
		ph_key = ph_key * 31 + ((long)ph_pal.rgb[i][0] << 16 | ph_pal.rgb[i][1] << 8 | ph_pal.rgb[i][2]);
	inf_path(ph_near, sizeof(ph_near), "near.dat");
	return 1;
}

static void viewer_ready(short ok);

/* two 5-6-5 pixels weighed a/32 of c1: red and blue together, green
   apart, each a 16 by 16 multiply (mulu.w: no long multiply's call) */
static inline unsigned short blend565(unsigned short c0, unsigned short c1, unsigned short a)
{
	unsigned short b = 32 - a;
	unsigned long rb = (unsigned long)(unsigned short)(c0 & 0xF81F) * b +
			   (unsigned long)(unsigned short)(c1 & 0xF81F) * a;
	unsigned long g = (unsigned long)(unsigned short)(c0 & 0x07E0) * b +
			  (unsigned long)(unsigned short)(c1 & 0x07E0) * a;
	return (unsigned short)(((rb >> 5) & 0xF81F) | ((g >> 5) & 0x07E0));
}

/* a thumbnail's few pixels enlarged to w x h, smoothly: each of its rows
   across first (a few rows), then each row down from the two around it;
   a turn's chance every 8 rows (the decode's poll) */
static PIC *pic_enlarge(const PIC *q, short w, short h)
{
	PIC *p = calloc(1, sizeof(PIC));
	unsigned short *across = malloc((size_t)q->h * w * 2);
	short x, y;
	long f, sx = q->w > 1 ? ((long)(q->w - 1) << 5) / (w > 1 ? w - 1 : 1) : 0;
	long sy = q->h > 1 ? ((long)(q->h - 1) << 5) / (h > 1 ? h - 1 : 1) : 0;
	if (!p || !across || !(p->px = malloc((size_t)w * h * 2))) {
		free(across);
		free(p);
		return 0;
	}
	p->w = w;
	p->h = h;
	p->how = q->how;
	for (y = 0; y < q->h; y++) {
		const unsigned short *r = q->px + (long)y * q->w;
		unsigned short *o = across + (long)y * w;
		if (pic_poll && !pic_poll()) {
			free(across);
			pic_free(p);
			return 0;
		}
		for (x = 0, f = 0; x < w; x++, f += sx) {
			short x0 = (short)(f >> 5), a = (short)(f & 31);
			o[x] = a && x0 + 1 < q->w ? blend565(r[x0], r[x0 + 1], (unsigned short)a) : r[x0];
		}
	}
	for (y = 0, f = 0; y < h; y++, f += sy) {
		short y0 = (short)(f >> 5), a = (short)(f & 31);
		const unsigned short *r0 = across + (long)y0 * w, *r1 = y0 + 1 < q->h ? r0 + w : r0;
		unsigned short *o = p->px + (long)y * w;
		if (pic_poll && !pic_poll()) {	/* (4 rows of 240 took 20 ms) */
			free(across);
			pic_free(p);
			return 0;
		}
		if (!a || r1 == r0)
			memcpy(o, r0, (size_t)w * 2);
		else
			for (x = 0; x < w; x++)
				o[x] = blend565(r0[x], r1[x], (unsigned short)a);
	}
	free(across);
	return p;
}

/* the viewer's photo decoded (ph_job), smaller where its size finds no
   room: a 4 MB Falcon under NVDI had some 600 KB free in one piece, and
   572 x 429 asks for 735 KB of pixels and alpha, then the pens beside
   them. What comes after the picture (the pens with a palette, else the
   room of the screen's form) is taken first, so a picture that fits is
   never decoded to fail after it; each try three quarters of the last,
   not under 64 x 32. The size made in *w, *h; *pens, or *after (given
   back just before ph_make takes the form) */
static PIC *ph_viewer_decode(short *w, short *h, unsigned char **pens, void **after, int *why)
{
	for (;;) {
		long n = (long)*w * *h;
		void *r = malloc((size_t)(planes <= 8 ? n : n * 2));
		PIC *p = r ? pic_decode(ph_in.jpg, ph_in.jlen, *w, *h, 4000000L, why) : 0;
		if (!r)
			*why = PIC_MEMORY;
		if (p) {
			if (planes <= 8)
				*pens = r;
			else
				*after = r;
			return p;
		}
		free(r);
		if (*why != PIC_MEMORY || ph_stop || quit || *w * 3 / 4 < 64 || *h * 3 / 4 < 32)
			return 0;
		*w = (short)((long)*w * 3 / 4);
		*h = (short)((long)*h * 3 / 4);
		NF_LINE("ECHAT photo %s %s at %dx%d: memory\n", cur_id, ph_in.id, *w, *h);
	}
}

/* EWeb's EWPN pens (what a Gateway made for the palette it was sent, net.h's palette: this screen's) as a byte a pen,
   w by h: the box exactly (*w, *h: a chat's photo, the pens stretched or squeezed to it by nearest pixel) or, with fit,
   the pens' own size cut down, its shape kept, to the room (*w, *h) and no bigger (the viewer's); *w and *h are the size
   made. 0: not pens for this screen (a header that is not EWPN's, more pens than the screen has, too short) or no memory.
   The pens' bits are 1, 2, 4 or 8 a pixel, a row a whole number of bytes, high bits first (aerapens.c) */
static unsigned char *ph_ewpn(const unsigned char *d, long n, short *w, short *h, short fit)
{
	short sw, sh, bits, rb, tw = *w, th = *h, x, y, sy = 0;
	long err;
	unsigned char *out, *o;
	short *xmap;
	if (n < 20 || memcmp(d, "EWPN", 4) || d[4] != 1 || planes > 8)
		return 0;
	bits = d[5];
	if ((bits != 1 && bits != 2 && bits != 4 && bits != 8) || d[7] + 1 > (1 << planes))
		return 0;
	sw = (short)(d[8] << 8 | d[9]);
	sh = (short)(d[10] << 8 | d[11]);
	rb = (short)((sw * bits + 7) / 8);
	if (sw < 1 || sh < 1 || n < 20 + (long)rb * sh)
		return 0;
	if (fit) {			/* no bigger than it is, and its shape kept (ST medium: its pixels are twice as tall) */
		short eh = sys_ch < 16 ? (short)((sh + 1) / 2) : sh;
		if (sw <= tw && eh <= th)
			tw = sw, th = eh;
		else if ((long)sw * th > (long)eh * tw)
			th = (short)((long)eh * tw / sw);
		else
			tw = (short)((long)sw * th / eh);
		if (tw < 1 || th < 1)
			return 0;
	}
	out = malloc((size_t)tw * th);
	xmap = malloc((size_t)tw * sizeof(short));
	if (!out || !xmap) {
		free(out);
		free(xmap);
		return 0;
	}
	err = 0;
	for (x = 0, sy = 0; x < tw; x++) {		/* the source column of each: no division in the loops */
		xmap[x] = sy;
		for (err += sw; err >= tw; err -= tw)
			sy++;
	}
	o = out;
	err = 0;
	for (y = 0, sy = 0; y < th; y++) {
		const unsigned char *r = d + 20 + (long)sy * rb;
		for (x = 0; x < tw; x++) {
			short sx = xmap[x];
			unsigned char v = r[sx * bits >> 3];
			if (bits == 8)
				*o++ = v;
			else
				*o++ = (unsigned char)((v >> (8 - bits - ((sx * bits) & 7))) & ((1 << bits) - 1));
		}
		for (err += sh; err >= th; err -= th)
			sy++;
		if ((y & 15) == 15 && pic_poll && !pic_poll()) {
			free(out);
			free(xmap);
			return 0;
		}
	}
	free(xmap);
	*w = tw;
	*h = th;
	return out;
}

/* the photo decoded, dithered and made into the screen's form, on its
   own stack (ph_work started it). The DSP's dither is PIC.OVL's of the
   whole picture (pic_ovl_dither), its poll every 4 rows a turn's chance;
   else the CPU's, in turns */
static void ph_job(void *arg)
{
	PHOTO *e;
	PIC *p;
	unsigned char *pens = 0;
	void *after = 0;
	short ok = 0, dsp = 0, w = ph_in.w, h = ph_in.h, decoded = 0;
	int why = 0;
	unsigned long t0, t1, t2;
	(void)arg;
#ifdef PH_SPLIT
	{
		/* (the rigs' split, a build of its own: the decode at the
		   JPEG's own size, at the box's, and at half, each in one piece,
		   with the CPU and, where there is one, the DSP) */
		long sw = 0, sh = 0;
		PIC *q;
		unsigned long a;
		const PIC_DSP *keep = pic_dsp;
		short k;
		pic_poll = 0;
		pic_size(ph_in.jpg, ph_in.jlen, &sw, &sh);
		for (k = 0; k < 2 && (!k || keep); k++) {
			static const char *const by[2] = { "the CPU", "the DSP" };
			pic_dsp = k ? keep : 0;
			a = pf_ms();
			q = pic_decode(ph_in.jpg, ph_in.jlen, (int)sw, (int)sh, 4000000L, &why);
			NF_LINE("ECHAT photo split %s: its own %ldx%ld in %lu ms (1/%d, how %d)\n", by[k], sw, sh,
				pf_ms() - a, q ? 1 << q->scale : 0, q ? q->how : -1);
			pic_free(q);
			a = pf_ms();
			q = pic_decode(ph_in.jpg, ph_in.jlen, w, h, 4000000L, &why);
			NF_LINE("ECHAT photo split %s: the box's %dx%d in %lu ms (1/%d)\n", by[k], w, h, pf_ms() - a,
				q ? 1 << q->scale : 0);
			pic_free(q);
			a = pf_ms();
			q = pic_decode(ph_in.jpg, ph_in.jlen, (int)sw / 2, (int)sh / 2, 4000000L, &why);
			NF_LINE("ECHAT photo split %s: half, %ldx%ld in %lu ms (1/%d)\n", by[k], sw / 2, sh / 2,
				pf_ms() - a, q ? 1 << q->scale : 0);
			pic_free(q);
		}
		pic_dsp = keep;
	}
#endif
	t0 = pf_ms();
	pic_poll = ph_poll;
	pic_scale_poll_rows = 1;
	/* (not when the DSP failed its check or stopped answering before:
	   the 68030's decode then, and the services go on) */
	ph_dsp_job = pic_dsp != 0 && strcmp(pic_dsp_state(), "68030");
	if (ph_in.pens) {
		/* the Gateway made it for this screen's pens (net.h's palette): no decode and no dither, the pens as they
		   are, to the box's size (a chat's photo) or no bigger than its window (the viewer's) */
		pens = ph_ewpn(ph_in.jpg, ph_in.jlen, &w, &h, ph_in.id[0] == 'v');
		if (pens && ph_in.id[0] == 'v' && (w != v_ph.w || h != v_ph.h)) {
			v_ph.w = w;
			v_ph.h = h;
		}
		if (!pens)
			why = PIC_DAMAGED;
		p = 0;
		ph_dsp_job = 0;
	} else if (ph_in.id[0] == 't' && ph_in.id[1] == ':') {
		/* a thumbnail (DESIGN 3.5): at its own few pixels, then enlarged
		   smoothly to the box, blurred as it should look */
		long sw = 0, sh = 0;
		PIC *q = 0;
		const PIC_DSP *keep = pic_dsp;
		ph_dsp_job = 0;
		pic_dsp = 0;		/* (a few pixels: the 68030's, without the DSP's start) */
		if (pic_size(ph_in.jpg, ph_in.jlen, &sw, &sh) && sw > 0 && sh > 0 && sw <= 160 && sh <= 160)
			q = pic_decode(ph_in.jpg, ph_in.jlen, (int)sw, (int)sh, 40000L, &why);
		pic_dsp = keep;
		p = q ? pic_enlarge(q, w, h) : 0;
		pic_free(q);
	} else if (ph_in.id[0] == 'v') {
		p = ph_viewer_decode(&w, &h, &pens, &after, &why);
		if (p && (w != v_ph.w || h != v_ph.h)) {
			v_ph.w = w;	/* (ph_make's check, the viewer's centering) */
			v_ph.h = h;
		}
	} else
		p = pic_decode(ph_in.jpg, ph_in.jlen, w, h, 4000000L, &why);
	ph_dsp_job = 0;
	if (ph_in.id[0] != 'v')
		free(ph_in.jpg);	/* (the viewer's are kept for Save: v_jpg) */
	ph_in.jpg = 0;
	t1 = pf_ms();
	ph_poll();		/* (a turn's chance between the steps: each its own set-up) */
	if (p && planes <= 8 && !ph_stop && (pens || (pens = malloc((size_t)w * h)) != 0)) {
		dsp = ph_ovl == 1 && pic_ovl_dither(p, &ph_pal, pens);
		if (!dsp && !pic_dither(p, &ph_pal, pens)) {
			free(pens);
			pens = 0;
		}
	}
	t2 = pf_ms();
	ph_poll();
	if (p && pens) {
		pic_free(p);		/* (the pens are all ph_make needs: its memory back first) */
		p = 0;
		decoded = 1;
	}
	free(after);
	if (!ph_stop && !quit && (p || pens) && (planes > 8 || pens))
		ok = ph_make(ph_in.id, w, h, p, pens);
	pic_poll = 0;
	ph_gap_now();
	/* (a turn may have let its entry go: the chat left, another made in its place) */
	e = ph_gen == ph_in.gen || ph_in.id[0] == 'v' ? ph_entry(ph_in.id) : 0;
	if (e) {
		e->st = ok ? PH_READY : PH_FAILED;
		if (!ok) {
			free(e->form);
			e->form = 0;
		}
	}
	NF_LINE("ECHAT photo time %s %ld bytes: decoded%s in %lu ms, %s in %lu ms, made in %lu ms; the longest "
		"stretch without an event call %lu ms%s\n", ph_in.id, ph_in.jlen,
		pic_dsp ? (strcmp(pic_dsp_state(), "DSP") ? " (the DSP offered, the 68030's)" : " by the DSP") : "", t1 - t0,
		dsp ? "the DSP's dither" : "the dither", t2 - t1, pf_ms() - t2, ph_gap, ph_stop ? " (stopped)" : "");
	NF_LINE("ECHAT photo stack %ld of %d bytes used\n", coro_used(ph_stack, PH_STACK), PH_STACK);
	if (!ok)
		NF_LINE("ECHAT photo %s %s failed %s\n", cur_id, ph_in.id, ph_stop || quit ? "stopped" :
			!p && !decoded ? pic_why_text(why) : "no memory");
	if (p)
		pic_free(p);
	free(pens);
	if (e && ph_in.id[0] == 'v')
		viewer_ready(ok);
	else if (e)	/* (a failed one too: its box's words) */
		ph_rows_dirty(ph_in.id[0] == 't' && ph_in.id[1] == ':' ? ph_in.id + 2 : ph_in.id);
}

/* the job's next slice, from the event loop's idle turn (ph_work); its
   stack freed once it has ended */
static void ph_resume(void)
{
	ph_last = pf_ms();
	aes_profile_tag("photo");
	if (coro_resume())
		return;
	free(ph_stack);
	ph_stack = 0;
	ph_busy = ph_stop = 0;
}

/* the photo in work ended now (the quit): told to stop, then resumed
   until it has given back what it holds */
static void ph_end(void)
{
	ph_stop = 1;
	while (ph_busy)
		ph_resume();
}

/* the event loop's idle turn: the photo in work a slice further, or the
   next one started, the one drawn last of those whose bytes came. A step
   of PIC.OVL's first */
static void ph_work(void)
{
	static short dsp_asked;
	PHOTO *e = 0;
	short i;
	if (ph_ovl_due == 2) {
		ph_ovl_due = 0;
		return;		/* (PIC.OVL's load's turn: nothing more in it) */
	}
	if (ph_busy) {
		ph_resume();
		return;
	}
	if (ph_drew)
		return;		/* (a job's start, its stack's set-up, not after the pane's drawing) */
	if (v_ph.st == PH_GOT)
		e = &v_ph;		/* the viewer's first */
	else
		for (i = 0; i < PH_N; i++)
			if (photos[i].st == PH_GOT && (!e || photos[i].used > e->used))
				e = &photos[i];
	if (!e)
		return;
	if (icons_gem_busy())
		icons_gem_abort();	/* (a picture's job under way is put aside: the chat's photo comes first) */
	if (!dsp_asked) {
		dsp_asked = 1;
		if (dspjpeg_present())
			pic_dsp = &dspjpeg_port_jpeg;	/* a Falcon: baseline JPEGs on its DSP (EPDF's way) */
	}
	if (planes <= 8) {
		if (!ph_pal_ready())
			return;
		if (ph_ovl < 0 && !ph_ovl_loaded) {
			ph_ovl_due = 1;	/* (the next turn's, ui_turn) */
			return;
		}
		if (ph_ovl < 0) {
			static short armed;
			if (!armed) {
				armed = ph_quiet = 1;	/* (the step the next turn's: ph_quiet) */
				return;
			}
			armed = 0;
			aes_profile_tag("photo PIC.OVL");
			ph_ovl = (short)pic_ovl_step(&ph_pal, ph_near, ph_key);
			if (ph_ovl < 0)
				return;		/* (a step a turn: the next turn goes on) */
			NF_LINE("ECHAT photo dither by %s\n", ph_ovl ? "PIC.OVL (the DSP)" : "the CPU");
		}
	}
	if (!ph_stack && !(ph_stack = malloc(PH_STACK))) {
		e->st = PH_FAILED;
		NF_LINE("ECHAT photo %s %s failed no memory\n", cur_id, e->id);
		return;
	}
	/* the bytes are the work's now: the entry may go meanwhile */
	strcpy(ph_in.id, e->id);
	ph_in.jpg = e->jpg;
	ph_in.jlen = e->jlen;
	ph_in.w = e->w;
	ph_in.h = e->h;
	ph_in.gen = ph_gen;
	ph_in.pens = e->pens;
	e->jpg = 0;
	if (!coro_start(ph_job, 0, ph_stack, PH_STACK)) {
		e->jpg = ph_in.jpg;	/* (never: one job at a time, and this is it) */
		return;
	}
	ph_busy = 1;
	ph_stop = 0;
	ph_gap = 0;
	NF_LINE("ECHAT photo start %s %s\n", cur_id, ph_in.id);
	/* its first slice the next turn's, a turn of its own (ph_quiet): not
	   after whatever this turn did (the viewer's bytes taken, its window
	   drawn) */
	ph_quiet = 1;
}

/* the photos wanted since the last turn asked for (at most PH_N: the
   service keeps the newest wishes) */
static void ph_ask(void)
{
	short i;
	ph_due = 0;
	if (cur_svc < 0 || !svc[cur_svc].acct || !cur_id[0])
		return;
	for (i = 0; i < PH_N; i++)
		if (photos[i].st == PH_WANT && !(photos[i].id[0] == 't' && photos[i].id[1] == ':'))
			photos[i].st = svc[cur_svc].net->get_photo(svc[cur_svc].acct, cur_id, photos[i].id, 0) == ECN_OK ?
				       PH_ASKED : PH_FAILED;
}


/* ---- the photo viewer (DESIGN 5.3): a second window, its photo the
   big size (get_photo's big), decoded to fit the screen in the same
   job as the chat's (ph_work, "v:" its id), the chat's own size shown in
   it until then. Left and Right: the chat's photo before or after; Esc,
   ^U or its closer close it; ^S (File > Save photo as...) saves the
   bytes as they came; ^W goes round EChat's windows (winset.c). It
   iconifies where the AES can (common's iconify.c, as EMail's viewer:
   EChat's icon, no words under it) ---- */
#define VKIND icon_kind(NAME | CLOSER | MOVER)
static void set_reply(short m);
static short v_win = -1;
static short v_icon;			/* iconified (WM_ICONIFY) */
static char v_msg[ECN_ID], v_title[ECN_NAME + 32], v_name[16];
static unsigned char *v_jpg;		/* the photo as it came: what Save writes */
static void (*v_jpg_free)(void *);	/* v_jpg the service's, handed over (net.h's take_data): its
					   free_data; else 0, our own malloc */
static long v_jlen;
static short v_wx, v_wy, v_ww, v_wh;	/* its work area */
static short v_save_due;		/* Save asked before the bytes came */
static short v_draw_due;		/* its picture made: drawn in the next turn (viewer_draw_new) */
/* the AES's first WM_REDRAW for the viewer as it opened, all of it drawn
   in the open's own turn since (viewer_open): left, as EMail's
   win_skip_open_redraw. The whole window filled white in a turn of its
   own was 65 ms of a stock Falcon's in 16 colors with a service's step
   after it, 80 in 256 under NVDI. TOS's AES sends it a turn or two after
   the open: it is left until a key or a click comes (what could show
   something over the viewer) or half a second has gone (ui_turn) */
static short v_skip_redraw;
static unsigned long v_skip_at;
static void viewer_redraw(short ax, short ay, short aw, short ah);
static void file_menu_update(void);
static void viewer_save(void);

/* the viewer's title: v_title, and while a Save waits for the photo to
   come, that it will be saved then (decided 13 Dec 2026: in the title,
   which the viewer doesn't cover as it covers the chat's header and its
   notices on a 640 x 480 screen): " EChat - Photo: Dana Cohen, 09:53 (saved when
   it has come) " */
static void viewer_name(void)
{
	static char shown[sizeof(v_title) + 32];
	short n;
	if (v_win < 0)
		return;
	strlcpy_(shown, v_title, sizeof(shown));
	if (v_save_due) {
		n = strlen(shown);
		if (n && shown[n - 1] == ' ')
			shown[--n] = 0;
		strlcpy_(shown + n, " (saved when it has come) ", sizeof(shown) - n);
	}
	wind_set_str(v_win, WF_NAME, shown);
}

static void viewer_close(void)
{
	if (ph_busy && ph_in.id[0] == 'v')
		ph_stop = 1;
	if (v_win >= 0) {
		winset_remove(&wins, v_win);
		wind_close(v_win);
		wind_delete(v_win);
		v_win = -1;
		v_icon = 0;
		NF_LINE("ECHAT viewer closed\n");
	}
	if (v_ph.jpg == v_jpg)
		v_ph.jpg = 0;		/* (one copy: v_jpg's) */
	ph_drop(&v_ph);
	if (v_jpg_free)
		v_jpg_free(v_jpg);
	else
		free(v_jpg);
	v_jpg = 0;
	v_jpg_free = 0;
	v_jlen = 0;
	v_save_due = 0;
	v_draw_due = 0;
	v_skip_redraw = 0;
	v_msg[0] = 0;
	file_menu_update();
}

/* the viewer's picture: the photo's shape at its big size (2.5 times the
   chat's, Telegram's 800 against 320), at most what the screen's work
   area leaves; half as high where pixels are twice as tall */
static void viewer_size(const MSG *m, short *w, short *h)
{
	short bx, by, bw, bh;
	long pw = m->pw > 0 ? m->pw : 320, ph = m->ph > 0 ? m->ph : 240, mw, mh;
	wind_calc(WC_WORK, VKIND, desk_x, desk_y, desk_w, desk_h, &bx, &by, &bw, &bh);
	mw = bw - 8;
	mh = bh - 8;
	pw = pw * 5 / 2;
	ph = ph * 5 / 2;
	if (sys_ch < 16)
		ph /= 2;
	if (pw > mw) {
		ph = ph * mw / pw;
		pw = mw;
	}
	if (ph > mh) {
		pw = pw * mh / ph;
		ph = mh;
	}
	*w = (short)(pw < 16 ? 16 : pw);
	*h = (short)(ph < 16 ? 16 : ph);
}

/* message m's photo in the viewer: asked for at its big size, the window
   opened at once (or brought forward with it) */
static void viewer_open(short m)
{
	short w, h, x, y, bx, by, bw, bh;
	char t[8];
	MSG *g = &msgs[m];
	if (g->kind != ECN_KIND_PHOTO || cur_svc < 0 || !svc[cur_svc].acct)
		return;
	if (v_win >= 0 && !strcmp(v_msg, g->id)) {
		wind_set(v_win, WF_TOP, 0, 0, 0, 0);
		return;
	}
	viewer_close();
	viewer_size(g, &w, &h);
	if (svc[cur_svc].net->get_photo(svc[cur_svc].acct, cur_id, g->id, 1) != ECN_OK) {
		say_notice("The photo can't be asked for now");
		return;
	}
	strlcpy_(v_msg, g->id, sizeof(v_msg));
	v_ph.id[0] = 'v';
	v_ph.id[1] = ':';
	strlcpy_(v_ph.id + 2, g->id, sizeof(v_ph.id) - 2);
	v_ph.w = w;
	v_ph.h = h;
	v_ph.st = PH_ASKED;
	/* its name and the file's proposal: the sender and the time
	   (" EChat - Photo: Dana Cohen, 09:53 ", dana0953.jpg: a name EChat gives, in
	   lower case, the guidelines' 6.6) */
	when_text(g->time, t, sizeof(t), 1);
	snprintf(v_title, sizeof(v_title), " EChat - Photo: %s, %s ", g->from[0] ? g->from : "You", t);
	{	/* a Hebrew name in display order (the AES draws the title as it is) */
		short n = (short)strlen(v_title);
		if (n <= BIDI_MAX && bidi_has_rtl(v_title, n)) {
			static char vis[BIDI_MAX];
			bidi_visual(v_title, n, 0, vis);
			memcpy(v_title, vis, (size_t)n);
		}
	}
	{
		const char *f = g->from[0] ? g->from : "mine";
		short k, n = 0;
		for (k = 0; f[k] && n < 4; k++)
			if ((f[k] >= 'A' && f[k] <= 'Z') || (f[k] >= 'a' && f[k] <= 'z') || (f[k] >= '0' && f[k] <= '9'))
				v_name[n++] = f[k] >= 'A' && f[k] <= 'Z' ? f[k] + 32 : f[k];
		for (k = 0; t[k] && n < 8; k++)
			if (t[k] >= '0' && t[k] <= '9')
				v_name[n++] = t[k];
		strcpy(v_name + n, ".jpg");
	}
	x = desk_x + (desk_w - w) / 2;
	y = desk_y + (desk_h - h) / 2;
	wind_calc(WC_BORDER, VKIND, x, y, w, h, &bx, &by, &bw, &bh);
	if (bx < desk_x)
		bx = desk_x;
	if (by < desk_y)
		by = desk_y;
	v_win = wind_create(VKIND, bx, by, bw, bh);
	if (v_win < 0) {
		winset_no_window("EChat");	/* the family's words (3.2) */
		ph_drop(&v_ph);
		v_msg[0] = 0;
		return;
	}
	winset_add(&wins, v_win, &v_win);	/* (no memory for it: ^W passes it by) */
	viewer_name();
	wind_open(v_win, bx, by, bw, bh);
	wind_get(v_win, WF_WORKXYWH, &v_wx, &v_wy, &v_ww, &v_wh);
	viewer_redraw(v_wx, v_wy, v_ww, v_wh);	/* (with the open: v_skip_redraw) */
	v_skip_redraw = 1;
	v_skip_at = pf_ms();
	NF_LINE("ECHAT viewer open %s %dx%d\n", g->id, w, h);
	file_menu_update();
}

/* the big photo's bytes (ECN_EV_PHOTO with code 1) */
static void viewer_take(short sv, const ECN_EVENT *ev)
{
	const ECN_NET *net = svc[sv].net;
	if (!v_msg[0] || strcmp(ev->msg.id, v_msg) || v_ph.st != PH_ASKED)
		return;
	/* the service's buffer itself where it hands it over (net.h's
	   take_data: some 200 KB, 50 ms of copying on a Falcon), else a copy */
	if (ev->data && ev->len > 0 && net->take_data && net->free_data && svc[sv].acct &&
	    (v_jpg = net->take_data(svc[sv].acct, ev)) != 0)
		v_jpg_free = net->free_data;
	else if (!ev->data || ev->len <= 0 || !(v_jpg = malloc((size_t)ev->len))) {
		char why[sizeof(ev->text)];
		free(v_jpg);
		v_jpg = 0;
		v_ph.st = PH_FAILED;
		to_atari(ev->data ? "Not enough memory for the photo" : ev->text[0] ? ev->text : "The photo didn't come",
			 why, sizeof(why), 0);
		say_notice(why);
		NF_LINE("ECHAT viewer failed\n");
		if (v_save_due) {	/* nothing to save: the title as it was */
			v_save_due = 0;
			viewer_name();
		}
		if (v_win >= 0)
			form_dial(FMD_FINISH, v_wx, v_wy, v_ww, v_wh);
		return;
	}
	else
		memcpy(v_jpg, ev->data, (size_t)ev->len);
	v_ph.jpg = v_jpg;		/* the job's to read, the viewer's to keep (Save) */
	v_jlen = v_ph.jlen = ev->len;
	v_ph.pens = (ev->code & ECN_PHOTO_PENS) != 0;
	v_ph.st = PH_GOT;
	file_menu_update();
	if (v_save_due) {
		v_save_due = 0;
		viewer_save();
		viewer_name();	/* saved (or the dialog left): the title as it was */
	}
}

/* its picture made (ph_job): drawn, in the next turn (v_draw_due) */
static void viewer_ready(short ok)
{
	NF_LINE("ECHAT viewer %s %s %dx%d\n", ok ? "shown" : "failed", v_msg, v_ph.w, v_ph.h);
	if (v_win < 0)
		return;
	if (!ok) {
		form_dial(FMD_FINISH, v_wx, v_wy, v_ww, v_wh);	/* the AES's redraw: its words */
		return;
	}
	v_draw_due = 1;
	ph_quiet = 1;		/* (that turn without the services' step) */
}

/* the viewer's area (x, y, w, h) drawn: the picture centered on white,
   until it comes the chat's size of it, or "Loading..." */
static void viewer_redraw(short ax, short ay, short aw, short ah)
{
	short r[4], a[4], b[4];
	PHOTO *p = v_ph.st == PH_READY && v_ph.form ? &v_ph : 0;
	const char *say = v_ph.st == PH_FAILED ? "The photo didn't come" : "Loading...";
	if (!p) {
		short k;
		for (k = 0; k < PH_N; k++)
			if (photos[k].st == PH_READY && photos[k].form && !strcmp(photos[k].id, v_msg))
				p = &photos[k];
	}
	b[0] = ax;
	b[1] = ay;
	b[2] = aw;
	b[3] = ah;
	wind_update(BEG_UPDATE);
	graf_mouse(M_OFF, 0);
	set_font(1, 0);
	vswr_mode(vh, 2);
	wind_get(v_win, WF_FIRSTXYWH, &r[0], &r[1], &r[2], &r[3]);
	while (r[2] && r[3]) {
		a[0] = r[0];
		a[1] = r[1];
		a[2] = r[2];
		a[3] = r[3];
		if (rc_intersect(b, a)) {
			clip[0] = a[0];
			clip[1] = a[1];
			clip[2] = a[0] + a[2] - 1;
			clip[3] = a[1] + a[3] - 1;
			text_clip(vh, clip);
			if (!p)
				fill(clip[0], clip[1], clip[2], clip[3], 0);
			if (p) {
				MFDB src, dst;
				short pxy[8], x = v_wx + (v_ww - p->w) / 2, y = v_wy + (v_wh - p->h) / 2;
				short cx1 = x > clip[0] ? x : clip[0], cy1 = y > clip[1] ? y : clip[1];
				short cx2 = x + p->w - 1 < clip[2] ? x + p->w - 1 : clip[2];
				short cy2 = y + p->h - 1 < clip[3] ? y + p->h - 1 : clip[3];
				/* white only around the picture, which covers the rest:
				   the whole area filled first was 50 ms of a stock
				   Falcon's in 256 colors under NVDI for the viewer's
				   572 x 429 */
				if (cx1 > cx2 || cy1 > cy2)
					fill(clip[0], clip[1], clip[2], clip[3], 0);
				else {
					if (cy1 > clip[1])
						fill(clip[0], clip[1], clip[2], cy1 - 1, 0);
					if (cy2 < clip[3])
						fill(clip[0], cy2 + 1, clip[2], clip[3], 0);
					if (cx1 > clip[0])
						fill(clip[0], cy1, cx1 - 1, cy2, 0);
					if (cx2 < clip[2])
						fill(cx2 + 1, cy1, clip[2], cy2, 0);
				}
				if (cx1 <= cx2 && cy1 <= cy2) {
					memset(&src, 0, sizeof(src));
					memset(&dst, 0, sizeof(dst));
					src.fd_addr = p->form;
					src.fd_w = (short)(p->wpl * 16);
					src.fd_h = p->h;
					src.fd_wdwidth = p->wpl;
					src.fd_nplanes = planes;
					pxy[0] = cx1 - x + p->sx;
					pxy[1] = cy1 - y;
					pxy[2] = cx2 - x + p->sx;
					pxy[3] = cy2 - y;
					pxy[4] = cx1;
					pxy[5] = cy1;
					pxy[6] = cx2;
					pxy[7] = cy2;
					vro_cpyfm(vh, 3, pxy, &src, &dst);
				}
			}
			if (p != &v_ph) {
				short n = strlen(say);
				grey_text(on_byte(v_wx + (v_ww - n * cw) / 2, v_wx), v_wy + v_wh - ch - 4, say, n);
			}
		}
		wind_get(v_win, WF_NEXTXYWH, &r[0], &r[1], &r[2], &r[3]);
	}
	graf_mouse(M_ON, 0);
	wind_update(END_UPDATE);
	set_font(font_id, font_pt);
}

/* area a (x, y, w, h) drawn where the box b (x, y, w, h) doesn't cover it:
   up to four pieces round it */
static void viewer_redraw_but(const short *a, const short *b)
{
	short ax2 = a[0] + a[2], ay2 = a[1] + a[3], bx2 = b[0] + b[2], by2 = b[1] + b[3], y1, y2;
	if (a[2] <= 0 || a[3] <= 0)
		return;
	if (b[0] >= ax2 || bx2 <= a[0] || b[1] >= ay2 || by2 <= a[1]) {
		viewer_redraw(a[0], a[1], a[2], a[3]);
		return;
	}
	y1 = b[1] > a[1] ? b[1] : a[1];
	y2 = by2 < ay2 ? by2 : ay2;
	if (b[1] > a[1])
		viewer_redraw(a[0], a[1], a[2], b[1] - a[1]);
	if (by2 < ay2)
		viewer_redraw(a[0], by2, a[2], ay2 - by2);
	if (b[0] > a[0])
		viewer_redraw(a[0], y1, b[0] - a[0], y2 - y1);
	if (bx2 < ax2)
		viewer_redraw(bx2, y1, ax2 - bx2, y2 - y1);
}

/* the picture come: what changes drawn, not the whole window (the white
   round it stays): the picture's box, and where the chat's size of it and
   "Loading..." were. The window drawn whole by the AES's redraw for it
   filled the white again, 85 ms of a stock Falcon's in 256 colors under
   NVDI, the picture's copy some half of it */
static void viewer_draw_new(void)
{
	short pic[4], old[4], say[4], k, n = (short)strlen("Loading...");
	v_draw_due = 0;
	if (v_icon)
		return;		/* drawn whole as it opens again */
	if (v_win < 0 || v_ph.st != PH_READY || !v_ph.form) {
		if (v_win >= 0)
			form_dial(FMD_FINISH, v_wx, v_wy, v_ww, v_wh);
		return;
	}
	pic[0] = v_wx + (v_ww - v_ph.w) / 2;
	pic[1] = v_wy + (v_wh - v_ph.h) / 2;
	pic[2] = v_ph.w;
	pic[3] = v_ph.h;
	old[2] = old[3] = 0;
	for (k = 0; k < PH_N; k++)
		if (photos[k].st == PH_READY && photos[k].form && !strcmp(photos[k].id, v_msg)) {
			old[0] = v_wx + (v_ww - photos[k].w) / 2;
			old[1] = v_wy + (v_wh - photos[k].h) / 2;
			old[2] = photos[k].w;
			old[3] = photos[k].h;
		}
	say[0] = on_byte(v_wx + (v_ww - n * cw) / 2, v_wx);
	say[1] = v_wy + v_wh - ch - 4;
	say[2] = n * cw + 1;
	say[3] = ch;
	viewer_redraw(pic[0], pic[1], pic[2], pic[3]);
	viewer_redraw_but(old, pic);
	viewer_redraw_but(say, pic);
}

/* the viewer's window messages: 1 when msg was its */
static short viewer_msg(const short *msg)
{
	if (v_win < 0 || msg[3] != v_win)
		return 0;
	switch (msg[0]) {
	case WM_REDRAW:
		if (v_skip_redraw && !v_icon && msg[4] <= v_wx && msg[5] <= v_wy && msg[4] + msg[6] >= v_wx + v_ww &&
		    msg[5] + msg[7] >= v_wy + v_wh) {
			v_skip_redraw = 0;	/* (drawn as it opened) */
			break;
		}
		if (v_icon) {
			GRECT a;
			a.x = msg[4];
			a.y = msg[5];
			a.w = msg[6];
			a.h = msg[7];
			icon_redraw(v_win, &a, icon_bits, icon16_px, "");
		} else
			viewer_redraw(msg[4], msg[5], msg[6], msg[7]);
		break;
	case WM_TOPPED:
		wind_set(v_win, WF_TOP, 0, 0, 0, 0);
		winset_topped(&wins, v_win);
		break;
	case WM_BOTTOMED:
		wind_set(v_win, WF_BOTTOM, 0, 0, 0, 0);
		break;
	case WM_ICONIFY:
	case WM_ALLICONIFY:
		if (v_icon)
			break;
		v_icon = 1;
		wind_set(v_win, WF_ICONIFY, msg[4], msg[5], msg[6], msg[7]);
		NF_LINE("ECHAT viewer iconified\n");
		break;
	case WM_UNICONIFY:
		if (!v_icon)
			break;
		wind_set(v_win, WF_UNICONIFY, msg[4], msg[5], msg[6], msg[7]);
		v_icon = 0;
		wind_get(v_win, WF_WORKXYWH, &v_wx, &v_wy, &v_ww, &v_wh);
		NF_LINE("ECHAT viewer uniconified\n");
		break;
	case WM_CLOSED:
		viewer_close();
		break;
	case WM_MOVED:
		wind_set(v_win, WF_CURRXYWH, msg[4], msg[5], msg[6], msg[7]);
		if (!v_icon)
			wind_get(v_win, WF_WORKXYWH, &v_wx, &v_wy, &v_ww, &v_wh);
		break;
	default:
		return 0;
	}
	return 1;
}

/* ^W (the guidelines' 3.2): EChat's window longest behind brought to the
   front, round them all (common's winset.c, as the family's programs); with
   one window, nothing */
static void next_window(void)
{
	short top, d;
	winset_next(&wins);
	wind_get(0, WF_TOP, &top, &d, &d, &d);
	NF_LINE("ECHAT next window %s\n", top == v_win ? "viewer" : top == win ? "chat" : "other");
}

/* the viewer on top: 1 when it took the key (Esc, ^U and Undo close it,
   ^W goes round EChat's windows, Left and Right the photo before or after,
   ^S saves; iconified, only the first two) */
static short viewer_key(short kstate, short kr)
{
	short top, d, scan = (kr >> 8) & 0xff, a = kr & 0xff, m, step = 0;
	if (v_win < 0)
		return 0;
	wind_get(0, WF_TOP, &top, &d, &d, &d);
	if (top != v_win)
		return 0;
	(void)kstate;
	if (a == 0x1b || a == 0x15 || scan == 0x61) {
		viewer_close();
		return 1;
	}
	if (a == 0x17) {
		next_window();
		return 1;
	}
	if (v_icon)
		return 0;
	if (a == 0x13 && !key_shift(kstate, kr)) {
		viewer_save();
		return 1;
	}
	if (scan == 0x4b)
		step = -1;
	else if (scan == 0x4d)
		step = 1;
	if (!step)
		return 0;
	m = find_msg(v_msg);
	for (m += step; m >= 0 && m < nmsg && msgs[m].kind != ECN_KIND_PHOTO; m += step)
		;
	if (m >= 0 && m < nmsg)
		viewer_open(m);
	return 1;
}

/* File > Save photo as... (^S): the viewer's photo as it came, through
   the family's file dialog (G 5.12), its name proposed (DANA0953.JPG) */
static char save_dir[FP_PATH], save_recent[FP_RECENT][FP_PATH];

static void fp_start_dir(char *dir)
{
	if (dir[0])
		return;
	strlcpy_(dir, home_dir, FP_PATH);
}

static void viewer_save(void)
{
	static const DL_TYPE types[] = { { "JPEG files", "JPG JPEG" }, { "All files", "" } };
	static const FP_SPEC spec = { "Save photo as", "Save", "No photo saved yet", "ECHAT", types, 2 };
	char name[FP_NAMEW], path[FP_PATH + 16];
	if (v_win < 0 || !v_msg[0])
		return;
	if (v_jpg && v_ph.pens) {	/* what came is pens for this screen, not a picture file */
		say_notice("Can't save: made for this screen");
		return;
	}
	if (!v_jpg) {
		if (!v_save_due) {	/* once it has come; the title says so */
			v_save_due = 1;
			viewer_name();
			NF_LINE("ECHAT viewer save due\n");
		}
		return;
	}
	fp_start_dir(save_dir);
	strlcpy_(name, v_name, sizeof(name));
	flush_dirty();
	if (!filepick_save(&spec, save_dir, save_recent, name, sizeof(name), path, sizeof(path), 0)) {
		dirty |= D_ALL | D_WHOLE;
		return;
	}
	dirty |= D_ALL | D_WHOLE;
	if (pf_save(path, v_jpg, v_jlen) != 0) {
		alert(1, "[3][Couldn't write that file.|Is the disk write-protected|or full?][ OK ]");
		return;
	}
	NF_LINE("ECHAT photo saved %ld bytes\n", v_jlen);
	say_notice("Photo saved");
}

/* File > Send photo... (^T, DESIGN 3.5): a JPEG or PNG through the
   family's file dialog, at most 10 MB; the reply line's words its caption.
   The folder it came from is kept (PHOTO_DIR=) */
static char send_dir[FP_PATH], send_recent[FP_RECENT][FP_PATH], send_path[FP_PATH + 16];

static short can_send_photo(void)
{
	return cur_id[0] && cur_svc >= 0 && svc[cur_svc].acct && (svc[cur_svc].net->caps & ECN_CAP_SEND_PHOTOS) &&
	       svc[cur_svc].net->send_photo && !cur_readonly;
}

static void send_take(const char *path)
{
	if (!send_path[0])
		strlcpy_(send_path, path, sizeof(send_path));	/* the first file chosen */
}

static void send_photo_file(void);

static void send_photo_open(void)
{
	static const DL_TYPE types[] = { { "Photos", "JPG JPEG PNG" } };
	static const FP_SPEC spec = { "Send photo", "Send", "No photo sent yet", "ECHAT", types, 1 };
	if (!can_send_photo())
		return;
	fp_start_dir(send_dir);
	send_path[0] = 0;
	flush_dirty();
	filepick_run(&spec, send_dir, send_recent, send_take, 0);
	dirty |= D_ALL | D_WHOLE;
	if (!send_path[0] || send_path[strlen(send_path) - 1] == '\\')
		return;
	config_due = 1;		/* its folder kept: written in an idle turn, not
				   in the photo's (the INF's writer, 13 ms of
				   Falcon-4:256's "a photo sent" under NVDI) */
	send_photo_file();
}

/* a name Send photo... takes: .JPG, .JPEG or .PNG, in any case (its
   dialog's types) */
static short photo_file(const char *path)
{
	const char *e = strrchr(path, '.');
	char x[6];
	short k;
	if (!e || strchr(e, '\\') || strlen(e + 1) > 4)
		return 0;
	for (k = 0; e[k + 1]; k++)
		x[k] = e[k + 1] >= 'a' && e[k + 1] <= 'z' ? e[k + 1] - 32 : e[k + 1];
	x[k] = 0;
	return !strcmp(x, "JPG") || !strcmp(x, "JPEG") || !strcmp(x, "PNG");
}

/* files handed over by VA_START or dropped on the window (guidelines 4.1,
   4.2; ClaudeST's av_start): a photo goes to the open chat as Send
   photo... sends it; any other file gets the family's answer, common's
   alert_refused: a stop alert saying what EChat takes (6.2) */
static void take_files(const char *s)
{
	char path[200];
	const char *p = s;
	while ((p = av_arg(p, path, sizeof(path))) != 0) {
		if (!photo_file(path)) {
			NF_LINE("ECHAT took file refused\n");
			alert_refused("EChat", "send", path, "it sends photos, JPEG|and PNG files, only.");
			continue;
		}
		if (!can_send_photo()) {
			alert(1, "[1][Open a chat first: the photo|goes to the chat that is open.][ OK ]");
			return;
		}
		strlcpy_(send_path, path, sizeof(send_path));
		send_photo_file();
	}
}

/* send_path to the open chat, with the reply line as its caption */
static void send_photo_file(void)
{
	long size;
	char *u = 0;
	long n = 0;
	int r;
	size = pf_size(send_path);
	if (size <= 0) {
		alert(1, "[3][EChat can't read that file.|Check the disk, or pick|another photo.][ OK ]");
		return;
	}
	if (size > 10L * 1024 * 1024) {
		alert(1, "[1][That photo is over 10 MB:|EChat sends photos of up to|10 MB. Pick a smaller one.][ OK ]");
		return;
	}
	input[inlen] = 0;
	if (inlen)
		u = atari_to_utf8(input, inlen, &n);
	r = svc[cur_svc].net->send_photo(svc[cur_svc].acct, cur_id, send_path, u ? u : "");
	free(u);
	if (r != ECN_OK) {
		say_notice(r == ECN_E_NOTYET ? "Sending comes later" : "Not sent");
		return;
	}
	NF_LINE("ECHAT send photo %ld bytes%s\n", size, inlen ? ", with a caption" : "");
	say_notice("Sending the photo...");
	inlen = in_cur = in_start = 0;
	input[0] = 0;
	set_reply(-1);
	dirty |= D_INPUT;
}

/* File's items grayed as they can't be done now */
static void file_menu_update(void)
{
	short o = mbar_object(&mb, C_SENDPH);
	if (o >= 0)
		menu_ienable(mb.tree, o, can_send_photo());
	o = mbar_object(&mb, C_SAVEPH);
	if (o >= 0)
		menu_ienable(mb.tree, o, v_win >= 0);
	o = mbar_object(&mb, C_NEXTWIN);
	if (o >= 0)
		menu_ienable(mb.tree, o, winset_count(&wins) > 1);
}

/* a photo's box drawn in one piece rather than a row at a time (each
   row a fill or a copy of its own, each of which waits on a Falcon's
   blitter): draw_photo_row, while draw_text lets it (ph_defer), keeps its
   sides and its picture's or gray's part pending, the next row of the
   same box adds to them, and ph_flush draws them, at draw_text's end or
   before anything else needs them drawn. The same pixels either way */
static struct {
	short on;
	short x, w, y1, y2;		/* the sides: x and x + w + 1, from y1 to y2 */
	short iy1, iy2;			/* the inside's rows, -1: none yet */
	PHOTO *p;			/* its picture (top: the picture's first row), else 0: gray */
	short top, h, cx1, cx2;
	short lab;			/* gray: its label (photo_label: 1 loading, 2 not loaded) */
} ph_pend;
static short ph_lab;			/* draw_photo_row: the label of the gray it adds (ph_add) */

/* the words in a photo's box with no picture in it yet (5.1, decided 16
   Dec 2026): "Loading the photo...", or "Loading..." in a narrower box,
   nothing in one narrower still; "Photo not loaded" once it failed or
   was stopped (lab 2), else nothing. centered, dark gray on the light
   gray, black in mono on a white piece of the dots (no text over a
   pattern). Drawn with the box's gray, where its rows are drawn: only
   when the box is drawn */
static short photo_label(short x, short w, short top, short h, short iy1, short iy2, short lab)
{
	const char *t = lab == 2 ? "Photo not loaded" : "Loading the photo...";
	short n = (short)strlen(t), lx, ly = top + 1 + (h - ch) / 2;
	if (lab != 1 && lab != 2)
		return 0;
	if (n * cw > w - 8 && lab == 1) {
		t = "Loading...";
		n = 10;
	}
	if (n * cw > w - 8 || h < ch + 2)
		return 0;
	if (ly > iy2 || ly + ch - 1 < iy1)
		return 1;
	lx = on_byte(x + 1 + (w - n * cw) / 2, x + 1);
	if (ncolors < 16)
		fill(lx - 4, ly, lx + n * cw + 3, ly + ch - 1, 0);
	text(lx, ly, t, n, 0, ncolors >= 16 ? tos_pen[9] : 1);
	return 1;
}

static void ph_flush(void)
{
	if (!ph_pend.on)
		return;
	ph_pend.on = 0;
	line(ph_pend.x, ph_pend.y1, ph_pend.x, ph_pend.y2, 1);
	line(ph_pend.x + ph_pend.w + 1, ph_pend.y1, ph_pend.x + ph_pend.w + 1, ph_pend.y2, 1);
	if (ph_pend.iy1 < 0)
		return;
	if (ph_pend.p) {
		MFDB src, dst;
		PHOTO *p = ph_pend.p;
		short pxy[8], x = ph_pend.x;
		memset(&src, 0, sizeof(src));
		memset(&dst, 0, sizeof(dst));
		src.fd_addr = p->form;
		src.fd_w = (short)(p->wpl * 16);
		src.fd_h = ph_pend.h;
		src.fd_wdwidth = p->wpl;
		src.fd_nplanes = planes;
		pxy[0] = ph_pend.cx1 - (x + 1) + p->sx;
		pxy[1] = ph_pend.iy1 - (ph_pend.top + 1);
		pxy[2] = ph_pend.cx2 - (x + 1) + p->sx;
		pxy[3] = ph_pend.iy2 - (ph_pend.top + 1);
		pxy[4] = ph_pend.cx1;
		pxy[5] = ph_pend.iy1;
		pxy[6] = ph_pend.cx2;
		pxy[7] = ph_pend.iy2;
		vro_cpyfm(vh, 3, pxy, &src, &dst);	/* S_ONLY */
	} else if (ncolors >= 16)
		fill(ph_pend.x + 1, ph_pend.iy1, ph_pend.x + ph_pend.w, ph_pend.iy2, tos_pen[8]);	/* light gray */
	else {
		short pxy[4];
		pxy[0] = ph_pend.x + 1;
		pxy[1] = ph_pend.iy1;
		pxy[2] = ph_pend.x + ph_pend.w;
		pxy[3] = ph_pend.iy2;
		vsf_interior(vh, 2);	/* a gray of dots */
		vsf_style(vh, 4);
		vsf_color(vh, 1);
		vr_recfl(vh, pxy);
		vsf_interior(vh, 1);
		vc_fint = 1;
		vc_fcol = 1;
	}
	if (!ph_pend.p)
		photo_label(ph_pend.x, ph_pend.w, ph_pend.top, ph_pend.h, ph_pend.iy1, ph_pend.iy2, ph_pend.lab);
}

/* this row's part of the box (sides y1..y2, inside iy1..iy2, -1 none;
   picture p or gray): added to what is pending where it goes on from it,
   else what is pending drawn first */
static void ph_add(short x, short w, short y1, short y2, short iy1, short iy2, PHOTO *p, short top, short h,
		   short cx1, short cx2)
{
	if (ph_pend.on && (ph_pend.x != x || ph_pend.w != w || ph_pend.y2 + 1 != y1 || ph_pend.p != p ||
			   ph_pend.top != top || (p && (ph_pend.cx1 != cx1 || ph_pend.cx2 != cx2)) ||
			   (iy1 >= 0 && ph_pend.iy1 >= 0 && ph_pend.iy2 + 1 != iy1)))
		ph_flush();
	if (!ph_pend.on) {
		ph_pend.on = 1;
		ph_pend.x = x;
		ph_pend.w = w;
		ph_pend.y1 = y1;
		ph_pend.iy1 = -1;
		ph_pend.p = p;
		ph_pend.top = top;
		ph_pend.h = h;
		ph_pend.cx1 = cx1;
		ph_pend.cx2 = cx2;
		ph_pend.lab = p ? 0 : ph_lab;
	}
	ph_pend.y2 = y2;
	if (iy1 >= 0) {
		if (ph_pend.iy1 < 0)
			ph_pend.iy1 = iy1;
		ph_pend.iy2 = iy2;
		if (!p)
			ph_pend.lab = ph_lab;
	}
}

/* a row of a photo's box (line li at y): its frame's part, and the
   picture's rows there, or the gray ground until it comes. The VDI's
   copy isn't clipped: cut to the clip here */
static void draw_photo_row(short li, short y)
{
	LINE *l = &lines[li];
	short k = (short)((u8)tb[l->off] - 0x20), m = msg_at(l->off), w, h, x, top, y1, y2, iy1, iy2;
	PHOTO *p;
	if (m < 0)
		return;
	photo_size(&msgs[m], &w, &h);
	x = msgs[m].bx2 > msgs[m].bx1 ? msgs[m].btx : msgs[m].flags & ECN_MSG_OUT ? tx + (cols - TIMEW - 1) * cw - (w + 2) : tx;
	top = y - k * ch;		/* the box's top */
	y1 = y;
	y2 = y + ch - 1;
	if (y2 > top + h + 1)
		y2 = top + h + 1;
	if (y1 > y2)
		return;
	if (top >= y1)
		line(x, top, x + w + 1, top, 1);
	if (top + h + 1 <= y2)
		line(x, top + h + 1, x + w + 1, top + h + 1, 1);
	iy1 = y1 > top + 1 ? y1 : top + 1;
	iy2 = y2 < top + h ? y2 : top + h;
	if (ph_pend.on && ph_pend.p && ph_pend.top != top)
		ph_flush();	/* another box's picture: drawn before ph_find may reuse its entry */
	if (iy1 > iy2) {
		if (ph_defer)
			ph_add(x, w, y1, y2, -1, -1, 0, top, h, 0, 0);
		else {
			line(x, y1, x, y2, 1);
			line(x + w + 1, y1, x + w + 1, y2, 1);
		}
		return;
	}
	p = ph_find(msgs[m].id, w, h, 1);
	if (p->st == PH_READY && p->form) {
		PHOTO *t;
		char tid[ECN_ID + 2];
		tid[0] = 't';
		tid[1] = ':';
		strlcpy_(tid + 2, msgs[m].id, sizeof(tid) - 2);
		if ((t = ph_find(tid, 0, 0, 0)) != 0 && (!ph_busy || strcmp(ph_in.id, tid)))
			ph_drop(t);	/* the photo came: its thumbnail not needed */
	} else if (p->st != PH_FAILED && msgs[m].thumb) {
		/* gray until it comes: the thumbnail, enlarged and blurred (3.5) */
		char tid[ECN_ID + 2];
		PHOTO *t;
		tid[0] = 't';
		tid[1] = ':';
		strlcpy_(tid + 2, msgs[m].id, sizeof(tid) - 2);
		t = ph_find(tid, w, h, 1);
		p = ph_find(msgs[m].id, w, h, 1);	/* (kept: the thumbnail's place wasn't its) */
		if (t->st == PH_WANT && (t->jpg = malloc((size_t)msgs[m].thumb_len)) != 0) {
			memcpy(t->jpg, msgs[m].thumb, (size_t)msgs[m].thumb_len);
			t->jlen = msgs[m].thumb_len;
			t->st = PH_GOT;
		}
		if (t->st == PH_READY && t->form) {
			if (!t->told) {
				t->told = 1;
				NF_LINE("ECHAT thumb %s %s %dx%d\n", cur_id, msgs[m].id, w, h);
			}
			p = t;
		}
	}
	ph_lab = p->st == PH_READY && p->form ? 0 : p->st == PH_FAILED || p->st == PH_STOPPED ? 2 : 1;
	if (ph_defer && p->st != PH_FAILED) {
		/* pending, drawn with the box's next rows (ph_flush) */
		if (p->st == PH_READY && p->form) {
			short cx1 = x + 1, cx2 = x + w, cy1 = iy1, cy2 = iy2;
			if (cx1 < clip[0])
				cx1 = clip[0];
			if (cx2 > clip[2])
				cx2 = clip[2];
			if (cy1 < clip[1])
				cy1 = clip[1];
			if (cy2 > clip[3])
				cy2 = clip[3];
			if (cx1 > cx2 || cy1 > cy2)
				ph_add(x, w, y1, y2, -1, -1, p, top, h, cx1, cx2);
			else
				ph_add(x, w, y1, y2, cy1, cy2, p, top, h, cx1, cx2);
			if (!p->told && p->id[0] != 't') {
				p->told = 1;
				NF_LINE("ECHAT photo %s %s %dx%d at %d %d\n", cur_id, p->id, w, h, x + 1 + w / 2,
					top + 1 + h / 2);
			}
		} else
			ph_add(x, w, y1, y2, iy1, iy2, 0, top, h, 0, 0);
		return;
	}
	line(x, y1, x, y2, 1);
	line(x + w + 1, y1, x + w + 1, y2, 1);
	if (p->st == PH_READY && p->form) {
		MFDB src, dst;
		short pxy[8], cx1 = x + 1, cx2 = x + w, cy1 = iy1, cy2 = iy2;
		if (cx1 < clip[0])
			cx1 = clip[0];
		if (cx2 > clip[2])
			cx2 = clip[2];
		if (cy1 < clip[1])
			cy1 = clip[1];
		if (cy2 > clip[3])
			cy2 = clip[3];
		if (cx1 > cx2 || cy1 > cy2)
			return;
		memset(&src, 0, sizeof(src));
		memset(&dst, 0, sizeof(dst));
		src.fd_addr = p->form;
		src.fd_w = (short)(p->wpl * 16);
		src.fd_h = h;
		src.fd_wdwidth = p->wpl;
		src.fd_nplanes = planes;
		pxy[0] = cx1 - (x + 1) + p->sx;
		pxy[1] = cy1 - (top + 1);
		pxy[2] = cx2 - (x + 1) + p->sx;
		pxy[3] = cy2 - (top + 1);
		pxy[4] = cx1;
		pxy[5] = cy1;
		pxy[6] = cx2;
		pxy[7] = cy2;
		vro_cpyfm(vh, 3, pxy, &src, &dst);	/* S_ONLY */
		if (!p->told && p->id[0] != 't') {
			p->told = 1;
			NF_LINE("ECHAT photo %s %s %dx%d at %d %d\n", cur_id, p->id, w, h, x + 1 + w / 2,
				top + 1 + h / 2);
		}
	} else if (ncolors >= 16)
		fill(x + 1, iy1, x + w, iy2, tos_pen[8]);	/* light gray */
	else {
		short pxy[4];
		pxy[0] = x + 1;
		pxy[1] = iy1;
		pxy[2] = x + w;
		pxy[3] = iy2;
		vsf_interior(vh, 2);	/* a gray of dots */
		vsf_style(vh, 4);
		vsf_color(vh, 1);
		vr_recfl(vh, pxy);
		vsf_interior(vh, 1);
		vc_fint = 1;
		vc_fcol = 1;
	}
	if (!(p->st == PH_READY && p->form) && photo_label(x, w, top, h, iy1, iy2, ph_lab))
		;		/* its words in place of the cross */
	else if (p->st == PH_FAILED && p->id[0] != 't') {
		/* a failed one crossed (a box too small for its words): each
		   diagonal's part in this row */
		short yy;
		for (yy = iy1; yy <= iy2; yy++) {
			short dx = (short)((long)(yy - top - 1) * (w - 1) / (h > 1 ? h - 1 : 1));
			line(x + 1 + dx, yy, x + 1 + dx, yy, 1);
			line(x + w - dx, yy, x + w - dx, yy, 1);
		}
	}
}

static void free_msgs(void)
{
	short i;
	ph_free_all();
	for (i = 0; i < nmsg; i++) {
		free(msgs[i].text);
		free(msgs[i].thumb);
	}
	nmsg = 0;
	read_upto[0] = marked[0] = 0;
	pane_due = 0;
}

/* a message of the open chat (ECN_EV_MESSAGE): in the order of the ids,
   one of each (a message again, changed or confirmed, takes the place of
   the one before); the pane made again at the turn's end */
static void store_msg(const ECN_MSG *m)
{
	static char t[2048];
	char *copy = 0;
	short i;
	MSG *g;
	t[0] = 0;
	if (m->text && m->text[0])
		to_atari(m->text, t, sizeof(t), 1);
	else if ((m->flags & ECN_MSG_SERVICE) && m->what && m->what[0])
		to_atari(m->what, t, sizeof(t), 0);	/* a service line's words */
	if (t[0] && (copy = malloc(strlen(t) + 1)) != 0)
		strcpy(copy, t);
	for (i = 0; i < nmsg && id_cmp(msgs[i].id, m->id) < 0; i++)
		;
	if (i < nmsg && !strcmp(msgs[i].id, m->id)) {
		free(msgs[i].text);
		free(msgs[i].thumb);
	} else {
		if (i == nmsg && nmsg && newer_cut && !newer_wait) {
			/* past the newest end that went: it comes with the
			   page after the newest kept, when the user is back */
			newer_missed = 1;
			free(copy);
			return;
		}
		if (nmsg == MAXMSG) {
			/* full: the end away from where the user reads goes.
			   An older one (scrolled up): the newest, asked for
			   again later; a newer page's, or one at the end: the
			   oldest */
			if (i == 0 || (!newer_wait && i < nmsg && (newer_cut || !at_bottom()))) {
				nmsg--;
				free(msgs[nmsg].text);
				free(msgs[nmsg].thumb);
				newer_cut = 1;
				newer_asked[0] = 0;
			} else {
				free(msgs[0].text);
				free(msgs[0].thumb);
				memmove(msgs, msgs + 1, (nmsg - 1) * sizeof(MSG));
				nmsg--;
				i--;
				chat_start = 0;
			}
		}
		memmove(msgs + i + 1, msgs + i, (nmsg - i) * sizeof(MSG));
		nmsg++;
	}
	g = &msgs[i];
	strlcpy_(g->id, m->id, sizeof(g->id));
	strlcpy_(g->reply_to, m->reply_to, sizeof(g->reply_to));
	g->from[0] = 0;
	if (!(m->flags & ECN_MSG_OUT))
		to_atari(m->sender, g->from, sizeof(g->from), 0);
	g->time = m->time;
	g->flags = m->flags;
	g->kind = m->kind;
	g->what[0] = 0;
	if (m->kind == ECN_KIND_OTHER && m->what)
		to_atari(m->what, g->what, sizeof(g->what), 0);
	g->pw = (short)m->photo_w;
	g->ph = (short)m->photo_h;
	g->thumb = 0;
	g->thumb_len = 0;
	if (m->kind == ECN_KIND_PHOTO && m->thumb && m->thumb_len > 0 && m->thumb_len < 8192 &&
	    (g->thumb = malloc((size_t)m->thumb_len)) != 0) {
		memcpy(g->thumb, m->thumb, (size_t)m->thumb_len);	/* (valid only until the next poll) */
		g->thumb_len = (short)m->thumb_len;
	}
	g->text = copy;
	g->haslink = copy && link_any(copy, (long)strlen(copy));
	g->beg = g->end = -1;
	pane_due = new_in = 1;
	NF_LINE("ECHAT msg %s %s %s %s%s%s%.40s\n", g->id, m->flags & ECN_MSG_OUT ? "out" : "in",
		g->reply_to[0] ? g->reply_to : "-", g->what[0] ? "[" : "", g->what, g->what[0] ? "] " : "", t);
}

static void delete_msg(const char *id)
{
	short i = find_msg(id);
	if (i < 0)
		return;
	free(msgs[i].text);
	free(msgs[i].thumb);
	memmove(msgs + i, msgs + i + 1, (nmsg - i - 1) * sizeof(MSG));
	nmsg--;
	pane_due = 1;
}

/* one paragraph into tb: its marks, its words and the line's end (what
   doesn't fit the buffer is left out) */
static void para(const char *marks, short mn, const char *t, long n)
{
	if (tlen + mn + n + 2 >= tcap)
		return;
	memcpy(tb + tlen, marks, mn);
	tlen += mn;
	memcpy(tb + tlen, t, n);
	tlen += n;
	tb[tlen++] = '\n';
}

/* who a message is from, as the chat shows it */
static const char *msg_from(const MSG *m)
{
	return m->flags & ECN_MSG_OUT ? "You" : m->from[0] ? m->from : chat_title;
}

/* a gap of h pixels between bubbles (MK_GAP: its height + 0x20, never a
   line's end) */
static void gap_para(short h)
{
	char g[2];
	g[0] = MK_GAP;
	g[1] = (char)(0x20 + h);
	para(g, 2, "", 0);
}

/* the length of a paragraph's last line wrapped at w columns (wrap_para's
   breaks: at a space, else at w) */
static short wrap_last(const char *p, short n, short w)
{
	short q = 0, b;
	while (q < n) {
		if (n - q <= w)
			return n - q;
		for (b = q + w; b > q && p[b] != ' '; b--)
			;
		if (b == q)
			b = q + w;
		q = p[b] == ' ' ? b + 1 : b;
	}
	return 0;
}

/* each message's bubble, once its lines are wrapped (5.1): as wide as its
   widest line (or its photo, or its last line with the time), theirs at the
   pane's left, yours at its right; its words on a byte (the fast text) */
static void bubbles_lay(void)
{
	static short wide[MAXMSG], lastlen[MAXMSG];
	short li, m, i;
	for (i = 0; i < nmsg; i++)
		wide[i] = 0, lastlen[i] = -1;
	for (li = 0; li < nlines; li++) {
		LINE *l = &lines[li];
		short n, type = l->kind & L_TYPE;
		if ((l->role != 'A' && l->role != 'U') || type == L_GAP || (l->kind & L_CENTRE) ||
		    (m = msg_at(l->off)) < 0)
			continue;
		if (type == L_PHOTO) {
			short w, h;
			photo_size(&msgs[m], &w, &h);
			n = (short)((w + 2 + cw - 1) / cw);
			lastlen[m] = 0x7fff;	/* (a photo's row: no time beside it) */
		} else {
			n = type == L_HEADER ? l->len - 2 : l->len;
			lastlen[m] = n;
		}
		if (n > wide[m])
			wide[m] = n;
	}
	/* a group's senders' pens (5.1): the six dark ones (VDI 10 to 15 on the
	   stock palette: dark red, green, blue, cyan, magenta, yellow), given in
	   the order the senders first come in the chat, none shared until a
	   seventh comes (light cyan was two senders' at once, and too faint) */
	static char seen[6][ECN_NAME];
	short nseen = 0;
	for (i = 0; i < 6; i++)
		seen[i][0] = 0;
	for (i = 0; i < nmsg; i++) {
		MSG *g = &msgs[i];
		short tl = g->flags & ECN_MSG_OUT ? 8 : 5, c = wide[i], wpx, mono = ncolors < 16;
		if (g->flags & ECN_MSG_SERVICE || lastlen[i] < 0) {
			g->bx1 = g->bx2 = 0;
			continue;
		}
		if (lastlen[i] + 1 + tl <= bub_cols && lastlen[i] + 1 + tl > c)
			c = lastlen[i] + 1 + tl;	/* the time beside the last line */
		if (c < tl)
			c = tl;
		wpx = c * cw;
		if (g->flags & ECN_MSG_OUT) {
			g->btx = (px + pw - 1 - 6 - (mono ? 2 : 0) - 7 - wpx) & ~7;
			if (g->btx < px + 8)
				g->btx = (px + 15) & ~7;
		} else
			g->btx = (px + 6 + 8 + 7) & ~7;
		g->bx1 = g->btx - 8;
		g->bx2 = g->btx + wpx + 7;
		g->bew = 1;
		g->bpen = mono ? 1 : 9;
		if (cur_group && !(g->flags & ECN_MSG_OUT) && g->from[0] && !mono) {
			short k;
			for (k = 0; k < 6 && k < nseen && strcmp(seen[k], g->from); k++)
				;
			if (k == 6 || k == nseen) {	/* a sender not seen: the next pen (round again past six) */
				k = nseen % 6;
				strlcpy_(seen[k], g->from, sizeof(seen[k]));
				nseen++;
			}
			g->bpen = av_pen(k);	/* a group's sender: their name in their pen, the avatars' six (5.2: the screen's own) */
			g->bew = 2;
		}
	}
}

/* the open chat's text made again from its messages (5.1): a day's
   heading centered where the day changes, a group's sender over their run,
   a reply's quoted line, a photo's place, the words; then wrapped. The
   message at the top stays at the top, or the end stays in view */
static void render_pane(void)
{
	short i, k, follow = at_bottom() && !newer_wait, top_m = -1, lastrun = -1, screen_top = top_line - pending_scroll;
	short was_loading = loading_shown, into = 0, gap = 0, l, prev = 0;	/* prev: 1 a bubble, 2 a centered line */
	char top_id[ECN_ID], mk[3];
	long lastday = -0x7fffffffL, d;

	pane_due = 0;
	if (!nmsg && loading_shown)
		return;
	/* the first message shown (by its place as last made: the messages
	   that came since have none yet), how far into it the pane starts
	   and the rows above it (a day's heading): the pane stays on it when a
	   page comes above or below (no jump) */
	for (l = top_line; !follow && top_m < 0 && l < nlines && l < top_line + rows; l++)
		for (i = 0; i < nmsg; i++)
			if (msgs[i].beg >= 0 && lines[l].off >= msgs[i].beg && lines[l].off < msgs[i].end) {
				top_m = i;
				strcpy(top_id, msgs[i].id);
				gap = l - top_line;
				for (k = l; k > 0 && lines[k - 1].off >= msgs[i].beg; k--)
					;
				into = l - k;
				break;
			}
	loading_shown = 0;
	/* the rows on the screen kept as they are where they show the same
	   line (its text summed, whose message, its time and check marks: row_meta),
	   so that a message coming draws only what it changed, not the pane
	   (85 ms on a Falcon) */
	forget_shown();
	tlen = 0;
	reply_off = -1;
	/* what doesn't fit the buffer: the oldest messages go, or the newest
	   when the user reads further up (asked for again as they come back) */
	{
		long need = 0;
		if (follow) {
			for (i = nmsg - 1; i >= 0; i--) {
				need += (msgs[i].text ? strlen(msgs[i].text) : 0) + ECN_NAME + 48;
				if (need > tcap - 1024)
					break;
			}
			for (k = 0; k <= i; k++) {
				free(msgs[k].text);
				free(msgs[k].thumb);
			}
			if (i >= 0) {
				memmove(msgs, msgs + i + 1, (nmsg - i - 1) * sizeof(MSG));
				nmsg -= i + 1;
				chat_start = 0;
			}
		} else {
			for (i = 0; i < nmsg; i++) {
				need += (msgs[i].text ? strlen(msgs[i].text) : 0) + ECN_NAME + 48;
				if (need > tcap - 1024)
					break;
			}
			if (i < nmsg) {
				for (k = i; k < nmsg; k++) {
					free(msgs[k].text);
					free(msgs[k].thumb);
				}
				nmsg = i;
				newer_cut = 1;
				newer_asked[0] = 0;
			}
		}
	}
	for (i = 0; i < nmsg; i++) {
		MSG *m = &msgs[i];
		char role = m->flags & ECN_MSG_OUT ? 'U' : 'A';
		short tl = role == 'U' ? 8 : 5, last = -1, newrun;	/* the time's columns: "10:42", " \x08\x08" */
		m->bx1 = m->bx2 = 0;
		d = ct_days(local_ct(m->time));
		if (d != lastday) {
			char w[40];
			day_words(m->time, w, sizeof(w));
			gap_para(prev == 1 ? 10 : 4);
			mk[0] = MK_CENTRE;
			para(mk, 1, w, strlen(w));
			lastday = d;
			lastrun = -1;
			prev = 2;
		}
		if (m->flags & ECN_MSG_SERVICE) {	/* "Avi joined": centered, gray */
			const char *t = m->text ? m->text : "";
			gap_para(prev == 1 ? 10 : 4);
			m->beg = tlen;
			mk[0] = MK_CENTRE;
			para(mk, 1, t, strlen(t));
			m->end = tlen;
			lastrun = -1;
			prev = 2;
			continue;
		}
		/* a bubble (5.1): a new speaker's 6 pixels below the last, the
		   same one's 2 (each has 4 of padding, its edge in them) */
		newrun = lastrun < 0 || ((msgs[lastrun].flags ^ m->flags) & ECN_MSG_OUT) || strcmp(msgs[lastrun].from, m->from);
		gap_para(prev == 1 ? (newrun ? 14 : 10) : prev == 2 ? 8 : 6);
		prev = 1;
		m->beg = tlen;
		if (newrun && cur_group && role == 'A' && m->from[0]) {
			mk[0] = MK_HEADER;	/* the sender's name, the run's first bubble's first line */
			mk[1] = 'A';
			para(mk, 2, m->from, strlen(m->from));
		}
		lastrun = i;
		mk[0] = MK_ROLE;
		mk[1] = role;
		mk[2] = MK_GREY;
		if (m->reply_to[0] && (k = find_msg(m->reply_to)) >= 0) {
			/* the quoted line (5.1): who and the start of what */
			char q[ECN_NAME + 64];
			const char *qt = msgs[k].text ? msgs[k].text : msgs[k].kind == ECN_KIND_PHOTO ? "[Photo]" : "";
			short n;
			snprintf(q, sizeof(q), "\x03 %s: %s", msg_from(&msgs[k]), qt);
			for (n = 0; q[n] && q[n] != '\n'; n++)
				;
			if (n > bub_cols)
				n = bub_cols;
			para(mk, 3, q, n);
		}
		if (m->kind == ECN_KIND_PHOTO) {	/* its box: rows of its own */
			short n = photo_rows(m), j;
			char pm[4];
			pm[0] = MK_ROLE;
			pm[1] = role;
			pm[2] = MK_PHOTO;
			for (j = 0; j < n; j++) {
				pm[3] = (char)(0x20 + j);
				para(pm, 4, "", 0);
			}
		}
		if (m->kind == ECN_KIND_OTHER) {	/* what can't be shown yet, named (DESIGN 3.3) */
			char nm[sizeof(m->what) + 2];
			snprintf(nm, sizeof(nm), "[%s]", m->what[0] ? m->what : "?");
			para(mk, 3, nm, strlen(nm));
			last = (short)strlen(nm);
		}
		if (m->text) {	/* the words, a photo's or a file's caption too */
			const char *p = m->text, *e;
			for (;;) {
				for (e = p; *e && *e != '\n'; e++)
					;
				para(mk, 2, p, e - p);
				if (!*e) {
					last = wrap_last(p, (short)(e - p), bub_cols);
					break;
				}
				p = e + 1;
			}
		} else if (m->kind == ECN_KIND_TEXT) {
			para(mk, 2, "", 0);
			last = 0;
		}
		/* the time at the bubble's bottom right: on its last line where it
		   fits, else a line of its own */
		if (last < 0 || last + 1 + tl > bub_cols)
			para(mk, 2, "", 0);
		m->end = tlen;
	}
	if (prev == 1)
		gap_para(6);	/* the last bubble's padding */
	if (ad.on && cur_channel && !newer_cut) {
		/* the sponsored message after the newest post (Telegram's terms
		   3.3): its box's top edge, "Sponsored", the sponsor, its words,
		   its button, the small print, the bottom edge */
		char sm[3], bt[48];
		const char *p, *e;
		para("", 0, "", 0);
		sm[0] = MK_ROLE;
		sm[1] = 'S';
		para(sm, 2, "", 0);
		sm[2] = MK_BOLD;
		para(sm, 3, "Sponsored", 9);
		if (ad.title[0])
			para(sm, 3, ad.title, strlen(ad.title));
		for (p = ad.text; *p; p = *e ? e + 1 : e) {
			for (e = p; *e && *e != '\n'; e++)
				;
			para(sm, 2, p, e - p);
		}
		if (ad.button[0]) {
			snprintf(bt, sizeof(bt), "[ %s ]", ad.button);
			para(sm, 3, bt, strlen(bt));
		}
		sm[2] = MK_GREY;
		for (p = ad.info; *p; p = *e ? e + 1 : e) {	/* the sponsor's small print, a line each */
			for (e = p; *e && *e != '\n'; e++)
				;
			para(sm, 3, p, e - p);
		}
		para(sm, 2, "", 0);
	}
	rewrap_all();
	bubbles_lay();
	if (follow || top_m < 0 || (k = find_msg(top_id)) < 0)
		top_line = top_end();
	else {
		for (top_line = 0; top_line < nlines - 1 && lines[top_line].off < msgs[k].beg; top_line++)
			;
		top_line += into - gap;
	}
	if (jump_id[0] && (k = find_msg(jump_id)) >= 0 && msgs[k].beg >= 0) {	/* a link's message at the top */
		for (top_line = 0; top_line < nlines - 1 && lines[top_line].off < msgs[k].beg; top_line++)
			;
	}
	if (newer_wait == 2) {
		newer_wait = 0;		/* (the newer page drawn where the user was) */
		jump_id[0] = 0;
	}
	clamp_top();
	/* a message coming at the end moves the pane up: the rows on the
	   screen moved with it (blit_scroll), then each compared, so that only
	   the new message's rows are drawn (the whole pane was 145 ms on a
	   Falcon with a photo in it) */
	pending_scroll = 0;
	scroll_diff = 0;
	if (!was_loading && top_line > screen_top && top_line - screen_top < rows) {
		pending_scroll = top_line - screen_top;
		scroll_diff = 1;
	}
	text_dirty_row = 0;
	dirty |= D_TEXT;
	slider_due = 1;
}

/* ---- what the services say ---- */

static void svc_stop(short i);
static short pw_dismissed[NSVC];	/* its check's dialog stopped: not shown again until asked */
static void chat_menu_update(void);
static short settings_due;		/* Settings to open at this page + 1, after the turn */
static void settings_open(void);
static short sd_first;
static void secret_ready(void);
static short secret_own;		/* the pairing secret asked for by Settings' button: Cancel leaves the link as it is */
static void svc_keys_load(short i);
static const char *svc_keys_file(short i);

/* the link's trouble of a linked service (Signal: DESIGN 16), told from the adapter's events (its codes, ECN_ERR_...
   in net.h) as the family's alerts, shown after the turn (a dialog may be up: its QR code closes first). All words
   are proposed, the owner's to confirm (NEXT.md) */
enum { LA_NONE, LA_UNLINKED, LA_EXPIRED, LA_TIMEOUT, LA_REFUSED, LA_LIMIT, LA_FAILED, LA_NOANSWER, LA_LOCKED, LA_PHONE };
static short link_due, link_svc = -1, link_days;
static void svc_drop_chats(short i);

static short link_error(short i, const ECN_EVENT *ev)
{
	short k = LA_NONE;
	switch (ev->code) {
	case ECN_ERR_UNLINKED:
		k = LA_UNLINKED;
		break;
	case ECN_ERR_EXPIRED:
		k = LA_EXPIRED;
		break;
	case ECN_ERR_LOCKED:
		k = LA_LOCKED;
		break;
	case ECN_ERR_LINK_TIMEOUT:
		k = LA_TIMEOUT;
		break;
	case ECN_ERR_LINK_REFUSED:
		k = LA_REFUSED;
		break;
	case ECN_ERR_LINK_LIMIT:
		k = LA_LIMIT;
		break;
	case ECN_ERR_LINK_FAILED:
		k = LA_FAILED;
		break;
	case ECN_ERR_NOANSWER:
		k = LA_NOANSWER;
		break;
	}
	if (k == LA_NONE)
		return 0;
	if (k == LA_TIMEOUT && qr_off[i]) {	/* a code the user let go (Cancel) running out: not worth an alert */
		strcpy(svc[i].status, "Not signed in");
		last_svc = i;
		status_update();
		return 1;
	}
	if (qr_open == i)
		qr_end = 1;		/* the code's dialog closes (its idle), then the alert */
	link_due = k;
	link_svc = i;
	return 1;
}

/* the alert for what link_error found, in the main loop: "Link"/"New code" asks the service for a QR code
   again, the other button leaves it not signed in (Options > Account... links later) */
static void link_alert(void)
{
	short k = link_due, i = link_svc, r = 2, again = 1;
	const ECN_NET *n;
	if (!k || i < 0 || i >= nsvc || !svc[i].acct)
		return;
	link_due = 0;
	n = svc[i].net;
	NF_LINE("ECHAT link alert %d\n", k);
	switch (k) {
	case LA_UNLINKED:
		r = alert(1, "[2][EChat was unlinked from Signal|(on the phone or by the|Gateway). Link again?][ Link | Not now ]");
		break;
	case LA_EXPIRED:
		r = alert(1, "[2][The phone was not opened for|30 days, so Signal unlinked|EChat. Link again?][ Link | Not now ]");
		break;
	case LA_TIMEOUT:
		r = alert(1, "[2][The code ran out before it was|scanned.|Get a new code?][New code| Cancel ]");
		break;
	case LA_REFUSED:
		r = alert(1, "[2][The phone refused to link|EChat. Get a new code?][New code| Cancel ]");
		break;
	case LA_LIMIT:
		r = alert(1, "[2][The phone has too many linked|devices: remove one in Signal,|Settings > Linked devices.|Then get a new code?][New code| Cancel ]");
		break;
	case LA_FAILED:
		r = alert(1, "[2][Linking to Signal failed.|Get a new code?][New code| Cancel ]");
		break;
	case LA_NOANSWER:
		if (alert(1, "[3][The Gateway does not answer.|Is it running, and is its|address right?][Settings...| OK ]") == 1)
			settings_due = i + 1;
		return;
	case LA_LOCKED:
		alert(1, "[3][The Gateway has locked this|address out for a while.|Try again in a few minutes.][ OK ]");
		return;
	case LA_PHONE:
		alert(1, "[1][The phone has not been opened|for %d days. Signal will|unlink EChat soon. Open|Signal on the phone.][ OK ]", link_days);
		return;
	}
	if (k == LA_UNLINKED || k == LA_EXPIRED) {	/* the chats are gone with the link */
		svc[i].signed_in = 0;
		svc_drop_chats(i);
		title_count();
	}
	if (r == again && svc[i].acct) {
		qr_off[i] = 0;
		n->sign_in(svc[i].acct, ECN_ASK_QR, "");
		return;
	}
	qr_off[i] = 1;
	strcpy(svc[i].status, "Not signed in");
	last_svc = i;
	status_update();
}

/* what a service said happened */
static void net_event(short i, const ECN_EVENT *ev)
{
	char t[sizeof(ev->text)];
	short open = i == cur_svc && cur_id[0] && !strcmp(ev->msg.chat, cur_id);
	switch (ev->type) {
	case ECN_EV_STATUS:		/* its words, the dot green when online */
		to_atari(ev->text, svc[i].status, sizeof(svc[i].status), 0);
		if (svc_linked(i)) {
			/* the Gateway's warning about the phone (H offline, GATEWAY-SIGNAL 4.1) in the family's words:
			   short on the status line, an alert from 25 days (the device is dropped at 30) */
			if (!strncmp(svc[i].status, "Phone not seen for ", 19)) {
				short d = (short)atoi(svc[i].status + 19);
				snprintf(svc[i].status, sizeof(svc[i].status), "The phone was not opened for %d days", d);
				if (d >= 25 && !link_due) {
					link_due = LA_PHONE;
					link_svc = i;
					link_days = d;
				}
			} else if (!strncmp(svc[i].status, "Phone seen again", 16))
				strcpy(svc[i].status, svc[i].signed_in ? "Signed in" : "Online");
		}
		if (strncmp(svc[i].status, "Checking your password", 22))
			pw_dismissed[i] = 0;
		/* the green dot: connected ("Online"), or signed in on top of it;
		   off while it is offline or connecting; the words of work on the
		   way ("Sending the photo: 12 KB of 30 KB", "Photo sent",
		   "Checking your password...") leave it as it was */
		if (!strncmp(svc[i].status, "Online", 6) || !strncmp(svc[i].status, "Signed in", 9))
			svc[i].online = 1, svc[i].why[0] = 0;
		else if (!strncmp(svc[i].status, "Offline", 7) || !strncmp(svc[i].status, "Connecting", 10) ||
			 !strncmp(svc[i].status, "Starting", 8) || !strncmp(svc[i].status, "Loading", 7) ||
			 !strncmp(svc[i].status, "Making", 6) || !strncmp(svc[i].status, "Moving", 6))
			svc[i].online = 0;
		if (svc[i].online && svc[i].signed_in && !strncmp(svc[i].status, "Online", 6))
			strcpy(svc[i].status, "Signed in");
		last_svc = i;
		status_update();
		/* "Not connected" or "No chats yet", which an empty list shows:
		   only then the list again (a photo's "Sending the photo: 12 KB
		   of 30 KB" drew all its rows each part, 100 ms on a Falcon) */
		if (!nvis)
			dirty |= D_LIST;
		if (win_icon)
			icon_window(0);
		break;
	case ECN_EV_ERROR:		/* the family's alert */
		/* its whole words in the log: the status bar cuts long ones, an
		   alert's lines may be cut too */
		conn_log("EChat", " !! ", ev->text, (long)strlen(ev->text));
		to_atari(ev->text, t, sizeof(t), 0);
		strlcpy_(svc[i].why, t, sizeof(svc[i].why));
		if (qr_open < 0 && pw_open < 0)	/* over a dialog: the window under it is drawn after */
			flush_dirty();
		NF_LINE("ECHAT alert %s\n", t);
		if (svc_linked(i) && link_error(i, ev))
			break;			/* its own alert, after the turn (link_alert) */
		if (svc_keys_file(i) && !echat_hosts[i].setting("api_id")[0]) {
			/* sign-in needs the user's own pair (DESIGN 4.6): Settings at
			   the service's page, opened after this turn (not in its poll) */
			if (alert(1, "[1][%s][Settings...| OK ]", t) == 1)
				settings_due = i + 1;
		} else	/* (a stop alert: the service's step failed, 6.2; the one
			   above offers Settings, and a stop alert has OK alone) */
			alert(1, "[3][%s][ OK ]", t);	/* wrapped, Hebrew in order */
		break;
	case ECN_EV_SIGNIN:
		if (qr_open == i && ev->ask != ECN_ASK_QR)
			qr_end = 1;		/* signed in, or another question: the QR dialog closes */
		if (ev->ask == ECN_ASK_QR) {	/* a QR code's text, a fresh one every 30 s */
			if (qr_off[i])
				break;		/* dropped: no dialog */
			strlcpy_(qr_text, ev->text, sizeof(qr_text));
			qr_secs = (short)(ev->seconds > 0 ? ev->seconds : 30);
			qr_at = tos_ms();
			NF_LINE("ECHAT ask qr %s %.24s\n", svc[i].net->name, qr_text);
			to_atari(ev->hint, ask_hint, sizeof(ask_hint), 0);
			if (qr_open == i)
				qr_new = 1;	/* drawn again in the open dialog */
			else {
				ask_pending = ECN_ASK_QR;
				ask_svc = i;
			}
			break;
		}
		if (ev->ask == ECN_ASK_NONE) {	/* signed in (5.4): the chats */
			svc[i].signed_in = 1;
			strcpy(svc[i].status, "Signed in");
			last_svc = i;
			status_update();
			list_end[i] = 0;
			if (svc[i].acct)
				svc[i].net->list(svc[i].acct, 0, 50);
		} else {
			/* asked from the main loop, not from inside the services'
			   turn (which a press or a dialog may be in) */
			char lg[64];
			ask_pending = ev->ask;
			ask_svc = i;
			to_atari(ev->hint, ask_hint, sizeof(ask_hint), 0);
			snprintf(lg, sizeof(lg), "service %s: asks (kind %d)", svc[i].net->name, (int)ev->ask);
			elog(lg);
		}
		break;
	case ECN_EV_CHAT:
		take_chat(i, &ev->chat);
		NF_LINE("ECHAT chat %s%s%s%s%s\n", ev->chat.id, ev->chat.flags & ECN_CHAT_MUTED ? " muted" : "",
			ev->chat.flags & ECN_CHAT_PINNED ? " pinned" : "", ev->chat.flags & ECN_CHAT_CHANNEL ? " channel" : "",
			ev->chat.flags & ECN_CHAT_READONLY ? " readonly" : "");
		if (i == cur_svc && !strcmp(ev->chat.id, cur_id))
			chat_menu_update();
		break;
	case ECN_EV_ICON:		/* a picture's bytes (or none): the cache's (icons.c) */
		icons_got(i, ev->code, ev->msg.chat, ev->hint, ev->data, ev->data ? ev->len : 0);
		break;
	case ECN_EV_MESSAGE:
		if (open)
			store_msg(&ev->msg);
		break;
	case ECN_EV_DELETED:
		if (open)
			delete_msg(ev->msg.id);
		break;
	case ECN_EV_LINK:		/* a link followed: its chat opened, an invite offered, or why not */
		link_event(i, ev);
		break;
	case ECN_EV_FOUND: {		/* a result of the find dialog's search, if it is open */
		FIND_ROW fr;
		memset(&fr, 0, sizeof(fr));
		strlcpy_(fr.id, ev->chat.id, sizeof(fr.id));
		strlcpy_(fr.title8, ev->chat.title, sizeof(fr.title8));
		to_atari(ev->chat.title, fr.label, sizeof(fr.label), 0);
		fr.svc = i;
		fr.flags = ev->chat.flags;
		fr.kind = ev->chat.flags & ECN_CHAT_CHANNEL ? FIND_CHANNEL : ev->chat.flags & ECN_CHAT_GROUP ? FIND_GROUP : FIND_PERSON;
		fr.mine = ev->code;
		find_add(&fr);
		break;
	}
	case ECN_EV_FOUND_END:
		find_done();
		break;
	case ECN_EV_GONE:		/* a chat left or deleted: its row out, the chat closed if it was open */
		chat_gone(i, ev->msg.chat);
		break;
	case ECN_EV_AD:			/* the open channel's sponsored message: one, after its newest post */
		if (!open || !cur_channel || ad.on)
			break;
		strlcpy_(ad.id, ev->msg.id, sizeof(ad.id));
		to_atari(ev->ad.title, ad.title, sizeof(ad.title), 0);
		to_atari(ev->ad.text, ad.text, sizeof(ad.text), 1);
		to_atari(ev->ad.button, ad.button, sizeof(ad.button), 0);
		to_atari(ev->ad.info, ad.info, sizeof(ad.info), 1);
		to_atari(ev->ad.url, ad.url, sizeof(ad.url), 0);
		ad.on = 1;
		ad.drawn = ad.viewed = 0;
		pane_due = 1;
		NF_LINE("ECHAT ad %s %s\n", cur_id, ad.id);
		break;
	case ECN_EV_PAGE:		/* a page of the open chat's messages came whole */
		if (!open)
			break;
		NF_LINE("ECHAT page %s %s %d of %d\n", cur_id, ev->ask == ECN_PAGE_NEWER ? "newer" :
			ev->ask == ECN_PAGE_OLDER ? "older" : "newest", ev->code, ev->seconds);
		if (ev->ask != ECN_PAGE_NEWER && ev->code < ev->seconds && !chat_start) {
			chat_start = 1;		/* fewer than asked: nothing older */
			NF_LINE("ECHAT chat start %s %s\n", cur_id, nmsg ? msgs[0].id : "-");
		}
		if (jump_id[0] && ev->ask == ECN_PAGE_OLDER)
			newer_msgs();		/* a link's message: the ones after it too */
		if (ev->ask == ECN_PAGE_NEWER) {
			if (!pane_due)
				jump_id[0] = 0;
			if (ev->code < ev->seconds) {	/* fewer than asked: the newest are in */
				if (newer_missed)
					newer_asked[0] = 0;	/* (one came meanwhile: asked again) */
				else
					newer_cut = 0;
				newer_missed = 0;
			}
			newer_wait = pane_due ? 2 : 0;
		}
		break;
	case ECN_EV_READ:		/* yours read up to here: two check marks */
		if (open) {
			strlcpy_(read_upto, ev->msg.id, sizeof(read_upto));
			text_dirty_row = 0;	/* the rows whose check marks changed (row_meta) */
			dirty |= D_TEXT;
		}
		break;
	case ECN_EV_PHOTO:		/* a photo's bytes: the open chat's, decoded at once */
		if (open)
			ph_take(i, ev);
		break;
	case ECN_EV_WAIT:		/* a pause asked for: its words, for its seconds */
		to_atari(ev->text, wait_text, sizeof(wait_text), 0);
		wait_until = tos_ms() + (unsigned long)(ev->seconds > 0 ? ev->seconds : 1) * 1000UL;
		icons_wait(i, ev->seconds);	/* (no picture is asked of it for that long either) */
		status_update();
		break;
	}
}

/* a pause a service asked for runs now (ECN_EV_WAIT) */
static short waiting(void)
{
	return wait_text[0] && (long)(wait_until - tos_ms()) > 0;
}

static void status_update(void)
{
	char t[sizeof(status)];
	short i, on = 0;
	for (i = 0; i < nsvc; i++)
		on += svc[i].on;
	if (wait_text[0] && (long)(wait_until - tos_ms()) > 0)
		strlcpy_(t, wait_text, sizeof(t));
	else if (!on)
		strcpy(t, "No service switched on: Options > Settings > Services");
	else if (last_svc < 0 || !svc[last_svc].on)
		return;			/* none has spoken yet: the words as they are */
	else if (on == 1)
		strlcpy_(t, svc[last_svc].status, sizeof(t));
	else if (strstr(svc[last_svc].status, " KB of ") || strchr(svc[last_svc].status, '%'))
		snprintf(t, sizeof(t), "%s: %s", svc[last_svc].net->title, svc[last_svc].status);	/* a job's: its fraction */
	else {
		/* every link's words (DESIGN 15: "the status bar shows every link"): Telegram: Signed in  Discord: Online */
		short k, n = 0;
		t[0] = 0;
		for (k = 0; k < nsvc; k++) {
			if (!svc[k].on)
				continue;
			n += snprintf(t + n, sizeof(t) - (size_t)n, "%s%s: %s", n ? "  " : "", svc[k].net->title,
				      svc[k].status[0] ? svc[k].status : "...");
			if (n >= (short)sizeof(t) - 1)
				break;
		}
	}
	if (!(wait_text[0] && (long)(wait_until - tos_ms()) > 0))
		wait_text[0] = 0;
	online = on && last_svc >= 0 && svc[last_svc].on && svc[last_svc].online;
	if (strcmp(t, status))
		status_words(t);
	/* only the letters that changed drawn again (a photo's "Sending the
	   photo: 32 KB of 90 KB": statbar_text) */
	dirty |= D_WORDS;
}

/* the status bar brought to the status words (the letters that changed)
   and, where they say how far a job has come ("Sending the photo: 12 KB
   of 30 KB", "Checking your password... 40%"), its ribbon (the guidelines
   5.9: its new part); none otherwise ("Making this Atari's key with
   Telegram (once)..." says no fraction). Both in one pass (statbar_show) */
static short pens_found;	/* the ribbon's pens found (ribbon_pens, ui_turn) */

/* the ribbon's pens, on the bar's ground (5.9): found a few at a time in
   idle turns (ui_turn), what is left of them when a bar is first drawn */
static void ribbon_pens(void)
{
	if (pens_found)
		return;
	while (!progbar_pens_step(vh, statbar_ground(), 256))
		;
	pens_found = 1;
}

static void status_bar(void)
{
	long done = -1, whole = 0;
	const char *p = strstr(status, " KB of "), *q;
	if (p) {
		for (q = p; q > status && q[-1] >= '0' && q[-1] <= '9'; q--)
			;
		if (q < p)
			done = atol(q);
		if (p[7] >= '0' && p[7] <= '9')
			whole = atol(p + 7);
	} else if ((p = strchr(status, '%')) != 0) {
		for (q = p; q > status && q[-1] >= '0' && q[-1] <= '9'; q--)
			;
		if (q < p) {
			done = atol(q);
			whole = 100;
		}
	}
	if (done >= 0)
		ribbon_pens();
	statbar_show(&sbar, status, done, done >= 0 ? whole : 0);
}

/* ---- signing in (DESIGN 5.4): common's builder and dialog loop, as its
   askpass.c builds the family's password prompt ---- */

static short signin_band(DLGB *b, short w, const char *title)
{
	static char band[48];
	snprintf(band, sizeof(band), " %s", title);
	db_band(b, w, band);
	return b->band;
}

/* the dialog shown, run and put away: the object it ended on. c: the
   phone number's country button (country.c), its list opened over the
   dialog when it is pressed, the pick's code put in num (size bytes) */
static short signin_qrb;
static char ask_say[48];	/* "ECHAT ask code telegram": printed when the dialog shows */	/* the phone dialog's "Use a QR code instead", for the rigs' line */

static short signin_run(DLGB *b, const char *name, short field, short cancel, COUNTRY *c, char *num, short size)
{
	short x, y, w, h, r;
	db_end(b);
	dlg_name(name);
	dlg_band(b->band);
	flush_dirty();
	dlg_open(b->tree, &x, &y, &w, &h);
	if (ask_say[0]) {
		NF_LINE("%s", ask_say);
		ask_say[0] = 0;
	}
	if (c) {
		objc_offset(b->tree, c->obj, &x, &y);
		NF_LINE("ECHAT country button %d %d %d %d %s\n", x, y, b->tree[c->obj].ob_width,
			b->tree[c->obj].ob_height, c->sel >= 0 ? country_name(c->sel) : "none");
	}
	if (signin_qrb > 0) {
		objc_offset(b->tree, signin_qrb, &x, &y);
		NF_LINE("ECHAT qr button %d %d %d %d\n", x, y, b->tree[signin_qrb].ob_width, b->tree[signin_qrb].ob_height);
	}
	for (;;) {
		r = (short)(dlg_do(b->tree, field, cancel) & 0x7fff);
		if (!c || r != c->obj)
			break;
		if (country_run(c, b->tree, field, num, size)) {
			char code[8];
			short n = 0;
			while (n < 7 && num[n] && num[n] != ' ')	/* the code alone, not the number */
				n++;
			memcpy(code, num, n);
			code[n] = 0;
			NF_LINE("ECHAT country %s field %s\n", country_name(c->sel), code);
		}
	}
	dlg_close();
	return r;
}

/* the hint a code's question carries ("in the app on another device,
   digits: 5"): where it went, and its length */
static void code_hint(char *where, short wn, char *len, short ln)
{
	const char *d = strstr(ask_hint, ", digits: ");
	short n = d ? d - ask_hint : (short)strlen(ask_hint);
	if (n > wn - 1)
		n = wn - 1;
	memcpy(where, ask_hint, n);
	where[n] = 0;
	len[0] = 0;
	if (d)
		snprintf(len, ln, "It has %s digits.", d + 10);
}

/* ---- the QR code's dialog (5.4): common's qr.c and qrdraw.c, the code in
   a white box of the dialog at the largest scale that fits; the services
   stepped meanwhile (dlg_idle), a fresh token drawn in place ---- */

static void net_turn(void);
static unsigned char qr_mod[QR_BUF];
static int qr_size;
static OBJECT *qr_tree;
static short qr_area, qr_wake, qr_poked;

/* the code drawn in its box, cut to cx, cy, cw_, ch_ (the AES's piece, or
   the whole box) */
static void qr_paint(short cx, short cy, short cw_, short ch_)
{
	short x, y, w, h, sc, ew, eh;
	GRECT c;
	if (!qr_tree || qr_size <= 0)
		return;
	objc_offset(qr_tree, qr_area, &x, &y);
	w = qr_tree[qr_area].ob_width;
	h = qr_tree[qr_area].ob_height;
	sc = qr_scale_for(qr_size, w, h);
	if (!sc)
		return;
	qr_extent(qr_size, sc, &ew, &eh);
	c.x = cx > x ? cx : x;
	c.y = cy > y ? cy : y;
	c.w = (cx + cw_ < x + w ? cx + cw_ : x + w) - c.x;
	c.h = (cy + ch_ < y + h ? cy + ch_ : y + h) - c.y;
	if (c.w <= 0 || c.h <= 0)
		return;
	ec_ui_clip_on(&c);
	graf_mouse(M_OFF, 0);
	ec_ui_fill(&c, 0);
	qr_draw(qr_mod, qr_size, x + (w - ew) / 2, y + (h - eh) / 2, sc);
	graf_mouse(M_ON, 0);
	ec_ui_clip_off();
}

/* "A new code in 0:24" (DESIGN 5.4): its line, the seconds the token has
   left, written into the string the dialog shows (the same length) */
static char qr_line[24];
static short qr_line_obj, qr_line_left = -1;

static void qr_line_set(void)
{
	long left = qr_secs - (long)((tos_ms() - qr_at) / 1000);
	if (left < 0)
		left = 0;
	if (left == qr_line_left)
		return;
	qr_line_left = (short)left;
	snprintf(qr_line, sizeof(qr_line), "A new code in %ld:%02ld", left / 60, left % 60);
	if (qr_tree)
		dlg_draw(qr_tree, qr_line_obj);
}

/* the dialog's wait: the services' turn; a fresh token's code drawn, its
   countdown; what closes the dialog handed to dlg_do as a press on its
   hidden object */
static void qr_idle(void)
{
	net_turn();
	qr_line_set();
	if (qr_new && qr_tree) {
		short x, y, w, h;
		qr_new = 0;
		if (qr_encode((const unsigned char *)qr_text, strlen(qr_text), qr_mod, &qr_size))
			qr_size = 0;
		objc_offset(qr_tree, qr_area, &x, &y);
		w = qr_tree[qr_area].ob_width;
		h = qr_tree[qr_area].ob_height;
		if (dlg_cut(&x, &y, &w, &h))
			qr_paint(x, y, w, h);
	}
	if (qr_end && !qr_poked && qr_tree) {
		short x, y;
		objc_offset(qr_tree, qr_wake, &x, &y);
		dlg_press_later(x + 1, y + 1, 0);
		qr_poked = 1;
	}
}

/* the QR code's dialog for service i: until signed in (or another
   question), Cancel, or the phone number instead */
static void qr_dialog(short i, const char *title)
{
	static char line1[64];
	const ECN_NET *n = svc[i].net;
	short x, y, w, h, r, cancel, phone = -1, rows, cols_ = 52, sc, lnk = svc_linked(i);
	DLGB b;
	if (qr_encode((const unsigned char *)qr_text, strlen(qr_text), qr_mod, &qr_size))
		return;
	if (lnk) {		/* the steps on the phone: two lines of the dialog's own (proposed words) */
		cols_ = 62;
		title = "Link EChat to Signal";
	}
	/* the box: the largest scale the screen leaves room for, 4 at most */
	{
		short room_h = desk_h - 11 * sys_ch, room_w = (cols_ - 4) * sys_cw, ew, eh;
		sc = qr_scale_for(QR_MAX_SIZE, room_w, room_h);
		if (sc > 4)
			sc = 4;
		if (!sc)
			sc = 1;
		qr_extent(QR_MAX_SIZE, sc, &ew, &eh);
		rows = (eh + sys_ch - 1) / sys_ch;
		w = (ew + sys_cw - 1) / sys_cw;
	}
	if (!db_alloc(&b, 12, 6, 0, 0, 0))
		return;
	snprintf(line1, sizeof(line1), "Scan this with %s on your phone:", n->title);
	db_begin(&b, cols_, rows + 10);
	signin_band(&b, cols_, title);
	if (lnk) {
		db_text(&b, 2, 2, "On your phone open Signal, then Settings > Linked devices,");
		db_text(&b, 2, 3, "choose Link new device and scan this code.");
	} else {
		db_text(&b, 2, 2, line1);
		/* the steps on the phone, in the network's words (the question's hint) */
		db_text(&b, 2, 3, ask_hint);
	}
	qr_area = db_add(&b, G_BOX, 0, 0, 0x00001100L, (cols_ - w) / 2, 5, w, rows);
	qr_line_left = -1;
	qr_tree = 0;
	qr_line_set();
	qr_line_obj = db_text(&b, 2, rows + 7, qr_line);
	/* DESIGN 5.4's buttons: [ Use the number ] [ Cancel ], the number the
	   default (Return), Cancel Esc's and Undo's */
	if (lnk)
		cancel = db_button(&b, cols_ - 12, rows + 7, 10, "Cancel", EXIT | DEFAULT);
	else {
		phone = db_button(&b, cols_ - 30, rows + 7, 16, "Use the number", EXIT | DEFAULT);
		cancel = db_button(&b, cols_ - 12, rows + 7, 10, "Cancel", EXIT);
	}
	/* a corner no one clicks: pressed by qr_idle when the dialog is to close */
	qr_wake = db_add(&b, G_IBOX, TOUCHEXIT, 0, 0, cols_ - 1, rows + 9, 1, 1);
	db_end(&b);
	qr_tree = b.tree;
	qr_open = i;
	qr_new = qr_end = qr_poked = 0;
	dlg_name(title);
	dlg_band(b.band);
	flush_dirty();
	dlg_more(qr_paint);
	dlg_open(b.tree, &x, &y, &w, &h);
	objc_offset(b.tree, qr_area, &x, &y);
	qr_paint(x, y, b.tree[qr_area].ob_width, b.tree[qr_area].ob_height);
	{
		short ax, ay;
		objc_offset(b.tree, qr_area, &ax, &ay);
		short bt = phone >= 0 ? phone : cancel;
		objc_offset(b.tree, bt, &x, &y);
		NF_LINE("ECHAT qr dialog %d %d %d %d %s %d %d\n", ax, ay, b.tree[qr_area].ob_width,
			b.tree[qr_area].ob_height, phone >= 0 ? "phone" : "cancel", x + b.tree[bt].ob_width / 2,
			y + b.tree[bt].ob_height / 2);
	}
	dlg_idle = qr_idle;
	for (;;) {
		r = (short)(dlg_do(b.tree, 0, cancel) & 0x7fff);
		if (r == qr_wake && !qr_end)
			continue;		/* a click in that corner */
		break;
	}
	dlg_idle = 0;
	dlg_more(0);
	dlg_close();
	qr_tree = 0;
	qr_open = -1;
	db_free(&b);
	dirty |= D_ALL | D_WHOLE;	/* what the dialog covered */
	NF_LINE("ECHAT asked\n");
	if (qr_end)
		return;			/* signed in, or the next question waits (ask_pending) */
	qr_off[i] = 1;			/* its fresh tokens open nothing now */
	if (r == phone) {		/* the phone number's dialog instead */
		ask_pending = ECN_ASK_PHONE;
		ask_svc = i;
		ask_hint[0] = 0;
		return;
	}
	strcpy(svc[i].status, "Not signed in");
	last_svc = i;
	status_update();
}


/* ---- the two-step password's check (DESIGN 3.4, 5.4): while the
   service says "Checking your password... N%" a dialog shows it with the
   family's progress bar (G 5.9), the time left worked out from how fast
   it goes, and [ Stop ], which stops the service's work (its stop()): it
   then asks for the password again. It closes as the words change ---- */
static OBJECT *pw_tree;
static short pw_bar, pw_line_obj, pw_wake, pw_poked, pw_end;
static unsigned long pw_drawn;
static short pw_pct, pw_pct0 = -1;
static unsigned long pw_t0;
static char pw_line[56];

/* the percent in the service's words, -1 where there is none (the last
   steps: "Checking your password...") */
static short pw_percent(const char *st)
{
	const char *p = strstr(st, "... ");
	short n = 0;
	if (!p || p[4] < '0' || p[4] > '9')
		return -1;
	for (p += 4; *p >= '0' && *p <= '9'; p++)
		n = n * 10 + (*p - '0');
	return n > 100 ? 100 : n;
}

static void pw_line_make(void)
{
	unsigned long left = 0;
	if (pw_pct >= 0 && pw_pct0 >= 0 && pw_pct > pw_pct0 + 1)
		left = (tos_ms() - pw_t0) / 1000UL * (unsigned long)(100 - pw_pct) / (unsigned long)(pw_pct - pw_pct0);
	if (pw_pct < 0)
		strcpy(pw_line, "Checking your password...");
	else if (!left)
		snprintf(pw_line, sizeof(pw_line), "Checking your password... %d%%", pw_pct);
	else {				/* D35's "2 min left": common's progbar_left */
		char w[20];
		progbar_left(w, sizeof(w), left);
		snprintf(pw_line, sizeof(pw_line), "Checking your password... %s", w);
	}
	{
		/* 46 characters always: a shorter line leaves no tail of the last */
		size_t n = strlen(pw_line);
		while (n < 46)
			pw_line[n++] = ' ';
		pw_line[46] = 0;
	}
}

static void pw_paint(short cx, short cy, short cw_, short ch_)
{
	short x, y, w, h;
	GRECT c;
	if (!pw_tree)
		return;
	objc_offset(pw_tree, pw_bar, &x, &y);
	w = pw_tree[pw_bar].ob_width;
	h = pw_tree[pw_bar].ob_height;
	c.x = cx > x ? cx : x;
	c.y = cy > y ? cy : y;
	c.w = (cx + cw_ < x + w ? cx + cw_ : x + w) - c.x;
	c.h = (cy + ch_ < y + h ? cy + ch_ : y + h) - c.y;
	if (c.w <= 0 || c.h <= 0)
		return;
	ec_ui_clip_on(&c);
	graf_mouse(M_OFF, 0);
	progbar_fill(vh, x + 1, y + 1, w - 2, h - 2, 0, (short)((pw_pct < 0 ? 100 : pw_pct) * (long)PB_FULL / 100));
	graf_mouse(M_ON, 0);
	ec_ui_clip_off();
}

/* the dialog's wait: the services' turn; the words and the bar as the
   service's change; closed (a press on its hidden corner) once they say
   something else */
static void pw_idle(void)
{
	short p, x, y, w, h;
	net_turn();
	if (pw_open < 0 || !pw_tree)
		return;
	if (strncmp(svc[pw_open].status, "Checking your password", 22) || ask_pending)
		pw_end = 1;
	p = pw_percent(svc[pw_open].status);
	if (!pw_end && (p != pw_pct || tos_ms() - pw_drawn > 1000)) {
		if (p >= 0 && pw_pct0 < 0) {
			pw_pct0 = p;
			pw_t0 = tos_ms();
		}
		if (p != pw_pct) {
			pw_pct = p;
			objc_offset(pw_tree, pw_bar, &x, &y);
			w = pw_tree[pw_bar].ob_width;
			h = pw_tree[pw_bar].ob_height;
			if (dlg_cut(&x, &y, &w, &h))
				pw_paint(x, y, w, h);
			NF_LINE("ECHAT pw progress %d\n", p);
		}
		pw_line_make();
		dlg_draw(pw_tree, pw_line_obj);
		pw_drawn = tos_ms();
	}
	if (pw_end && !pw_poked) {
		objc_offset(pw_tree, pw_wake, &x, &y);
		dlg_press_later(x + 1, y + 1, 0);
		pw_poked = 1;
	}
}

static void pw_dialog(short i)
{
	static char title[48];
	short x, y, w, h, r, stop, cols_ = 50;
	DLGB b;
	if (!db_alloc(&b, 12, 6, 0, 0, 0))
		return;
	snprintf(title, sizeof(title), "Sign in to %s", svc[i].net->title);
	pw_pct = pw_percent(svc[i].status);
	pw_pct0 = -1;
	pw_line_make();
	db_begin(&b, cols_, 10);
	signin_band(&b, cols_, title);
	pw_line_obj = db_text(&b, 2, 2, pw_line);
	pw_bar = db_add(&b, G_BOX, 0, 0, 0x00011100L, 2, 5, cols_ - 4, 1);
	stop = db_button(&b, cols_ - 12, 7, 10, "Stop", EXIT | DEFAULT);
	pw_wake = db_add(&b, G_IBOX, TOUCHEXIT, 0, 0, cols_ - 1, 9, 1, 1);
	db_end(&b);
	pw_tree = b.tree;
	pw_open = i;
	pw_end = pw_poked = 0;
	ribbon_pens();		/* (its bar's) */
	dlg_name(title);
	dlg_band(b.band);
	flush_dirty();
	dlg_more(pw_paint);
	dlg_open(b.tree, &x, &y, &w, &h);
	objc_offset(b.tree, pw_bar, &x, &y);
	pw_paint(x, y, b.tree[pw_bar].ob_width, b.tree[pw_bar].ob_height);
	NF_LINE("ECHAT pw dialog\n");
	dlg_idle = pw_idle;
	for (;;) {
		r = (short)(dlg_do(b.tree, 0, stop) & 0x7fff);
		if (r == pw_wake && !pw_end)
			continue;
		break;
	}
	dlg_idle = 0;
	dlg_more(0);
	dlg_close();
	pw_tree = 0;
	pw_open = -1;
	db_free(&b);
	dirty |= D_ALL | D_WHOLE;
	if (r == stop && svc[i].acct) {
		NF_LINE("ECHAT pw stopped\n");
		pw_dismissed[i] = 1;	/* (until its words change: not opened again meanwhile) */
		svc[i].net->stop(svc[i].acct);	/* the service asks for the password again */
	} else
		NF_LINE("ECHAT pw closed\n");
}

/* a step of signing in to service i: its dialog, the answer to the
   service. Cancel leaves the service signed out (until the next start) */
static void ask_sign_in(void)
{
	static char a[112], b2[40], title[48], line1[64], line2[64];
	short ask = ask_pending, i = ask_svc, r, field, ok, cancel, back = -1, again = -1, qrb = -1;
	const ECN_NET *n;
	COUNTRY country;
	DLGB b;
	ask_pending = 0;
	if (i < 0 || !svc[i].acct)
		return;
	n = svc[i].net;
	snprintf(title, sizeof(title), "Sign in to %s", n->title);
	a[0] = b2[0] = 0;
	if (ask == ECN_ASK_QR) {	/* its own dialog (its line printed with its token) */
		qr_dialog(i, title);
		return;
	}
	/* the rigs' line once the dialog shows (signin_run): what they type
	   then goes into it, not into the window under it */
	snprintf(ask_say, sizeof(ask_say), "ECHAT ask %s %s\n", ask < 9 ? ask_word[ask] : "?", n->name);
again_phone:
	if (!db_alloc(&b, 24, 14, 0, 3, 0))
		return;
	switch (ask) {
	case ECN_ASK_PHONE:		/* the phone number, its country from a list (country.c) */
		/* the default: the number's code, else the time zone's country */
		country.w = 39;
		country_guess(&country, a, 32, tz_name[0] ? tz_name : zone ? zone->name : pf_getenv("TZ"));
		db_begin(&b, 52, 12);
		signin_band(&b, 52, title);
		db_text(&b, 2, 2, n->about);
		db_text(&b, 2, 3, "Your phone number, with its country code:");
		db_text(&b, 2, 5, "Country");
		country_button(&b, 11, 5, 39, &country);
		db_text(&b, 2, 7, "Number");
		field = db_framed(&b, db_long(&b, 11, 7, a, 24, 31, 0));
		qrb = db_button(&b, 2, 10, 24, "Use a QR code instead", EXIT);
		signin_qrb = qrb;
		cancel = db_button(&b, 52 - 24, 10, 10, "Cancel", EXIT);
		ok = db_button(&b, 52 - 12, 10, 10, "Next", EXIT | DEFAULT);
		break;
	case ECN_ASK_CODE: {		/* the code, and where it went */
		static char where[48], len[32];
		code_hint(where, sizeof(where), len, sizeof(len));
		/* "A code was sent in Telegram on another device." (the hint's
		   words; the service's name not said twice) */
		snprintf(line1, sizeof(line1), "A code was sent%s%s.", where[0] ? " " : "", where);
		db_begin(&b, 56, 12);
		signin_band(&b, 56, title);
		db_text(&b, 2, 2, line1);
		db_text(&b, 2, 3, len);
		db_text(&b, 2, 5, "Code");
		field = db_framed(&b, db_long(&b, 11, 5, a, 12, 16, 0));
		db_text(&b, 2, 7, "No code?");
		again = db_button(&b, 11, 7, 24, "Send it again", EXIT);	/* "Send it again in 0:59" fits */
		back = db_button(&b, 56 - 36, 10, 10, "Back", EXIT);
		cancel = db_button(&b, 56 - 24, 10, 10, "Cancel", EXIT);
		ok = db_button(&b, 56 - 12, 10, 10, "Sign in", EXIT | DEFAULT);
		break;
	}
	case ECN_ASK_PASSWORD:		/* two-step verification's password, masked */
		snprintf(line2, sizeof(line2), "Hint: %s", ask_hint);
		db_begin(&b, 52, 11);
		signin_band(&b, 52, title);
		db_text(&b, 2, 2, "Your account has a password (two-step");
		db_text(&b, 2, 3, "verification).");
		if (ask_hint[0])
			db_text(&b, 2, 4, line2);
		db_text(&b, 2, 6, "Password");
		field = db_framed(&b, db_pass(&b, 11, 6, a, 24, 63));
		back = db_button(&b, 52 - 36, 9, 10, "Back", EXIT);
		cancel = db_button(&b, 52 - 24, 9, 10, "Cancel", EXIT);
		ok = db_button(&b, 52 - 12, 9, 10, "Sign in", EXIT | DEFAULT);
		break;
	case ECN_ASK_TOKEN:		/* a bot's or an account's token (Discord's), masked as a password is */
		snprintf(line2, sizeof(line2), "%s", ask_hint);
		if (svc_linked(i)) {	/* Signal's: the Gateway's pairing secret (proposed words) */
			db_begin(&b, 56, 12);
			signin_band(&b, 56, title);
			db_text(&b, 2, 2, "The Gateway's pairing secret (shown once");
			db_text(&b, 2, 3, "when the Gateway was installed):");
			if (ask_hint[0] && strncmp(ask_hint, "The Gateway's pairing secret", 28))	/* (the first ask's own is said above) */
				db_text(&b, 2, 5, line2);
			db_text(&b, 2, 7, "Secret");
			field = db_framed(&b, db_pass(&b, 9, 7, a, 40, 95));
			cancel = db_button(&b, 56 - 24, 10, 10, "Cancel", EXIT);
			ok = db_button(&b, 56 - 12, 10, 10, "Sign in", EXIT | DEFAULT);
			break;
		}
		db_begin(&b, 56, 11);
		signin_band(&b, 56, title);
		if ((n->caps & ECN_CAP_ACCOUNTS) && svc[i].kind) {
			db_text(&b, 2, 2, "An unofficial client for your own Discord account.");
			db_text(&b, 2, 3, "Your account token:");
		} else {
			db_text(&b, 2, 2, n->about);
			db_text(&b, 2, 3, "The bot's token (developer portal, Bot page):");
		}
		if (ask_hint[0])
			db_text(&b, 2, 4, line2);
		db_text(&b, 2, 6, "Token");
		field = db_framed(&b, db_pass(&b, 9, 6, a, 40, 95));
		cancel = db_button(&b, 56 - 24, 9, 10, "Cancel", EXIT);
		ok = db_button(&b, 56 - 12, 9, 10, "Sign in", EXIT | DEFAULT);
		break;
	case ECN_ASK_NAME:		/* a new account: its name */
		snprintf(line1, sizeof(line1), "This number has no %s account yet:", n->title);
		db_begin(&b, 52, 12);
		signin_band(&b, 52, title);
		db_text(&b, 2, 2, line1);
		db_text(&b, 2, 3, "a new one is made with your name.");
		db_text(&b, 2, 5, "First name");
		field = db_framed(&b, db_long(&b, 14, 5, a, 24, 40, 0));
		db_text(&b, 2, 7, "Last name");
		db_framed(&b, db_long(&b, 14, 7, b2, 24, 39, 0));
		cancel = db_button(&b, 52 - 24, 10, 10, "Cancel", EXIT);
		ok = db_button(&b, 52 - 12, 10, 10, "Sign up", EXIT | DEFAULT);
		break;
	case ECN_ASK_SERVER:		/* Signal: the Gateway's address is Settings' (its page), offered at once */
		db_free(&b);
		ask_say[0] = 0;
		NF_LINE("ECHAT ask server %s\n", n->name);
		if (alert(1, "[1][%s needs your Gateway's|address: its host, or|host:port (8880 if no port).][Settings...|Cancel]", n->title) == 1)
			settings_due = i + 1;
		else {
			strcpy(svc[i].status, "No Gateway address");
			last_svc = i;
			status_update();
		}
		NF_LINE("ECHAT asked\n");
		return;
	default:			/* a QR code, a user name, a server: not yet */
		db_free(&b);
		ask_say[0] = 0;
		NF_LINE("ECHAT asked\n");
		set_status("Can't sign in here yet");
		return;
	}
	if (ask == ECN_ASK_CODE) {
		/* "Send it again" counts down the rest of a minute from the code's
		   sending (a question with its hint is a new one) */
		unsigned long gone;
		if (ask_hint[0] || !code_sent_at)
			code_sent_at = tos_ms();
		gone = (tos_ms() - code_sent_at) / 1000;
		if (gone < 60)
			dlg_countdown(b.tree, again, (unsigned)(60 - gone), "Send it again in %u:%02u", "Send it again");
	}
	r = signin_run(&b, title, field, cancel, ask == ECN_ASK_PHONE ? &country : 0, a, 32);
	signin_qrb = 0;
	if (again > 0)		/* its countdown ended before the tree goes: dlg_do would tick it in the next dialog */
		dlg_countdown(b.tree, again, 0, "Send it again in %u:%02u", "Send it again");
	if (ask == ECN_ASK_PASSWORD || ask == ECN_ASK_TOKEN)
		for (field = 0; field < b.nlf; field++)
			memset(b.lf[field].view, 0, sizeof(b.lf[field].view));
	db_free(&b);
	dirty |= D_ALL | D_WHOLE;	/* what the dialog covered */
	if (r == back) {		/* the number again */
		ask = ECN_ASK_PHONE;
		a[0] = 0;
		goto again_phone;
	}
	NF_LINE("ECHAT asked\n");
	if (r == again) {		/* a new code: the countdown from now */
		code_sent_at = tos_ms();
		svc[i].net->sign_in(svc[i].acct, ECN_ASK_CODE, "");
		return;
	}
	if (r == qrb) {			/* a QR code instead: its token comes as a question */
		qr_off[i] = 0;
		svc[i].net->sign_in(svc[i].acct, ECN_ASK_QR, "");
		return;
	}
	if (r != ok || !a[0]) {
		memset(a, 0, sizeof(a));
		if (secret_own || (ask == ECN_ASK_TOKEN && svc[i].online))
			return;			/* a new secret not given: the link goes on as it was */
		strcpy(svc[i].status, "Not signed in");
		last_svc = i;
		status_update();
		return;
	}
	{
		char whole[112], *u;
		long un;
		snprintf(whole, sizeof(whole), "%s%s%s", a, ask == ECN_ASK_NAME && b2[0] ? " " : "",
			 ask == ECN_ASK_NAME ? b2 : "");
		u = atari_to_utf8(whole, strlen(whole), &un);
		memset(whole, 0, sizeof(whole));
		r = u ? (short)svc[i].net->sign_in(svc[i].acct, ask, u) : ECN_E_MEMORY;
		if (r == ECN_E_NOTYET) {
			/* not now (a wait runs): the service asks again after it */
			status_update();
		} else if (r != ECN_OK) {
			strcpy(svc[i].status, "Not signed in");
			last_svc = i;
			status_update();
		}
		if (u) {
			memset(u, 0, un);
			free(u);
		}
		memset(whole, 0, sizeof(whole));
		memset(a, 0, sizeof(a));
	}
}

/* a turn's work for the services: a slice of each one's work (20 ms, the
   guidelines' Speed), then what happened (ClaudeST's poll_link); the
   open chat made again once, its messages marked read once they are in */
static void net_turn(void)
{
	static short in_turn, pane_waited;
	ECN_EVENT ev;
	/* the step waits in a turn the pane is drawn in (pane_waited), or a
	   photo's slice's (ph_net_long) */
	short i, got = 0, wait = (ph_busy && ph_net_long) || (pane_due && pane_waited), long_step = 0;
	if (in_turn)
		return;
	in_turn = 1;
	ph_net_long = 0;
	for (i = 0; i < nsvc; i++) {
		if (!svc[i].acct)
			continue;
		/* (a photo's decode may hold the DSP: ph_dsp_job.) While a photo
		   is in work, a step that took a slice's time (a packet opened in
		   slices: some 25 ms on a Falcon) and the photo's slice (as long)
		   take turns rather than share one: the step waits in the turn
		   after it, the photo's slice in the turn of it (ph_hold) */
		if (!ph_dsp_job && !wait) {
			unsigned long t0 = pf_ms();
			svc[i].net->step(svc[i].acct, 20);
			t0 = pf_ms() - t0;
			/* (the slice waits even after a turn that waited: the
			   next turn's step does, ph_net_long. A packet opened
			   and a slice together were 55 ms of a stock Falcon's
			   as a sent photo's came) */
			if (ph_busy && t0 >= 15) {
				ph_net_long = 1;
				ph_hold = 2;
			}
			if (t0 >= 10)
				long_step = 1;
		}
		while (svc[i].acct && svc[i].net->poll(svc[i].acct, &ev)) {
			if (ev.type == ECN_EV_MESSAGE)
				got = 1;
			net_event(i, &ev);
		}
	}
	/* the messages that came made into the pane, and drawn, in the turn
	   after the one that took them (a packet opened and read: up to 50 ms
	   on a Falcon, the pane's drawing as long) */
	if (pane_due && (long_step || got) && !pane_waited)
		pane_waited = 1;	/* (once: the next turn's, however long) */
	else if (pane_due) {
		pane_waited = 0;
		got = 1;	/* (marked read a turn after: not with the drawing) */
		render_pane();
	}
	if (ph_due)
		ph_ask();
	/* the open chat read, up to its newest message, a turn after the
	   last of them came */
	if (!got && !new_in && cur_id[0] && nmsg && cur_svc >= 0 && svc[cur_svc].acct &&
	    strcmp(marked, msgs[nmsg - 1].id)) {
		short k = find_item(cur_svc, cur_id);
		strcpy(marked, msgs[nmsg - 1].id);
		svc[cur_svc].net->mark_read(svc[cur_svc].acct, cur_id, marked);
		if (k >= 0 && items[k].unread) {
			items[k].unread = 0;
			redraw_item_row(k);
			if (rail_w)
				title_count();	/* (the rail's badge; the title, as 0.7, follows the service's row) */
		}
	}
	new_in = 0;
	if (ad.on && ad.drawn && !ad.viewed && cur_svc >= 0 && svc[cur_svc].acct && svc[cur_svc].net->ad) {
		ad.viewed = 1;		/* drawn on the screen: told once (terms 3.3) */
		if (svc[cur_svc].net->ad(svc[cur_svc].acct, cur_id, ad.id, ECN_AD_VIEW) == ECN_OK)
			NF_LINE("ECHAT ad viewed %s\n", ad.id);
	}
	if (more_due && list_top + list_rows >= nvis)
		more_chats();		/* a page was on its way: the next one, while the list's end is in view */
	if (newer_cut && !newer_wait && !pane_due && at_bottom())
		newer_msgs();
	if (wait_text[0] && (long)(wait_until - tos_ms()) <= 0)
		status_update();	/* the pause is over */
	in_turn = 0;
}

/* TCP/IP: asked each time while there is none (the stack may be started
   after EChat: the question is a cookie and a socket, cheap), then kept.
   TLS.OVL's crypto for a Direct service: once, the answer kept (while
   TLS.OVL is missing every call would search the disk again) */
static short tcp_ok(void)
{
	static short ok;
	if (!ok) {
		ok = net_init();
		if (!ok)
			set_status("Offline: no TCP/IP stack");
	}
	return ok;
}

static short crypto_ready(void)
{
	static short done;
	char err[120];
	if (done)
		return crypto_ok;
	done = 1;
	set_status("Loading TLS.OVL...");
	flush_dirty();
	inf_path(tls_ovl_path, sizeof(tls_ovl_path), "tls.ovl");
	/* the root certificates a TLS connection (Discord's) checks the server against: CACERT.PEM
	   beside ECHAT.PRG, and ROOTS.DAT, its decoded copy, made there the first time */
	inf_path(conn_cacert, sizeof(conn_cacert), "cacert.pem");
	inf_path(tls_roots_cache, sizeof(tls_roots_cache), "roots.dat");
	err[0] = 0;
	graf_mouse(BUSYBEE, 0);
	crypto_ok = tls_ovl_load(err, sizeof(err)) && echat_crypto_ready();
	graf_mouse(ARROW, 0);
	if (!crypto_ok) {
		set_status("Offline");
		flush_dirty();
		if (err[0] && !strstr(err, "missing"))
			alert(1, "[3][%s][ OK ]", err);
		else {
			NF_LINE("ECHAT alert TLS.OVL missing\n");
			alert(1, "[3][EChat needs TLS.OVL 1.28 or later|beside ECHAT.PRG: copy it from|EChat's release.][ OK ]");
		}
	}
	return crypto_ok;
}

/* ECHAT.KEY loaded or made, once: the networks' files and the user's
   api pair are encrypted with it (G 7.2) */
static void secret_ready(void)
{
	if (!secret_done) {
		char path[160];
		inf_path(path, sizeof(path), "echat.key");
		secret_init(path);
		strlcpy_(echat_dir, home_dir, sizeof(echat_dir));
		secret_done = 1;
	}
}

/* what a service needs the user to bring (DESIGN 4.6, decision 11): its
   net->key_file names where the host keeps it (the api_id and api_hash,
   typed into the service's Settings page, encrypted: echat_api_*) */
static short svc_keys_read[NSVC];	/* each service's file read once */

static const char *svc_keys_file(short i)
{
	return svc[i].net->key_file;
}

/* the kept pair into the host's settings, once; the rig hears only
   whether it is there */
static void svc_keys_load(short i)
{
	const char *f = svc_keys_file(i);
	if (!f || svc_keys_read[i])
		return;
	secret_ready();
	echat_api_load(i, f);
	svc_keys_read[i] = 1;
	NF_LINE("ECHAT api %s\n", echat_api_isset(i) ? "set" : "not set");
}

/* the screen's pens for a Gateway asked for pens (net.h's palette): the registers' colors, by register (common's
   scrpens.c, as the dither takes them), 0 past 8 planes. rgb has room for 256 */
static int ui_palette(unsigned char *rgb, int max)
{
	if (max < 1 << planes)
		return 0;
	return planes <= 8 ? scr_pens(vh, planes, (unsigned char (*)[3])rgb) : 0;
}

/* what a Gateway is told of this machine in HELLO (GATEWAY-PROTOCOL 3.3, 8.1): its class from the cookies (_MCH: ST,
   STE, TT, Falcon; a 68060 on a Falcon is a CT60), the pictures it wants (pens on a 68000, which cannot decode a JPEG
   in any useful time; the 68020 and up decode their own), the pens' count and the biggest picture the screen shows.
   Set before the INF's own keys, so a line in the INF ([SIGNAL] PICTURE=pens or jpeg) wins */
static void svc_pictures_set(short i)
{
	long mch = get_cookie(0x5F4D4348L) >> 16, cpu = get_cookie(0x5F435055L);	/* '_MCH', '_CPU' */
	char b[16];
	echat_set(i, "machine", mch == 0 ? "st" : mch == 1 ? "ste" : mch == 2 ? "tt" : mch == 3 ? (cpu >= 60 ? "ct60" : "falcon") : "other");
	if (cpu < 20 && planes <= 8) {
		echat_set(i, "picture", "pens");
		snprintf(b, sizeof(b), "%d", 1 << planes);
		echat_set(i, "colors", b);
	} else
		echat_set(i, "picture", "jpeg");
	snprintf(b, sizeof(b), "%dx%d", scr_w, scr_h);
	echat_set(i, "maxpic", b);
}

/* service i started: its settings to the host, its account made and
   connected; events follow */
static short nostack_told;	/* the "no network software" alert is shown once a session */

static void svc_start(short i)
{
	short k;
	char lg[64];
	if (svc[i].acct || !svc[i].on)
		return;
	snprintf(lg, sizeof(lg), "service %s: starting", svc[i].net->name);
	elog(lg);
	if (!tcp_ok()) {
		snprintf(lg, sizeof(lg), "service %s: no TCP/IP stack", svc[i].net->name);
		elog(lg);
		/* in plain words, once a session: the status line alone is easy
		   to miss, and a service that never starts looks like a fault */
		if (!nostack_told) {
			nostack_told = 1;
			NF_LINE("ECHAT alert no network software for %s\n", svc[i].net->name);
			alert(1, "[3][No network software (STinG|or MiNTnet) is running, so|%s can't connect.|Start it, then switch the|service on again.][ OK ]",
			      svc[i].net->title);
		}
		return;
	}
	if ((svc[i].net->caps & ECN_CAP_DIRECT) && !svc[i].gateway && !crypto_ready()) {
		snprintf(lg, sizeof(lg), "service %s: TLS.OVL not loaded", svc[i].net->name);
		elog(lg);
		return;
	}
	secret_ready();
	svc_keys_load(i);
	if (svc[i].net->caps & ECN_CAP_GATEWAY)
		svc_pictures_set(i);
	for (k = 0; k < svc[i].nset; k++) {
		char low[16];
		short j;
		for (j = 0; svc[i].key[k][j] && j < 15; j++)
			low[j] = svc[i].key[k][j] >= 'A' && svc[i].key[k][j] <= 'Z' ? svc[i].key[k][j] + 32 : svc[i].key[k][j];
		low[j] = 0;
		echat_set(i, low, svc[i].val[k]);
	}
	if (svc[i].net->caps & ECN_CAP_ACCOUNTS)
		echat_set(i, "account", svc[i].kind ? "user" : "bot");
	tls_ovl_dsp(0, svc[i].dsp);
	svc[i].online = svc[i].signed_in = 0;
	svc[i].acct = svc[i].net->create(&echat_hosts[i]);
	if (!svc[i].acct) {
		strcpy(svc[i].status, "Offline: no memory");
		last_svc = i;
		status_update();
		return;
	}
	svc[i].net->start(svc[i].acct);
	snprintf(lg, sizeof(lg), "service %s: started", svc[i].net->name);
	elog(lg);
}

/* service i stopped: its account let go, its chats out of the list */
static void svc_drop_chats(short i);

static void svc_stop(short i)
{
	if (svc[i].acct) {
		svc[i].net->stop(svc[i].acct);
		svc[i].net->destroy(svc[i].acct);
		svc[i].acct = 0;
	}
	svc[i].online = svc[i].signed_in = 0;
	icons_drop(i);
	svc_drop_chats(i);
}

/* the open chat closed: the pane empty, its header and reply line as with no chat */
static void chat_menu_update(void);
static void file_menu_update(void);
static void close_chat(void)
{
	cur_svc = -1;
	cur_id[0] = chat_title[0] = 0;
	reply_id[0] = 0;
	free_msgs();
	clear_text();
	dirty |= D_TITLE | D_INPUT;
}

/* service i's chats out of the list, its open chat closed */
static void svc_drop_chats(short i)
{
	short k, j;
	for (k = j = 0; k < nitems; k++)
		if (items[k].svc != i)
			items[j++] = items[k];
	nitems = j;
	svc_tree[i] = 0;
	sel_gi[i] = 0;
	last_chat[i][0] = 0;
	order_items();
	lcur = -1;
	list_top = 0;
	icons_view();
	if (cur_svc == i)
		close_chat();
	if (ask_svc == i)
		ask_pending = 0;
	if (last_svc == i)
		last_svc = -1;
	dirty |= D_LIST;
	status_update();
	title_count();
}

/* the services this build has, switched on as the INF has them (before
   it is read: the first on, the others off) */
static void svc_init(void)
{
	for (nsvc = 0; ecn_nets[nsvc] && nsvc < NSVC; nsvc++) {
		svc[nsvc].net = ecn_nets[nsvc];
		svc[nsvc].on = nsvc == 0;
		svc[nsvc].dsp = 1;
	}
}

/* the service shown is one that is on: the first, when it was not (the INF read, Settings) */
static void act_fix(void)
{
	short i;
	if (act_svc >= 0 && act_svc < nsvc && svc[act_svc].on)
		return;
	for (i = 0; i < nsvc; i++)
		if (svc[i].on) {
			act_svc = i;
			return;
		}
	act_svc = 0;
}

/* the services started, once, after the window's first draw */
static void net_begin(void)
{
	short i;
	net_started = 1;
	for (i = 0; i < nsvc; i++)
		svc_start(i);
	status_update();
}

/* ---- settings: ECHAT.INF next to the program (ClaudeST's INF code) ---- */


/* the AERA INF format (the guidelines, 6.1): "; notes", [SECTION] lines
 * and NAME=value, names in capitals but read in any case. A save starts
 * from the file's text as read (or last written): its notes and the lines
 * EChat doesn't know stay where they are, EChat's own lines get their
 * values, and a setting the file lacks is added, with its note, at the end
 * of its section. A save whose text comes out the same writes nothing (6.1:
 * the INF is written only when a setting changed), so no list of the
 * settings to compare can leave one out (6.5: what the user sets goes to
 * disk at once). Read and written with futil.c's pf_load and pf_save, the
 * text made again by its pf_inf_text (the family's INF writer). */
static char *inf_old;		/* the file's text (pf_load), or the defaults' */
static long inf_old_len;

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

/* one NAME=value line of [OPTIONS]: 1 if EChat knows the name */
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
	} else if (inf_key(l, "BELL", &v)) {
		opt_bell = inf_num(&v) != 0;
	} else if (inf_key(l, "NOTIFY_MUTED", &v)) {
		opt_muted = inf_num(&v) != 0;
	} else if (inf_key(l, "NOTIFY", &v)) {
		opt_notify = inf_num(&v) != 0;
	} else if (inf_key(l, "PICTURES", &v)) {
		opt_pictures = inf_num(&v) != 0;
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
	} else if (inf_key(l, "TZ", &v)) {
		strlcpy_(tz_name, v, sizeof(tz_name));
	} else if (inf_key(l, "PHOTO_DIR", &v)) {
		strlcpy_(send_dir, v, sizeof(send_dir));
	} else if (!kv_line(&keep, l))
		return 0;
	return 1;
}

/* a service's name as the INF writes it: in capitals */
static void svc_upper(short i, char *out, short n)
{
	const char *p = svc[i].net->name;
	short k;
	for (k = 0; p[k] && k < n - 1; k++)
		out[k] = p[k] >= 'a' && p[k] <= 'z' ? p[k] - 32 : p[k];
	out[k] = 0;
}

/* the sections EChat writes: 0 [OPTIONS] (and the lines before any
   section), 1 [SERVICES], 2 + i service i's ([TELEGRAM]; [NETWORK], 0.1's
   working copy, is the first service's); -1 another's */
#define INF_SECTS (2 + NSVC)
static short inf_sect_of(const char *l)
{
	char up[16], s[16];
	short n, i;
	if (*l != '[')
		return 0;
	for (n = 0, l++; *l && *l != ']' && n < (short)sizeof(s) - 1; l++)
		s[n++] = *l >= 'a' && *l <= 'z' ? *l - 32 : *l;
	s[n] = 0;
	if (!strcmp(s, "OPTIONS"))
		return 0;
	if (!strcmp(s, "SERVICES"))
		return 1;
	for (i = 0; i < nsvc; i++) {
		svc_upper(i, up, sizeof(up));
		if (!strcmp(s, up) || (i == 0 && !strcmp(s, "NETWORK")))
			return 2 + i;
	}
	return -1;
}

static const char *const inf_opts[] = {
	"FONT", "LOG", "BELL", "NOTIFY", "NOTIFY_MUTED", "PANES", "PHOTO_DIR", "WINDOW", "TZ", "NATFEATS", "PICTURES", "LAST_SERVICE", "LAST_CHANNEL"
};
#define INF_OPTS (short)(sizeof(inf_opts) / sizeof(inf_opts[0]))

/* setting k of section sect, its name in name: 0 when there are no more */
static short inf_name(short sect, short k, char *name)
{
	if (sect == 0) {
		if (k >= INF_OPTS)
			return 0;
		strcpy(name, inf_opts[k]);
	} else if (sect == 1) {
		if (k >= nsvc)
			return 0;
		svc_upper(k, name, 16);
	} else {
		if (k > ((svc[sect - 2].net->caps & ECN_CAP_ACCOUNTS) ? 1 : 0))
			return 0;
		strcpy(name, k ? "ACCOUNT" : svc_linked(sect - 2) ? "SERVER" : "DSP");
	}
	return 1;
}

/* setting k of section sect as it is now: its value in v, its note in
   note; 1 when a file without it gets it */
static short inf_value(short sect, short k, char *v, short vn, char *note, short nn)
{
	short add = 1;
	const char *s = 0;
	u16 n = 0;
	if (sect == 0 && k >= 11) {		/* the view kept (keepview.h), after PICTURES */
		char name[24];
		const char *kn;
		short r = kv_value(&keep, (short)(k - 11), name, v, vn, &kn);
		strlcpy_(note, kn, nn);
		return r > 0;
	}
	if (sect == 1) {
		snprintf(note, nn, "%s: 1 on, 0 off (Settings > Services)", svc[k].net->title);
		snprintf(v, vn, "%d", svc[k].on);
		return 1;
	}
	if (sect >= 2 && k == 1) {
		strlcpy_(note, "bot: a bot's account; user: your own account (Settings > its page)", nn);
		strlcpy_(v, svc[sect - 2].kind ? "user" : "bot", vn);
		return 1;
	}
	if (sect >= 2 && svc_linked(sect - 2)) {	/* the Gateway's address */
		strlcpy_(note, "the Gateway's address: host or host:port, 8880 when no port (Settings > its page)", nn);
		strlcpy_(v, svc_val(sect - 2, "SERVER"), vn);
		return v[0] != 0;
	}
	if (sect >= 2) {
		strlcpy_(note, "the DSP for the key exchange: 1 on, 0 off (Settings > its page)", nn);
		snprintf(v, vn, "%d", svc[sect - 2].dsp);
		return 1;
	}
	switch (k) {
	case 0:
		snprintf(v, vn, "%s,%u", font_id != 1 && font_name[0] ? font_name : "System font", font_pt);
		s = "text font: its name (System font, or a GDOS font's), size in points (system font: 0, 8 small, 16 large)";
		break;
	case 1: n = log_on; s = "write ECHAT.LOG as things happen: 1 on, 0 off (Options > Write a log)"; break;
	case 2: n = opt_bell; s = "ring a bell for a new message (Settings > Notices)"; break;
	case 3: n = opt_notify; s = "show a notification through BGEM.NG, where it runs (Settings > Notices)"; break;
	case 4: n = opt_muted; s = "notices for muted chats too (Settings > Notices)"; break;
	case 5: n = sb_user; s = "the chat list's width in pixels, 0 = EChat's choice (drag its edge)"; break;
	case 6:
		strlcpy_(v, send_dir, vn);
		s = "the folder File > Send photo... opens at (the last one sent from)";
		add = send_dir[0] != 0;
		break;
	case 7:
		snprintf(v, vn, "%u,%u,%u,%u", (u16)place_x, (u16)place_y, (u16)place_w, (u16)place_h);
		s = "the window's place and size: x,y,w,h (moved or sized, kept at the quit)";
		add = place_w != 0;
		break;
	case 8:
		strlcpy_(v, tz_name, vn);
		s = "the time zone, as Europe/London; empty = the system's TZ, else UTC";
		break;
	case 10: n = opt_pictures; s = "pictures for chats and servers (Settings > Pictures): 1 on, 0 off"; break;
	default:
		n = (u16)nf_on;
		s = "the emulator's console, for the test rigs (1 on)";
		add = nf_read;
		break;
	}
	if ((k >= 1 && k <= 5) || k == 9 || k == 10)
		snprintf(v, vn, "%u", n);	/* a number */
	strlcpy_(note, s, nn);
	return add;
}

/* [NETWORK] */
static short inf_is_network(const char *l)
{
	const char *w = "NETWORK";
	for (l++; *w; ) {
		char c = *l++;
		if (c >= 'a' && c <= 'z')
			c -= 32;
		if (c != *w++)
			return 0;
	}
	return *l == ']';
}

/* the INF made again by common's pf_inf_text (futil.c): EChat's sections
   and settings, as these calls give them */
static short inf_f_section(void *u, const char *l, char *name, short size)
{
	short s = inf_sect_of(l);
	(void)u;
	if (s == 2 && inf_is_network(l))
		svc_upper(0, name, size);	/* [NETWORK]: the first service's, by its name now */
	return s;
}

static void inf_f_heading(void *u, short s, char *name, short size)
{
	(void)u;
	if (s >= 2)
		svc_upper(s - 2, name, size);
	else
		strlcpy_(name, s ? "SERVICES" : "OPTIONS", size);
}

static short inf_f_name(void *u, short s, short k, char *name, short size)
{
	(void)u;
	(void)size;		/* (16 at most) */
	return inf_name(s, k, name);
}

static short inf_f_value(void *u, short s, short k, char *v, short vn, char *note, short nn)
{
	(void)u;
	return inf_value(s, k, v, vn, note, nn);
}

/* a service's API_ID and API_HASH are never written back: kept
   encrypted, from Settings (DESIGN 4.6) */
static short inf_f_drop(void *u, short s, const char *l)
{
	const char *v;
	(void)u;
	return s >= 2 && (inf_key(l, "API_ID", &v) || inf_key(l, "API_HASH", &v));
}

/* the INF's whole text for the settings as they are now, made from old
   (0: no file yet); 0 when there is no memory */
static char *config_text(const char *old, long len, long *outlen)
{
	PF_INF f;
	f.u = 0;
	f.nsect = 2 + nsvc;
	f.head = "; EChat settings, written by ECHAT.PRG. Lines starting with ; are notes.\r\n"
		 "; Most of these are set in Options > Settings; see the guide.\r\n"
		 "; 1 means on, 0 means off.\r\n\r\n";
	f.section = inf_f_section;
	f.heading = inf_f_heading;
	f.name = inf_f_name;
	f.value = inf_f_value;
	f.drop = inf_f_drop;
	return pf_inf_text(&f, old, len, outlen);
}

/* a line as read: the section it opens, or a setting of the section */
static short inf_sect = 0;
static void inf_line(const char *l)
{
	const char *v;
	short n, i;
	if (*l == ';')
		return;
	if (*l == '[') {
		inf_sect = inf_sect_of(l);
		return;
	}
	if (inf_sect == 1) {			/* NAME=1: switched on */
		char up[16];
		for (i = 0; i < nsvc; i++) {
			svc_upper(i, up, sizeof(up));
			if (inf_key(l, up, &v)) {
				svc[i].on = inf_num(&v) != 0;
				return;
			}
		}
	} else if (inf_sect >= 2 && strchr(l, '=')) {	/* a service's own setting */
		i = inf_sect - 2;
		if (inf_key(l, "DSP", &v)) {
			svc[i].dsp = inf_num(&v) != 0;
			return;
		}
		if (inf_key(l, "ACCOUNT", &v) && (svc[i].net->caps & ECN_CAP_ACCOUNTS)) {
			svc[i].kind = (*v == 'u' || *v == 'U');		/* "user": the person's own; anything else, a bot */
			return;
		}
		if (inf_key(l, "API_ID", &v) || inf_key(l, "API_HASH", &v))
			return;		/* never from the INF: Settings', kept encrypted (DESIGN 4.6) */
		if (svc[i].nset < SVC_SETS) {
			const char *eq = strchr(l, '=');
			short k = svc[i].nset++;
			for (n = 0; l + n < eq && l[n] != ' ' && l[n] != '\t' && n < 15; n++)
				svc[i].key[k][n] = l[n] >= 'a' && l[n] <= 'z' ? l[n] - 32 : l[n];
			svc[i].key[k][n] = 0;
			for (eq++; *eq == ' ' || *eq == '\t'; eq++)
				;
			strlcpy_(svc[i].val[k], eq, sizeof(svc[i].val[k]));
		}
	} else if (inf_sect == 0)
		inf_setting(l);
}

/* ECHAT.INF read, and its text kept for the saves; without one, the text
   the settings as they are would have, so a save of the same writes
   nothing */
static void load_config(void)
{
	char path[160], line[256];
	const char *p, *end;
	inf_path(path, sizeof(path), "echat.inf");
	inf_old = pf_load(path, &inf_old_len);	/* (an echat.in$ a reset left, too) */
	for (p = inf_old, end = p + inf_old_len; p && p < end; ) {
		const char *e = p;
		short n;
		while (e < end && *e != '\r' && *e != '\n')
			e++;
		while (p < e && (*p == ' ' || *p == '\t'))
			p++;
		n = e - p < (long)sizeof(line) ? e - p : (short)sizeof(line) - 1;
		memcpy(line, p, n);
		line[n] = 0;
		if (n)
			inf_line(line);
		p = e + 1;
	}
	if (!inf_old)
		inf_old = config_text(0, 0, &inf_old_len);
}

static void save_config(void)
{
	char path[160], *t;
	long n;
	t = config_text(inf_old, inf_old_len, &n);
	if (!t || (n == inf_old_len && inf_old && !memcmp(t, inf_old, n))) {
		free(t);
		return;		/* nothing changed: no open, no write */
	}
	inf_path(path, sizeof(path), "echat.inf");
	if (pf_save(path, t, n) == 0) {
		free(inf_old);
		inf_old_len = n;
		inf_old = t;
	} else
		free(t);
}

/* ------------------------------------------------------------------ */
/* user actions                                                        */
/* ------------------------------------------------------------------ */

static void set_window_name(void)
{
	wind_set_str(win, WF_NAME, title_now);
}

/* replying to message m of the open chat (5.1): "Reply to <name>" over
   the reply line; -1 drops it */
static void set_reply(short m)
{
	short had = reply_id[0] != 0;
	if (m >= 0) {
		strlcpy_(reply_id, msgs[m].id, sizeof(reply_id));
		strlcpy_(reply_name, msg_from(&msgs[m]), sizeof(reply_name));
	} else
		reply_id[0] = 0;
	if (had != (reply_id[0] != 0))
		on_resize();		/* the reply line grows or shrinks */
	dirty |= D_INPUT;
}

/* Return in the reply line: the text to the open chat (a reply, where one
   is chosen). It shows when the service confirms it (ECN_EV_MESSAGE); the
   text stays in the field when it couldn't go */
static void submit(void)
{
	char *u;
	long n;
	int r;
	input[inlen] = 0;
	if (!inlen)
		return;
	if (!cur_id[0] || cur_svc < 0) {
		say_notice("Pick a chat first");
		return;
	}
	if (cur_readonly) {
		say_notice("Only its admins post");
		return;
	}
	u = atari_to_utf8(input, inlen, &n);
	r = svc[cur_svc].acct && u ? svc[cur_svc].net->send_text(svc[cur_svc].acct, cur_id, reply_id, u) : ECN_E_STATE;
	free(u);
	if (r != ECN_OK) {
		say_notice(r == ECN_E_NOTYET ? "Sending comes later" : "Not sent");
		return;
	}
	NF_LINE("ECHAT sent\n");
	inlen = in_cur = in_start = 0;
	input[0] = 0;
	set_reply(-1);
	dirty |= D_INPUT;
}

/* ---- the services in one window (DESIGN 15, layout A) ---- */

/* the list's rows another set (another service, guild or folding): put in order, drawn whole */
static void view_changed(void)
{
	order_items();
	lcur = -1;
	if (list_top > nvis - list_rows)
		list_top = nvis - list_rows;
	if (list_top < 0)
		list_top = 0;
	rs_count = -1;
	list_due = rs_bar = 0;
	say_view();
	pic_view();
	dirty |= D_SIDEBAR | D_LIST | D_RAIL | D_TITLE;
	resort_due = 0;
	svc_menu_tick();
	title_count();
}

/* service sv shown: its list (as it was left), the chat it had open (the pane belongs to the
   service: DESIGN 15), else an empty pane */
static void open_item(short i);
static void svc_activate(short sv, short reopen)
{
	short k;
	if (sv < 0 || sv >= nsvc || !svc[sv].on || sv == act_svc)
		return;
	view_top[act_svc] = list_top;
	act_svc = sv;
	list_top = view_top[sv];
	keep_note_svc();
	NF_LINE("ECHAT service %s\n", svc[sv].net->name);
	view_changed();
	if (!reopen)
		return;
	k = last_chat[sv][0] ? find_item(sv, last_chat[sv]) : -1;
	if (k >= 0 && k < nvis)
		open_item(k);
	else if (cur_svc != sv && cur_id[0]) {
		static const char hint[] = "Pick a chat on the left.";
		close_chat();
		begin_message('X', 0);
		append(hint, sizeof(hint) - 1);
		chat_menu_update();
		file_menu_update();
	}
	dirty |= D_INPUT;
}

/* the n-th service that is on (Alt+1, Alt+2), the next one (Alt+Tab) */
static void svc_nth(short n)
{
	short i;
	for (i = 0; i < nsvc; i++)
		if (svc[i].on && n-- == 0) {
			svc_activate(i, 1);
			return;
		}
}

static void svc_next(void)
{
	short i, k = act_svc;
	for (i = 1; i <= nsvc; i++)
		if (svc[(k + i) % nsvc].on) {
			svc_activate((short)((k + i) % nsvc), 1);
			return;
		}
}

/* a row not in the list now (another service's, another guild's, in a folded group) made shown, as
   a link or the find dialog opening it needs: its service, guild and group; the row's new place */
static short item_reveal(short i)
{
	short sv = items[i].svc, gi = items[i].gi, ci = items[i].ci;
	char id[ECN_ID];
	strlcpy_(id, items[i].id, sizeof(id));
	if (sv != act_svc && svc[sv].on) {
		view_top[act_svc] = list_top;
		act_svc = sv;
		list_top = view_top[sv];
		keep_note_svc();
	}
	if (svc_tree[sv]) {
		if (gi) {
			sel_gi[sv] = gi;
			gdt[gi - 1].used = ++gd_clock;
			if (ci)
				cat[ci - 1].folded = 0;
			else
				gfold[gi - 1] = 0;
		} else
			dm_fold[sv] = 0;
	}
	view_changed();
	return find_item(sv, id);
}

/* a heading's group folded or opened (mode 1, 0, -1: the other way) */
static void fold_group(short sv, short gi, short ci, short mode)
{
	char *f;
	short v;
	if (!svc_tree[sv])
		return;
	f = !gi ? &dm_fold[sv] : ci ? &cat[ci - 1].folded : &gfold[gi - 1];
	v = mode < 0 ? !*f : mode;
	if (*f == v)
		return;
	*f = (char)v;
	NF_LINE("ECHAT fold %s %s\n", !gi ? "direct" : ci ? cat[ci - 1].name : "channels", v ? "folded" : "open");
	view_changed();
}

/* a guild chosen in the server picker: its channels in the list (the picker lists the latest first) */
static void guild_pick(short gi)
{
	if (gi <= 0 || gi > ngd || gi == sel_gi[act_svc])
		return;
	sel_gi[act_svc] = gi;
	keep_user();
	gdt[gi - 1].used = ++gd_clock;
	list_top = 0;
	NF_LINE("ECHAT guild %s\n", gdt[gi - 1].name);
	view_changed();
}

/* the list's heading clicked: a service with servers lists them (the latest used first), another
   service the services (DESIGN 15: "the arrow lists accounts and services, the same choice as the
   rail") */
static short menu_popup(short x, short y, short alt_y, const char *const *lab, short n);
static void head_click(void)
{
	static char tx_[MAXGD > ECHAT_SLOTS ? MAXGD : ECHAT_SLOTS][ECN_NAME + 2];
	static const char *lab[MAXGD > ECHAT_SLOTS ? MAXGD : ECHAT_SLOTS];
	short pick[MAXGD > ECHAT_SLOTS ? MAXGD : ECHAT_SLOTS], n = 0, i, j, r;
	if (act_svc < 0 || act_svc >= nsvc)
		return;
	if (svc_tree[act_svc]) {
		for (i = 0; i < ngd; i++)
			if (gdt[i].svc == act_svc)
				pick[n++] = (short)(i + 1);
		if (n < 1)
			return;
		for (i = 1; i < n; i++) {		/* the latest used first, else as they came */
			short t = pick[i];
			for (j = i; j > 0 && gdt[t - 1].used > gdt[pick[j - 1] - 1].used; j--)
				pick[j] = pick[j - 1];
			pick[j] = t;
		}
		for (i = 0; i < n; i++) {
			snprintf(tx_[i], sizeof(tx_[i]), "%s%s", pick[i] == sel_gi[act_svc] ? "\x08" : "", gdt[pick[i] - 1].name);
			lab[i] = tx_[i];
		}
	} else if (n_on() >= 2) {
		for (i = 0; i < nsvc; i++)
			if (svc[i].on) {
				snprintf(tx_[n], sizeof(tx_[n]), "%s%s", i == act_svc ? "\x08" : "", svc[i].net->title);
				lab[n] = tx_[n];
				pick[n++] = i;
			}
	} else
		return;
	NF_LINE("ECHAT picker %d\n", n);
	flush_dirty();
	r = menu_popup(lstx + 2, wy + title_h, wy, lab, n);
	if (r < 0 || r >= n)
		return;
	if (svc_tree[act_svc])
		guild_pick(pick[r]);
	else
		svc_activate(pick[r], 1);
}

/* the rail's square at (mx, my): its service, or -1 */
static short rail_hit(short mx, short my)
{
	short i, k = 0;
	if (!rail_w || mx < wx || mx >= wx + RAIL_W)
		return -1;
	for (i = 0; i < nsvc; i++) {
		if (!svc[i].on)
			continue;
		if (my >= rail_y(k) && my < rail_y(k) + 34 && mx >= wx + (RAIL_W - 34) / 2 && mx < wx + (RAIL_W + 34) / 2)
			return i;
		k++;
	}
	return -1;
}

/* a chat chosen in the list: its messages asked for (open), the pane
   emptied until they come; marked read once they are in (net_turn) */
static void open_item_msg(short i, const char *msg);

static void open_item(short i)
{
	open_item_msg(i, "");
}

/* chat i opened; msg: a message to show (a link to it: the page ends at it, the newer ones come
   as the user scrolls down), "" the newest */
static void open_item_msg(short i, const char *msg)
{
	ITEM *it;
	short sv;
	int r;
	char before[ECN_ID];
	if (items[i].heading)
		return;
	if (i >= nvis) {		/* a chat the list doesn't show now: made shown first */
		i = item_reveal(i);
		if (i < 0)
			return;
	}
	it = &items[i];
	sv = it->svc;
	strlcpy_(last_chat[sv], it->id, sizeof(last_chat[sv]));
	keep_note_chan(sv, it->id);
	if (reply_id[0])
		set_reply(-1);
	free_msgs();
	older_asked[0] = 0;
	strlcpy_(cur_id, it->id, sizeof(cur_id));
	cur_svc = sv;
	cur_group = it->group;
	cur_channel = it->channel;
	cur_readonly = it->readonly;
	chat_start = newer_cut = newer_wait = newer_missed = 0;
	ad.on = ad.drawn = ad.viewed = 0;
	newer_asked[0] = 0;
	jump_id[0] = before[0] = 0;
	if (msg[0] && atol(msg) > 0) {
		snprintf(before, sizeof(before), "%ld", atol(msg) + 1);	/* the page ends at it */
		strlcpy_(jump_id, msg, sizeof(jump_id));
		newer_cut = 1;
	}
	strlcpy_(chat_title, it->label, sizeof(chat_title));
	clear_text();
	NF_LINE("ECHAT open %s %s%s%s\n", svc[sv].net->name, cur_id, cur_channel ? " channel" : "",
		cur_readonly ? " readonly" : "");
	r = svc[sv].acct ? svc[sv].net->open(svc[sv].acct, it->id, before, 40) : ECN_E_STATE;
	begin_message('X', 0);
	if (r == ECN_OK)
		append("Loading...", 10);
	else {
		static const char later[] = "The messages can't be asked for now.";
		append(later, sizeof(later) - 1);
	}
	loading_shown = 1;	/* gone when messages come */
	dirty |= D_LIST | D_TITLE | D_INPUT;
	chat_menu_update();
	file_menu_update();
	NF_LINE("ECHAT send photos %s\n", can_send_photo() ? "on" : "off");
}

static void update_slider(void);

/* scrolled up to the open chat's start: its older messages asked for
   (DESIGN 3.3: open before the oldest), once for each oldest (older_asked) */

static void older_msgs(void)
{
	if (!cur_id[0] || cur_svc < 0 || !svc[cur_svc].acct || !nmsg || chat_start || !strcmp(older_asked, msgs[0].id))
		return;
	strcpy(older_asked, msgs[0].id);
	if (svc[cur_svc].net->open(svc[cur_svc].acct, cur_id, msgs[0].id, 40) == ECN_OK)
		NF_LINE("ECHAT older %s %s\n", cur_id, msgs[0].id);
}

/* where a link leads, which EChat can't open (no browser): in an alert, the link in lines of 30
   (an alert's, the alert's own marks left out), with Copy link (the family's clipboard) */
static void show_link(const char *title, const char *url)
{
	char t[ECN_NAME + 200], u[200];
	short i, k = 0, b;
	for (i = 0; url[i] && k < (short)sizeof(u) - 2; i++) {
		if (i && i % 30 == 0)
			u[k++] = '|';
		u[k++] = strchr("|[]", url[i]) ? ' ' : url[i];
	}
	u[k] = 0;
	snprintf(t, sizeof(t), "%s", title[0] ? title : "Link");
	for (i = 0; t[i]; i++)
		if (strchr("|[]", t[i]))
			t[i] = ' ';
	flush_dirty();
	b = alert(2, "[1][%.30s|EChat can't open links. It goes to:|%s][Copy link| OK ]", t, u[0] ? u : "-");
	NF_LINE("ECHAT ad alert %d\n", b);
	if (b == 1)
		say_notice(clip_put(url, strlen(url)) ? "Copied to the clipboard." : "Not copied");
	dirty |= D_ALL;
}

/* a click on the sponsored message: told to the service (terms 3.3),
   then where it leads */
static void ad_click(void)
{
	if (!ad.on || cur_svc < 0 || !svc[cur_svc].acct)
		return;
	if (svc[cur_svc].net->ad && svc[cur_svc].net->ad(svc[cur_svc].acct, cur_id, ad.id, ECN_AD_CLICK) == ECN_OK)
		NF_LINE("ECHAT ad clicked %s\n", ad.id);
	show_link(ad.title[0] ? ad.title : "Sponsored", ad.url);
}

/* a link clicked in a message (DESIGN 5.1): the open chat's service follows a link to a chat (a t.me
   name, an invite, @name): ECN_EV_LINK comes back; any other goes to show_link's alert */
static void link_follow(const char *url)
{
	const ECN_NET *net = cur_svc >= 0 ? svc[cur_svc].net : 0;
	int r = ECN_E_NOTSUP;
	if (net && svc[cur_svc].acct && net->resolve)
		r = net->resolve(svc[cur_svc].acct, url);
	NF_LINE("ECHAT link followed %d\n", r == ECN_OK);
	if (r == ECN_E_NOTSUP)
		show_link("Link", url);
	else if (r != ECN_OK)
		say_notice("Not now");
}

/* scrolled down to the end of what is kept, its newest end gone: the
   messages after it asked for again, once for each newest */
static void newer_msgs(void)
{
	if (!newer_cut || newer_wait || !cur_id[0] || cur_svc < 0 || !svc[cur_svc].acct || !svc[cur_svc].net->open_newer ||
	    !nmsg || !strcmp(newer_asked, msgs[nmsg - 1].id))
		return;
	strcpy(newer_asked, msgs[nmsg - 1].id);
	if (svc[cur_svc].net->open_newer(svc[cur_svc].acct, cur_id, newer_asked, 40) == ECN_OK) {
		newer_wait = 1;
		NF_LINE("ECHAT newer %s %s\n", cur_id, newer_asked);
	}
}

static void scroll_text(short delta)
{
	short old = top_line, d;
	if (delta < 0 && top_line + delta <= 0)
		older_msgs();
	top_line += delta;
	clamp_top();
	if (delta > 0 && at_bottom())
		newer_msgs();
	d = top_line - old;
	if (!d)
		return;
	/* what stays on the screen moves; only the rows that come in are
	   drawn (the clip leaves the others alone) */
	if (!pending_scroll && !(dirty & D_TEXT) && blit_scroll(d)) {
		text_dirty_row = 0;
		if (blit_y1 > blit_y0)
			redraw(D_TEXT, px, blit_y0, pw, blit_y1 - blit_y0);
		if (ty + th > blit_y2)
			redraw(D_TEXT, px, blit_y2, pw, ty + th - blit_y2);
		text_dirty_row = 0x7fff;
		slider_due = 1;
		return;
	}
	text_dirty_row = 0;
	dirty |= D_TEXT;
}

static void list_scrolled(short old);

/* scrolled to the list's end: the services' next chats asked for (DESIGN
   3.3: pages of 50), from each until it has no more (list_end); a page on
   its way is waited for (more_due: asked again at each turn while the
   list's end is in view) */
static void more_chats(void)
{
	short i;
	more_due = 0;
	if (!nvis || nitems - nheads >= MAXITEMS)
		return;
	for (i = 0; i < nsvc; i++) {
		int r;
		if (!svc[i].acct || !svc[i].signed_in || list_end[i])
			continue;
		r = svc[i].net->list(svc[i].acct, svc_rows(i), 50);
		if (r == ECN_OK)
			NF_LINE("ECHAT list more %s %d\n", svc[i].net->name, svc_rows(i));
		else if (r == ECN_E_END) {
			list_end[i] = 1;
			NF_LINE("ECHAT list end %s %d\n", svc[i].net->name, svc_rows(i));
		} else if (r == ECN_E_NOTYET)
			more_due = 1;
	}
}

static void scroll_list(short delta)
{
	short old = list_top;
	list_top += delta;
	if (list_top > nvis - list_rows)
		list_top = nvis - list_rows;
	if (list_top < 0)
		list_top = 0;
	if (list_top + list_rows >= nvis)
		more_chats();
	list_scrolled(old);
}

static void about(void);
static void keys_dialog(void);

/* ------------------------------------------------------------------ */
/* popup menus                                                         */
/* ------------------------------------------------------------------ */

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

/* Help > Keys..., and the Help key's button when no help viewer runs:
 * EChat's keys in the family's Keys box, EMail's dlg_keys_box: common's
 * builder and dlg_do, the title band, OK at W - 12 (CONTROLS 5.11), in a
 * window where the AES runs several programs (3.5). Return, Esc, Undo or OK
 * close it. ("\x01" is Shift's arrow, written apart from a letter that
 * would read as a hex digit) */
static void keys_dialog(void)
{
	static const char *const lines[] = {
		"Return send            \x01" "Return  new line",
		"Tab    the chat list   Insert  the chat's menu",
		"^T  send a photo       ^S  save the photo",
		"\x01" "^S hide the chat list ^R  reply",
		"^M  mark as read       F10 Hebrew keyboard",
		"Up Down  scroll        \x01" "Up \x01" "Down  a page",
		"Clr/Home the top       \x01" "Clr/Home  the end",
		"Esc stop               \x01" "Del empty the line",
		"^C  copy   ^X  cut     ^V  paste",
		"^,  settings           Help the guide",
		"^U  close the window   ^W  next window",
		"^Q  quit               Undo stop",
		"Alt+1 Alt+2  a service  Alt+Tab  the next"	/* (with two services on) */
	};
	short i, n = (short)(sizeof(lines) / sizeof(lines[0]) - (n_on() >= 2 ? 0 : 1)), ok, x, y, w, h;
	DLGB b;
	if (!db_alloc(&b, n + 4, 1, 0, 0, 0))
		return;
	db_begin(&b, 52, n + 6);
	signin_band(&b, 52, "Keys");
	for (i = 0; i < n; i++)
		db_text(&b, 3, 3 + i, lines[i]);
	ok = db_button(&b, 40, n + 4, 10, "OK", EXIT | DEFAULT);
	db_end(&b);
	dlg_name("Keys");
	dlg_band(b.band);
	flush_dirty();
	dlg_open(b.tree, &x, &y, &w, &h);
	objc_offset(b.tree, 0, &x, &y);
	objc_offset(b.tree, ok, &w, &h);
	/* the rigs: OK's right edge from the box's, in cells (2: at W - 12) */
	NF_LINE("ECHAT keys box ok right %d\n", (x + b.tree[0].ob_width - w - b.tree[ok].ob_width) / cw);
	dlg_do(b.tree, 0, ok);
	dlg_close();
	db_free(&b);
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
	if (cur_font_id == 1 && cw == sys_cw && ch == sys_ch)
		return;		/* the system font at the AES's size already (statbar.c's every step) */
	use_sys();
}

void ec_ui_font_sys_pop(void)
{
	if (!sys_depth || --sys_depth)
		return;
	if (cur_font_id == sys_saved_id && cur_font_pt == sys_saved_pt && cw == sys_saved_cw && ch == sys_saved_ch)
		return;		/* (push changed nothing) */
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
 * EChat is connected, what it holds, then the memory; the fine print is
 * each service's own line (net->about: what its terms ask to be shown,
 * Telegram's 2.2), the services switched on */
static void about(void)
{
	static char conn[64], chats[32], mem[64];
	short i, k = 0, on = 0;
	ABOUT a = { "EChat", APP_VERSION, "Chats on your Atari", { conn, chats, mem }, { 0, 0, 0 },
		    icon_bits, icon16_px, icon16_rgb, icon256_px, icon256_rgb };
	for (i = 0; i < nsvc; i++) {
		on += svc[i].acct != 0;
		if (svc[i].on && k < 3 && svc[i].net->about)
			a.fine[k++] = svc[i].net->about;
	}
	/* line 1 as every app says it (1.3, aboutline.c; EMail's about.c):
	   the stack ("No network" only without one), how, and "online" with a
	   connection open, else "ready". With no service started the stack
	   isn't looked for yet: it is now (net_init only asks; tcp_ok's
	   status line is the services') */
	if (!on)
		net_init();
	about_net_line(conn, sizeof(conn), net_stack(), ABOUT_DIRECT, online ? ABOUT_ONLINE : ABOUT_READY);
	if (nitems - nheads) {
		*put_num(chats, (u16)nitems - nheads) = 0;
		strcat(chats, nitems - nheads == 1 ? " chat" : " chats");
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
	if (i >= list_top && i < list_top + list_rows && i < nvis)
		redraw(D_SIDEBAR, lstx, item_row_y(i) - 2, lbar.r.x - lstx, lrow_h + 1);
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
	pxy[0] = pxy[4] = lstx;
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
	pic_view();
	lbar.top = list_top;
	if (rs_bar || list_due) {
		rs_bar = list_due = 0;	/* (the slider or the rows not yet drawn as they are: the whole list) */
		dirty |= D_LIST;
	}
	if ((dirty & (D_LIST | D_SIDEBAR)) || !list_blit(n)) {
		dirty |= D_LIST;
		return;
	}
	/* the keyboard cursor's frame ends on the line below its row's: the
	   rows that come in with that line, and the line at the other end of
	   what moved, whose frame went or came; then the bar's slider. All
	   three in one redraw (one turn of the AES's, the pointer and the
	   window's rectangles once) */
	{
		short a[3][4];
		a[0][0] = a[1][0] = lstx;
		a[0][2] = a[1][2] = lbar.r.x - lstx;
		a[0][3] = k * lrow_h + 1;
		a[1][3] = 1;
		if (n > 0) {
			a[0][1] = y0 + (list_rows - k) * lrow_h;
			a[1][1] = y0;
		} else {
			a[0][1] = y0;
			a[1][1] = y0 + list_rows * lrow_h;
		}
		m = pb_moved(&lbar, old);
		a[2][0] = m.x;
		a[2][1] = m.y;
		a[2][2] = m.w;
		a[2][3] = m.h;
		redraw_areas(D_LIST, a, 3);
	}
}

static short current_item(void)
{
	short i;
	for (i = 0; i < nvis; i++)
		if (cur_id[0] && items[i].svc == cur_svc && !strcmp(items[i].id, cur_id))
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
		if (j < list_top || j >= list_top + list_rows || j >= nvis || (k == 1 && j == old))
			continue;
		a[n][0] = lstx;
		a[n][1] = item_row_y(j) - 2;
		a[n][2] = lbar.r.x - lstx;
		a[n][3] = lrow_h + 1;
		n++;
	}
	if (n)
		redraw_areas(D_SIDEBAR, a, n);
}

/* chat i marked read (5.2): the service told (mark_read, up to the open
   chat's newest message, else everything), its count gone */
static void mark_read_item(short i)
{
	ITEM *it = &items[i];
	const char *upto = "";
	if (svc[it->svc].acct == 0)
		return;
	if (it->svc == cur_svc && !strcmp(it->id, cur_id) && nmsg) {
		upto = msgs[nmsg - 1].id;
		strcpy(marked, upto);
	}
	if (svc[it->svc].net->mark_read(svc[it->svc].acct, it->id, upto) == ECN_OK) {
		NF_LINE("ECHAT read %s %s\n", it->id, upto[0] ? upto : "all");
		it->noticed = 0;
		if (it->unread) {
			it->unread = 0;
			redraw_item_row(i);
			title_count();
		}
	} else
		say_notice("Not marked as read");
}

/* a chat muted or pinned, or not (DESIGN 5.2), through its service's
   set_chat; the row comes back changed (ECN_EV_CHAT) */
static void chat_set(short i, short what)
{
	ITEM *it = &items[i];
	short on = what == ECN_SET_MUTE ? !it->muted : !it->pinned;
	const ECN_NET *net = svc[it->svc].net;
	if (!svc[it->svc].acct || !net->set_chat)
		return;
	if (net->set_chat(svc[it->svc].acct, it->id, what, on) == ECN_OK)
		NF_LINE("ECHAT set %s %s %s\n", it->id, what == ECN_SET_MUTE ? "mute" : "pin", on ? "on" : "off");
	else
		say_notice(what == ECN_SET_MUTE ? "Not muted" : "Not pinned");
}

/* the right-click menu on a chat (DESIGN 5.2): Open, the double-click's
   action, first; Mark as read; Mute (Unmute) and Pin to top (Unpin),
   grayed while the service has no set_chat */
static void context_menu(short i, short x, short y)
{
	static const char *chat_menu[6];
	short r, y0, y1, can = svc[items[i].svc].acct && svc[items[i].svc].net->set_chat;
	short can_del = svc[items[i].svc].acct && svc[items[i].svc].net->delete_chat;
	short can_lv = svc[items[i].svc].acct && svc[items[i].svc].net->leave && (items[i].group || items[i].channel);

	(void)y;
	if (items[i].heading)
		return;
	if (i < list_top)
		list_top = i;
	if (i >= list_top + list_rows)
		list_top = i - list_rows + 1;
	y0 = item_row_y(i);
	y1 = y0 + lrow_h;
	chat_menu[0] = "Open";
	chat_menu[1] = "Mark as read";
	/* Mute and Pin to top checked as the chat is, as the Chat menu has
	   them (D14); grayed while its service can't, the check mark kept
	   (popup.c's "~\x08": grayed and checked, as the menu bar shows it) */
	chat_menu[2] = items[i].muted ? (can ? "\x08" "Mute" : "~\x08" "Mute") : can ? "Mute" : "~Mute";
	chat_menu[3] = items[i].pinned ? (can ? "\x08" "Pin to top" : "~\x08" "Pin to top") :
		       can ? "Pin to top" : "~Pin to top";
	/* Delete chat..., and Leave... where it is a group or a channel (DESIGN 5.2): grayed while
	   the service can't; a supergroup or channel is left to be deleted */
	chat_menu[4] = !can_del ? "~Delete chat..." : items[i].channel || items[i].sup ? "Leave and delete..." : "Delete chat...";
	chat_menu[5] = !can_lv ? "~Leave..." : items[i].channel ? "Leave channel..." : "Leave group...";
	NF_LINE("ECHAT chat menu %s %s\n", items[i].id, can ? "can mute" : "can't mute");
	list_hold++;			/* its rows stay where they are */
	set_menu_target(i);		/* highlight the item before the menu opens */
	r = menu_popup(x, y1, y0, chat_menu, 6);
	set_menu_target(-1);
	list_hold--;
	if (r == 0)
		open_item(i);
	else if (r == 1)
		mark_read_item(i);
	else if (r == 2)
		chat_set(i, ECN_SET_MUTE);
	else if (r == 3)
		chat_set(i, ECN_SET_PIN);
	else if (r == 4)
		chat_delete(i);
	else if (r == 5)
		chat_leave(i);
}

/* the Chat menu's Mute and Pin to top: checked as the open chat is,
   grayed without one or while its service has no set_chat */
static void chat_menu_update(void)
{
	short i = cur_id[0] ? find_item(cur_svc, cur_id) : -1;
	short can = i >= 0 && svc[cur_svc].acct && svc[cur_svc].net->set_chat;
	short om = mbar_object(&mb, C_MUTE), op = mbar_object(&mb, C_PIN), od, ol;
	if (om >= 0) {
		menu_ienable(mb.tree, om, can);
		menu_icheck(mb.tree, om, i >= 0 && items[i].muted);
	}
	if (op >= 0) {
		menu_ienable(mb.tree, op, can);
		menu_icheck(mb.tree, op, i >= 0 && items[i].pinned);
	}
	od = mbar_object(&mb, C_DELETE);
	ol = mbar_object(&mb, C_LEAVE);
	if (od >= 0)
		menu_ienable(mb.tree, od, i >= 0 && svc[cur_svc].acct && svc[cur_svc].net->delete_chat);
	if (ol >= 0)
		menu_ienable(mb.tree, ol, i >= 0 && svc[cur_svc].acct && svc[cur_svc].net->leave &&
			     (items[i].group || items[i].channel));
}

/* Chat > Mute, Chat > Pin to top: the open chat */
static void chat_set_open(short what)
{
	short i = cur_id[0] ? find_item(cur_svc, cur_id) : -1;
	if (i >= 0)
		chat_set(i, what);
}

/* a group or channel that isn't in the list (a link's, a search result): Join it or just look. 1: Join
   was asked of the service (its answer, a chat to open, comes as ECN_EV_LINK); else 0, and it is opened to
   look at */
static char joining[ECN_ID];
static short joined_invite;		/* an invite's Join asked: the chat that answers is ours, not to be asked about */		/* the chat Join was asked for: its answer opens it without asking again */

static short ask_join(short sv, const ECN_CHAT *c)
{
	char nm[ECN_NAME], t[ECN_NAME];
	short b, i;
	if (!(c->flags & (ECN_CHAT_GROUP | ECN_CHAT_CHANNEL)) || !svc[sv].acct || !svc[sv].net->join ||
	    !strcmp(joining, c->id))
		return 0;
	if (joined_invite) {
		joined_invite = 0;
		return 0;
	}
	to_atari(c->title, t, sizeof(t), 0);
	for (i = 0; t[i]; i++)
		if (strchr("|[]", t[i]))
			t[i] = ' ';
	snprintf(nm, sizeof(nm), "%s", t);
	NF_LINE("ECHAT ask join %s\n", c->id);
	flush_dirty();
	b = alert(1, "[2][%.30s|%s you are not in.|Join it, or just look?][Join|Look]", nm,
		  c->flags & ECN_CHAT_CHANNEL ? "A channel" : "A group");
	dirty |= D_ALL;
	if (b != 1 || svc[sv].net->join(svc[sv].acct, c->id) != ECN_OK)
		return 0;
	strlcpy_(joining, c->id, sizeof(joining));
	NF_LINE("ECHAT join %s\n", c->id);
	return 1;
}

/* ---- a link's answer (ECN_EV_LINK): a chat is opened (put in the list when it isn't there), an invite
   shown with its members and Join, a refusal said in an alert ---- */
static void link_event(short sv, const ECN_EVENT *ev)
{
	char t[sizeof(ev->text) + 8], title[ECN_NAME + 8], about[96];
	if (ev->code == ECN_LINK_CHAT) {
		short k = find_item(sv, ev->chat.id);
		if (k < 0 && ask_join(sv, &ev->chat))
			return;		/* joining: its answer opens it */
		if (k < 0) {
			take_chat(sv, &ev->chat);
			k = find_item(sv, ev->chat.id);
		}
		if (!strcmp(joining, ev->chat.id))
			joining[0] = 0;
		NF_LINE("ECHAT link chat %s %s\n", ev->chat.id, ev->msg.id[0] ? ev->msg.id : "-");
		if (k >= 0)
			open_item_msg(k, ev->msg.id);
		return;
	}
	to_atari(ev->text, t, sizeof(t), 0);
	if (ev->code == ECN_LINK_INVITE) {
		short b;
		to_atari(ev->chat.title, title, sizeof(title), 0);
		to_atari(ev->text, about, sizeof(about) - 1, 0);
		about[sizeof(about) - 1] = 0;
		about[60] = 0;
		for (b = 0; title[b]; b++)
			if (strchr("|[]", title[b]))
				title[b] = ' ';
		for (b = 0; about[b]; b++)
			if (strchr("|[]\n", about[b]))
				about[b] = ' ';
		NF_LINE("ECHAT link invite %s\n", ev->chat.title);
		flush_dirty();
		b = alert(1, "[2][%.30s|%s, %d members.|%s][Join|Cancel]", title,
			  ev->chat.flags & ECN_CHAT_CHANNEL ? "Channel" : "Group", ev->seconds, about);
		if (b == 1 && svc[sv].acct && svc[sv].net->join && svc[sv].net->join(svc[sv].acct, ev->hint) == ECN_OK) {
			joined_invite = 1;
			NF_LINE("ECHAT link join\n");
		}
		else if (b == 1)
			say_notice("Not joined");
		dirty |= D_ALL;
		return;
	}
	joined_invite = 0;
	joining[0] = 0;
	NF_LINE("ECHAT link none\n");
	flush_dirty();
	alert(1, "[1][%s][ OK ]", t[0] ? t : "That link leads nowhere.");
	dirty |= D_ALL;
}

/* ---- Find people and groups... (DESIGN 5.2): common's dialog machinery in ui/find.c; the own chats
   are filtered at once, the services' searches come after a pause and are added ---- */

/* q's letters in a name, upper or lower case, anywhere in it (a part of a word counts) */
static short name_has(const char *name, const char *q)
{
	short n = (short)strlen(q), i, k;
	for (i = 0; name[i]; i++) {
		for (k = 0; k < n && name[i + k]; k++) {
			char a = name[i + k], b = q[k];
			if (a >= 'A' && a <= 'Z')
				a = (char)(a + 32);
			if (b >= 'A' && b <= 'Z')
				b = (char)(b + 32);
			if (a != b)
				break;
		}
		if (k == n)
			return 1;
	}
	return 0;
}

static short find_local(const char *q, FIND_ROW *rows, short max)
{
	short i, n = 0;
	for (i = 0; i < nitems && n < max; i++) {
		ITEM *it = &items[i];
		FIND_ROW *f = &rows[n];
		if (it->heading || (q[0] && !name_has(it->label, q)))
			continue;
		memset(f, 0, sizeof(*f));
		strlcpy_(f->id, it->id, sizeof(f->id));
		strlcpy_(f->label, it->label, sizeof(f->label));
		f->svc = it->svc;
		f->kind = it->channel ? FIND_CHANNEL : it->group ? FIND_GROUP : FIND_PERSON;
		f->mine = 1;
		n++;
	}
	return n;
}

/* the services that search, asked for what is typed (UTF-8): 1 if one was */
static short find_ask(const char *q)
{
	short i, asked = 0;
	long n;
	char *u = atari_to_utf8(q, (long)strlen(q), &n);
	if (!u)
		return 0;
	for (i = 0; i < nsvc; i++)
		if (svc[i].acct && svc[i].net->search && svc[i].net->search(svc[i].acct, u) == ECN_OK)
			asked = 1;
	free(u);
	NF_LINE("ECHAT find asks %d\n", asked);
	return asked;
}

static void find_idle(void)
{
	net_turn();
}

/* a pick: the chat opened; one that isn't in the list is put in it first, as a link's is */
static void find_open_row(const FIND_ROW *f)
{
	short k = find_item(f->svc, f->id);
	if (k < 0) {
		ECN_CHAT c;
		memset(&c, 0, sizeof(c));
		strlcpy_(c.id, f->id, sizeof(c.id));
		strlcpy_(c.title, f->title8, sizeof(c.title));
		c.flags = f->flags;
		if (ask_join(f->svc, &c))
			return;
		take_chat(f->svc, &c);
		k = find_item(f->svc, f->id);
	}
	if (k >= 0)
		open_item(k);
}

static void find_dialog(void)
{
	static const FIND_HOOKS hooks = { find_local, find_ask, find_idle };
	static FIND_ROW pick;
	short got;
	flush_dirty();
	NF_LINE("ECHAT find opens\n");
	got = find_run(&hooks, &pick);
	dirty |= D_ALL;
	if (!got) {
		NF_LINE("ECHAT find canceled\n");
		return;
	}
	NF_LINE("ECHAT find pick %s %s\n", pick.id, pick.mine ? "mine" : "found");
	find_open_row(&pick);
}

/* ---- Delete chat and Leave (DESIGN 5.2): both ask first, and the service does the rest; its
   answer (ECN_EV_GONE) takes the row out ---- */

static char gone_word[24];		/* the notice when the row goes: what was asked */

/* a chat's name in the words of a dialog or an alert: the AES draws a dialog's text as it is, so
   a Hebrew name is put in display order there (an alert does it itself); its own marks left out */
static void ask_name(const char *label, char *out, short max, short visual)
{
	short n = (short)strlen(label), k;
	if (n > max)
		n = max;
	memcpy(out, label, (size_t)n);
	out[n] = 0;
	for (k = 0; k < n; k++)
		if (strchr("|[]", out[k]))
			out[k] = ' ';
	if (visual && n <= BIDI_MAX && bidi_has_rtl(out, n)) {
		static char vis[BIDI_MAX];
		bidi_visual(out, n, bidi_is_rtl(out, n), vis);
		memcpy(out, vis, (size_t)n);
	}
}

/* Delete chat for a one-to-one chat: the family's box (as Keys' is built), with the check box "Also
   delete for <name>"; Cancel is the default. 1: Delete, *both the check box */
static short delete_box(const char *label, short *both)
{
	DLGB b;
	short x, y, w, h, r, k, ok, cancel;
	char q[48], t[48], nm[24];
	ask_name(label, nm, 16, 1);
	snprintf(q, sizeof(q), "Delete the chat with %s?", nm);
	snprintf(t, sizeof(t), "Also delete for %s", nm);
	*both = 0;
	if (!db_alloc(&b, 16, 8, 2, 0, 0))
		return 0;
	db_begin(&b, 44, 11);
	signin_band(&b, 44, "Delete chat");
	db_text(&b, 3, 3, q);
	db_text(&b, 3, 4, "Its messages go from your account.");
	k = db_tick(&b, 3, 6, t, both);
	cancel = db_button(&b, 20, 9, 10, "Cancel", EXIT | DEFAULT);
	ok = db_button(&b, 32, 9, 10, "Delete", EXIT);
	db_end(&b);
	dlg_name("Delete chat");
	dlg_band(b.band);
	flush_dirty();
	dlg_open(b.tree, &x, &y, &w, &h);
	objc_offset(b.tree, b.tick[k].box, &x, &y);
	NF_LINE("ECHAT delete box tick %d %d\n", x + 2, y + 2);
	objc_offset(b.tree, ok, &x, &y);
	NF_LINE("ECHAT delete box ok %d %d\n", x + b.tree[ok].ob_width / 2, y + b.tree[ok].ob_height / 2);
	for (;;) {
		short j;
		r = (short)(dlg_do(b.tree, 0, cancel) & 0x7fff);
		if ((j = db_tick_hit(&b, r)) >= 0) {
			db_tick_flip(&b, j);
			continue;
		}
		break;
	}
	dlg_close();
	db_free(&b);
	return r == ok;
}

/* the chat's row i asked to be deleted: a one-to-one chat in the box, with its check box (for the
   other side too); a group in an alert (the account leaves it, and its messages go); a supergroup
   or channel left to be deleted */
static void chat_delete(short i)
{
	ITEM *it = &items[i];
	const ECN_NET *net = svc[it->svc].net;
	char nm[24];
	short both = 0, go;
	if (!svc[it->svc].acct || !net->delete_chat)
		return;
	ask_name(it->label, nm, 20, 0);
	if (!it->group && !it->channel) {
		NF_LINE("ECHAT ask delete %s box\n", it->id);
		go = delete_box(it->label, &both);
	} else if (it->channel || it->sup) {
		NF_LINE("ECHAT ask delete %s leave\n", it->id);
		go = alert(2, "[2][Leave %s and delete it?|Its messages go from your|account. You join it again|to read it.][Leave and delete|Cancel]", nm) == 1;
	} else {
		NF_LINE("ECHAT ask delete %s group\n", it->id);
		go = alert(2, "[2][Delete the chat %s?|You leave the group, and its|messages go from your account.][Delete|Cancel]", nm) == 1;
	}
	if (!go) {
		NF_LINE("ECHAT delete canceled\n");
		return;
	}
	if (net->delete_chat(svc[it->svc].acct, it->id, both) == ECN_OK) {
		strcpy(gone_word, "Chat deleted");
		NF_LINE("ECHAT delete %s %s\n", it->id, both ? "both" : "me");
	} else
		say_notice("Not deleted");
}

/* Leave...: a group or a channel, asked first */
static void chat_leave(short i)
{
	ITEM *it = &items[i];
	const ECN_NET *net = svc[it->svc].net;
	char nm[24];
	short go;
	if (!svc[it->svc].acct || !net->leave || !(it->group || it->channel))
		return;
	ask_name(it->label, nm, 20, 0);
	NF_LINE("ECHAT ask leave %s\n", it->id);
	if (it->channel)
		go = alert(2, "[2][Leave the channel %s?|You stop getting its posts.|You can join it again.][Leave|Cancel]", nm) == 1;
	else
		go = alert(2, "[2][Leave the group %s?|You stop getting its messages.|You can join it again|if it lets you.][Leave|Cancel]", nm) == 1;
	if (!go) {
		NF_LINE("ECHAT leave canceled\n");
		return;
	}
	if (net->leave(svc[it->svc].acct, it->id) == ECN_OK) {
		strcpy(gone_word, "Left the chat");
		NF_LINE("ECHAT leave %s\n", it->id);
	} else
		say_notice("Not left");
}

static void chat_delete_open(void)
{
	short i = cur_id[0] ? find_item(cur_svc, cur_id) : -1;
	if (i >= 0)
		chat_delete(i);
}

static void chat_leave_open(void)
{
	short i = cur_id[0] ? find_item(cur_svc, cur_id) : -1;
	if (i >= 0)
		chat_leave(i);
}

/* ECN_EV_GONE: the chat's row out of the list, the chat closed if it was the open one */
static void chat_gone(short sv, const char *id)
{
	short k = find_item(sv, id);
	if (k < 0)
		return;
	memmove(&items[k], &items[k + 1], (size_t)(nitems - k - 1) * sizeof(ITEM));
	nitems--;
	order_items();
	lcur = -1;
	if (list_top >= nvis)
		list_top = nvis > 0 ? nvis - 1 : 0;
	pic_view();
	if (sv == cur_svc && !strcmp(id, cur_id)) {
		close_chat();
		chat_menu_update();
		file_menu_update();
	}
	dirty |= D_LIST;
	title_count();
	NF_LINE("ECHAT gone %s\n", id);
	say_notice(gone_word[0] ? gone_word : "Chat gone");
	gone_word[0] = 0;
}

static short list_hit(short mx, short my)
{
	short r;
	if (mx < lstx || mx >= lbar.r.x || my < list_y || my >= status_y)
		return -1;
	r = (my - list_y) / lrow_h;
	if (r >= list_rows || list_top + r >= nvis || items[list_top + r].heading)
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
	short maxc = (lbar.r.x - 2 - (lstx + cw)) / cw, i;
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
		else	/* (FMD_START only where hide_tip ends with FINISH: MyAES) */
			form_dial(FMD_START, tip_x, top, tip_w + 3, tip_h + 3);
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


/* the message on the chat's row at my, else -1 */
static short msg_hit(short mx, short my)
{
	short li, r = row_at(my);
	if (mx < px || r < 0)
		return -1;
	li = top_line + r;
	if (li < nlines && (lines[li].kind & L_TYPE) == L_GAP)
		return -1;		/* between bubbles */
	li = li < nlines ? msg_at(lines[li].off) : -1;
	if (li >= 0 && msgs[li].bx2 > msgs[li].bx1 && (mx < msgs[li].bx1 || mx > msgs[li].bx2))
		return -1;		/* beside its bubble */
	return li;
}

/* the right-click menu on a message (DESIGN 5.2): Reply, Copy text; for
   a photo Open photo first (the click's action) and Save photo as... */
static void msg_menu(short m, short x, short y)
{
	static const char *menu[2] = { "Reply", "Copy text" };
	static const char *pmenu[4] = { "Open photo", "Reply", "Copy text", "Save photo as..." };
	short photo = msgs[m].kind == ECN_KIND_PHOTO, r;
	if (photo) {
		pmenu[2] = msgs[m].text ? "Copy text" : "~Copy text";
		r = menu_popup(x, y, y, pmenu, 4);
		if (r == 0 || r == 3) {
			viewer_open(m);
			if (r == 3)
				viewer_save();	/* (once its bytes have come) */
			return;
		}
		r--;
	} else
		r = menu_popup(x, y, y, menu, 2);
	if (r == 0)
		set_reply(m);
	else if (r == 1 && msgs[m].text)
		say_notice(clip_put(msgs[m].text, strlen(msgs[m].text)) ? "Copied to the clipboard." :
			   "Couldn't write the clipboard.");
}

static void handle_rclick(short mx, short my)
{
	short i = list_hit(mx, my);
	if (i >= 0) {
		context_menu(i, mx, my);
		return;
	}
	i = msg_hit(mx, my);
	if (i >= 0 && !(msgs[i].flags & ECN_MSG_SERVICE))
		msg_menu(i, mx, my);
}

/* ------------------------------------------------------------------ */
/* the draggable divider between sidebar and conversation              */
/* ------------------------------------------------------------------ */

static short divider_x(void)
{
	return lstx + sb_w;
}

static void set_divider_watch(void)
{
	if (sb_hidden)		/* no divider: a box no pointer reaches */
		evnt_set_m1(0, -8, -8, 1, 1);
	else
		evnt_set_m1(over_divider, divider_x() - 2, wy, 5, status_y - wy);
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
	p[3] = status_y - 1;
	scr_xor(vh, p);
}

static void on_resize(void);

static void drag_divider(void)
{
	short mx, my, mb, ks, x, last = -1, m[8], clipr[4];
	short minx = lstx + 14 * cw, maxx = wx + ww - 34 * cw;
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
	if (last - lstx != sb_w) {
		sb_user = last - lstx;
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

static short msg_hit(short mx, short my);

static void handle_click(short mx, short my)
{
	short i;
	if (mx < wx || my < wy || mx >= wx + ww || my >= wy + wh)
		return;
	if (v_win >= 0 && wind_find(mx, my) == v_win)
		return;		/* the viewer's, over the window */
	if (pb_part(list_bar(), mx, my) != PB_NONE) {
		pb_click(&lbar, mx, my, list_bar_scroll, list_bar_goto);
		return;
	}
	if (rail_w && mx < lstx) {		/* the service rail (DESIGN 15) */
		short sv = rail_hit(mx, my);
		if (sv >= 0)
			svc_activate(sv, 1);
		return;
	}
	if (!sb_hidden && mx >= divider_x() - 2 && mx <= divider_x() + 2) {
		drag_divider();
		return;
	}
	if (mx < lstx + sb_w) {
		if (my >= wy && my < wy + title_h) {	/* the list's heading: the servers or the services */
			head_click();
			return;
		}
		if (my >= list_y && my < status_y) {
			short r = (my - list_y) / lrow_h;
			i = list_top + r;
			if (i < nvis && r < list_rows && items[i].heading) {
				/* a group's heading: folded or opened, on the release over it */
				short y = item_row_y(i), sv = items[i].svc, gi = items[i].gi, ci = items[i].ci;
				if (released_in(mx, my, lstx, y, lbar.r.x - 1, y + lrow_h - 1))
					fold_group(sv, gi, ci, -1);
			} else if (i < nvis && r < list_rows && !items[i].heading) {
				short y = item_row_y(i);	/* as the press found it */
				short cur = current_item();
				/* selected at once, on the press: this row in this turn,
				   the one chosen before it in the next (press_idle) */
				flush_dirty();
				list_hold++;	/* its rows stay where they are */
				menu_target = i;
				redraw_item_row(i);
				press_old = cur != i ? cur : -1;
				if (released_in(mx, my, lstx, y, lbar.r.x - 1, y + lrow_h - 1))
					open_item(i);	/* on the release over it */
				set_menu_target(-1);
				list_hold--;
			}
		}
		return;
	}
	if (reply_x0 >= 0 && mx >= reply_x0 && mx < reply_x0 + cw && my >= status_y - input_h &&
	    my < status_y - input_h + ch + 4) {
		set_reply(-1);		/* the reply bar's x */
		return;
	}
	if (send_x0 >= 0 && mx >= send_x0 && mx <= send_x1 && my >= send_y0 && my <= send_y1) {
		submit();		/* the Send button */
		return;
	}
	if (row_at(my) >= 0 && top_line + row_at(my) < nlines && lines[top_line + row_at(my)].role == 'S') {
		ad_click();	/* the sponsored message's box or its button */
		return;
	}
	if (link_click(mx, my))
		return;		/* a link in a message (5.1) */
	if (row_at(my) >= 0 && top_line + row_at(my) < nlines &&
	    (lines[top_line + row_at(my)].kind & L_TYPE) == L_PHOTO) {
		short m = msg_hit(mx, my);
		if (m >= 0) {
			viewer_open(m);	/* a click on a photo (5.1) */
			return;
		}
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
	dirty |= D_TITLE;	/* the badge is in the chat's header (5.8) */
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
	if (nvis == 0)
		return;
	/* no cursor: from the open chat's row when it is listed, else the list's top or foot */
	if (lcur < 0 && cur_id[0] && find_item(cur_svc, cur_id) >= 0)
		lcur = find_item(cur_svc, cur_id) + d;
	else
		lcur = lcur < 0 ? (d >= 0 ? list_top : list_top + list_rows - 1) : lcur + d;
	if (lcur >= nvis)
		lcur = nvis - 1;
	if (lcur < 0)
		lcur = 0;
	/* step over date headings; at either end, turn back */
	start = lcur;
	while (lcur >= 0 && lcur < nvis && items[lcur].heading)
		lcur += d > 0 ? 1 : -1;
	if (lcur < 0 || lcur >= nvis) {
		for (lcur = start; lcur >= 0 && lcur < nvis && items[lcur].heading; )
			lcur += d > 0 ? -1 : 1;
		if (lcur < 0 || lcur >= nvis) {
			lcur = -1;		/* nothing but headings */
			return;
		}
	}
	if (lcur < list_top)
		list_top = lcur;
	if (lcur >= list_top + list_rows)
		list_top = lcur - list_rows + 1;
	if (d > 0 && lcur >= nvis - 1)
		more_chats();		/* at the list's last row: the next chats */
	list_scrolled(top);	/* the list moved, or marked to be drawn */
	if (dirty & D_LIST)
		return;
	/* the rows the cursor left and came to; moved, it came to a row
	   that came in, drawn already */
	redraw_item_row(was);
	if (list_top == top)
		redraw_item_row(lcur);
}

/* ---- pictures for chats and servers (docs/DESIGN-ICONS.md): what icons.c asks of the window ---- */

static int pic_ask(int sv, int what, const char *id)
{
	int r;
	if (sv < 0 || sv >= nsvc || !svc[sv].acct || !svc[sv].net->get_icon)
		return ICON_NOPE;
	r = svc[sv].net->get_icon(svc[sv].acct, what, id);
	return r == ECN_OK ? ICON_ASKED : r == ECN_E_NOTYET ? ICON_BUSY : ICON_NOPE;
}

static int pic_svc_ok(int sv)
{
	return sv >= 0 && sv < nsvc && svc[sv].acct && svc[sv].on && svc[sv].online && svc[sv].signed_in;
}

/* a service's pictures may be written to disk: all services' (the owner decided 28 Dec 2026 that Signal's too, like the others; DESIGN-ICONS.md 7) */
static int pic_disk_ok(int sv)
{
	return sv >= 0 && sv < nsvc;
}

/* the least time between a service's requests: Discord's CDN gets the user's bot rules (no fast requests) */
static long pic_gap(int sv)
{
	return sv >= 0 && sv < nsvc && !strcmp(svc[sv].net->name, "discord") ? 1500 : 600;
}

static void pic_redraw(int sv, int what, const char *id, int size)
{
	static long ready;
	(void)size;
	if (what == ICON_SERVER)
		redraw(D_SIDEBAR, lstx, wy, sb_w, title_h);
	else {
		short k = find_item(sv, id);
		if (k >= 0)
			redraw_item_row(k);
	}
	NF_LINE("ECHAT icon ready %ld\n", ++ready);
}

/* no icon work while the window isn't the one in use: not on top or iconified, a drawing due, a photo in work or the
   viewer open */
static int pic_can_work(void)
{
	short top, d;
	if (quit || win_icon || dirty || ph_busy || v_win >= 0)
		return 0;
	wind_get(0, WF_TOP, &top, &d, &d, &d);
	return top == win;
}

static void pic_start(void)
{
	static char dir[200];
	ICON_CFG c;
	/* where there is room (color, 16 colors or more, the 8 x 16 font: the avatar's disc is 26 pixels) and a CPU for it
	   (a 68020 or better, or a ColdFire): the ST family keeps its letters (DESIGN-ICONS.md 1) */
	pic_ok = (short)(colour && ncolors >= 16 && sys_ch >= 16 && (get_cookie(0x5F435055L) >= 20 || get_cookie(0x5F43465FL)) &&
			 icons_gem_init(vh, planes, ncolors));
	memset(&c, 0, sizeof(c));
	inf_path(dir, sizeof(dir), "ICONS");
	c.dir = dir;
	c.ms = pf_ms;
	c.ask = pic_ask;
	c.svc_ok = pic_svc_ok;
	c.disk_ok = pic_disk_ok;
	c.gap = pic_gap;
	c.make = icons_gem_make;
	c.abort = icons_gem_abort;
	c.redraw = pic_redraw;
	c.can_work = pic_can_work;
	icons_init(&c, 32, opt_pictures && pic_ok);
	NF_LINE("ECHAT pictures %s\n", pic_ok ? (opt_pictures ? "on" : "off") : "none");
}

/* Options > Settings... (^,): the family's dialog (common/ui/settings.c;
 * the guidelines, 6.1; ClaudeST's use of it): the list of pages at the
 * left, Cancel and OK at the bottom right. Services first: a check box for each
 * service this build has, its own line under it; then a page for each,
 * with its connection: Direct, or through the Gateway (grayed until phase
 * 1b), and the DSP for the key exchange. OK starts or stops what changed */
static short sd_on[NSVC], sd_dsp[NSVC], sd_way[NSVC], sd_kind[NSVC], sd_kind_obj[NSVC], sd_page;
/* the page Settings opens at (Account..., the pair's alert: the service's), then 0 */
static const char *const sd_ways[2] = { "Direct", "Gateway" };
static const char *const sd_kinds[2] = { "Bot", "My account" };	/* a service with ECN_CAP_ACCOUNTS (Discord) */

static SETTINGS *sd_s;		/* the dialog being built */

static void sd_services(SETTINGS *s, short x, short y, void *user)
{
	short i;
	(void)y; (void)user;
	/* a check box each, no line under it: what a service is, is the guide's
	   Settings chapter's (the guidelines, 6.1: no explanations in Settings) */
	sd_s = s;		/* (the rigs' line: sd_drawn) */
	for (i = 0; i < nsvc; i++)
		set_tick(s, x, set_y(s, i), svc[i].net->title, &sd_on[i]);
}

/* the services' pages, built in their order: sd_page counts them */
/* the user's own api pair (DESIGN 4.6), on its service's page: masked as
   the family's passwords are (EMail's account dialog: '*'), never shown in
   full; checked at OK (sd_check) */
static char sd_id[16], sd_hash[40];
static short sd_keys_svc = -1, sd_id_obj, sd_hash_obj;

/* a linked service's (Signal's) page: its Gateway's address; its pairing secret is asked when it connects
   (the sign-in dialog), never kept in the INF */
static char sd_srv[NSVC][64];
static short sd_srv_obj[NSVC], sd_sec_obj[NSVC];

/* its button: the pairing secret's dialog (the one of signing in, "Sign in to Signal") at once, and the secret
   the adapter keeps and links again with. A service that is off has no adapter to give it to */
static void ask_sign_in(void);
static void sd_secret(SETTINGS *s, void *user)
{
	short i = (short)(long)user;
	(void)s;
	if (i < 0 || i >= nsvc || !svc[i].acct) {
		alert(1, "[1][%s is switched off.|Check it under Services,|press OK, then try again.][ OK ]", svc[i < 0 || i >= nsvc ? 0 : i].net->title);
		return;
	}
	ask_pending = ECN_ASK_TOKEN;
	ask_svc = i;
	ask_hint[0] = 0;
	secret_own = 1;
	ask_sign_in();
	secret_own = 0;
}

static void sd_service(SETTINGS *s, short x, short y, void *user)
{
	short i = sd_page++, g;
	(void)y; (void)user;
	if (i >= nsvc)
		return;
	if (svc_linked(i)) {
		sd_s = s;
		set_text(s, x, set_y(s, 0), "Gateway address");
		sd_srv_obj[i] = set_long(s, x, set_y(s, 1), sd_srv[i], 34, 63, 0);
		sd_sec_obj[i] = set_button(s, x, set_y(s, 3), 18, "Pairing secret...", sd_secret, (void *)(long)i);
		return;
	}
	set_text(s, x, set_y(s, 0), "Connect:");
	g = set_radio(s, x, set_y(s, 1), 9, sd_ways, 2, &sd_way[i]);
	if (g)
		set_radio_enable(s, g, 1, 0);	/* the Gateway: phase 1b */
	set_tick(s, x, set_y(s, 3), "Use the DSP for the key exchange", &sd_dsp[i]);
	if (svc[i].net->caps & ECN_CAP_ACCOUNTS) {
		set_text(s, x, set_y(s, 5), "Account:");
		sd_kind_obj[i] = set_radio(s, x, set_y(s, 6), 13, sd_kinds, 2, &sd_kind[i]);
	}
	if (svc_keys_file(i) && sd_keys_svc < 0) {
		sd_keys_svc = i;
		sd_s = s;
		/* the labels only: where the pair comes from is the guide's (6.1) */
		set_text(s, x, set_y(s, 5), "API ID");
		sd_id_obj = set_long(s, x + 10, set_y(s, 5), sd_id, 12, 15, '*');
		/* 4 pixels more: the frames clear of each other (EMail's a_gap) */
		set_text(s, x, set_y(s, 6) + (4 << 8), "API hash");
		sd_hash_obj = set_long(s, x + 10, set_y(s, 6) + (4 << 8), sd_hash, 24, 32, '*');
	}
}

static short all_of(const char *t, const char *set)
{
	for (; *t; t++)
		if (!strchr(set, *t))
			return 0;
	return 1;
}

/* OK: the pair both empty (none), or a positive number and 32 hex
   characters; else the family's alert, at the field (ClaudeST's sd_check) */
static int sd_check(SETTINGS *s, void *user)
{
	short bad = 0, k;
	(void)user;
	for (k = 0; k < nsvc; k++)
		if (svc_linked(k) && sd_srv[k][0]) {
			/* host or host:port: no blanks, a port of digits that fits */
			char *c = strrchr(sd_srv[k], ':');
			short ok = !strchr(sd_srv[k], ' ') && sd_srv[k][0] != ':' && (!c || (c[1] && strlen(c + 1) <= 5 && all_of(c + 1, "0123456789") && atol(c + 1) > 0 && atol(c + 1) < 65536));
			if (!ok) {
				alert(1, "[1][The Gateway's address is a|host name or number, with|:port if it is not 8880.][ OK ]");
				set_show(s, k + 1);
				set_focus(s, sd_srv_obj[k]);
				return 0;
			}
		}
	if (sd_keys_svc < 0 || (!sd_id[0] && !sd_hash[0]))
		return 1;
	if (!sd_id[0] || !all_of(sd_id, "0123456789") || atol(sd_id) <= 0 || strlen(sd_id) > 10) {
		alert(1, "[1][The API ID is a number:|the App api_id that|my.telegram.org > API|development tools shows.][ OK ]");
		bad = sd_id_obj;
	} else if (strlen(sd_hash) != 32 || !all_of(sd_hash, "0123456789abcdefABCDEF")) {
		alert(1, "[1][The API hash is 32 characters,|0 to 9 and a to f: the App|api_hash that my.telegram.org|> API development tools shows.][ OK ]");
		bad = sd_hash_obj;
	}
	if (!bad)
		return 1;
	set_show(s, sd_keys_svc + 1);
	set_focus(s, bad);
	return 0;
}

static const char sd_bell_label[] = "Ring a bell for a new message";

/* the rigs: where the pair's fields and their page's tab are, and
   Notices' tab and its bell's words, once the dialog is drawn (positions
   only: never what is in them) */
static void sd_drawn(OBJECT *tree, short band)
{
	short tx, ty, ix, iy, hx, hy, ox, oy, i;
	(void)band;
	if (!sd_s)
		return;
	for (i = 1; !(tree[i - 1].ob_flags & LASTOB); i++) {
		short k;
		for (k = 0; k < nsvc; k++)	/* (the Services page's check boxes: DESIGN 15's rig switches a service on and off) */
			if (tree[i].ob_type == G_STRING && tree[i].ob_spec == (long)svc[k].net->title) {
				objc_offset(tree, i, &ix, &iy);
				NF_LINE("ECHAT settings service %s tick %d %d\n", svc[k].net->name, ix + 8, iy + 4);
			}
	}
	for (i = 1; !(tree[i - 1].ob_flags & LASTOB); i++)
		if (tree[i].ob_type == G_STRING && tree[i].ob_spec == (long)sd_bell_label) {
			objc_offset(tree, set_obj_tab(sd_s, nsvc + 1), &tx, &ty);
			objc_offset(tree, i, &ix, &iy);
			NF_LINE("ECHAT settings notices tab %d %d bell %d %d\n", tx + 8, ty + 4, ix + 8, iy + 4);
			break;
		}
	for (i = 0; i < nsvc; i++)	/* (the rigs: a service's account choice, its page's tab and its two buttons) */
		if ((svc[i].net->caps & ECN_CAP_ACCOUNTS) && sd_kind_obj[i] > 0) {
			objc_offset(tree, set_obj_tab(sd_s, i + 1), &tx, &ty);
			objc_offset(tree, sd_kind_obj[i], &ix, &iy);
			objc_offset(tree, sd_kind_obj[i] + 1, &hx, &hy);
			NF_LINE("ECHAT settings account %s tab %d %d bot %d %d own %d %d\n", svc[i].net->name, tx + 8, ty + 4, ix + 8,
				iy + 4, hx + 8, hy + 4);
		}
	for (i = 0; i < nsvc; i++)
		if (svc_linked(i)) {
			objc_offset(tree, set_obj_tab(sd_s, i + 1), &tx, &ty);
			objc_offset(tree, sd_srv_obj[i], &ix, &iy);
			objc_offset(tree, set_obj_ok(sd_s), &hx, &hy);
			NF_LINE("ECHAT settings gateway %s tab %d %d addr %d %d ok %d %d\n", svc[i].net->name, tx + 8, ty + 4,
				ix + 8, iy + 4, hx + 8, hy + 4);
			objc_offset(tree, sd_sec_obj[i], &ix, &iy);
			NF_LINE("ECHAT settings secret %s button %d %d\n", svc[i].net->name, ix + 8, iy + 4);
		}
	if (sd_keys_svc < 0)
		return;
	objc_offset(tree, set_obj_tab(sd_s, sd_keys_svc + 1), &tx, &ty);
	objc_offset(tree, sd_id_obj, &ix, &iy);
	objc_offset(tree, sd_hash_obj, &hx, &hy);
	objc_offset(tree, set_obj_ok(sd_s), &ox, &oy);
	NF_LINE("ECHAT settings keys tab %d %d id %d %d hash %d %d ok %d %d\n", tx + 8, ty + 4, ix + 8, iy + 4,
		hx + 8, hy + 4, ox + 8, oy + 4);
}

/* Settings > Notices (DESIGN 5.5, 5.6) */
static short sd_bell, sd_notify, sd_muted;

static void sd_notices(SETTINGS *s, short x, short y, void *user)
{
	(void)y; (void)user;
	set_tick(s, x, set_y(s, 0), sd_bell_label, &sd_bell);
	set_tick(s, x, set_y(s, 1), "Show a notification", &sd_notify);	/* (BGEM.NG's: the guide) */
	set_tick(s, x, set_y(s, 2), "Also for muted chats", &sd_muted);
}

/* Settings > Pictures (DESIGN-ICONS.md 6): the check box, and the cache cleared after asking */
static short sd_pic;

static void sd_pic_clear(SETTINGS *s, void *user)
{
	(void)s; (void)user;
	if (alert(2, "[2][Remove the saved pictures?|They are fetched again as|chats come into view.][Remove|Cancel]") == 1) {
		icons_clear();
		NF_LINE("ECHAT icon cache cleared\n");
	}
}

static void sd_pictures(SETTINGS *s, short x, short y, void *user)
{
	short t;
	(void)y; (void)user;
	t = set_tick(s, x, set_y(s, 0), "Show pictures for chats", &sd_pic);
	if (!pic_ok)
		set_tick_enable(s, t, 0);	/* (this screen has no room for them) */
	set_button(s, x, set_y(s, 2), 22, "Clear icon cache...", sd_pic_clear, 0);
}

static void settings_uncovered(short x, short y, short w, short h)
{
	redraw(D_ALL, x, y, w, h);
}

static void settings_open(void)
{
	static SET_PAGE pages[NSVC + 3];
	SET_DEF d;
	short ok, i, w = SET_PW, set_on = 0;

	pages[0].name = "Services";
	pages[0].build = sd_services;
	for (i = 0; i < nsvc; i++) {
		sd_on[i] = svc[i].on;
		sd_dsp[i] = svc[i].dsp;
		sd_way[i] = svc[i].gateway;
		sd_kind[i] = svc[i].kind;
		pages[i + 1].name = svc[i].net->title;
		pages[i + 1].build = sd_service;
	}
	pages[nsvc + 1].name = "Notices";
	pages[nsvc + 1].build = sd_notices;
	pages[nsvc + 2].name = "Pictures";
	pages[nsvc + 2].build = sd_pictures;
	sd_pic = opt_pictures;
	for (i = 0; i < nsvc; i++)
		strlcpy_(sd_srv[i], svc_linked(i) ? svc_val(i, "SERVER") : "", sizeof(sd_srv[i]));
	sd_bell = opt_bell;
	sd_notify = opt_notify;
	sd_muted = opt_muted;
	sd_page = 0;
	sd_keys_svc = -1;
	memset(sd_kind_obj, 0, sizeof(sd_kind_obj));
	sd_s = 0;
	for (i = 0; i < nsvc && !svc_keys_file(i); i++)
		;
	if (i < nsvc) {
		svc_keys_load(i);
		strlcpy_(sd_id, echat_api_id(i), sizeof(sd_id));
		strlcpy_(sd_hash, echat_api_hash(i), sizeof(sd_hash));
	}
	memset(&d, 0, sizeof(d));
	d.title = "Settings";
	d.pages = pages;
	d.npages = nsvc + 3;
	d.page_w = w;
	d.height = nsvc + 7 > 11 ? nsvc + 7 : 11;
	if (i < nsvc && d.height < 16)
		d.height = 16;		/* the pair's rows under the DSP's, air above OK */
	d.first = sd_first;
	d.check = sd_check;
	sd_first = 0;
	settings_uncover = settings_uncovered;
	settings_drawn = sd_drawn;
	ok = settings_dialog(&d);
	settings_drawn = 0;
#ifdef AES_PROFILE
	{
		char b[24];
		snprintf(b, sizeof(b), "SETCROWDED %d\n", settings_crowded);
		nf_debug(b);
	}
#endif
	if (!ok) {
		memset(sd_id, 0, sizeof(sd_id));
		memset(sd_hash, 0, sizeof(sd_hash));
		return;
	}
	if (sd_keys_svc >= 0) {
		char *c;
		for (c = sd_hash; *c; c++)
			if (*c >= 'A' && *c <= 'F')
				*c += 32;
		i = sd_keys_svc;
		if (strcmp(sd_id, echat_api_id(i)) || strcmp(sd_hash, echat_api_hash(i))) {
			secret_ready();
			if (echat_api_save(i, svc_keys_file(i), sd_id, sd_hash) < 0)
				alert(1, "[3][The API ID and hash couldn't|be kept: ECHAT.KEY can't be|written. They are used until|EChat quits. Check that the|disk isn't locked or full.][ OK ]");
			NF_LINE("ECHAT api %s\n", echat_api_isset(i) ? "set" : "not set");
			if (svc[i].on && svc[i].acct && sd_on[i]) {
				svc_stop(i);	/* signing in again with the new pair */
				svc_start(i);
			}
		}
		memset(sd_id, 0, sizeof(sd_id));
		memset(sd_hash, 0, sizeof(sd_hash));
	}
	if (opt_pictures != sd_pic) {
		opt_pictures = sd_pic;
		icons_enable(opt_pictures && pic_ok);
		dirty |= D_LIST;
	}
	for (i = 0; i < nsvc; i++)
		if (svc_linked(i) && strcmp(sd_srv[i], svc_val(i, "SERVER"))) {
			svc_set_val(i, "SERVER", sd_srv[i]);
			echat_set(i, "server", sd_srv[i]);
			if (svc[i].acct && svc[i].on && sd_on[i]) {
				svc_stop(i);	/* the Gateway at its new address */
				svc_start(i);
			}
		}
	opt_bell = sd_bell;
	opt_notify = sd_notify;
	if (opt_muted != sd_muted) {
		opt_muted = sd_muted;
		title_count();
	}
	for (i = 0; i < nsvc; i++) {
		short again = 0;
		svc[i].dsp = sd_dsp[i];
		svc[i].gateway = sd_way[i];
		if ((svc[i].net->caps & ECN_CAP_ACCOUNTS) && sd_kind[i] != svc[i].kind) {
			/* the bot's account and the person's own are two sign-ins: the one running stops, the other starts.
			   Choosing the own account asks to confirm, and points to Discord's own terms without
			   interpreting them (decided 23 Dec 2026; the wording rule 25 Dec 2026) */
			if (sd_kind[i] && alert(2, "[2][EChat is unofficial, not made|or approved by Discord. Using|it is subject to Discord's own|Terms: read discord.com/terms.|Use a spare account if unsure.][Use it|Cancel]") != 1)
				sd_kind[i] = svc[i].kind;
			else {
				svc[i].kind = sd_kind[i];
				if (svc[i].acct) {
					svc_stop(i);
					again = 1;
				}
				NF_LINE("ECHAT account %s %s\n", svc[i].net->name, svc[i].kind ? "user" : "bot");
			}
		}
		if (sd_on[i] != svc[i].on) {
			svc[i].on = sd_on[i];
			set_on = 1;
			if (svc[i].on)
				svc_start(i);
			else
				svc_stop(i);
		} else if (again && svc[i].on)
			svc_start(i);
		else if (svc[i].acct)
			tls_ovl_dsp(0, svc[i].dsp);	/* the next key exchange's */
	}
	if (set_on) {
		act_fix();
		if (last_svc < 0 || !svc[last_svc].on)
			last_svc = act_svc;	/* (the status line: the one on show's words) */
		if ((n_on() >= 2) != (mbar_object(&mb, C_SVCNEXT) >= 0))
			menu_make(1);	/* the Service menu and the rail come or go with the second service */
		on_resize();
		view_changed();
	}
	status_update();
	save_config();
}

static void set_sidebar(short hide);


/* Chat > Reply (^R): their newest message of the open chat */
static void reply_last(void)
{
	short m;
	for (m = nmsg - 1; m >= 0 && (msgs[m].flags & (ECN_MSG_OUT | ECN_MSG_SERVICE)); m--)
		;
	if (m >= 0)
		set_reply(m);
}

/* Chat > Mark as read (^M): the open chat */
static void mark_read_open(void)
{
	short i = cur_id[0] ? find_item(cur_svc, cur_id) : -1;
	if (i >= 0)
		mark_read_item(i);
}

/* signing out of service i (DESIGN 5.5's Sign out...): asked first with
   the family's alert; the service wipes this Atari's keys for it and asks
   for the phone number again (its ECN_EV_SIGNIN) */
static void svc_sign_out(short i)
{
	const ECN_NET *net = svc[i].net;
	if (!svc[i].acct || !net->sign_out)
		return;
	NF_LINE("ECHAT ask sign out %s\n", net->name);
	if (svc_linked(i) ? alert(2, "[2][Sign out of %s?|The Gateway forgets this|account and its messages.|Remove EChat in Signal,|Linked devices, on the phone.][Sign out|Cancel]",
				  net->title) != 1 :
	    alert(2, "[2][Sign out of %s?|This Atari's keys and cache|for it are wiped: signing in|again needs a new code.][Sign out|Cancel]",
		  net->title) != 1) {
		NF_LINE("ECHAT sign out canceled\n");
		return;
	}
	if (net->sign_out(svc[i].acct) != ECN_OK) {
		alert(1, "[3][%s can't sign out now:|try again in a moment.][ OK ]", net->title);
		return;
	}
	NF_LINE("ECHAT signed out %s\n", net->name);
	svc[i].signed_in = 0;
	svc_drop_chats(i);
	icons_clear();		/* its people's pictures too: the cache is wiped with the keys (DESIGN-ICONS.md 6) */
	title_count();
}

/* Options > Account... (DESIGN 5.2, 5.4): signed out, the first service on
   that is connected asks again (the phone number's dialog); signed in,
   Sign out (asked first); a service on but not connected yet, an alert
   saying so and why; else Settings at the service's page */
static void account_open(void)
{
	short i;
	for (i = 0; i < nsvc; i++)
		if (svc[i].on && svc[i].acct && svc[i].online && !svc[i].signed_in) {
			qr_off[i] = 0;
			if (svc_linked(i)) {	/* no number: a new code to scan */
				svc[i].net->sign_in(svc[i].acct, ECN_ASK_QR, "");
				return;
			}
			ask_pending = ECN_ASK_PHONE;
			ask_svc = i;
			ask_hint[0] = 0;
			return;
		}
	for (i = 0; i < nsvc && !(svc[i].on && svc[i].signed_in); i++)
		;
	if (i < nsvc && svc[i].acct && svc[i].net->sign_out) {
		svc_sign_out(i);
		return;
	}
	for (i = 0; i < nsvc; i++)
		if (svc[i].on && svc[i].acct && !svc[i].online) {
			/* not connected yet: said so, with why where it failed, not
			   Settings (decided 14 Dec 2026: the two looked the same) */
			char a[200];
			snprintf(a, sizeof(a), "[1][%s isn't connected yet.|Account opens once it is.%s%s][ OK ]",
				 svc[i].net->title, svc[i].why[0] ? "|" : "", svc[i].why);
			alert(1, "%s", a);
			return;
		}
	sd_first = i < nsvc ? i + 1 : 0;
	settings_open();
}

/* what the services are doing stopped (DESIGN 5.2: Esc and Undo): each
   one's stop() (its photos' downloads dropped), the photo being decoded
   stopped; the photos asked for stay gray until the chat is opened again */
static void stop_work(void)
{
	short i;
	if (ph_busy)
		ph_stop = 1;
	for (i = 0; i < nsvc; i++)
		if (svc[i].acct)
			svc[i].net->stop(svc[i].acct);
	for (i = 0; i < PH_N; i++)
		if (photos[i].st == PH_WANT || photos[i].st == PH_ASKED || photos[i].st == PH_GOT) {
			free(photos[i].jpg);
			photos[i].jpg = 0;
			photos[i].st = PH_STOPPED;
			if (photos[i].id[0] != 't')	/* its box says so */
				ph_rows_dirty(photos[i].id);
		}
	ph_due = 0;
}

/* Esc in the window (DESIGN 5.2; D46 and WINDOWS 2.2, ClaudeST's
   esc_key): what the services do stopped. The reply line, several lines,
   is never emptied by it (Shift+Delete does that); while it is empty the
   reply is dropped (5.1). It lets go of the chat picked in the list */
static void esc_key(void)
{
	stop_work();
	if (!inlen && reply_id[0])
		set_reply(-1);
	if (lcur >= 0) {
		lcur = -1;
		dirty |= D_LIST;
	}
	NF_LINE("ECHAT esc line kept %d\n", inlen);
}

/* Tab (DESIGN 5.2): the keys to the chat list, its frame on the open
   chat's row (else the first), or back to the reply line, the frame off */
static void set_focus_list(short on)
{
	if (on && (sb_hidden || !nvis))
		on = 0;
	if (on == focus_list)
		return;
	focus_list = on;
	if (on) {
		lcur = -1;
		move_cursor(0);
	} else if (lcur >= 0) {
		lcur = -1;
		dirty |= D_LIST;
	}
	dirty |= D_INPUT;
	NF_LINE("ECHAT focus %s\n", on ? "list" : "reply");
}

static void handle_key(short kstate, short kr)
{
	u8 ascii = kr & 0xff;
	u8 scan = (kr >> 8) & 0xff;
	short shift = key_shift(kstate, kr);	/* also typed while busy (gem.h) */

	if (crash_test(scan))		/* test builds only: F1-F4 crash on purpose */
		return;
	if (viewer_key(kstate, kr))
		return;		/* the photo viewer on top */
	if ((kstate & 8) && n_on() >= 2) {	/* Alt+1, Alt+2: a service; Alt+Tab: the next (DESIGN 15) */
		short k = scan >= 0x78 && scan <= 0x7f ? scan - 0x78 : scan >= 0x02 && scan <= 0x09 ? scan - 2 : -1;
		if (k >= 0) {
			svc_nth(k);
			return;
		}
		if (scan == 0x0f) {
			svc_next();
			return;
		}
	}
	if (focus_list && !sb_hidden && (scan == 0x4b || scan == 0x4d) && !shift && lcur >= 0 && lcur < nvis) {
		/* Left and Right in the list: the group of the row folded, opened */
		ITEM *it = &items[lcur];
		fold_group(it->svc, it->gi, it->ci, scan == 0x4b);
		return;
	}
	if (focus_list && !sb_hidden && (scan == 0x48 || scan == 0x50) && !shift) {
		move_cursor(scan == 0x48 ? -1 : 1);	/* Up, Down in the list (5.2) */
		return;
	}
	switch (scan) {
	case 0x48: scroll_text(shift ? -(rows - 1) : -1); return;	/* up */
	case 0x50: scroll_text(shift ? rows - 1 : 1); return;		/* down */
	case 0x47: scroll_text(shift ? 32000 : -32000); return;		/* Clr/Home */
	case 0x62: help(); return;					/* Help */
	case 0x61: stop_work(); return;	/* Undo: stops what the services do (5.2) */
	case 0x52:						/* Insert: the chat's menu */
		if (sb_hidden)
			return;
		{
			/* under the selected row, at its left; with nothing
			   selected in view, the list's first chat */
			short i = lcur;
			if (i < 0 && cur_id[0])	/* the chat open, if listed */
				i = find_item(cur_svc, cur_id);
			if (i < list_top || i >= nvis || i >= list_top + list_rows)
				for (i = list_top; i < nvis && i < list_top + list_rows && items[i].heading; i++)
					;
			if (i >= list_top && i < nvis && i < list_top + list_rows)
				context_menu(i, lstx + 4, 0);	/* opens under the row */
		}
		return;
	case 0x0f: set_focus_list(!focus_list); return;			/* Tab, Shift+Tab */
	case 0x44: toggle_hebrew(); return;				/* F10 */
	}
	if (key_ctrl(kstate, kr) && scan == 0x32) {	/* ^M: Mark as read (its ASCII is Return's) */
		mark_read_open();
		return;
	}
	if (key_ctrl(kstate, kr) && scan == 0x33) {	/* ^, (0x0c, kstate 0 if typed while busy) */
		settings_open();
		return;
	}
	if (scan == 0x53 && shift) {		/* Shift+Delete clears the reply line */
		inlen = in_cur = in_start = 0;
		dirty |= D_INPUT;
		NF_LINE("ECHAT line cleared\n");
		return;
	}
	if (clip_key(kr)) {
		if (!(cur_id[0] && cur_readonly) || clip_key(kr) == CLIP_COPY)
			reply_clip(clip_key(kr));
		return;
	}
	switch (ascii) {
	case 0x13:		/* Shift+^S: the list (D45); ^S: Save photo as... (5.2), the
				   family's Save (3.2): with no photo, nothing (key_shift keeps a
				   Shift typed while EChat was busy) */
		if (shift)
			set_sidebar(!sb_hidden);
		else if (v_win >= 0)
			viewer_save();
		return;
	case 0x06:				/* Shift+^F: Find people and groups... */
		if (shift)
			find_dialog();
		return;
	case 0x14:				/* ^T: Send photo... */
		send_photo_open();
		return;
	case 0x12:				/* ^R: reply to their newest message (5.2) */
		reply_last();
		return;
	case 0x11: quit = 1; return;		/* ^Q */
	case 0x15: quit = 1; return;		/* ^U: closes the one window (3.2) */
	case 0x17: next_window(); return;	/* ^W: the next window (3.2) */
	case 0x0d:				/* Return / Enter */
		if ((focus_list || inlen == 0) && lcur >= 0 && lcur < nvis) {
			short i = lcur;
			set_focus_list(0);
			open_item(i);
		} else if (focus_list) {
			set_focus_list(0);
		} else if (shift) {		/* Shift+Return: a new line (5.1) */
			if (inlen < INMAX) {
				memmove(input + in_cur + 1, input + in_cur, inlen - in_cur);
				input[in_cur++] = '\n';
				inlen++;
				dirty |= D_INPUT;
			}
		} else {
			submit();
		}
		return;
	case 0x1b:				/* Esc */
		if (focus_list) {
			set_focus_list(0);
			return;
		}
		esc_key();
		return;
	}
	if (focus_list)
		set_focus_list(0);	/* typing: back to the reply line */
	if (cur_id[0] && cur_readonly)
		return;			/* a channel the account only reads: nothing typed */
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
	NF_LINE("ECHAT list %s\n", hide ? "hidden" : "shown");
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
	if (nmsg)
		render_pane();	/* a photo's rows follow the font's height */
	else
		rewrap_all();
	if (at_end)
		top_line = top_end();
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
   window back from its icon and to the front (EWeb's av_start), and the
   files it names taken (take_files) */
static void handle_msg(short *msg);

static void av_start(const char *s)
{
	if (win_icon) {
		short m[8];
		m[0] = WM_UNICONIFY;
		m[1] = apid;
		m[2] = 0;
		m[3] = win;
		m[4] = norm_x;
		m[5] = norm_y;
		m[6] = norm_w;
		m[7] = norm_h;
		handle_msg(m);
	}
	wind_set(win, WF_TOP, 0, 0, 0, 0);
	take_files(s);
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
	if (notify_message(msg))
		return;		/* BGEM.NG's: its answer, a notice shown, Open */
	if (viewer_msg(msg))
		return;		/* the photo viewer's window */
	switch (msg[0]) {
	case MN_SELECTED:
		switch (mbar_command(&mb, msg[4])) {
		case C_ABOUT: about(); break;
		case C_SIDEBAR: set_sidebar(!sb_hidden); break;
		case C_FONT: font_menu(); break;
		case C_HELP: help(); break;
		case C_KEYS: keys_dialog(); break;
		case C_SET: settings_open(); break;
		case C_LOG: log_on = !log_on; log_menu(); save_config(); set_logging(); break;
		case C_CUT: reply_clip(CLIP_CUT); break;
		case C_COPY: reply_clip(CLIP_COPY); break;
		case C_PASTE: reply_clip(CLIP_PASTE); break;
		case C_QUIT: quit = 1; break;
		case C_CLOSE: {		/* the window in front: the viewer, else EChat's last: quit */
			short top, d;
			wind_get(0, WF_TOP, &top, &d, &d, &d);
			if (v_win >= 0 && top == v_win)
				viewer_close();
			else
				quit = 1;
			break;
		}
		case C_NEXTWIN: next_window(); break;
		case C_REPLY: reply_last(); break;
		case C_READ: mark_read_open(); break;
		case C_SENDPH: send_photo_open(); break;
		case C_SAVEPH: viewer_save(); break;
		case C_MUTE: chat_set_open(ECN_SET_MUTE); break;
		case C_PIN: chat_set_open(ECN_SET_PIN); break;
		case C_DELETE: chat_delete_open(); break;
		case C_LEAVE: chat_leave_open(); break;
		case C_FIND: find_dialog(); break;
		case C_ACCOUNT: account_open(); break;
		case C_SVCNEXT: svc_next(); break;
		case C_SVC0: case C_SVC1: case C_SVC2: case C_SVC3: svc_activate((short)(mbar_command(&mb, msg[4]) - C_SVC0), 1); break;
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
				scroll_diff = 0;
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
		winset_topped(&wins, win);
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
		if (!sb_hidden && nvis > list_rows) {
			panes[0].r.x = lstx;
			panes[0].r.y = list_y;
			panes[0].r.w = sb_w;
			panes[0].r.h = status_y - list_y;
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
		/* dropped: files as VA_START's (a photo sent to the open
		   chat), text into the reply line (4.2, ClaudeST's) */
		switch (dd_message(msg, DD_WANT_FILES | DD_WANT_TEXT, &d)) {
		case DD_FILES:
			av_start(d.data);
			break;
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
	if (pic_dsp_give_back)
		pic_dsp_give_back();	/* a photo's decode held the DSP: back for the programs after */
	if (v_win > 0) {		/* the photo viewer (EMail's crash_quit: every window) */
		wind_close(v_win);
		wind_delete(v_win);
	}
	if (win > 0) {
		wind_close(win);
		wind_delete(win);
	}
	theme_exit();
	bell_free();		/* a bell still ringing stopped, the settings back */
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

static char about_ready;
static long last_user;

/* a turn of the event loop: an event (a key, a click, a message, or the
   timer after `timer` ms), what it asks, the services' slice, the drawing.
   The main loop's only (a timer of 0 while a photo is in work: its job
   is resumed after each turn, ph_work) */
static short slider_quiet;	/* the slider waits for a turn without them */

static void ui_turn(unsigned long timer)
{
	short msg[8];
	AEVENT ev;
	/* 0x101/3/0: wake on any button press, left or right */
	evnt_multi_(MU_KEYBD | MU_BUTTON | MU_MESAG | MU_TIMER | (win_icon ? 0 : MU_M1),
		    0x101, 3, 0, timer, msg, &ev);
	if (win_icon)	/* an icon takes no keys or clicks */
		ev.which &= ~(MU_KEYBD | MU_BUTTON);
	ticks++;
	if (ev.which & (MU_KEYBD | MU_BUTTON | MU_MESAG))
		last_user = ticks;
	if (v_skip_redraw && ((ev.which & (MU_KEYBD | MU_BUTTON)) || pf_ms() - v_skip_at > 500))
		v_skip_redraw = 0;	/* (the viewer's open's redraw drawn after all) */
	if ((ev.which & MU_TIMER) && !about_ready && net_started && !dirty && ticks - last_user > 75) {
		/* the About box's 256-color icon map, made while idle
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
		NF_LINE("ECHAT about prepared\n");	/* (the speed rig's About row after it) */
	} else if ((ev.which & MU_TIMER) && config_due && !dirty && ticks - last_user > 75) {
		config_due = 0;	/* the send folder kept (send_photo) */
		save_config();
	} else if ((ev.which & MU_TIMER) && about_ready && !pens_found && !dirty && ticks - last_user > 75) {
		/* the ribbon's pens (common's progbar_pens_step): on 256 colors
		   every pen asked of the VDI, 30 ms of a stock Falcon's under
		   NVDI and 256 vq_color calls. 16 pens an idle turn (some 2 ms),
		   after the About box's map, so that neither the start nor the
		   first ribbon (a photo sent) has them */
		if (progbar_pens_step(vh, statbar_ground(), 16))
			pens_found = 1;
	}
	heap_trim();	/* what a dialog or a copy let go, back to GEMDOS */
	bell_poll();	/* the bell ended: the sound settings back */
	tip_poll(ev.which);
	if (ev.which & MU_MESAG)
		handle_msg(msg);
	if (ev.which & (MU_KEYBD | MU_BUTTON))
		icons_activity();	/* (the pictures wait for a quiet spell, DESIGN-ICONS.md 4) */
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
	{
		/* the photos asked for and the services' turn: where they took a
		   while (a call sealed, a packet read: 15 ms or more), the
		   photo's slice waits for the next turn (ph_hold) */
		unsigned long t0 = pf_ms();
		svc_ms = 0;
		if (ph_due && !dirty)
			ph_ask();	/* the photos the last drawing wanted */
		if (ph_ovl_due == 1)
			ph_ovl_load();	/* PIC.OVL's load, a turn of its own: no service stepped in it */
		else if (ph_quiet)
			ph_quiet = 0;	/* (the photo job's step, after this, a turn of its own) */
		else if (!net_started && !dirty)
			net_begin();	/* once the window is drawn: TLS.OVL's load in a turn of its own */
		else
			net_turn();
		svc_ms = pf_ms() - t0;
		if (pf_ms() - t0 >= 15)
			ph_hold = 1;
	}
	if (resort_due && !list_hold)
		resort();
	else if (rs_bar && !list_hold)
		resort_bar();
	if (keep_open_due && !resort_due && !list_hold)
		keep_turn();
	if (ask_pending && !waiting())	/* (not during a wait: the service asks again after it) */
		ask_sign_in();
	{
		short k;
		for (k = 0; k < nsvc && pw_open < 0 && !ask_pending; k++)
			if (svc[k].acct && !strncmp(svc[k].status, "Checking your password", 22) && !pw_dismissed[k])
				pw_dialog(k);
	}
	if (link_due && pw_open < 0 && qr_open < 0 && !ask_pending)
		link_alert();
	if (settings_due) {
		sd_first = settings_due;
		settings_due = 0;
		settings_open();
	}
	if (notice[0] && ticks > notice_until) {
		notice[0] = 0;
		dirty |= D_TITLE;
	}
	if (list_due && (!rs_rows || ++list_due > 4)) {
		list_due = 0;
		dirty |= D_LIST;
	}
	rs_rows = 0;
	if (v_draw_due)
		viewer_draw_new();	/* the viewer's picture come */
	if (dirty && tip_on)
		hide_tip();	/* keep the tip from being drawn over */
	{
		short drew = dirty || pending_scroll;
		ph_drew = 0;
		if (dirty & (D_TEXT | D_WHOLE))
			ph_hold = ph_drew = 1;	/* the pane drawn: the photo's work in the next turn */
		flush_dirty();
		/* the AES redraws the slider (45 ms on an ST): not in the
		   pass that scrolled or drew, nor while a key is in; nor after
		   the services' step (a packet's work: 5 ms or more), nor
		   with a photo's slice: then in a turn without them
		   (ph_quiet; ph_hold), as a photo sent's new rows' slider was
		   45 ms of a stock Falcon's under NVDI after 30 of the rest */
		if (slider_due && !drew && !(ev.which & (MU_KEYBD | MU_BUTTON))) {
			if (svc_ms >= 5 && !slider_quiet) {
				slider_quiet = 1;
				ph_quiet = 1;
			} else {
				slider_due = slider_quiet = 0;
				update_slider();
				/* (never with a photo's slice, held the last turn
				   or not: the two were 65 ms of a stock Falcon's in
				   256 colors under NVDI as a sent photo's came) */
				ph_hold = 2;
			}
		}
	}
}

/* ---- the view kept between starts (keepview.h); after the rest, as new functions go last ---- */

/* the service shown changed: kept, written in an idle turn (and at the quit) */
static void keep_note_svc(void)
{
	if (act_svc < 0 || act_svc >= nsvc)
		return;
	kv_set_service(&keep, svc[act_svc].net->name);
	config_due = 1;
}

/* the user opened a chat or chose a server: the channel kept is theirs now, and what was kept for the
   start is let go */
static void keep_user(void)
{
	keep_pending = keep_open_due = 0;
}

/* chat id of service sv opened: in a service with servers it is the channel kept */
static void keep_note_chan(short sv, const char *id)
{
	keep_user();
	if (sv < 0 || sv >= nsvc || !svc_tree[sv])
		return;
	kv_set_chan(&keep, id);
	config_due = 1;
}

/* row i of service sv came: the channel kept, when the service is on, gets its server and its place
   (the list's turn opens it, once the rows are in order) */
static void keep_row(short sv, short i)
{
	if (!keep_pending || !svc_tree[sv] || !svc[sv].on || !items[i].gi || !kv_is_chan(&keep, items[i].id))
		return;
	keep_pending = 0;
	sel_gi[sv] = items[i].gi;
	gdt[items[i].gi - 1].used = ++gd_clock;
	strlcpy_(last_chat[sv], items[i].id, sizeof(last_chat[sv]));
	keep_open_due = 1;
}

/* the channel kept has come and the list is in order: its server shown, and it opened where its
   service is the one shown (else it waits as that service's last chat) */
static void keep_turn(void)
{
	short sv, k;
	keep_open_due = 0;
	for (sv = 0; sv < nsvc && !(svc_tree[sv] && last_chat[sv][0] && kv_is_chan(&keep, last_chat[sv])); sv++)
		;
	if (sv >= nsvc)
		return;
	k = find_item(sv, last_chat[sv]);
	if (k < 0)
		return;
	list_top = 0;
	view_changed();
	if (sv == act_svc && !(cur_svc == sv && cur_id[0])) {
		k = find_item(sv, last_chat[sv]);
		if (k >= 0)
			open_item(k);
		NF_LINE("ECHAT keep opened\n");
	}
}

/* the start: the service kept becomes the one shown when it is on, else the default stays; the
   channel kept is looked for among the rows (keep_row) */
static void keep_start(void)
{
	const char *names[ECHAT_SLOTS];
	short on[ECHAT_SLOTS], i, k;
	for (i = 0; i < nsvc && i < ECHAT_SLOTS; i++) {
		names[i] = svc[i].net->name;
		on[i] = svc[i].on;
	}
	k = kv_service(&keep, names, on, i);
	if (k >= 0) {
		act_svc = k;
		NF_LINE("ECHAT keep service %s\n", svc[k].net->name);
	}
	keep_pending = keep.chan[0] != 0;
}

int app_main(void)
{
	short work_out[57], dx, dy, dw, dh, wbox, hbox;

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
	notify_init("ECHAT   ");	/* BGEM.NG's notices (5.6): before the first event */
	notify_clicked = notified;
	notify_ask();
	bell_init();		/* the new-message bell: its ST RAM before the first event */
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
	svc_init();		/* the services this build has, before the INF names them */
	load_config();		/* (its text kept: a save of the same writes nothing) */
	act_fix();
	keep_start();		/* the service kept, when it is on */
	crash_install(home_dir, "EChat", APP_VERSION);
	crash_cleanup = crash_quit;
	crash_report = conn_log_append;	/* the report in ECHAT.LOG too */
	conn_log_size = pf_handle_size;	/* the log's cap from the open handle (6.5) */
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
	echat_palette_set(ui_palette);	/* the pens a Gateway asked for pens is given */
	if (!screen_check("EChat", scr_w)) {	/* not in ST low */
		v_clsvwk(vh);
		appl_exit();
		return 1;
	}

	if (!alloc_buffers()) {
		alert(1, "[3][EChat hasn't the memory it|needs to start. Quit a program|or take out an accessory,|then start EChat again.][ Quit ]");
		v_clsvwk(vh);
		appl_exit();
		return 1;
	}

	if (menu_make(0)) {
		alert(1, "[3][EChat hasn't the memory it|needs to start. Quit a program|or take out an accessory,|then start EChat again.][ Quit ]");
		v_clsvwk(vh);
		appl_exit();
		return 1;
	}
	log_menu();
	svc_menu_tick();
	nf_menu_at(C_ACCOUNT, "account");
	{
		chat_menu_update();	/* no chat open: Mute and Pin to top grayed */
		file_menu_update();
	}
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
	echat_theme();		/* the family's roles and EChat's own (5.2): after planes */
	set_logging();		/* (after planes: its first lines name them) */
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
		alert(1, "[3][EChat can't open its window:|the AES has no more. Close|a window, then start EChat|again.][ Quit ]");
		menu_bar(mb.tree, 0);
		v_clsvwk(vh);
		appl_exit();
		return 1;
	}
	winset_add(&wins, win, 0);	/* (^W's; no memory for it: passed by) */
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
	/* the time zone (common's tz.c): TZ= in ECHAT.INF, else the system's
	   TZ (MiNT, MagiC), else UTC; the host's clock and TLS.OVL take its
	   offset now */
	zone = tz_name[0] ? tz_find(tz_name) : 0;
	if (!zone && pf_getenv("TZ"))
		zone = tz_find(pf_getenv("TZ"));
	if (zone) {
		PFTIME t;
		pf_now(&t);
		echat_tz_minutes = tz_offset(zone, tz_to_utc(zone, ct_make(t.year, t.mon, t.day, t.hour, t.min)));
		tls_tz_minutes = echat_tz_minutes;
	}
	layout();
	set_divider_watch();
	pic_start();		/* the pictures' cache and queue (DESIGN-ICONS.md): after the INF's PICTURES= is read */

	begin_message('X', 0);
	{
		static const char hi[] = "Welcome to EChat. Your chats appear on the left once "
			"EChat is connected and you are signed in.";
		append(hi, sizeof(hi) - 1);
	}

	dirty = D_ALL | D_WHOLE;
	if (crash_previous()) {
		flush_dirty();
		crash_offer("EChat", "next to ECHAT.PRG");
	}

	while (!quit) {
		ui_turn(ph_busy ? 0 : 40);	/* (no wait while a photo is in work) */
		if (ph_hold && (!ph_held || ph_hold > 1)) {
			ph_hold = 0;	/* (the turn went on the services or the drawing) */
			ph_held = 1;	/* (never two turns in a row, but for the slider's and a long step's) */
		} else if (!quit) {
			ph_hold = ph_held = 0;
			ph_work();	/* a photo whose bytes came: decoded in turns */
		}
		if (!quit && !ph_busy)
			icons_turn();	/* one step of the lazy pictures (its own rules say when) */
	}
	ph_end();		/* the photo in work, if any, ended and its stack freed */
	{
		/* the pictures' counts, for the log (never a name, an id or a version) */
		long a, d, g, f, r;
		char t[120];
		icons_stats(&a, &d, &g, &f, &r);
		if (a || d || f) {
			snprintf(t, sizeof(t), "pictures: %ld asked for, %ld from disk, %ld received, %ld failed, %ld shown", a, d, g, f, r);
			elog(t);
		}
	}

	quit_step("EChat quits");
	if (config_due)
		save_config();	/* (what an idle turn hadn't written yet) */
	NF_LINE("ECHAT quit\n");
	{
		/* the four longest stretches between event calls (common's
		   gem.c): where a real machine waits (the guidelines' Speed) */
		char t[200];
		const char *sl = aes_slowest();
		if (*sl) {
			snprintf(t, sizeof(t), "the longest waits this session: %s", sl);
			elog(t);
		}
	}
	{
		short i;
		for (i = 0; i < nsvc; i++)
			if (svc[i].acct) {
				svc[i].net->stop(svc[i].acct);
				svc[i].net->destroy(svc[i].acct);
				svc[i].acct = 0;
			}
	}
	free_msgs();
	quit_step("the services' connections closed");
	bell_free();		/* a bell still ringing stopped, the settings back */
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
	icons_exit();
	icons_gem_exit();
	if (ph_pal_made) {
		if (ph_ovl >= 0)
			pic_ovl_near_save(&ph_pal, ph_near, ph_key);	/* its table, if it learned more */
		pic_ovl_unload();
		pic_pal_free(&ph_pal);
	}
	quit_step("colors, menu bar and AV given back");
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
	conn_log_flush();
	return 0;
}
