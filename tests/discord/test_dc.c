/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * test_dc.c - the Discord adapter's readers without a network: times, message objects as net.h's messages
 * (replies, attachments, reactions, embeds, stickers, service lines, edits, escapes, a cut at a character
 * boundary, damaged JSON), and the json.c additions the adapter needs (line breaks kept, thousandths, UTF-8 out).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dc.h"

static int fails, checks;
static void check(int ok, const char *what)
{
	checks++;
	if (!ok) {
		printf("FAIL %s\n", what);
		fails++;
	}
}

static int msg(const char *json, ECN_MSG *m, char *text, int cap, DC_MX *x)
{
	JS j;
	js_init(&j, json, (long)strlen(json));
	return dc_message(&j, m, text, cap, "900000000000000001", x);
}

int main(void)
{
	ECN_MSG m;
	DC_MX x;
	char t[DC_TEXT], big[5000];
	JS j;
	char out[64];
	long v;
	int k;

	/* times */
	check(dc_time("1970-01-01T00:00:00+00:00") == 0, "epoch");
	check(dc_time("2026-01-01T00:00:00.000000+00:00") == 1767225600, "2026-01-01");
	check(dc_time("2026-01-01T02:00:00+02:00") == 1767225600, "an offset");
	check(dc_time("2024-02-29T12:30:45.5Z") == 1709209845, "a leap day, a fraction, Z (no offset)");
	check(dc_time("garbage") == 0 && dc_time("") == 0 && dc_time("2026-13-01T00:00:00+00:00") == 0, "not a time");

	/* a plain message */
	check(msg("{\"id\":\"600000000000000001\",\"channel_id\":\"700000000000000002\",\"guild_id\":\"8\","
		  "\"author\":{\"id\":\"1\",\"username\":\"u\",\"global_name\":\"G Name\",\"bot\":false},"
		  "\"content\":\"line one\\nline two \\u00e9 \\ud83d\\udc4d\",\"timestamp\":\"2026-01-01T00:01:00.000000+00:00\","
		  "\"edited_timestamp\":null,\"type\":0,\"attachments\":[],\"embeds\":[],\"unknown\":{\"a\":[1,2,{\"b\":null}]}}",
		  &m, t, sizeof t, &x), "a message reads");
	check(!strcmp(m.id, "600000000000000001") && !strcmp(m.chat, "700000000000000002"), "ids as text");
	check(!strcmp(m.sender, "G Name") && !strcmp(x.author, "1") && !x.bot && !strcmp(x.guild, "8"), "sender, author, guild");
	check(!strcmp(t, "line one\nline two \xc3\xa9 \xf0\x9f\x91\x8d") && m.text == t, "a line break kept, escapes and a surrogate pair as UTF-8");
	check(m.time == 1767225660 && !(m.flags & ECN_MSG_EDITED) && !(m.flags & ECN_MSG_OUT), "time, not edited, not ours");

	/* the username when there is no global name; ours; edited */
	check(msg("{\"id\":\"1\",\"channel_id\":\"2\",\"author\":{\"id\":\"900000000000000001\",\"username\":\"bot\",\"global_name\":null},"
		  "\"content\":\"hi\",\"timestamp\":\"2026-01-01T00:00:00+00:00\",\"edited_timestamp\":\"2026-01-01T00:05:00+00:00\",\"type\":0}",
		  &m, t, sizeof t, &x), "ours");
	check((m.flags & ECN_MSG_OUT) && (m.flags & ECN_MSG_EDITED) && !m.sender[0], "out and edited, no sender");
	check(msg("{\"author\":{\"id\":\"5\",\"username\":\"just_user\",\"global_name\":null},\"content\":\"x\",\"type\":0}", &m, t, sizeof t, &x) &&
	      !strcmp(m.sender, "just_user"), "username when no global name");

	/* a reply, with the quoted message's line cut and flattened */
	check(msg("{\"id\":\"3\",\"channel_id\":\"2\",\"author\":{\"id\":\"5\",\"username\":\"a\"},\"content\":\"Agreed\",\"type\":19,"
		  "\"message_reference\":{\"message_id\":\"2\"},\"referenced_message\":{\"id\":\"2\",\"author\":{\"username\":\"b\",\"global_name\":\"Bee\"},"
		  "\"content\":\"a very long first line\\nand a second line that goes on and on and on\"}}", &m, t, sizeof t, &x), "a reply reads");
	check(!strncmp(t, "[re Bee: a very long first line and a second ", 44) && strstr(t, "...]\nAgreed") != 0, "the quote line, cut, then the text");
	check(msg("{\"id\":\"3\",\"channel_id\":\"2\",\"author\":{\"id\":\"5\",\"username\":\"a\"},\"content\":\"Agreed\",\"type\":19,"
		  "\"referenced_message\":null}", &m, t, sizeof t, &x) && !strcmp(t, "[re a message]\nAgreed"), "a reply to a deleted message");

	/* attachments, embeds, stickers, reactions as lines */
	check(msg("{\"id\":\"4\",\"channel_id\":\"2\",\"author\":{\"id\":\"5\",\"username\":\"a\"},\"content\":\"\",\"type\":0,"
		  "\"attachments\":[{\"filename\":\"a.png\"},{\"filename\":\"b.zip\"}],"
		  "\"embeds\":[{\"title\":\"A page\"},{\"description\":\"no title\"}],\"sticker_items\":[{\"id\":\"1\",\"name\":\"s\"}],"
		  "\"reactions\":[{\"emoji\":{\"id\":null,\"name\":\"\\ud83d\\udc4d\"},\"count\":3},{\"emoji\":{\"id\":\"99\",\"name\":\"party\"},\"count\":1}]}",
		  &m, t, sizeof t, &x), "extras read");
	check(!strcmp(t, "[a.png]\n[b.zip]\n[embed: A page]\n[embed]\n[sticker]\n[\xf0\x9f\x91\x8d 3] [:party: 1]"), "attachments, embeds, sticker, reaction chips as lines");
	{
		char a[900];
		int n = 0, i;
		n += snprintf(a + n, sizeof a - (size_t)n, "{\"author\":{\"id\":\"5\",\"username\":\"a\"},\"content\":\"\",\"type\":0,\"attachments\":[");
		for (i = 0; i < 11; i++)
			n += snprintf(a + n, sizeof a - (size_t)n, "%s{\"filename\":\"f%d\"}", i ? "," : "", i);
		snprintf(a + n, sizeof a - (size_t)n, "]}");
		check(msg(a, &m, t, sizeof t, &x) && strstr(t, "[f7]") && !strstr(t, "[f8]") && strstr(t, "[+3 files]"), "many attachments: eight, then a count");
	}

	/* a service line, an empty message (no content intent) */
	check(msg("{\"id\":\"6\",\"channel_id\":\"2\",\"author\":{\"id\":\"5\",\"username\":\"a\"},\"content\":\"\",\"type\":7}", &m, t, sizeof t, &x) &&
	      (m.flags & ECN_MSG_SERVICE) && !strcmp(t, "[server notice]") && x.type == 7, "a join is a server notice");
	check(msg("{\"id\":\"6\",\"channel_id\":\"2\",\"author\":{\"id\":\"5\",\"username\":\"a\"},\"content\":\"\",\"type\":0}", &m, t, sizeof t, &x) &&
	      strstr(t, "[no text:") != 0, "no content: said so");

	/* a text too long: cut at a character boundary with "..." */
	k = snprintf(big, sizeof big, "{\"author\":{\"id\":\"5\",\"username\":\"a\"},\"content\":\"");
	for (; k < 4000; k += 2) {
		big[k] = (char)0xc3;
		big[k + 1] = (char)0xa9;
	}
	strcpy(big + 4000, "\",\"type\":0}");
	check(msg(big, &m, t, sizeof t, &x), "a long text reads");
	k = (int)strlen(t);
	check(k < DC_TEXT && !strcmp(t + k - 3, "..."), "cut and marked");
	{
		int ok = 1, i;
		for (i = 0; i < k - 3; i += 2)
			if ((unsigned char)t[i] != 0xc3 || (unsigned char)t[i + 1] != 0xa9)
				ok = 0;
		check(ok, "never in the middle of a character");
	}
	{
		char small[16];
		check(msg("{\"author\":{\"id\":\"5\",\"username\":\"a\"},\"content\":\"\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\",\"type\":0}", &m, small, sizeof small, &x), "a tiny buffer");
		check(strlen(small) < sizeof small && !strcmp(small + strlen(small) - 3, "..."), "its text still ends");
	}

	/* damaged and wrong JSON */
	check(!msg("{\"id\":\"1\",\"content\":\"cut off", &m, t, sizeof t, &x), "a damaged message is refused");
	check(!msg("[1,2]", &m, t, sizeof t, &x) && !msg("null", &m, t, sizeof t, &x) && !msg("", &m, t, sizeof t, &x), "not an object");

	/* helpers */
	{
		char s[8];
		dc_copy(s, sizeof s, "\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9");
		check(!strcmp(s, "\xc3\xa9\xc3\xa9\xc3\xa9"), "dc_copy cuts at a boundary");
		strcpy(s, "ab");
		dc_cut8(s, 2);
		check(!strcmp(s, "a"), "dc_cut8");
	}

	/* json.c's additions */
	js_init(&j, "1.5", 3);
	check(js_num_ms(&j) == 1500, "js_num_ms 1.5");
	js_init(&j, "0.4,", 4);
	check(js_num_ms(&j) == 400, "js_num_ms 0.4");
	js_init(&j, "12", 2);
	check(js_num_ms(&j) == 12000, "js_num_ms 12");
	js_init(&j, "2.0255 ", 7);
	check(js_num_ms(&j) == 2025, "js_num_ms drops past thousandths");
	js_init(&j, "null", 4);
	check(js_num_ms(&j) == 0, "js_num_ms null");
	v = js_put8(out, 0, sizeof out, "a\"b\\c\nd\xc3\xa9");
	check(v > 0 && !strcmp(out, "\"a\\\"b\\\\c\\nd\xc3\xa9\""), "js_put8 escapes, keeps UTF-8");
	check(js_put8(out, 0, 6, "too long for it") < 0, "js_put8 refuses what won't fit");

	printf("test_dc: %d checks, %d failures\n", checks, fails);
	return fails != 0;
}
