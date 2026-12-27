/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/* tg_chats.c - Telegram's peers and its dialogs as chat-list rows (tg_chats.h) */
#include <stdlib.h>
#include <string.h>
#include "tg_chats.h"
#include "tl_gen.h"

#define VECTOR 0x1cb5c415UL

int tg_peers_init(TG_PEERS *ps, int max)
{
	/* not cleared: each peer is when it is put in (put); 800 cleared at
	   the start were some 10 ms of a stock Falcon's */
	ps->p = malloc((size_t)max * sizeof *ps->p);
	ps->n = 0;
	ps->max = ps->p ? max : 0;
	return ps->p ? 0 : -1;
}

void tg_peers_free(TG_PEERS *ps)
{
	free(ps->p);
	ps->p = 0;
	ps->n = ps->max = 0;
}

TG_PEER *tg_peer(TG_PEERS *ps, char kind, uint64_t id)
{
	int i;
	char k = kind == 'b' ? 's' : kind;	/* a channel and a supergroup share the numbers */
	for (i = 0; i < ps->n; i++) {
		char pk = ps->p[i].kind == 'b' ? 's' : ps->p[i].kind;
		if (ps->p[i].id == id && pk == k)
			return &ps->p[i];
	}
	return 0;
}

static TG_PEER *put(TG_PEERS *ps, char kind, uint64_t id)
{
	TG_PEER *p = tg_peer(ps, kind, id);
	ps->last_kind = kind == 'b' ? 's' : kind;
	ps->last_id = id;
	if (p)
		return p;
	if (ps->n == ps->max)		/* full: the oldest goes (the table is a cache) */
		memmove(ps->p, ps->p + 1, sizeof *ps->p * (size_t)--ps->n);
	p = &ps->p[ps->n++];
	memset(p, 0, sizeof *p);
	p->kind = kind;
	p->id = id;
	return p;
}

/* UTF-8 copied, cut at a character's start so no half character is left */
static void copy_utf8(char *out, size_t max, const char *s, size_t n)
{
	size_t k = n < max - 1 ? n : max - 1;
	while (k && k < n && ((unsigned char)s[k] & 0xc0) == 0x80)
		k--;
	memcpy(out, s, k);
	out[k] = 0;
}

static void read_string(TLR *r, char *out, size_t max)
{
	uint32_t n;
	const uint8_t *s = tlr_bytes(r, &n);
	out[0] = 0;
	if (s)
		copy_utf8(out, max, (const char *)s, n);
}

/* a UserProfilePhoto or ChatPhoto (type) read at the object o's field k: its photo_id and data centre into p
   (0 for an empty one); 0, or -1 when it doesn't fit */
static int read_photo(TLOBJ *o, TLR *r, int type, TG_PEER *p)
{
	TLOBJ ph;
	p->photo = 0;
	p->pdc = 0;
	if (tl_open(&ph, r, type))
		return -1;
	if (ph.ctor == (type == TLT_ChatPhoto ? TLC_chatPhoto : TLC_userProfilePhoto)) {
		if (type == TLT_ChatPhoto) {
			tl_field(&ph, TLF_chatPhoto_photo_id);
			p->photo = tlr_long(r);
			tl_took(&ph);
			tl_field(&ph, TLF_chatPhoto_dc_id);
		} else {
			tl_field(&ph, TLF_userProfilePhoto_photo_id);
			p->photo = tlr_long(r);
			tl_took(&ph);
			tl_field(&ph, TLF_userProfilePhoto_dc_id);
		}
		p->pdc = (unsigned char)tlr_int(r);
		tl_took(&ph);
	}
	if (tl_close(&ph))
		return -1;
	tl_took(o);
	return 0;
}

/* one User into the table: 0, or -1 when it doesn't fit */
static int read_user(TG_PEERS *ps, TLR *r)
{
	TLOBJ o;
	TG_PEER *p;
	uint64_t id;
	int self, min;
	if (tl_open(&o, r, TLT_User))
		return -1;
	if (o.ctor != TLC_user)
		return tl_close(&o);
	self = tl_field(&o, TLF_user_self);
	min = tl_field(&o, TLF_user_min);
	tl_field(&o, TLF_user_id);
	id = tlr_long(r);
	tl_took(&o);
	p = put(ps, 'u', id);
	p->self = (char)self;
	if (tl_field(&o, TLF_user_access_hash)) {
		p->hash = tlr_long(r);
		tl_took(&o);
	}
	if (tl_field(&o, TLF_user_first_name)) {
		read_string(r, p->name, sizeof p->name);
		tl_took(&o);
	}
	if (tl_field(&o, TLF_user_last_name)) {
		char last[ECN_NAME];
		size_t k = strlen(p->name);
		read_string(r, last, sizeof last);
		tl_took(&o);
		if (last[0] && k + 1 < sizeof p->name) {
			if (k)
				p->name[k++] = ' ';
			copy_utf8(p->name + k, sizeof p->name - k, last, strlen(last));
		}
	}
	if (!p->name[0])
		strcpy(p->name, "Deleted account");
	if (tl_field(&o, TLF_user_photo)) {
		if (read_photo(&o, r, TLT_UserProfilePhoto, p))
			return -1;
	} else if (!min)			/* (a min user's photo is only a hint: kept if it has none) */
		p->photo = 0;
	return tl_close(&o);
}

