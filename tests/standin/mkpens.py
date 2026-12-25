#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""mkpens.py - makes tests/standin/ewpn_fixtures.py: EWeb's EWPN pens (what common/tools/pens/aerapens writes) of
signal_standin.py's own 64x48 picture, for the stand-in's PIC with pens (docs/GATEWAY-PROTOCOL.md 8.3), one for
each of the Gateway's pen counts (2, 4, 16, 256) with the grey ramp the tests use as the screen's palette
(PALETTE below: pen i is grey i*255/(n-1)). The fixtures are committed; run this only to make them again:

    make -C common/tools/pens B=/some/dir        (builds /some/dir/aerapens, the TJpgDec edition 't' is used)
    python3 tests/standin/mkpens.py /some/dir/aerapens

The stand-in answers a PIC whose palette it holds with the fixture of that many pens, its CRC field (bytes 16-19)
set to the palette's own, so the fixture is exact for the grey ramp and stands in for any other palette."""
import importlib.util
import os
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def palette(n):
    return bytes(v for i in range(n) for v in [i * 255 // (n - 1)] * 3)


def main():
    spec = importlib.util.spec_from_file_location("signal_standin", os.path.join(HERE, "signal_standin.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    out = ['# SPDX-License-Identifier: GPL-2.0-or-later',
           '# Copyright (C) 2026 AERA | Erez Yaary',
           '"""Made by mkpens.py (aerapens, the TJpgDec edition) from signal_standin.py\'s picture: do not edit."""',
           "", "EWPN = {"]
    for n in (2, 4, 16, 256):
        req = b"AEPQ" + bytes([1, ord("t"), n - 1, 0]) + struct.pack(">HHI", mod.JPEG_W, mod.JPEG_H, len(mod.JPEG)) + palette(n) + mod.JPEG
        r = subprocess.run([sys.argv[1]], input=req, capture_output=True, check=True)
        ans = r.stdout[r.stdout.index(b"\n") + 1:]
        assert ans[:4] == b"EWPN" and ans[8:12] == struct.pack(">HH", mod.JPEG_W, mod.JPEG_H), ans[:20]
        out.append("    %d: bytes.fromhex(" % n)
        h = ans.hex()
        for i in range(0, len(h), 96):
            out.append('        "%s"' % h[i:i + 96])
        out.append("    ),")
    out.append("}")
    open(os.path.join(HERE, "ewpn_fixtures.py"), "w").write("\n".join(out) + "\n")


if __name__ == "__main__":
    main()
