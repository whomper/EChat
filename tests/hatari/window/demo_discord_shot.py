#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""demo_discord_shot.py: the README's second picture, a real screen of EChat with two services on.

Telegram (with demo_shot.py's made-up account) and Discord (the stand-in's made-up server, tests/standin/
discord_standin.py --world) are both signed in on the emulated Atari. The picture shows the rail of service
squares, Discord's tree of categories (one folded, by a click on its heading) and a channel open with its
messages. People, servers and words are made up; no real account; no Hebrew.

    demo_discord_shot.py WORK [MACHINE]      (default Falcon-4:256, a color screen: the rail is for color)

The picture lands in WORK/<machine>-demo-discord/shots/demo-discord.png. Make first: make -C atari.
"""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import standin_rig as rig  # noqa: E402
import demo_shot  # noqa: E402
from standin_rig import standin, RETURN, TAB, SCAN  # noqa: E402


def main():
    work = sys.argv[1]
    spec = sys.argv[2] if len(sys.argv) > 2 else "Falcon-4:256"
    demo_shot.demo_data()
    w = os.path.join(work, spec.replace(":", "-") + "-demo-discord")
    os.makedirs(work, exist_ok=True)
    tcp, http = standin.serve()
    standin.LOG = open(os.path.join(work, "standin.log"), "a")
    dcp, dcport = rig.dc_standin(w if os.path.isdir(w) else (os.makedirs(w, exist_ok=True) or w))
    r = rig.Rig(w, spec, "tcp", tcp, rig.INF_DC % ("tcp", tcp, dcport))
    r.start()
    try:
        done = set()
        while len(done) < 2:
            l = r.wait(lambda l: l.startswith("ECHAT ask phone") or l.startswith("ECHAT ask token"), 600)
            assert l, "a sign-in dialog didn't come"
            if "token" in l:
                time.sleep(1)
                r.type(rig.DC_TOKEN)
                r.key(RETURN)
                done.add("discord")
            else:
                r.type("7700900" + time.strftime("%M%S"))
                r.key(RETURN)
                assert r.wait(lambda l: l.startswith("ECHAT ask code"), 60), "no code dialog"
                r.type("22222")
                r.key(RETURN)
                if r.wait(lambda l: l.startswith("ECHAT ask name"), 60):
                    r.type("Alex")
                    r.key(TAB)
                    r.type("Morgan")
                    r.key(RETURN)
                done.add("telegram")
        time.sleep(5)
        r.shot("d0")
        png = os.path.join(r.shots, "d0.png")
        ls = r.lines()
        sq = {l.split()[3]: (int(l.split()[4]), int(l.split()[5])) for l in ls if l.startswith("ECHAT rail square ")}
        assert "discord" in sq, "no rail: %s" % sq
        x, y = sq["discord"]
        r.click(x + 17, y + 17, png)
        assert r.wait(lambda l: l == "ECHAT service discord", 20), "Discord not shown"
        time.sleep(2)
        at = [l for l in r.lines() if l.startswith("ECHAT list at ")][-1].split()
        lx, ly, lw, lh = (int(v) for v in at[3:7])
        v = rig.last_view(r, "discord")
        idx = [i for i, (k, n, _) in enumerate(v) if n == "ANNOUNCEMENTS"][0]
        r.click(lx + lw // 2, ly + idx * lh + lh // 2, png)
        assert r.wait(lambda l: l == "ECHAT fold Announcements folded", 20), "not folded"
        time.sleep(1.5)
        v = rig.last_view(r, "discord")
        idx = [i for i, (k, n, _) in enumerate(v) if n == "#hardware"][0]
        r.click(lx + lw // 2, ly + idx * lh + lh // 2, png)
        assert r.wait(lambda l: l.startswith("ECHAT open discord"), 30), "#hardware not opened"
        assert r.wait(lambda l: l.startswith("ECHAT msg ") and "Nice, is that the new revision" in l, 40), "no messages"
        time.sleep(4)
        r.shot("pre")
        demo_shot.park(r, os.path.join(r.shots, "pre.png"))
        r.shot("demo-discord")
        print("demo: %s" % os.path.join(r.shots, "demo-discord.png"))
    finally:
        r.stop()
        dcp.terminate()
        dcp.wait()


if __name__ == "__main__":
    main()