/* the row's picture version: the profile photo's id as text, "" none */
static void peer_icon(const TG_PEER *p, ECN_CHAT *row)
{
	row->icon[0] = 0;
	if (p && p->photo) {
		char t[ECN_ID];
		tg_chat_id('#', p->photo, t);
		strcpy(row->icon, t + 1);
	}
}

/* one Chat into the table: 0, or -1 when it doesn't fit */
static int read_chat(TG_PEERS *ps, TLR *r)
{
	TLOBJ o;
	TG_PEER *p = 0;
	if (tl_open(&o, r, TLT_Chat))
		return -1;
	if (o.ctor == TLC_chat) {
		tl_field(&o, TLF_chat_id);
		p = put(ps, 'g', tlr_long(r));
		tl_took(&o);
		tl_field(&o, TLF_chat_title);
		read_string(r, p->name, sizeof p->name);
		tl_took(&o);
		tl_field(&o, TLF_chat_photo);
		if (read_photo(&o, r, TLT_ChatPhoto, p))
			return -1;
	} else if (o.ctor == TLC_channel) {
		int creator = tl_field(&o, TLF_channel_creator);
		int broadcast = tl_field(&o, TLF_channel_broadcast);
		/* a min channel (in an update, a forward) has no usable access
		   hash and leaves the account's rights out: what is kept stays */
		int min = tl_field(&o, TLF_channel_min), post = 0;
		uint64_t id;
		tl_field(&o, TLF_channel_id);
		id = tlr_long(r);
		tl_took(&o);
		p = put(ps, broadcast ? 'b' : 's', id);
		p->kind = broadcast ? 'b' : 's';
		if (tl_field(&o, TLF_channel_access_hash)) {
			uint64_t h = tlr_long(r);
			if (!min || !p->hash)
				p->hash = h;
			tl_took(&o);
		}
		tl_field(&o, TLF_channel_title);
		read_string(r, p->name, sizeof p->name);
		tl_took(&o);
		if (tl_field(&o, TLF_channel_photo)) {
			if (read_photo(&o, r, TLT_ChatPhoto, p))
				return -1;
		} else if (!min)
			p->photo = 0;
		if (tl_field(&o, TLF_channel_admin_rights)) {	/* an admin: may post, if its rights say so */
			TLOBJ a;
			if (tl_open(&a, r, TLT_ChatAdminRights))
				return -1;
			post = tl_field(&a, TLF_chatAdminRights_post_messages);
			if (tl_close(&a))
				return -1;
			tl_took(&o);
		}
		if (!min)
			p->post = (char)(creator || post);
	}
	return tl_close(&o);
}

/* a vector's head: its count, checked against the bytes left (every item
   takes 4 or more); 0, or -1 */
static int vector_head(TLR *r, uint32_t *count)
{
	if (tlr_int(r) != VECTOR)
		return -1;
	*count = tlr_int(r);
	if (r->err || *count > (uint32_t)(r->end - r->p) / 4) {
		r->err = 1;
		return -1;
	}
	return 0;
}

int tg_read_users(TG_PEERS *ps, TLR *r)
{
	uint32_t i, count;
	if (vector_head(r, &count))
		return -1;
	for (i = 0; i < count; i++)
		if (read_user(ps, r))
			return -1;
	return r->err ? -1 : 0;
}

int tg_read_chats(TG_PEERS *ps, TLR *r)
{
	uint32_t i, count;
	if (vector_head(r, &count))
		return -1;
	for (i = 0; i < count; i++)
		if (read_chat(ps, r))
			return -1;
	return r->err ? -1 : 0;
}

static const char hex_digits[] = "0123456789";

void tg_chat_id(char kind, uint64_t id, char out[ECN_ID])
{
	char d[24];
	int k = 0, i = 0;
	uint32_t hi = (uint32_t)(id >> 32), lo = (uint32_t)id;
	/* the digits from 32-bit divisions: a 64-bit one is common's ll64.c on the Atari (the cross
	   compiler's libgcc has the 68020's divu.l, a trap on a 68060 and an illegal instruction on a
	   68000), 64 shifts and subtracts a digit; a chat's id is formatted for every row and message */
	if (!hi) {
		do {
			d[k++] = hex_digits[lo % 10];
			lo /= 10;
		} while (lo);
	} else {
		do {
			uint32_t r = hi % 10, t, q;
			hi /= 10;
			t = r << 16 | lo >> 16;		/* (r:lo) / 10 in two 16-bit steps: r < 10, so no step overflows */
			q = t / 10;
			t = t % 10 << 16 | (lo & 0xFFFF);
			lo = q << 16 | t / 10;
			d[k++] = hex_digits[t % 10];
		} while (hi | lo);
	}
	out[i++] = kind;
	while (k)
		out[i++] = d[--k];
	out[i] = 0;
}

