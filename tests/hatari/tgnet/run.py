#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""TGNET.TOS in Hatari: EChat's Telegram adapter on the Atari, without a
window, through FAKESTNG (common's tools/machines.py network()) to
Telegram's TEST data centre, or to a server given: the auth key made in
slices on the 68030 (the DH on the DSP where there is one), kept encrypted,
then a second start with the kept key. Passes when both reach "Online".

    run.py WORK [MACHINE...] [--server HOST] [--transport tcp|http]
        (default Falcon-4; test DC 2 over HTTP: the build machine's
        containers pass only the web)

Make first: make -C atari (build/atari/TGNET.TOS).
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


def run(work, spec, server, transport):
    w = os.path.join(work, spec.replace(":", "-"))
    shutil.rmtree(w, ignore_errors=True)
    hd = os.path.join(w, "hd")
    os.makedirs(hd)
    shutil.copy(os.path.join(ROOT, "build", "atari", "TGNET.TOS"), hd)
    shutil.copy(os.path.join(COMMON, "tlsovl", "tls.ovl"), os.path.join(hd, "tls.ovl"))
    with open(os.path.join(hd, "TGNET.INF"), "w", newline="") as f:
        f.write("test=1\r\ntransport=%s\r\nserver=%s\r\n" % (transport, server))
    m = machines.Machine(spec, hd)
    net = m.network()
    log = os.path.join(w, "hatari.log")
    args = ["hatari"] + m.args() + net + ["--natfeats", "yes", "--log-level", "warn", "--statusbar", "no",
                                          "--sound", "off", "--auto", "C:\\TGNET.TOS"]
    print("TGNET on %s, %s to %s" % (m.describe(), transport, server))
    p = subprocess.Popen(args, env=m.env(), stdout=open(log, "w"), stderr=subprocess.STDOUT)
    end = time.time() + 1200
    seen = 0
    result = None
    try:
        while time.time() < end and p.poll() is None:
            time.sleep(1)
            lines = [l.rstrip() for l in open(log, errors="replace") if l.startswith("TGN ")]
            for l in lines[seen:]:
                print("  " + l)
            seen = len(lines)
            if any(l == "TGN done" for l in lines):
                result = "TGN PASS" in lines
                break
    finally:
        p.kill()
        p.wait()
        m.stop()
    if result is None:
        print("  no end: see %s" % log)
    # the key files as EChat names them (tgkey1.dat ... tgkey5.dat, echat.key: lower case, 6.6)
    kept = [f for f in os.listdir(hd) if f.lower() == "echat.key" or
            (f.lower().startswith("tgkey") and f.lower().endswith(".dat"))]
    print("  kept: %s" % ", ".join(sorted(kept)))
    for f in sorted(kept):
        if result and f.lower() != "echat.key":
            raw = open(os.path.join(hd, f), "rb").read()
            result = raw.startswith(b"{E}")
            print("  %s %s" % (f, "encrypted ({E}...)" if result else "NOT encrypted"))
    return bool(result)


def main():
    server = opt("--server", "149.154.167.40")
    transport = opt("--transport", "http")
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    specs = sys.argv[2:] or ["Falcon-4"]
    bad = [s for s in specs if not run(sys.argv[1], s, server, transport)]
    print("tgnet: %s" % ("FAIL on " + ", ".join(bad) if bad else "PASS"))
    sys.exit(1 if bad else 0)


main()
