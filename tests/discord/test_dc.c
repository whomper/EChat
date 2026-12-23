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


/* a guild object as GUILD_CREATE gives it: owner 5, @everyone (the guild's id 800) with `every`, role 801 with
   `brole` and role 802 with 8 (administrator, held by nobody here); the bot (900) has the roles in `mroles` */
static void guild(DC_GP *g, const char *owner, const char *every, const char *brole, const char *mroles, int member)
{
	static char js[1024];
	JS j;
	snprintf(js, sizeof js,
		 "{\"id\":\"800\",\"owner_id\":\"%s\",\"members\":[{\"user\":{\"id\":\"1\"},\"roles\":[\"802\"]}%s%s%s],"
		 "\"roles\":[{\"id\":\"800\",\"permissions\":\"%s\"},{\"id\":\"801\",\"permissions\":\"%s\"},{\"id\":\"802\",\"permissions\":\"8\"}]}",
		 owner, member ? ",{\"user\":{\"id\":\"900\"},\"roles\":[" : "", member ? mroles : "", member ? "]}" : "", every, brole);
	js_init(&j, js, (long)strlen(js));
	dc_guild_perms(&j, "900", g);
}

static int send_in(const DC_GP *g, const char *ow)
{
	JS j;
	js_init(&j, ow, (long)strlen(ow));
	return dc_can_send(g, dc_overwrites(&j, g, "900"));
}

static void perm_tests(void)
{
	DC_GP g;
	const char *view_send = "3072", *view = "1024";
	/* the guild's side */
	guild(&g, "5", "1071698660929", "0", "", 1);
	check(g.known && !g.all && g.nroles == 0 && g.base == (uint32_t)1071698660929ULL, "@everyone's permissions are the base");
	check(send_in(&g, "[]"), "no overwrites: may send (an @everyone with send)");
	guild(&g, "5", view, "0", "", 1);
	check(g.known && !send_in(&g, "[]"), "@everyone with view only: read only");
	guild(&g, "5", view, "2048", "\"801\"", 1);
	check(send_in(&g, "[]"), "a role of the bot's with SEND_MESSAGES adds to @everyone's view");
	guild(&g, "5", view, "2048", "\"802\",\"801\"", 1);
	check(g.all && send_in(&g, "[{\"id\":\"800\",\"type\":0,\"allow\":\"0\",\"deny\":\"3072\"}]"), "an administrator role: everything, whatever the overwrites");
	guild(&g, "900", view, "0", "", 1);
	check(g.all && g.owner, "the owner: everything");
	guild(&g, "5", view_send, "0", "", 1);
	check(!g.all && send_in(&g, "[]"), "view and send");
	check(!send_in(&g, "[{\"id\":\"800\",\"type\":0,\"allow\":\"0\",\"deny\":\"2048\"}]"), "@everyone's overwrite denies SEND: read only");
	check(!send_in(&g, "[{\"id\":\"800\",\"type\":0,\"allow\":\"0\",\"deny\":\"1024\"}]"), "VIEW_CHANNEL denied: the bot can't use it");
	check(send_in(&g, "[{\"id\":\"800\",\"type\":0,\"allow\":\"0\",\"deny\":\"64\"}]"), "an overwrite of other bits changes nothing");
	check(send_in(&g, "[{\"id\":\"1\",\"type\":1,\"allow\":\"0\",\"deny\":\"2048\"},{\"id\":\"77\",\"type\":0,\"allow\":\"0\",\"deny\":\"2048\"}]"),
	      "overwrites for another member and a role it doesn't have");
	/* the role overwrite beats @everyone's, the member's beats the roles' */
	guild(&g, "5", view_send, "0", "\"801\"", 1);
	check(send_in(&g, "[{\"id\":\"800\",\"type\":0,\"allow\":\"0\",\"deny\":\"2048\"},{\"id\":\"801\",\"type\":0,\"allow\":\"2048\",\"deny\":\"0\"}]"),
	      "a role's allow beats @everyone's deny");
	check(!send_in(&g, "[{\"id\":\"801\",\"type\":0,\"allow\":\"2048\",\"deny\":\"0\"},{\"id\":\"900\",\"type\":1,\"allow\":\"0\",\"deny\":\"2048\"}]"),
	      "the bot's own deny beats its role's allow");
	check(send_in(&g, "[{\"id\":\"800\",\"type\":0,\"allow\":\"0\",\"deny\":\"2048\"},{\"id\":\"900\",\"type\":1,\"allow\":\"2048\",\"deny\":\"0\"}]"),
	      "the bot's own allow beats @everyone's deny");
	/* big permission values and what is not known */
	guild(&g, "5", "9223372036854775807", "0", "", 1);
	check(g.known && g.base == 0xffffffffu && g.all, "a 63-bit value keeps its low 32 bits (all set: administrator too)");
	guild(&g, "5", view_send, "0", "", 0);
	check(!g.known, "the bot's own member not in the event: not known (the row stays writable until a 403)");
	{
		JS j;
		const char *bad = "{\"id\":\"800\",\"members\":[";
		js_init(&j, bad, (long)strlen(bad));
		dc_guild_perms(&j, "900", &g);
		check(!g.known, "damaged JSON: not known");
	}
	/* the answers of the refresh calls */
	{
		JS j;
		const char *mem = "{\"user\":{\"id\":\"900\"},\"roles\":[\"801\"],\"joined_at\":\"x\"}", *other = "{\"user\":{\"id\":\"1\"},\"roles\":[\"801\"]}";
		const char *roles = "[{\"id\":\"800\",\"permissions\":\"1024\"},{\"id\":\"801\",\"permissions\":\"2048\"},{\"id\":\"803\",\"permissions\":\"8\"}]";
		memset(&g, 0, sizeof g);
		snprintf(g.gid, sizeof g.gid, "800");
		js_init(&j, other, (long)strlen(other));
		check(!dc_member_roles(&j, "900", &g) && !g.have_member, "a member that is not the bot's is ignored");
		js_init(&j, mem, (long)strlen(mem));
		check(dc_member_roles(&j, "900", &g) && g.nroles == 1 && g.have_member, "the bot's member: its roles");
		js_init(&j, roles, (long)strlen(roles));
		dc_roles_base(&j, &g);
		dc_guild_done(&g);
		check(g.known && !g.all && g.base == 3072, "roles answer: @everyone and the bot's role added (the one it doesn't have not)");
	}
}

