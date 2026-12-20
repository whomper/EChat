#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""zvec.py - test vectors for src/net/discord/dc_zlib.c: gateway messages as Discord's compress=zlib-stream makes
them (one zlib stream per connection, every message ended by Z_SYNC_FLUSH). Prints, per stream, "S <name>" and then
for each message "M <packed hex> <plain hex>". Fixed seeds: the same output every time. usage: zvec.py > file"""
import json
import random
import zlib


def streams():
    rnd = random.Random(20261220)
    words = ["falcon", "studio", "atari", "hardware", "general", "message", "channel", "guild", "content", "author"]

    def event(i, pad=""):
        return json.dumps({"op": 0, "t": "MESSAGE_CREATE", "s": i, "d": {
            "id": str(600000000000000000 + i), "channel_id": "700000000000000002",
            "content": " ".join(rnd.choice(words) for _ in range(rnd.randint(1, 30))) + pad,
            "author": {"id": "100000000000000001", "username": "falcon_fan"}}}, separators=(",", ":")).encode()

    yield "small", 6, [event(i) for i in range(12)]                 # matches reach into earlier messages
    yield "level0", 0, [event(i) for i in range(5)]                 # stored blocks only
    yield "level1", 1, [event(i, "é" * 40) for i in range(8)]
    yield "tiny", 9, [b"{\"op\":11}", b"{\"op\":11}", b"{\"op\":11}", b""]
    yield "random", 6, [bytes(rnd.randrange(256) for _ in range(rnd.choice([1, 100, 5000, 40000]))) for _ in range(4)]
    yield "long", 6, [b"x" * 200000, event(1), b"y" * 70000 + b"x" * 40000, event(2)]   # past the window, long runs
    big = json.dumps({"channels": [{"id": str(i), "name": "chan%d" % i, "topic": rnd.choice(words)} for i in range(3000)]}).encode()
    yield "big", 6, [big, event(1)]


def main():
    for name, level, msgs in streams():
        z = zlib.compressobj(level)
        print("S", name)
        for m in msgs:
            packed = z.compress(m) + z.flush(zlib.Z_SYNC_FLUSH)
            assert packed.endswith(b"\x00\x00\xff\xff")
            print("M", packed.hex(), m.hex())


main()
