/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/* The view kept between starts (ui/keepview.c): the INF lines' round trip and the fallbacks. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "keepview.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static const char *const names[] = { "telegram", "discord", "signal" };

/* the lines a save writes for k, as a file: only those it keeps */
static void write_lines(const KEEP_VIEW *k, char *out, int size)
{
	char name[24], v[KV_ID + 4];
	const char *note;
	short n, r;
	out[0] = 0;
	for (n = 0; (r = kv_value(k, n, name, v, sizeof v, &note)) >= 0; n++)
		if (r > 0)
			snprintf(out + strlen(out), size - (int)strlen(out), "%s=%s\r\n", name, v);
}

static void read_lines(KEEP_VIEW *k, const char *text)
{
	char line[128];
	const char *p = text;
	while (*p) {
		int n = 0;
		while (*p && *p != '\r' && *p != '\n' && n < 127)
			line[n++] = *p++;
		line[n] = 0;
		while (*p == '\r' || *p == '\n')
			p++;
		if (n)
			kv_line(k, line);
	}
}

int main(void)
{
	KEEP_VIEW a, b;
	short on[3] = { 1, 1, 1 };
	char text[256];

	/* missing keys: the default */
	memset(&a, 0, sizeof a);
	read_lines(&a, "FONT=System font,0\r\nWINDOW=1,2,3,4\r\n");
	CHECK(kv_service(&a, names, on, 3) == -1);
	CHECK(!kv_is_chan(&a, "1"));
	write_lines(&a, text, sizeof text);
	CHECK(text[0] == 0);			/* nothing kept: no line is added to a file */

	/* the round trip */
	kv_set_service(&a, "discord");
	kv_set_chan(&a, "1234567890123456");
	write_lines(&a, text, sizeof text);
	CHECK(!strcmp(text, "LAST_SERVICE=discord\r\nLAST_CHANNEL=1234567890123456\r\n"));
	memset(&b, 0, sizeof b);
	read_lines(&b, text);
	CHECK(!strcmp(b.svc, "discord") && !strcmp(b.chan, "1234567890123456"));
	CHECK(kv_service(&b, names, on, 3) == 1);
	CHECK(kv_is_chan(&b, "1234567890123456"));

	/* the service switched off: the default */
	on[1] = 0;
	CHECK(kv_service(&b, names, on, 3) == -1);
	on[1] = 1;

	/* a service this build doesn't have */
	kv_set_service(&b, "matrix");
	CHECK(kv_service(&b, names, on, 3) == -1);

	/* a stale channel (the server left, the channel deleted): it is never found among other ids */
	CHECK(!kv_is_chan(&b, "1234567890123457"));
	CHECK(!kv_is_chan(&b, ""));
	CHECK(!kv_is_chan(&b, "123456789012345"));

	/* keys in any case, spaces around, the later line wins */
	memset(&b, 0, sizeof b);
	read_lines(&b, "last_service = telegram\r\nLast_Channel=5\r\nLAST_CHANNEL = 6  \r\n");
	CHECK(!strcmp(b.svc, "telegram") && !strcmp(b.chan, "6"));

	/* a value that isn't a plain id (a name, a path, too long) is not kept */
	memset(&b, 0, sizeof b);
	read_lines(&b, "LAST_SERVICE=Studio Atari\r\nLAST_CHANNEL=C:\\HOME\\X\r\n");
	CHECK(!b.svc[0] && !b.chan[0]);
	memset(&b, 0, sizeof b);
	read_lines(&b, "LAST_CHANNEL=1234567890123456789012345678901234567890123456789\r\n");
	CHECK(!b.chan[0]);
	kv_set_chan(&b, "a b");
	CHECK(!b.chan[0]);
	kv_set_chan(&b, "#general");
	CHECK(!b.chan[0]);

	/* what is written never holds more than codes and ids */
	kv_set_service(&b, "signal");
	kv_set_chan(&b, "abc-12_x");
	write_lines(&b, text, sizeof text);
	CHECK(!strcmp(text, "LAST_SERVICE=signal\r\nLAST_CHANNEL=abc-12_x\r\n"));

	/* a line that isn't ours is left alone */
	CHECK(kv_line(&b, "FONT=x") == 0 && kv_line(&b, "LAST_SERVICE_X=1") == 0 && kv_line(&b, "LAST=1") == 0);

	if (fails)
		return 1;
	printf("test_keep: ok\n");
	return 0;
}