static int known_only_a(void *u, const char *id) { (void)u; return !strcmp(id, "600000000000000002"); }

static void reply_tests(void)
{
	static const char *const reply =
		"{\"id\":\"600000000000000003\",\"channel_id\":\"7\",\"type\":19,\"content\":\"Yes, it is rock solid.\","
		"\"author\":{\"id\":\"3\",\"username\":\"b\",\"global_name\":\"Blitter Bob\"},\"timestamp\":\"2026-01-01T00:02:00+00:00\","
		"\"message_reference\":{\"message_id\":\"600000000000000002\",\"channel_id\":\"7\"},"
		"\"referenced_message\":{\"id\":\"600000000000000002\",\"content\":\"Anyone running a Falcon with a CT60?\","
		"\"author\":{\"id\":\"2\",\"username\":\"s\",\"global_name\":\"ST Tinkerer\"}}}";
	ECN_MSG m;
	DC_MX x;
	char t[DC_TEXT];
	JS j;
	js_init(&j, reply, (long)strlen(reply));
	check(dc_message(&j, &m, t, sizeof t, "900", &x) && !strcmp(m.reply_to, "600000000000000002") && !strcmp(x.reply, m.reply_to),
	      "a reply: reply_to is the id of the message it answers");
	check(!strncmp(t, "[re ST Tinkerer: Anyone running", 30) && strstr(t, "\nYes, it is rock solid."), "without a known quote: the line, then the text");
	js_init(&j, reply, (long)strlen(reply));
	check(dc_message_q(&j, &m, t, sizeof t, "900", &x, known_only_a, 0) && !strcmp(t, "Yes, it is rock solid.") && !strcmp(m.reply_to, "600000000000000002"),
	      "the core has the quoted message: reply_to alone, no line");
	{
		static const char *const gone =
			"{\"id\":\"4\",\"channel_id\":\"7\",\"type\":19,\"content\":\"re gone\",\"author\":{\"id\":\"3\",\"username\":\"b\"},"
			"\"message_reference\":{\"message_id\":\"600000000000000009\"},\"referenced_message\":null}";
		js_init(&j, gone, (long)strlen(gone));
		check(dc_message_q(&j, &m, t, sizeof t, "900", &x, known_only_a, 0) && !strcmp(m.reply_to, "600000000000000009") && !strncmp(t, "[re a message]", 14),
		      "a quoted message that is gone: reply_to, and the line says so");
	}
	{
		static const char *const empty =
			"{\"id\":\"5\",\"channel_id\":\"7\",\"type\":19,\"content\":\"\",\"author\":{\"id\":\"3\",\"username\":\"b\"},"
			"\"message_reference\":{\"message_id\":\"600000000000000002\"}}";
		js_init(&j, empty, (long)strlen(empty));
		check(dc_message_q(&j, &m, t, sizeof t, "900", &x, known_only_a, 0) && strstr(t, "[no text"), "a reply with nothing else and its quote shown by the core: the empty-message hint");
	}
	{
		static const char *const fwd = "{\"id\":\"6\",\"channel_id\":\"7\",\"type\":0,\"content\":\"plain\",\"author\":{\"id\":\"3\",\"username\":\"b\"}}";
		js_init(&j, fwd, (long)strlen(fwd));
		check(dc_message(&j, &m, t, sizeof t, "900", &x) && !m.reply_to[0] && !strcmp(t, "plain"), "no reference: no reply_to");
	}
}

