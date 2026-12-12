#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""ECHAT.PRG in Hatari: the window opens and draws, and reaches Telegram
through FAKESTNG (common's tools/machines.py network()) over HTTP to the
test data centre (or a server given), TLS.OVL beside it. Passes when the
status goes from "Connecting to Telegram..." to "Online" and, with no
api_id in this build, the alert that says so comes; a screenshot of each
step is left in WORK.

    run.py WORK [MACHINE...] [--server HOST] [--transport tcp|http]
        (default Falcon-4; the test DC 2 over HTTP: the build machine's
        containers pass only the web)

Make first: make -C atari (build/atari/ECHAT.PRG).
"""
import os
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..", "..")
COMMON = os.path.join(ROOT, "common")
sys.path.insert(0, os.path.join(COMMON, "tools"))
import machines  # noqa: E402


def opt(name, default):
    if name in sys.argv:
        i = sys.argv.index(name)
        v = sys.argv[i + 1]
        del sys.argv[i:i + 2]
        return v
    return default


def cmd(fifo, *a):
    with open(fifo, "w") as f:
        f.write(" ".join(a) + "\n")
    time.sleep(0.3)


def lines(log):
    try:
        return [l.rstrip() for l in open(log, errors="replace") if l.startswith("ECHAT ")]
    except FileNotFoundError:
        return []


def run(work, spec, server, transport):
    w = os.path.join(work, spec.replace(":", "-"))
    shutil.rmtree(w, ignore_errors=True)
    hd = os.path.join(w, "hd")
    shots = os.path.join(w, "shots")
    os.makedirs(hd)
    os.makedirs(shots)
    shutil.copy(os.path.join(ROOT, "build", "atari", "ECHAT.PRG"), hd)
    shutil.copy(os.path.join(COMMON, "tlsovl", "tls.ovl"), os.path.join(hd, "TLS.OVL"))
    with open(os.path.join(hd, "ECHAT.INF"), "w", newline="") as f:
        f.write("[OPTIONS]\r\nNATFEATS=1\r\n[NETWORK]\r\nTRANSPORT=%s\r\nTEST=1\r\nSERVER=%s\r\n" % (transport, server))
    m = machines.Machine(spec, hd)
    net = m.network()
    fifo, log = os.path.join(w, "cmd.fifo"), os.path.join(w, "hatari.log")
    disp = ":%d" % (60 + os.getpid() % 30)
    x = machines.xvfb(disp)
    env = m.env(dict(os.environ, DISPLAY=disp, SDL_VIDEODRIVER="x11"))
    args = ["hatari"] + m.args() + net + ["--fast-boot", "yes", "--natfeats", "yes", "--cmd-fifo", fifo,
                                          "--screenshot-dir", shots, "--log-level", "warn", "--statusbar", "no",
                                          "--borders", "no", "--zoom", "1", "--sound", "off", "--auto",
                                          "C:\\ECHAT.PRG"]
    print("ECHAT on %s, %s to %s" % (m.describe(), transport, server))
    p = subprocess.Popen(args, env=env, stdout=open(log, "w"), stderr=subprocess.STDOUT)
    seen, shot_at, result = 0, {}, None
    end = time.time() + 900
    try:
        while time.time() < end and p.poll() is None:
            time.sleep(1)
            got = lines(log)
            for l in got[seen:]:
                print("  " + l)
                # a screenshot at each step the window shows
                for k in ("Connecting", "Online", "alert", "Sign"):
                    if k in l and k not in shot_at:
                        shot_at[k] = time.time() + (4 if k == "alert" else 1)
            seen = len(got)
            for k, t in list(shot_at.items()):
                if t and time.time() >= t:
                    cmd(fifo, "hatari-shortcut", "screenshot")
                    shot_at[k] = 0
            statuses = [l[len("ECHAT status "):] for l in got if l.startswith("ECHAT status ")]
            alerts = [l for l in got if l.startswith("ECHAT alert ")]
            if alerts and shot_at.get("alert") == 0:
                result = ("Connecting to Telegram..." in statuses and "Online" in statuses
                          and statuses.index("Connecting to Telegram...") < statuses.index("Online"))
                break
            if any(s.startswith("Offline") for s in statuses) and alerts:
                result = False
                time.sleep(3)
                cmd(fifo, "hatari-shortcut", "screenshot")
                break
    finally:
        time.sleep(2)
        p.kill()
        p.wait()
        m.stop()
        if x:
            x.kill()
    if result is None:
        print("  no end: see %s" % log)
    print("  screenshots: %s" % ", ".join(os.path.join(shots, s) for s in sorted(os.listdir(shots))))
    return bool(result)


def main():
    server = opt("--server", "149.154.167.40")
    transport = opt("--transport", "http")
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    specs = sys.argv[2:] or ["Falcon-4"]
    bad = [s for s in specs if not run(os.path.abspath(sys.argv[1]), s, server, transport)]
    print("window: %s" % ("FAIL on " + ", ".join(bad) if bad else "PASS"))
    sys.exit(1 if bad else 0)


main()