int tg_chat_parse(const char *s, char *kind, uint64_t *id)
{
	uint64_t v = 0;
	if (!s[0] || !strchr("ugs", s[0]) || !s[1])
		return -1;
	*kind = s[0];
	for (s++; *s; s++) {
		if (*s < '0' || *s > '9')
			return -1;
		v = v * 10 + (uint64_t)(*s - '0');
	}
	*id = v;
	return 0;
}

/* a Peer: its kind and id; 0, or -1 */
static int read_peer(TLR *r, char *kind, uint64_t *id)
{
	TLOBJ o;
	if (tl_open(&o, r, TLT_Peer))
		return -1;
	*kind = o.ctor == TLC_peerUser ? 'u' : o.ctor == TLC_peerChat ? 'g' : 's';
	tl_field(&o, 0);
	*id = tlr_long(r);
	tl_took(&o);
	return tl_close(&o);
}

/* one Message, as much as a chat-list row needs: 1 and *l filled, 0 for
   one left out, -1 when it doesn't fit */
static int read_last(TLR *r, TG_LAST *l)
{
	TLOBJ o;
	int n = 0;
	if (tl_open(&o, r, TLT_Message))
		return -1;
	if (o.ctor == TLC_message) {
		memset(l, 0, sizeof *l);
		l->out = tl_field(&o, TLF_message_out);
		tl_field(&o, TLF_message_id);
		l->id = tlr_int(r);
		tl_took(&o);
		if (tl_field(&o, TLF_message_from_id)) {
			if (read_peer(r, &l->from_kind, &l->from))
				return -1;
			tl_took(&o);
		}
		tl_field(&o, TLF_message_peer_id);
		if (read_peer(r, &l->kind, &l->peer))
			return -1;
		tl_took(&o);
		tl_field(&o, TLF_message_date);
		l->date = (int32_t)tlr_int(r);
		tl_took(&o);
		tl_field(&o, TLF_message_message);
		read_string(r, l->text, sizeof l->text);
		tl_took(&o);
		if (tl_field(&o, TLF_message_media)) {
			TLR t = *r;
			uint32_t media = tlr_int(&t);
			if (!l->text[0])
				strcpy(l->text, media == (uint32_t)TL_messageMediaPhoto ? "[Photo]" : "[Attachment]");
		}
		n = 1;
	} else if (o.ctor == TLC_messageService) {
		memset(l, 0, sizeof *l);
		l->out = tl_field(&o, TLF_messageService_out);
		tl_field(&o, TLF_messageService_id);
		l->id = tlr_int(r);
		tl_took(&o);
		tl_field(&o, TLF_messageService_peer_id);
		if (read_peer(r, &l->kind, &l->peer))
			return -1;
		tl_took(&o);
		tl_field(&o, TLF_messageService_date);
		l->date = (int32_t)tlr_int(r);
		tl_took(&o);
		strcpy(l->text, "[A change to the chat]");
		n = 1;
	}
	return tl_close(&o) ? -1 : n;
}

/* one Dialog: 1 and *g filled, 0 for one left out (a folder), -1 when it
   doesn't fit */
static int read_dialog(TLR *d, int64_t now, TG_DLG *g)
{
	TLOBJ o, ns;
	if (tl_open(&o, d, TLT_Dialog))
		return -1;
	if (o.ctor != TLC_dialog)
		return tl_close(&o) ? -1 : 0;
	memset(g, 0, sizeof *g);
	if (tl_field(&o, TLF_dialog_pinned))
		g->flags |= ECN_CHAT_PINNED;
	tl_field(&o, TLF_dialog_peer);
	if (read_peer(d, &g->kind, &g->id))
		return -1;
	tl_took(&o);
	tl_field(&o, TLF_dialog_top_message);
	g->top = tlr_int(d);
	tl_took(&o);
	tl_field(&o, TLF_dialog_unread_count);
	g->unread = (int)tlr_int(d);
	tl_took(&o);
	tl_field(&o, TLF_dialog_notify_settings);	/* muted: until a time still to come */
	if (tl_open(&ns, d, TLT_PeerNotifySettings))
		return -1;
	if (ns.ctor == TLC_peerNotifySettings && tl_field(&ns, TLF_peerNotifySettings_mute_until)) {
		int64_t until = (int32_t)tlr_int(d);
		tl_took(&ns);
		if (until > now)
			g->flags |= ECN_CHAT_MUTED;
	}
	if (tl_close(&ns))
		return -1;
	tl_took(&o);
	return tl_close(&o) ? -1 : 1;
}

static void first_line(char *s)
{
	for (; *s; s++)
		if (*s == '\n' || *s == '\r') {
			*s = 0;
			return;
		}
}

/* a dialog's top message among those the answer brought: its index, or nlast */
static int top_of(const TG_DLG *g, const TG_LAST *last, int nlast)
{
	int k;
	for (k = 0; k < nlast; k++)
		if (last[k].id == g->top && last[k].peer == g->id && last[k].kind == g->kind)
			break;
	return k;
}

/* the answer's page (ps->page): whether it is the whole list, and where the
   next page starts, once its chats and users are in (their access hashes) */