static void photo_tests(void)
{
	static const char *const pic =
		"{\"id\":\"11\",\"channel_id\":\"7\",\"type\":0,\"content\":\"Board photo attached.\",\"author\":{\"id\":\"2\",\"username\":\"s\"},"
		"\"attachments\":[{\"id\":\"1\",\"filename\":\"board.png\",\"size\":12345,\"url\":\"https://cdn.discordapp.com/attachments/1/2/board.png?ex=1&is=2&hm=3&\","
		"\"proxy_url\":\"https://media.discordapp.net/attachments/1/2/board.png?ex=1&is=2&hm=3&\",\"content_type\":\"image/png\",\"width\":640,\"height\":480},"
		"{\"id\":\"2\",\"filename\":\"notes.pdf\",\"size\":9,\"url\":\"https://cdn.discordapp.com/x\",\"content_type\":\"application/pdf\"},"
		"{\"id\":\"3\",\"filename\":\"second.jpg\",\"size\":9,\"url\":\"https://cdn.discordapp.com/y\",\"content_type\":\"image/jpeg\",\"width\":10,\"height\":10}]}";
	ECN_MSG m;
	char t[DC_TEXT];
	JS j;
	DC_PHOTO p;
	js_init(&j, pic, (long)strlen(pic));
	check(dc_message(&j, &m, t, sizeof t, "900", 0) && m.kind == ECN_KIND_PHOTO && m.photo_w == 640 && m.photo_h == 480, "an image attachment: a photo message with its size");
	check(!strcmp(t, "Board photo attached.\n[notes.pdf]\n[second.jpg]"), "its text is the caption, the other attachments stay lines (one photo a message)");
	js_init(&j, pic, (long)strlen(pic));
	check(dc_photo(&j, &p) && p.found && p.w == 640 && p.size == 12345 && !strcmp(p.type, "image/png") &&
	      !strncmp(p.url, "https://cdn.discordapp.com/attachments/1/2/board.png?ex=1", 56) && !strncmp(p.proxy, "https://media.discordapp.net/", 29),
	      "dc_photo: the first picture's urls, size and type");
	{
		static const char *const nop = "{\"id\":\"12\",\"channel_id\":\"7\",\"content\":\"\",\"author\":{\"id\":\"2\"},"
			"\"attachments\":[{\"id\":\"2\",\"filename\":\"a.pdf\",\"url\":\"u\",\"content_type\":\"application/pdf\"}]}";
		js_init(&j, nop, (long)strlen(nop));
		check(dc_message(&j, &m, t, sizeof t, "900", 0) && m.kind == ECN_KIND_TEXT && !strcmp(t, "[a.pdf]"), "a file that is not a picture: a line");
		js_init(&j, nop, (long)strlen(nop));
		check(dc_photo(&j, &p) && !p.found, "dc_photo: none");
	}
	{
		static const char *const bare = "{\"id\":\"13\",\"channel_id\":\"7\",\"content\":\"\",\"author\":{\"id\":\"2\"},"
			"\"attachments\":[{\"id\":\"2\",\"filename\":\"a.JPG\",\"url\":\"u\",\"width\":4,\"height\":3}]}";
		js_init(&j, bare, (long)strlen(bare));
		check(dc_message(&j, &m, t, sizeof t, "900", 0) && m.kind == ECN_KIND_PHOTO && t[0] == 0, "no content type: the file name says, a photo with no caption has no text");
		check(dc_is_image("image/gif", "") && dc_is_image("", "x.WebP") && !dc_is_image("image/svg+xml", "x.svg") && !dc_is_image("", "x.txt"), "dc_is_image");
	}
	{
		static const char *const nodim = "{\"id\":\"14\",\"channel_id\":\"7\",\"content\":\"c\",\"author\":{\"id\":\"2\"},"
			"\"attachments\":[{\"id\":\"2\",\"filename\":\"a.png\",\"url\":\"u\",\"content_type\":\"image/png\"}]}";
		js_init(&j, nodim, (long)strlen(nodim));
		check(dc_message(&j, &m, t, sizeof t, "900", 0) && m.kind == ECN_KIND_TEXT && strstr(t, "[a.png]"), "a picture without a size: a file line (the box needs one)");
	}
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

	/* snowflakes as numbers (a read state: is the channel's newest message newer than the one read) */
	check(dc_snow_cmp("600000000000000002", "600000000000000002") == 0, "the same snowflake");
	check(dc_snow_cmp("600000000000000004", "600000000000000002") > 0 && dc_snow_cmp("600000000000000002", "600000000000000004") < 0, "by digits");
	check(dc_snow_cmp("1000000000000000000", "999999999999999999") > 0 && dc_snow_cmp("9", "10") < 0, "the longer is the bigger");
	check(dc_snow_cmp("", "1") < 0 && dc_snow_cmp("", "") == 0, "an empty one is the smallest");
	/* a user object: a direct message's recipient */
	{
		const char *u = "{\"id\":\"5\",\"username\":\"user_name\",\"global_name\":\"Shown Name\",\"unknown\":[1,2]}";
		js_init(&j, u, (long)strlen(u));
		dc_user_name(&j, out, sizeof out);
		check(!strcmp(out, "Shown Name") && !j.bad, "a recipient: the global name first");
		u = "{\"id\":\"5\",\"username\":\"user_name\",\"global_name\":null}";
		js_init(&j, u, (long)strlen(u));
		dc_user_name(&j, out, sizeof out);
		check(!strcmp(out, "user_name"), "else the user name");
		u = "{}";
		js_init(&j, u, (long)strlen(u));
		dc_user_name(&j, out, sizeof out);
		check(!out[0], "none: empty (missing fields are defaulted)");
	}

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

	/* permissions: decimal strings modulo 2^32, then the overwrite rules */
	check(dc_low32("0") == 0 && dc_low32("2048") == 2048 && dc_low32("4294967297") == 1, "dc_low32 small");
	check(dc_low32("18446744073709551615") == 0xffffffffu && dc_low32("1099511627776") == 0, "dc_low32 past 32 bits");
	check(dc_low32("1071698660929") == (uint32_t)1071698660929ULL, "dc_low32 of a usual @everyone");
	perm_tests();
	reply_tests();
	photo_tests();

	printf("test_dc: %d checks, %d failures\n", checks, fails);
	return fails != 0;
}
