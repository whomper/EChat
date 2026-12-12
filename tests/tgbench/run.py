#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""TGBENCH on the family's machines (common's speed.Rig, real TOS where the
machine has it): TGB030.PRG on the 68030 machines, TGB000.PRG on the ST.
Prints each figure and what follows for EChat (docs/DESIGN.md 3½):
cycles a byte, a message's cost, the DH's two exponentiations, PBKDF2's
100,000 iterations. Exit 1 when a result is wrong or a program didn't end.

    run.py WORK MACHINE...      (Falcon-4, Falcon, TT, ST)
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
COMMON = os.environ.get("COMMON", os.path.join(HERE, "..", "..", "build", "aera", "common"))
sys.path.insert(0, os.path.join(COMMON, "tests", "speed"))
import speed  # noqa: E402

MHZ = {"Falcon-4": 16, "Falcon": 32, "TT": 32, "ST": 8, "ST-1": 8, "STE": 8}

pos = [x for x in sys.argv[1:] if not x.startswith("--")]
if len(pos) < 2:
    sys.exit(__doc__)
bad = 0
for machine in pos[1:]:
    prg = "TGB000" if machine.startswith("ST") else "TGB030"
    r = speed.Rig(os.path.join(pos[0], machine), machine, display=os.environ.get("RIG_DISPLAY", ":95"))
    try:
        r.put(os.path.join(HERE, "build", prg + ".PRG"))
        r.start("C:\\%s.PRG" % prg, ready="TGB done", boot=3600)
        desc = r.describe()
        got = [l[4:] for l in r.console().splitlines() if l.startswith("TGB ")]
    finally:
        r.stop()
    mhz = MHZ.get(machine.split(":")[0], 16)
    print("TGBENCH on %s (%d MHz)" % (desc, mhz))
    if "done" not in got:
        print("  didn't end")
        bad = 1
    fig = {}
    for l in got:
        m = re.match(r"(\S+(?: blocks)?) (\d+) calls (\d+) bytes (\d+) ms", l)
        if m:
            per = int(m.group(4)) / int(m.group(2))            # ms a call
            fig[m.group(1)] = (per, int(m.group(3)))
            print("  %-14s %8.2f ms a call of %d bytes%s" % (m.group(1), per, int(m.group(3)),
                  "" if "blocks" in m.group(1) else ", %d cycles a byte" % (per * mhz * 1000 / int(m.group(3)))))
            continue
        m = re.match(r"modexp (\S+) (\d+)-bit exponent (\d+) ms (\w+)", l)
        if m:
            bits, ms = int(m.group(2)), int(m.group(3))
            print("  modexp on the %s, %d-bit exponent: %d ms (%s); the DH's two: %.1f s; "
                  "with a 2048-bit exponent ~%.0f s" % (m.group(1), bits, ms, m.group(4), 2 * ms / 1000,
                                                        2 * ms / 1000 * 2048 / bits))
            bad |= m.group(4) == "WRONG"
            continue
        m = re.match(r"send (\d+) bytes (\d+) calls (\d+) ms", l)
        if m:
            print("  mtp_send of %6d bytes: %8.1f ms (EChat's real path)" % (int(m.group(1)), int(m.group(3)) / int(m.group(2))))
            continue
        m = re.match(r"pq (\d+) factored (\d+) ms (\w+)", l)
        if m:
            print("  pq factored: %.0f ms each (%s)" % (int(m.group(2)) / int(m.group(1)), m.group(3)))
            bad |= m.group(3) == "WRONG"
            continue
        m = re.match(r"dsp e=65537 8 calls (\d+) ms, e=0x7fffff 8 calls (\d+) ms, (\w+)", l)
        if m:
            per = (int(m.group(2)) - int(m.group(1))) / 8 / 27
            # binary method: a 320-bit exponent ~319 squarings + ~160 multiplications
            print("  DSP: one 2048-bit multiplication %.2f ms (%s); a 320-bit exponent ~%.1f s, the DH's two ~%.1f s; "
                  "2048-bit ~%.0f s" % (per, m.group(3), per * 479 / 1000, 2 * per * 479 / 1000, 2 * per * 3070 / 1000))
            bad |= m.group(3) == "WRONG"
            continue
        m = re.match(r"dsp_modexp (\d+)-bit exponent (\d+) ms (\w+)", l)
        if m:
            print("  dsp_modexp (streamed), %s-bit exponent: %s ms (%s); the DH's two ~%.1f s"
                  % (m.group(1), m.group(2), m.group(3), 2 * int(m.group(2)) / 1000))
            bad |= m.group(3) != "right"
            continue
        if l.startswith("modexp DSP none"):
            print("  no DSP")
    if "sha512 blocks" in fig:
        blk = fig["sha512 blocks"][0] / 8          # one SHA-512 block, ms
        print("  PBKDF2-HMAC-SHA512, 100,000 iterations (200,000 blocks): %.1f min" % (blk * 200000 / 60000))
    if "sha256" in fig and "aes-ige" in fig:
        s, a = fig["sha256"][0] / 4096, fig["aes-ige"][0] / 4096       # ms a byte
        for n in (200, 1024, 25 * 1024, 100 * 1024):
            # SHA-256 over the message and 32 key bytes, two key-derivation blocks, AES over it
            ms = a * n + s * (n + 32 + 64 + 128)
            print("  a %6d-byte message: %8.1f ms" % (n, ms))
sys.exit(bad)
