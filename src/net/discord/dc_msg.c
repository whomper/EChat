/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/* dc_msg.c - Discord's message objects as net.h's (dc.h). In place, no tree: json.c walks the text once. */
#include <stdio.h>
#include <string.h>
#include "dc.h"

void dc_copy(char *d, int n, const char *s)
{
	int k = (int)strlen(s);
	if (n < 1)
		return;
	if (k > n - 1) {
		k = n - 1;
		while (k > 0 && ((unsigned char)s[k] & 0xc0) == 0x80)
			k--;
	}
	memcpy(d, s, (size_t)k);
	d[k] = 0;
}

void dc_cut8(char *s, int n)
{
	int k = (int)strlen(s);
	if (n < 1 || k <= n - 1)
		return;
	k = n - 1;
	while (k > 0 && ((unsigned char)s[k] & 0xc0) == 0x80)	/* (the byte dropped goes on a character: its start goes too) */
		k--;
	s[k] = 0;
}

static int days_from_civil(int y, int m, int d)
{
	int era, yoe, doy, doe;
	y -= m <= 2;
	era = (y >= 0 ? y : y - 399) / 400;
	yoe = y - era * 400;
	doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
	doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + doe - 719468;
}

static int dig(const char *p, int n)
{
	int v = 0;
	while (n--) {
		if (*p < '0' || *p > '9')
			return -1;
		v = v * 10 + (*p++ - '0');
	}
	return v;
}

int64_t dc_time(const char *s)
{
	int y, mo, d, h, mi, se, off = 0;
	const char *p;
	if (!s || strlen(s) < 19 || s[4] != '-' || s[7] != '-' || (s[10] != 'T' && s[10] != ' ') || s[13] != ':' || s[16] != ':')
		return 0;
	y = dig(s, 4), mo = dig(s + 5, 2), d = dig(s + 8, 2), h = dig(s + 11, 2), mi = dig(s + 14, 2), se = dig(s + 17, 2);
	if (y < 1970 || mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || h > 23 || mi < 0 || mi > 59 || se < 0 || se > 60)
		return 0;
	p = s + 19;
	if (*p == '.')
		for (p++; *p >= '0' && *p <= '9'; p++)
			;
	if ((*p == '+' || *p == '-') && strlen(p) >= 6 && p[3] == ':') {
		int oh = dig(p + 1, 2), om = dig(p + 4, 2);
		if (oh >= 0 && om >= 0)
			off = (oh * 60 + om) * 60 * (*p == '-' ? -1 : 1);
	}
	return (int64_t)days_from_civil(y, mo, d) * 86400 + h * 3600 + mi * 60 + se - off;
}

/* appends to text[*k] (tcap bytes in all); what doesn't fit is left out and ends the text with "..." */
typedef struct { char *t; int k, cap, over; } OUT;

static void out_add(OUT *o, const char *s)
{
	int n = (int)strlen(s);
	if (o->over)
		return;
	if (o->k + n >= o->cap - 4) {
		n = o->cap - 4 - o->k;
		if (n < 0)
			n = 0;
		while (n > 0 && ((unsigned char)s[n] & 0xc0) == 0x80)
			n--;
		memcpy(o->t + o->k, s, (size_t)n);
		o->k += n;
		strcpy(o->t + o->k, "...");
		o->k += 3;
		o->over = 1;
		return;
	}
	memcpy(o->t + o->k, s, (size_t)n);
	o->k += n;
	o->t[o->k] = 0;
}

static void out_line(OUT *o, const char *s)
{
	if (o->k)
		out_add(o, "\n");
	out_add(o, s);
}

/* a user object: its name, global_name first (what the people see) else username; and its id, bot */
static void user_obj(JS *j, char *name, int nn, char *id, int bot_out[1])
{
	char key[24], g[ECN_NAME], u[ECN_NAME];
	g[0] = u[0] = 0;
	if (id)
		id[0] = 0;
	if (js_peek(j) != '{') {
		js_skip(j);
		return;
	}
	js_obj(j);
	while (js_key(j, key, sizeof key)) {
		if (!strcmp(key, "global_name"))
			js_str(j, g, sizeof g);
		else if (!strcmp(key, "username"))
			js_str(j, u, sizeof u);
		else if (!strcmp(key, "id") && id)
			js_str(j, id, DC_SNOW);
		else if (!strcmp(key, "bot") && bot_out)
			bot_out[0] = js_bool(j);
		else
			js_skip(j);
	}
	snprintf(name, (size_t)nn, "%s", g[0] ? g : u);
	dc_cut8(name, nn);
}

