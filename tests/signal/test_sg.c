/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * test_sg.c - what the Signal adapter's helpers (src/net/gateway) do with no network: SHA-256 and HMAC against the
 * standard vectors and against Python's hmac (tests/signal/vec.py gives the protocol's proofs), the line's fields and
 * escapes, the pairing secret as typed, small conversions. usage: test_sg [vectors.txt]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/net/gateway/gw.h"

static int fails, checks;
static void check(int ok, const char *what)
{
	checks++;
	if (!ok) {
		printf("FAIL %s\n", what);
		fails++;
	}
}

static void sha_hex(const void *d, size_t n, char *out)
{
	GW_SHA s;
	unsigned char h[32];
	gw_sha_begin(&s);
	gw_sha_update(&s, d, n);
	gw_sha_end(&s, h);
	gw_hex(h, 32, out);
}

int main(int argc, char **argv)
{
	char h[65], w[65], big[1000];
	unsigned char m[32];
	char *f[GW_FIELDS], line[200], d[80];
	int a, b, i;
	GW_SHA s;

	sha_hex("", 0, h);
	check(!strcmp(h, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"), "SHA-256 of nothing");
	sha_hex("abc", 3, h);
	check(!strcmp(h, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"), "SHA-256 of abc");
	sha_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, h);
	check(!strcmp(h, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"), "SHA-256 of the two-block message");
	memset(big, 'a', sizeof big);
	sha_hex(big, 1000, h);	/* the same in pieces below */
	gw_sha_begin(&s);
	for (i = 0; i < 1000; i += 7)
		gw_sha_update(&s, big + i, (size_t)(i + 7 <= 1000 ? 7 : 1000 - i));
	gw_sha_end(&s, m);
	gw_hex(m, 32, d);
	check(!strcmp(h, d), "SHA-256 in pieces is the same as whole");
	/* RFC 4231 test cases 1 and 2 */
	{
		unsigned char key[20];
		memset(key, 0x0b, 20);
		gw_hmac(key, 20, "Hi There", 8, m);
		gw_hex(m, 32, h);
		check(!strcmp(h, "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7"), "HMAC-SHA-256, RFC 4231 case 1");
		gw_hmac("Jefe", 4, "what do ya want for nothing?", 28, m);
		gw_hex(m, 32, h);
		check(!strcmp(h, "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843"), "HMAC-SHA-256, RFC 4231 case 2");
	}
	/* the protocol's own test vectors (GATEWAY-PROTOCOL 3.2, copied: the Gateway's tests copy them too) */
	{
		static const char *const cn = "000102030405060708090a0b0c0d0e0f", *const gn = "f0e1d2c3b4a5968778695a4b3c2d1e0f";
		static const char *const sec = "K7M2Q9XA4HBTR3WD";
		gw_proof(sec, "gw1", "signal", cn, gn, h);
		check(!strcmp(h, "3cdeea4e812a2f3e0ef3d26f7fb460c57c7db00b91b8071a32ae53f5a47c4244"), "the document's gproof for signal");
		gw_proof(sec, "at1", "signal", gn, cn, h);
		check(!strcmp(h, "d59b3cd7a2860d058fd90268a4994f2229fd0dfc878378efdbcd775bd00efc13"), "the document's proof for signal");
		gw_proof(sec, "gw1", "telegram", cn, gn, h);
		check(!strcmp(h, "231fe12badf15b4256bdb6f8e7947da12bad03beb439451fe13c7963c1b30291"), "the document's gproof for telegram");
		gw_proof(sec, "at1", "telegram", gn, cn, h);
		check(!strcmp(h, "84046a77eca92bef2f1307b65a66cc09dbea2e8e4c7ff0b572ebac8ae1babc82"), "the document's proof for telegram");
		gw_proof(sec, "gw1", "telegram", cn, gn, w);
		gw_proof(sec, "gw1", "signal", cn, gn, h);
		check(strcmp(h, w) != 0, "one network's proof is not the other's");
	}
	/* the proofs against Python's: lines "secret kind network a b expected" */
	if (argc > 1) {
		FILE *fp = fopen(argv[1], "r");
		char sec[64], kind[16], net[16], x[64], y[64], want[80];
		int n = 0;
		if (fp) {
			while (fscanf(fp, "%63s %15s %15s %63s %63s %79s", sec, kind, net, x, y, want) == 6) {
				gw_proof(sec, kind, net, x, y, h);
				n += !strcmp(h, want);
				check(!strcmp(h, want), "a proof the same as Python's");
			}
			fclose(fp);
		}
		check(n >= 8, "the proof vectors were read");
	}
	/* lines */
	strcpy(line, "M\tc12\t\t-\ta\\tb\\nc\\\\d");
	a = gw_split(line, f, GW_FIELDS);
	check(a == 5 && !strcmp(f[0], "M") && !strcmp(f[2], "") && !strcmp(f[3], "-"), "fields split at TABs, an empty one kept");
	gw_unesc(f[4]);
	check(!strcmp(f[4], "a\tb\nc\\d"), "escapes undone");
	check(gw_none("") && gw_none("-") && !gw_none("--") && !gw_none("x"), "none is empty or a dash");
	check(gw_esc(d, sizeof d, "a\tb\nc\\d\r") == 12 && !strcmp(d, "a\\tb\\nc\\\\d\\r"), "escape");
	check(gw_esc(d, 4, "abcd") == -1 && gw_esc(d, 5, "abcd") == 4, "escape into too little room fails, never overruns");
	{
		char u[40] = "\xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d\tx\\\\n\\n\\q";
		gw_unesc(u);
		check(!strcmp(u, "\xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d\tx\\n\nq"), "UTF-8 passes unescaped; an unknown escape is the character");
	}
	{
		char c[6];
		gw_copy(c, sizeof c, "ab\xd7\xa9\xd7\x9c");	/* 6 bytes: a character would be cut */
		check(!strcmp(c, "ab\xd7\xa9"), "a copy is cut at a character boundary");
		gw_copy(c, sizeof c, "abcdefgh");
		check(!strcmp(c, "abcde"), "a copy is ended");
	}
	check(gw_num("123x") == 123 && gw_num("") == 0 && gw_num("99999999999999999999") > 0, "numbers");
	check(gw_wxh("640x480", &a, &b) && a == 640 && b == 480 && !gw_wxh("-", &a, &b) && !gw_wxh("x9", &a, &b), "WxH");
	{
		char sec[17];
		check(gw_secret("abcd-efgh-jkmn-pqrs", sec) && !strcmp(sec, "ABCDEFGHJKMNPQRS"), "a secret as typed");
		check(gw_secret(" ab cd efgh jkmn pqrs ", sec) && !strcmp(sec, "ABCDEFGHJKMNPQRS"), "spaces and case do not matter");
		check(gw_secret("0000-0000-0000-0001", sec) && gw_secret("oooo-OOOO-oooo-iL01", sec) &&
		      !strcmp(sec, "0000000000001101"), "O is 0, I and L are 1");
		check(!gw_secret("abcd-efgh-jkmn-pqr", sec) && !sec[0], "too short");
		check(!gw_secret("abcd-efgh-jkmn-pqrst", sec), "too long");
		check(!gw_secret("abcd-efgh-jkmn-pqrU", sec), "U is not in the alphabet");
	}
	{
		char host[20];
		int port;
		gw_addr("192.168.1.9:8881", host, sizeof host, &port, 8880);
		check(!strcmp(host, "192.168.1.9") && port == 8881, "address and port");
		gw_addr("gateway", host, sizeof host, &port, 8880);
		check(!strcmp(host, "gateway") && port == 8880, "the default port");
		gw_addr("a-very-long-host-name-indeed:99999", host, sizeof host, &port, 8880);
		check(strlen(host) == 19 && port == 8880, "a long name cut, a port out of range ignored");
	}
	printf("test_sg: %d checks, %d failed\n", checks, fails);
	return fails != 0;
}
