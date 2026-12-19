#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""TLSBENCH.TOS under ARAnyM's 68040 (common's tests/aranym/run.py: EmuTOS 1.4, FreeMiNT, XaAES, fVDI),
once with tls.ovl and once with tls060.ovl's bytes as TLS.OVL, against Python's pow(): the 2048-bit
modular exponentiation of a key exchange, SHA-256, AES-256-IGE and pq's factoring, timed.

    run.py WORK [COMMON_COPY]      make -C atari tlsbench first

COMMON_COPY is a copy of common/ to run from (default common/): common's rig fetches FreeMiNT's archive
into its own tests/xaaes/build, which a repository's tree must not hold (a build changes no tracked file).
ARAnyM's 68040 does the 64-bit mulu.l itself, with no trap: it can't show what a real 040's support
package costs, only that tls060.ovl loads and computes the same answers (and its time here)."""
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))


def expected():
    rs = [0x12345678]

    def rnd():
        v = rs[0]
        v ^= (v << 13) & 0xFFFFFFFF
        v ^= v >> 17
        v ^= (v << 5) & 0xFFFFFFFF
        rs[0] = v
        return v
    m, x, e = bytearray(256), bytearray(256), bytearray(40)
    for i in range(256):
        m[i] = rnd() & 255
        x[i] = rnd() & 255
    m[0] |= 0x80
    m[255] |= 1
    x[0] = 1
    for i in range(40):
        e[i] = rnd() & 255
    e[0] |= 0x80
    return pow(int.from_bytes(x, "big"), int.from_bytes(e, "big"), int.from_bytes(m, "big")).to_bytes(256, "big")[:16].hex()


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    work = os.path.abspath(sys.argv[1])
    common = os.path.abspath(sys.argv[2]) if len(sys.argv) > 2 else os.path.join(ROOT, "common")
    run = os.path.join(common, "tests", "aranym", "run.py")
    want = expected()
    bad = 0
    for name, ovl in (("tls.ovl", "tls.ovl"), ("tls060.ovl", "tls060.ovl")):
        w = os.path.join(work, name)
        stage = os.path.join(work, name + "-files")
        shutil.rmtree(w, ignore_errors=True)
        os.makedirs(stage, exist_ok=True)
        shutil.copy(os.path.join(ROOT, "build", "atari", "TLSBENCH.TOS"), os.path.join(stage, "TLSBENCH.PRG"))
        shutil.copy(os.path.join(ROOT, "common", "tlsovl", ovl), os.path.join(stage, "TLS.OVL"))
        p = subprocess.run([sys.executable, run, w, os.path.join(stage, "TLSBENCH.PRG"), "--copy",
                            os.path.join(stage, "TLS.OVL"), "--display", os.environ.get("XDISPLAY", ":95"),
                            "--steps", "until TLB done 300; wait 1"], capture_output=True, text=True)
        log = open(os.path.join(w, "aranym.log"), errors="replace").read() if os.path.exists(os.path.join(w, "aranym.log")) else ""
        t = [l for l in log.splitlines() if l.startswith("TLB ")]
        ok = p.returncode == 0 and "TLB PASS" in t and any("result " + want in l for l in t)
        print("%s as TLS.OVL: %s" % (name, "ok" if ok else "FAIL"))
        for l in t:
            if "modexp x6" in l or "sha256" in l or "aes-ige" in l or "pq" in l:
                print("   " + re.sub(r" (result )?[0-9a-f]{32}$", "", l))
        bad += not ok
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
