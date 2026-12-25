/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/* gw_wire.c - the lines of docs/GATEWAY-PROTOCOL.md: fields, escapes, small conversions. See gw.h. */
#include <string.h>
#include "gw.h"

int gw_split(char *line, char **f, int max)
{
	int n = 0;
	char *p = line;
	while (n < max) {
		f[n++] = p;
		p = strchr(p, '\t');
		if (!p)
			break;
		*p++ = 0;
	}
	return n;
}

void gw_unesc(char *s)
{
	char *d = s;
	while (*s) {
		if (*s == '\\' && s[1]) {
			s++;
			*d++ = *s == 't' ? '\t' : *s == 'n' ? '\n' : *s == 'r' ? '\r' : *s;
			s++;
		} else
			*d++ = *s++;
	}
	*d = 0;
}

int gw_esc(char *d, int cap, const char *s)
{
	int k = 0;
	for (; *s; s++) {
		char c = *s, e = 0;
		if (c == '\\')
			e = '\\';
		else if (c == '\t')
			e = 't';
		else if (c == '\n')
			e = 'n';
		else if (c == '\r')
			e = 'r';
		if (k + (e ? 2 : 1) >= cap)
			return -1;
		if (e) {
			d[k++] = '\\';
			d[k++] = e;
		} else
			d[k++] = c;
	}
	d[k] = 0;
	return k;
}

int gw_none(const char *s)
{
	return !s[0] || (s[0] == '-' && !s[1]);
}

void gw_copy(char *d, int n, const char *s)
{
	int k = (int)strlen(s);
	if (n <= 0)
		return;
	if (k >= n) {
		k = n - 1;
		while (k > 0 && ((unsigned char)s[k] & 0xC0) == 0x80)	/* not in the middle of a character */
			k--;
	}
	memcpy(d, s, (size_t)k);
	d[k] = 0;
}

long gw_num(const char *s)
{
	long v = 0;
	while (*s >= '0' && *s <= '9') {
		if (v < 214748364L)
			v = v * 10 + (*s - '0');
		s++;
	}
	return v;
}

int gw_wxh(const char *s, int *w, int *h)
{
	const char *x = strchr(s, 'x');
	if (!x || x == s || x[1] < '0' || x[1] > '9' || *s < '0' || *s > '9')
		return 0;
	*w = (int)gw_num(s);
	*h = (int)gw_num(x + 1);
	return 1;
}

void gw_hex(const unsigned char *b, int n, char *out)
{
	static const char x[] = "0123456789abcdef";
	int i;
	for (i = 0; i < n; i++) {
		out[2 * i] = x[b[i] >> 4];
		out[2 * i + 1] = x[b[i] & 15];
	}
	out[2 * n] = 0;
}

int gw_secret(const char *typed, char out[17])
{
	static const char alpha[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
	int k = 0;
	out[0] = 0;
	for (; *typed; typed++) {
		char c = *typed;
		if (c == ' ' || c == '-' || c == '\t')
			continue;
		if (c >= 'a' && c <= 'z')
			c = (char)(c - 32);
		if (c == 'O')
			c = '0';
		else if (c == 'I' || c == 'L')
			c = '1';
		if (!c || !strchr(alpha, c) || k >= 16) {
			out[0] = 0;
			return 0;
		}
		out[k++] = c;
	}
	if (k != 16) {
		out[0] = 0;
		return 0;
	}
	out[16] = 0;
	return 1;
}

void gw_addr(const char *s, char *host, int hn, int *port, int dflt)
{
	const char *c = strchr(s, ':');
	int k = c ? (int)(c - s) : (int)strlen(s);
	long p = c ? gw_num(c + 1) : 0;
	if (k >= hn)
		k = hn - 1;
	memcpy(host, s, (size_t)k);
	host[k] = 0;
	*port = p > 0 && p < 65536 ? (int)p : dflt;
}