static void page_read(TG_PEERS *ps, const TG_JOB *j)
{
	TG_PAGE *pg = &ps->page;
	int i, k, at = -1;
	memset(pg, 0, sizeof *pg);
	pg->ready = 1;
	pg->slice = j->count >= 0;
	pg->count = j->count;
	pg->dialogs = j->ndlgs;
	/* the last dialog in Telegram's order that isn't pinned and whose top
	   message came (its date is the offset); only pinned ones: the last */
	for (i = j->ndlg - 1; i >= 0 && at < 0; i--)
		if (!(j->dlg[i].flags & ECN_CHAT_PINNED) && top_of(&j->dlg[i], j->last, j->nlast) < j->nlast)
			at = i;
	for (i = j->ndlg - 1; i >= 0 && at < 0; i--)
		if (top_of(&j->dlg[i], j->last, j->nlast) < j->nlast)
			at = i;
	if (at < 0)
		return;
	k = top_of(&j->dlg[at], j->last, j->nlast);
	pg->date = j->last[k].date;
	pg->id = j->dlg[at].top;
	pg->kind = j->dlg[at].kind;
	pg->peer = j->dlg[at].id;
	if (pg->kind != 'g') {		/* a user's or a channel's InputPeer needs its access hash */
		TG_PEER *p = tg_peer(ps, pg->kind, pg->peer);
		if (!p)
			return;
		pg->hash = p->hash;
	}
	pg->have = 1;
}

/* a dialog as a chat-list row, once the users, chats and last messages are
   in: 1 and *row filled */
static int dialog_row(TG_PEERS *ps, const TG_DLG *g, TG_LAST *last, int nlast, ECN_CHAT *row)
{
	TG_PEER *p;
	int k = top_of(g, last, nlast), channel;
	p = tg_peer(ps, g->kind, g->id);
	channel = p && p->kind == 'b';
	memset(row, 0, sizeof *row);
	row->flags = g->flags;
	row->unread = g->unread;
	tg_chat_id(g->kind, g->id, row->id);
	strcpy(row->title, p ? p->name : "?");
	peer_icon(p, row);
	if (channel)			/* posts, no senders; written in only by its admins */
		row->flags |= ECN_CHAT_CHANNEL | (p->post ? 0 : ECN_CHAT_READONLY);
	else if (g->kind != 'u')
		row->flags |= ECN_CHAT_GROUP | (g->kind == 's' ? ECN_CHAT_SUPER : 0);
	if (k < nlast) {
		TG_LAST *l = &last[k];
		TG_PEER *from = l->from_kind == 'u' ? tg_peer(ps, 'u', l->from) : 0;
		char name[ECN_NAME];
		row->time = l->date;
		first_line(l->text);
		name[0] = 0;
		if (channel)
			;		/* the channel's own post: no name before it */
		else if (l->out)
			strcpy(name, "You");
		else if (g->kind != 'u' && from)
			copy_utf8(name, sizeof name, from->name, strcspn(from->name, " "));
		if (name[0]) {
			size_t nk = strlen(name);
			memcpy(row->preview, name, nk);
			row->preview[nk++] = ':';
			row->preview[nk++] = ' ';
			copy_utf8(row->preview + nk, sizeof row->preview - nk, l->text, strlen(l->text));
		} else {
			copy_utf8(row->preview, sizeof row->preview, l->text, strlen(l->text));
		}
	}
	return 1;
}

/* the rank of a photo size's letter for each use: the chat wants 'm' (320
   px), the viewer 'x' (800); a size bigger than the one wanted ranks below
   every smaller one, so a phone's 'y' or 'w' is taken only when nothing
   else is there */
static int size_rank(char t, char want)
{
	static const char order[] = "smxyw";	/* 100, 320, 800, 1280, 2560 px */
	const char *pt = strchr(order, t), *pw = strchr(order, want);
	int a, b;
	if (!t || !pt)
		return -1;
	a = (int)(pt - order), b = (int)(pw - order);
	return a <= b ? 10 + a : 10 - a;
}

/* one PhotoSize: its letter, size and bytes; 0 for one with no file (a
   stripped or cached thumbnail), -1 when it doesn't fit */
static int read_size(TLR *r, char *type, int *w, int *h, uint32_t *bytes, TG_PHOTO *ph)
{
	TLOBJ o;
	char t[4];
	*type = 0;
	if (tl_open(&o, r, TLT_PhotoSize))
		return -1;
	if (o.ctor == TLC_photoStrippedSize) {
		tl_field(&o, TLF_photoStrippedSize_bytes);
		ph->strip = tlr_bytes(r, &ph->striplen);
		tl_took(&o);
	} else if (o.ctor == TLC_photoSize) {
		tl_field(&o, TLF_photoSize_type);
		tlr_string(r, t, sizeof t);
		tl_took(&o);
		*type = t[1] ? 0 : t[0];
		tl_field(&o, TLF_photoSize_w);
		*w = (int)tlr_int(r);
		tl_took(&o);
		tl_field(&o, TLF_photoSize_h);
		*h = (int)tlr_int(r);
		tl_took(&o);
		tl_field(&o, TLF_photoSize_size);
		*bytes = tlr_int(r);
		tl_took(&o);
	} else if (o.ctor == TLC_photoSizeProgressive) {
		uint32_t n, i;
		tl_field(&o, TLF_photoSizeProgressive_type);
		tlr_string(r, t, sizeof t);
		tl_took(&o);
		*type = t[1] ? 0 : t[0];
		tl_field(&o, TLF_photoSizeProgressive_w);
		*w = (int)tlr_int(r);
		tl_took(&o);
		tl_field(&o, TLF_photoSizeProgressive_h);
		*h = (int)tlr_int(r);
		tl_took(&o);
		tl_field(&o, TLF_photoSizeProgressive_sizes);
		if (tlr_int(r) != VECTOR)
			return -1;
		n = tlr_int(r);
		if (n > 64 || r->err)
			return -1;
		*bytes = 0;
		for (i = 0; i < n; i++)
			*bytes = tlr_int(r);	/* the last is the whole file */
		tl_took(&o);
	}
	if (tl_close(&o) || r->err)
		return -1;
	return *type ? 1 : 0;
}