int dc_message(JS *j, ECN_MSG *m, char *text, int tcap, const char *my_id, DC_MX *x)
{
	return dc_message_q(j, m, text, tcap, my_id, x, 0, 0);
}

int dc_message_q(JS *j, ECN_MSG *m, char *text, int tcap, const char *my_id, DC_MX *x,
		 int (*known)(void *u, const char *id), void *ku)
{
	char key[24], content[DC_TEXT], edited[40], ts[40], quote[96], aname[ECN_NAME];
	OUT o;
	char atts[8][40];
	char embeds[3][48];
	char react[12][40];
	int natt = 0, natt_all = 0, nemb = 0, nrea = 0, nstk = 0, saw_ref = 0;
	DC_MX lx;
	if (!x)
		x = &lx;
	memset(x, 0, sizeof *x);
	memset(m, 0, sizeof *m);
	content[0] = edited[0] = ts[0] = quote[0] = aname[0] = 0;
	if (js_peek(j) != '{') {
		js_skip(j);
		return 0;
	}
	j->keep_nl = 1;
	js_obj(j);
	while (js_key(j, key, sizeof key)) {
		if (!strcmp(key, "id"))
			js_str(j, m->id, sizeof m->id);
		else if (!strcmp(key, "channel_id"))
			js_str(j, m->chat, sizeof m->chat);
		else if (!strcmp(key, "guild_id"))
			js_str(j, x->guild, sizeof x->guild);
		else if (!strcmp(key, "content"))
			js_str(j, content, sizeof content);
		else if (!strcmp(key, "timestamp"))
			js_str(j, ts, sizeof ts);
		else if (!strcmp(key, "edited_timestamp"))
			js_str(j, edited, sizeof edited);
		else if (!strcmp(key, "type"))
			x->type = (int)js_num(j, 0);
		else if (!strcmp(key, "message_reference") && js_peek(j) == '{') {
			/* a reply's (or a forward's) pointer: the message it answers, by its id */
			char k2[16], ref[DC_SNOW];
			ref[0] = 0;
			js_obj(j);
			while (js_key(j, k2, sizeof k2)) {
				if (!strcmp(k2, "message_id"))
					js_str(j, ref, sizeof ref);
				else
					js_skip(j);
			}
			if (!j->bad)
				dc_copy(x->reply, (int)sizeof x->reply, ref);
		}
		else if (!strcmp(key, "author")) {
			int bot[1] = { 0 };
			user_obj(j, aname, sizeof aname, x->author, bot);
			x->bot = bot[0];
		} else if (!strcmp(key, "referenced_message")) {
			/* a reply: the message it answers, as one line */
			if (js_peek(j) == '{') {
				char k2[24], rc[DC_TEXT], rn[ECN_NAME];
				int n;
				rc[0] = rn[0] = 0;
				saw_ref = 1;
				js_obj(j);
				while (js_key(j, k2, sizeof k2)) {
					if (!strcmp(k2, "author"))
						user_obj(j, rn, sizeof rn, 0, 0);
					else if (!strcmp(k2, "content"))
						js_str(j, rc, sizeof rc);
					else
						js_skip(j);
				}
				for (n = 0; rc[n]; n++)
					if (rc[n] == '\n')
						rc[n] = ' ';
				if (strlen(rc) > 40) {
					rc[40] = 0;
					dc_cut8(rc, 41);
					strcat(rc, "...");
				}
				snprintf(quote, sizeof quote, "[re %.30s: %.52s]", rn[0] ? rn : "?", rc);
			} else {
				js_skip(j);
				saw_ref = 1;
				snprintf(quote, sizeof quote, "[re a message]");	/* (deleted, or not sent with it) */
			}
		} else if (!strcmp(key, "attachments")) {
			if (js_peek(j) == '[') {
				js_arr(j);
				while (js_item(j)) {
					char fn[40];
					fn[0] = 0;
					if (js_peek(j) == '{') {
						char k2[24];
						js_obj(j);
						while (js_key(j, k2, sizeof k2)) {
							if (!strcmp(k2, "filename"))
								js_str(j, fn, sizeof fn);
							else
								js_skip(j);
						}
					} else
						js_skip(j);
					natt_all++;
					if (natt < 8)
						dc_copy(atts[natt++], (int)sizeof atts[0], fn[0] ? fn : "file");
				}
			} else
				js_skip(j);
		} else if (!strcmp(key, "embeds")) {
			if (js_peek(j) == '[') {
				js_arr(j);
				while (js_item(j)) {
					char t[40];
					t[0] = 0;
					if (js_peek(j) == '{') {
						char k2[24];
						js_obj(j);
						while (js_key(j, k2, sizeof k2)) {
							if (!strcmp(k2, "title"))
								js_str(j, t, sizeof t);
							else
								js_skip(j);
						}
					} else
						js_skip(j);
					if (nemb < 3)
						dc_copy(embeds[nemb++], (int)sizeof embeds[0], t);
				}
			} else
				js_skip(j);
		} else if (!strcmp(key, "sticker_items")) {
			if (js_peek(j) == '[') {
				js_arr(j);
				while (js_item(j)) {
					js_skip(j);
					nstk++;
				}
			} else
				js_skip(j);
		} else if (!strcmp(key, "reactions")) {
			if (js_peek(j) == '[') {
				js_arr(j);
				while (js_item(j)) {
					char nm[28];
					long cnt = 0;
					nm[0] = 0;
					if (js_peek(j) == '{') {
						char k2[24];
						js_obj(j);
						while (js_key(j, k2, sizeof k2)) {
							if (!strcmp(k2, "count"))
								cnt = js_num(j, 0);
							else if (!strcmp(k2, "emoji") && js_peek(j) == '{') {
								char k3[16], en[28];
								int has_id = 0;
								en[0] = 0;
								js_obj(j);
								while (js_key(j, k3, sizeof k3)) {
									if (!strcmp(k3, "name"))
										js_str(j, en, sizeof en);
									else if (!strcmp(k3, "id")) {
										has_id = js_peek(j) == '"';
										js_skip(j);
									} else
										js_skip(j);
								}
								if (has_id)
									snprintf(nm, sizeof nm, ":%.24s:", en);	/* a server's own emoji: its name */
								else
									dc_copy(nm, (int)sizeof nm, en);
							} else
								js_skip(j);
						}
					} else
						js_skip(j);
					if (nrea < 12)
						snprintf(react[nrea++], sizeof react[0], "%s %ld", nm, cnt);
				}
			} else
				js_skip(j);
		} else
			js_skip(j);
	}
	j->keep_nl = 0;
	if (j->bad)
		return 0;

	o.t = text, o.k = 0, o.cap = tcap, o.over = 0;
	text[0] = 0;
	if (x->type != 0 && x->type != 19 && x->type != 20 && x->type != 23) {
		/* a join, a pin, a boost: a line of the server's, not a person's */
		m->flags |= ECN_MSG_SERVICE;
		out_add(&o, "[server notice]");
	} else {
		int i;
		/* the quote as a line of text, unless the core shows the quoted message itself (reply_to) and has it */
		if (saw_ref && !(known && x->reply[0] && known(ku, x->reply)))
			out_line(&o, quote);
		if (content[0])
			out_line(&o, content);
		for (i = 0; i < natt; i++) {
			char b[48];
			snprintf(b, sizeof b, "[%.40s]", atts[i]);
			out_line(&o, b);
		}
		if (natt_all > natt) {
			char b[24];
			snprintf(b, sizeof b, "[+%d files]", natt_all - natt);
			out_line(&o, b);
		}
		for (i = 0; i < nemb; i++) {
			char b[64];
			snprintf(b, sizeof b, embeds[i][0] ? "[embed: %.48s]" : "[embed]", embeds[i]);
			out_line(&o, b);
		}
		for (i = 0; i < nstk; i++)
			out_line(&o, "[sticker]");
		if (nrea) {
			char b[12 * 42];
			b[0] = 0;
			for (i = 0; i < nrea; i++) {
				strcat(b, i ? " [" : "[");
				strcat(b, react[i]);
				strcat(b, "]");
			}
			out_line(&o, b);
		}
		if (!text[0])
			out_add(&o, "[no text: the bot may not read this channel's messages]");
	}
	m->text = text;
	m->kind = ECN_KIND_TEXT;
	if (x->reply[0] && (x->type == 19 || x->type == 0))
		dc_copy(m->reply_to, (int)sizeof m->reply_to, x->reply);
	m->time = dc_time(ts);
	if (edited[0])
		m->flags |= ECN_MSG_EDITED;
	dc_copy(m->sender, (int)sizeof m->sender, aname);
	if (my_id && my_id[0] && !strcmp(x->author, my_id)) {
		m->flags |= ECN_MSG_OUT;
		m->sender[0] = 0;
	}
	return 1;
}
