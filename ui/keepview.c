/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/* keepview.c - see keepview.h */
#include <string.h>
#include "keepview.h"

/* a code or id: letters, digits, '-' and '_' only, up to size - 1 (spaces and a line's end after it
   are let go); copied to out, which is empty when s is not one */
static void plain(char *out, short size, const char *s)
{
	short n = 0, e = (short)strlen(s);
	while (e > 0 && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n'))
		e--;
	for (; n < e; n++) {
		char c = s[n];
		if (n >= size - 1 || !((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
				       c == '-' || c == '_')) {
			out[0] = 0;
			return;
		}
		out[n] = c;
	}
	out[n] = 0;
}

static short key_is(const char *l, const char *name, const char **v)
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

short kv_line(KEEP_VIEW *k, const char *l)
{
	const char *v;
	if (key_is(l, "LAST_SERVICE", &v))
		plain(k->svc, KV_SVC, v);
	else if (key_is(l, "LAST_CHANNEL", &v))
		plain(k->chan, KV_ID, v);
	else
		return 0;
	return 1;
}

short kv_value(const KEEP_VIEW *k, short n, char *name, char *v, short vn, const char **note)
{
	const char *s = n == 0 ? k->svc : k->chan;
	short i;
	if (n < 0 || n >= KV_KEYS)
		return -1;
	strcpy(name, n == 0 ? "LAST_SERVICE" : "LAST_CHANNEL");
	for (i = 0; s[i] && i < vn - 1; i++)
		v[i] = s[i];
	v[i] = 0;
	*note = n == 0 ? "the service shown at the last switch or quit (a code); the next start opens there when it is on"
		       : "the channel open in a service with servers (its id); the next start opens it when it is still there";
	return s[0] != 0;
}

short kv_service(const KEEP_VIEW *k, const char *const *names, const short *on, short n)
{
	short i;
	if (!k->svc[0])
		return -1;
	for (i = 0; i < n; i++)
		if (on[i] && !strcmp(names[i], k->svc))
			return i;
	return -1;
}

void kv_set_service(KEEP_VIEW *k, const char *name)
{
	plain(k->svc, KV_SVC, name);
}

void kv_set_chan(KEEP_VIEW *k, const char *id)
{
	plain(k->chan, KV_ID, id);
}

short kv_is_chan(const KEEP_VIEW *k, const char *id)
{
	return k->chan[0] && !strcmp(k->chan, id);
}