/* messageMediaPhoto: the photo's file and its two sizes (ph->id 0 for an
   empty or expired one); 0, or -1 when it doesn't fit */
static int read_media_photo(TLR *r, TG_PHOTO *ph)
{
	TLOBJ o, p;
	uint32_t i, n;
	int best[2] = { -100, -100 };
	memset(ph, 0, sizeof *ph);
	if (tl_open(&o, r, TLT_MessageMedia))
		return -1;
	if (o.ctor == TLC_messageMediaPhoto && tl_field(&o, TLF_messageMediaPhoto_photo)) {
		if (tl_open(&p, r, TLT_Photo))
			return -1;
		if (p.ctor == TLC_photo) {
			tl_field(&p, TLF_photo_id);
			ph->id = tlr_long(r);
			tl_took(&p);
			tl_field(&p, TLF_photo_access_hash);
			ph->hash = tlr_long(r);
			tl_took(&p);
			tl_field(&p, TLF_photo_file_reference);
			ph->ref = tlr_bytes(r, &ph->reflen);
			tl_took(&p);
			tl_field(&p, TLF_photo_sizes);
			if (tlr_int(r) != VECTOR)
				return -1;
			n = tlr_int(r);
			if (n > 32 || r->err)
				return -1;
			for (i = 0; i < n; i++) {
				char t;
				int w = 0, h = 0, k, rank;
				uint32_t b = 0;
				if ((k = read_size(r, &t, &w, &h, &b, ph)) < 0)
					return -1;
				if (!k)
					continue;
				for (k = 0; k < 2; k++) {
					rank = size_rank(t, k ? 'x' : 'm');
					if (rank > best[k]) {
						best[k] = rank;
						ph->type[k] = t, ph->w[k] = w, ph->h[k] = h, ph->bytes[k] = b;
					}
				}
			}
			tl_took(&p);
			tl_field(&p, TLF_photo_dc_id);
			ph->dc = (int)tlr_int(r);
			tl_took(&p);
			if (!ph->type[0] || ph->reflen > TG_FREF)
				ph->id = 0;	/* nothing EChat can fetch */
		}
		if (tl_close(&p))
			return -1;
		tl_took(&o);
	}
	return tl_close(&o) || r->err ? -1 : 0;
}

/* a document's kind from its attributes: a sticker, a GIF, a video, audio, or a file */
static const char *document_name(TLR *r, int voice, int round, int video)
{
	TLOBJ o, a;
	const char *what = voice ? "Voice message" : round ? "Video message" : video ? "Video" : "File";
	uint32_t i, n;
	if (tl_open(&o, r, TLT_Document))
		return 0;
	if (o.ctor == TLC_document && tl_field(&o, TLF_document_attributes)) {
		if (tlr_int(r) != VECTOR)
			return 0;
		n = tlr_int(r);
		if (n > 32 || r->err)
			return 0;
		for (i = 0; i < n; i++) {
			if (tl_open(&a, r, TLT_DocumentAttribute))
				return 0;
			if (!voice && !round) {
				if (a.ctor == TLC_documentAttributeSticker)
					what = "Sticker";
				else if (a.ctor == TLC_documentAttributeAnimated)
					what = "GIF";
				else if (a.ctor == TLC_documentAttributeVideo && strcmp(what, "Sticker") && strcmp(what, "GIF"))
					what = "Video";
				else if (a.ctor == TLC_documentAttributeAudio && !strcmp(what, "File"))
					what = "Audio";
			}
			if (tl_close(&a))
				return 0;
		}
		tl_took(&o);
	}
	return tl_close(&o) ? 0 : what;
}

/* a MessageMedia other than a photo: the name EChat shows in its place
   (0 for a link's preview or none, whose text is the message; 0 and r->err
   set when it doesn't fit) */
static const char *media_name(TLR *r)
{
	TLOBJ o;
	const char *what = 0;
	if (tl_open(&o, r, TLT_MessageMedia))
		return 0;
	switch (o.ctor) {
	case TLC_messageMediaDocument: {
		int video = tl_field(&o, TLF_messageMediaDocument_video);	/* fields in order */
		int round = tl_field(&o, TLF_messageMediaDocument_round);
		int voice = tl_field(&o, TLF_messageMediaDocument_voice);
		what = "File";
		if (tl_field(&o, TLF_messageMediaDocument_document)) {
			what = document_name(r, voice, round, video);
			if (!what) {
				r->err = 1;
				return 0;
			}
			tl_took(&o);
		}
		break;
	}
	case TLC_messageMediaGeo: case TLC_messageMediaGeoLive: case TLC_messageMediaVenue:
		what = "Location";
		break;
	case TLC_messageMediaContact:
		what = "Contact";
		break;
	case TLC_messageMediaPoll:
		what = "Poll";
		break;
	case TLC_messageMediaEmpty: case TLC_messageMediaWebPage:
		break;
	default:
		what = "Attachment";
		break;
	}
	if (tl_close(&o)) {
		r->err = 1;
		return 0;
	}
	return what;
}

int tg_read_message(TLR *r, TG_MSG *m)
{
	TLOBJ o;
	uint32_t n;
	memset(m, 0, sizeof *m);
	if (tl_open(&o, r, TLT_Message))
		return -1;
	if (o.ctor == TLC_message) {
		m->out = tl_field(&o, TLF_message_out);
		tl_field(&o, TLF_message_id);
		m->id = tlr_int(r);
		tl_took(&o);
		if (tl_field(&o, TLF_message_from_id)) {
			if (read_peer(r, &m->from_kind, &m->from))
				return -1;
			tl_took(&o);
		}
		tl_field(&o, TLF_message_peer_id);
		if (read_peer(r, &m->kind, &m->peer))
			return -1;
		tl_took(&o);
		if (tl_field(&o, TLF_message_reply_to)) {
			TLOBJ h;
			if (tl_open(&h, r, TLT_MessageReplyHeader))
				return -1;
			if (h.ctor == TLC_messageReplyHeader && tl_field(&h, TLF_messageReplyHeader_reply_to_msg_id)) {
				m->reply_to = tlr_int(r);
				tl_took(&h);
			}
			if (tl_close(&h))
				return -1;
			tl_took(&o);
		}
		tl_field(&o, TLF_message_date);
		m->date = (int32_t)tlr_int(r);
		tl_took(&o);
		tl_field(&o, TLF_message_message);
		m->text = (const char *)tlr_bytes(r, &n);
		m->tlen = m->text ? n : 0;
		tl_took(&o);
		if (tl_field(&o, TLF_message_media)) {
			TLR t = *r;
			if (tlr_int(&t) == (uint32_t)TL_messageMediaPhoto) {
				if (read_media_photo(r, &m->ph) < 0)
					return -1;
				m->photo = m->ph.id ? 1 : 2;
				tl_took(&o);
			} else {
				m->what = media_name(r);
				if (!m->what && r->err)
					return -1;
				tl_took(&o);
			}
		}
		if (!m->from_kind && !m->out && m->kind == 'u') {	/* a one-to-one chat: the other side's */
			m->from_kind = 'u';
			m->from = m->peer;
		}
		return tl_close(&o) ? -1 : 1;
	}
	if (o.ctor == TLC_messageService) {
		m->service = 1;
		m->out = tl_field(&o, TLF_messageService_out);
		tl_field(&o, TLF_messageService_id);
		m->id = tlr_int(r);
		tl_took(&o);
		tl_field(&o, TLF_messageService_peer_id);
		if (read_peer(r, &m->kind, &m->peer))
			return -1;
		tl_took(&o);
		tl_field(&o, TLF_messageService_date);
		m->date = (int32_t)tlr_int(r);
		tl_took(&o);
		return tl_close(&o) ? -1 : 1;
	}
	return tl_close(&o) ? -1 : 0;
}

/* ---------------- a big answer read in slices (tg_chats.h) ---------------- */


/* the next part's vector: the outer object moved to field k, its head read */
static int job_vector(TG_JOB *j, int k)
{
	tl_took(&j->o);
	tl_field(&j->o, k);
	if (j->r.err || vector_head(&j->r, &j->left))
		return -1;
	return 0;
}

static int job_fail(TG_JOB *j)
{
	j->phase = TG_JOB_DONE;
	j->err = 1;
	return -1;
}

int tg_job_begin(TG_JOB *j, int what, const uint8_t *data, size_t len, uint8_t *own)
{
	int c;
	memset(j, 0, sizeof *j);
	j->what = what;
	j->own = own;
	tlr_init(&j->r, data, len);
	j->phase = TG_JOB_DONE;
	if (tl_open(&j->o, &j->r, what == TG_JOB_DIALOGS ? TLT_messages_Dialogs :
				  what == TG_JOB_DIFF ? TLT_updates_Difference : TLT_messages_Messages))
		return j->err = 1, -1;
	c = j->o.ctor;
	if (what == TG_JOB_DIFF) {
		if (c == TLC_updates_difference) {
			j->fm = TLF_updates_difference_new_messages, j->fup = TLF_updates_difference_other_updates;
			j->fc = TLF_updates_difference_chats, j->fu = TLF_updates_difference_users;
			j->fst = TLF_updates_difference_state;
		} else if (c == TLC_updates_differenceSlice) {
			j->fm = TLF_updates_differenceSlice_new_messages;
			j->fup = TLF_updates_differenceSlice_other_updates;
			j->fc = TLF_updates_differenceSlice_chats, j->fu = TLF_updates_differenceSlice_users;
			j->fst = TLF_updates_differenceSlice_intermediate_state;
		} else {
			return 0;	/* empty, or too long: the caller reads its fields */
		}
	} else if (what == TG_JOB_DIALOGS) {
		if (c == TLC_messages_dialogs) {
			j->fd = TLF_messages_dialogs_dialogs, j->fm = TLF_messages_dialogs_messages;
			j->fc = TLF_messages_dialogs_chats, j->fu = TLF_messages_dialogs_users;
		} else if (c == TLC_messages_dialogsSlice) {
			j->fd = TLF_messages_dialogsSlice_dialogs, j->fm = TLF_messages_dialogsSlice_messages;
			j->fc = TLF_messages_dialogsSlice_chats, j->fu = TLF_messages_dialogsSlice_users;
			tl_field(&j->o, TLF_messages_dialogsSlice_count);
			j->count = (long)tlr_int(&j->r);
			tl_took(&j->o);
		} else {
			return tl_close(&j->o) ? (j->err = 1, -1) : 0;	/* not modified */
		}
		if (c == TLC_messages_dialogs)
			j->count = -1;
		tl_field(&j->o, j->fd);
		if (j->r.err || vector_head(&j->r, &j->left))
			return job_fail(j);
		j->ndlgs = (int)j->left;
		j->max = j->left < TG_JOB_MAX ? (int)j->left : TG_JOB_MAX;
		j->dlg = malloc(sizeof *j->dlg * (size_t)(j->max ? j->max : 1));
		j->last = malloc(sizeof *j->last * (size_t)(j->max ? j->max : 1));
		if (!j->dlg || !j->last)
			return job_fail(j);
		j->phase = TG_JOB_READ;
		return 1;
	}
	if (what == TG_JOB_DIFF) {
		/* its fields set above */
	} else if (c == TLC_messages_messages) {
		j->fm = TLF_messages_messages_messages, j->fc = TLF_messages_messages_chats;
		j->fu = TLF_messages_messages_users;
	} else if (c == TLC_messages_messagesSlice) {
		j->fm = TLF_messages_messagesSlice_messages, j->fc = TLF_messages_messagesSlice_chats;
		j->fu = TLF_messages_messagesSlice_users;
	} else if (c == TLC_messages_channelMessages) {
		j->fm = TLF_messages_channelMessages_messages, j->fc = TLF_messages_channelMessages_chats;
		j->fu = TLF_messages_channelMessages_users;
	} else {
		return tl_close(&j->o) ? (j->err = 1, -1) : 0;	/* not modified */
	}
	tl_field(&j->o, j->fm);
	if (j->r.err || vector_head(&j->r, &j->left))
		return job_fail(j);
	j->max = j->left < TG_JOB_MAX ? (int)j->left : TG_JOB_MAX;
	j->msg = malloc(sizeof *j->msg * (size_t)(j->max ? j->max : 1));
	if (!j->msg)
		return job_fail(j);
	j->phase = TG_JOB_MSGS;
	return 1;
}

int tg_job_step(TG_JOB *j, TG_PEERS *ps, void (*chat)(void *u, const ECN_CHAT *c),
		void (*msg)(void *u, const TG_MSG *m), void *u)
{
	int k;
	switch (j->phase) {
	case TG_JOB_READ:
		if (!j->left) {
			if (job_vector(j, j->fm))
				return job_fail(j);
			j->phase = TG_JOB_MSGS;
			return 1;
		}
		j->left--;
		{
			TG_DLG g;
			if ((k = read_dialog(&j->r, ps->now, &g)) < 0)
				return job_fail(j);
			if (k && j->ndlg < j->max)
				j->dlg[j->ndlg++] = g;
		}
		return 1;
	case TG_JOB_MSGS:
		if (!j->left) {
			if (j->what == TG_JOB_DIFF) {	/* its other updates: where they are, then each passed over */
				if (job_vector(j, j->fup))
					return job_fail(j);
				j->ups = j->r;
				j->nups = j->left;
				j->phase = TG_JOB_UPDS;
				return 1;
			}
			if (job_vector(j, j->fc))
				return job_fail(j);
			j->phase = TG_JOB_CHATS;
			return 1;
		}
		j->left--;
		if (j->what == TG_JOB_DIALOGS) {
			TG_LAST l;
			if ((k = read_last(&j->r, &l)) < 0)
				return job_fail(j);
			if (k && j->nlast < j->max)
				j->last[j->nlast++] = l;
		} else {
			TG_MSG m;
			if ((k = tg_read_message(&j->r, &m)) < 0)
				return job_fail(j);
			if (k && j->nmsg < j->max)
				j->msg[j->nmsg++] = m;
		}
		return 1;
	case TG_JOB_UPDS:
		if (!j->left) {
			if (job_vector(j, j->fc))
				return job_fail(j);
			j->phase = TG_JOB_CHATS;
			return 1;
		}
		j->left--;
		return tl_skip_type(&j->r, TLT_Update) ? job_fail(j) : 1;
	case TG_JOB_CHATS:
		if (!j->left) {
			if (job_vector(j, j->fu))
				return job_fail(j);
			j->phase = TG_JOB_USERS;
			return 1;
		}
		j->left--;
		return read_chat(ps, &j->r) ? job_fail(j) : 1;
	case TG_JOB_USERS:
		if (!j->left) {
			tl_took(&j->o);
			if (j->what == TG_JOB_DIFF) {	/* its state, read by the caller as the giving out begins */
				TLR st;
				tl_field(&j->o, j->fst);
				st = j->r;
				if (tl_skip_type(&j->r, TLT_updates_State))
					return job_fail(j);
				tl_took(&j->o);
				if (tl_close(&j->o))
					return job_fail(j);
				if (j->state)
					j->state(u, &st);
			} else if (tl_close(&j->o)) {
				return job_fail(j);
			}
			if (j->what == TG_JOB_DIALOGS)
				page_read(ps, j);
			j->phase = TG_JOB_EMIT;
			j->next = 0;
			return 1;
		}
		j->left--;
		return read_user(ps, &j->r) ? job_fail(j) : 1;
	case TG_JOB_EMIT:
		if (j->what == TG_JOB_DIALOGS) {
			ECN_CHAT row;
			if (j->next >= j->ndlg)
				break;
			if (dialog_row(ps, &j->dlg[j->next++], j->last, j->nlast, &row)) {
				chat(u, &row);
				j->rows++;
			}
		} else if (j->next < j->nmsg) {
			msg(u, &j->msg[j->next++]);
			j->rows++;
		} else if (j->what == TG_JOB_DIFF && j->nups) {
			j->nups--;
			if (j->update)
				j->update(u, &j->ups);
			if (j->ups.err)
				return job_fail(j);
		} else {
			break;
		}
		return 1;
	default:
		return j->err ? -1 : 0;
	}
	j->phase = TG_JOB_DONE;
	return 0;
}

void tg_job_free(TG_JOB *j)
{
	free(j->dlg);
	free(j->last);
	free(j->msg);
	free(j->own);
	j->dlg = 0;
	j->last = 0;
	j->msg = 0;
	j->own = 0;
	j->phase = TG_JOB_DONE;
}

/* a job run whole, at once */
static int job_whole(int what, TG_PEERS *ps, TLR *r, void (*chat)(void *u, const ECN_CHAT *c),
		     void (*msg)(void *u, const TG_MSG *m), void *u)
{
	TG_JOB *j = malloc(sizeof *j);
	int k;
	if (!j)
		return -1;
	k = tg_job_begin(j, what, r->p, (size_t)(r->end - r->p), 0);
	while (k > 0)
		k = tg_job_step(j, ps, chat, msg, u);
	k = k < 0 ? -1 : j->rows;
	r->p = j->r.p;
	if (j->r.err)
		r->err = 1;
	tg_job_free(j);
	free(j);
	return k;
}

int tg_read_dialogs(TG_PEERS *ps, TLR *r, void (*emit)(void *u, const ECN_CHAT *c), void *u)
{
	return job_whole(TG_JOB_DIALOGS, ps, r, emit, 0, u);
}

int tg_read_history(TG_PEERS *ps, TLR *r, void (*emit)(void *u, const TG_MSG *m), void *u)
{
	return job_whole(TG_JOB_HISTORY, ps, r, 0, emit, u);
}

int tg_read_chat(TG_PEERS *ps, TLR *r)
{
	if (read_chat(ps, r))
		return -1;
	return 0;
}

int tg_read_peer(TLR *r, char *kind, uint64_t *id)
{
	TLOBJ o;
	int f;
	if (tl_open(&o, r, TLT_Peer))
		return -1;
	if (o.ctor == TLC_peerUser) {
		*kind = 'u';
		f = TLF_peerUser_user_id;
	} else if (o.ctor == TLC_peerChat) {
		*kind = 'g';
		f = TLF_peerChat_chat_id;
	} else {
		*kind = 's';
		f = TLF_peerChannel_channel_id;
	}
	tl_field(&o, f);
	*id = tlr_long(r);
	tl_took(&o);
	return tl_close(&o);
}

int tg_peer_row(TG_PEERS *ps, char kind, uint64_t id, ECN_CHAT *row)
{
	TG_PEER *p = tg_peer(ps, kind, id);
	if (!p)
		return -1;
	memset(row, 0, sizeof *row);
	tg_chat_id(kind == 'b' ? 's' : kind, id, row->id);
	strcpy(row->title, p->name);
	peer_icon(p, row);
	if (p->kind == 'b')
		row->flags = ECN_CHAT_CHANNEL | (p->post ? 0 : ECN_CHAT_READONLY);
	else if (p->kind == 's')
		row->flags = ECN_CHAT_GROUP | ECN_CHAT_SUPER;
	else if (p->kind == 'g')
		row->flags = ECN_CHAT_GROUP;
	return 0;
}
