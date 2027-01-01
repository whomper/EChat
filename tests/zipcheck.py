#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""zipcheck.py - the release zips hold what EChat opens (make test-zip; needs neither hcp nor a build).

A Discord connection over TLS failed once because EChat never said where its root certificates were, and the
zips did not carry CACERT.PEM either. So:
  - `make zip-list` (the Makefile's DIST, FBDIST and ICONS with the lc rule `dist` uses: lower-case names) must
    hold cacert.pem in BOTH zips, the standard one and the FireBee's, with the FireBee's tls.ovl being common's
    tlsfb.ovl renamed (the `mv` in `dist`'s recipe is checked as well), no tlsfb.ovl or ECHATT.PRG in either;
  - the program must open exactly the names the zips give: "cacert.pem" is conn_cacert and "roots.dat"
    tls_roots_cache in ui/echat.c (both beside ECHAT.PRG), and the guide names CACERT.PEM and ROOTS.DAT.
    ROOTS.DAT is not in the zip: EChat makes it at run time from CACERT.PEM (the first TLS connection decodes the
    roots into it), so the zip is checked for cacert.pem and the code for roots.dat.
  - where `make dist` has run (dist/*.zip), the real zips are read as well.
"""
import glob
import os
import re
import subprocess
import sys
import zipfile

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
fails = 0


def check(cond, what):
    global fails
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        fails += 1


def text(path):
    with open(os.path.join(ROOT, path), errors="replace") as f:
        return f.read()


def zips(names, label):
    names = set(names)
    fb = label == "FireBee"
    check("cacert.pem" in names, "%s zip holds cacert.pem" % label)
    check("tls.ovl" in names, "%s zip holds tls.ovl%s" % (label, " (common's tlsfb.ovl renamed)" if fb else ""))
    check("echat.prg" in names and "echat.hyp" in names, "%s zip holds echat.prg and echat.hyp" % label)
    check("tlsfb.ovl" not in names, "%s zip has no tlsfb.ovl under its own name" % label)
    check(not any(n.lower().startswith("echatt") for n in names), "%s zip has no ECHATT.PRG (the rigs' build)" % label)
    check(all(n == n.lower() for n in names), "%s zip's names are all lower case" % label)
    check("roots.dat" not in names, "%s zip has no roots.dat (EChat makes it at run time)" % label)
    if fb:
        check("tls060.ovl" not in names and "pic.ovl" not in names, "FireBee zip has no tls060.ovl or pic.ovl")
    else:
        check("tls060.ovl" in names and "pic.ovl" in names, "standard zip holds tls060.ovl and pic.ovl")


def main():
    out = subprocess.run(["make", "-s", "-C", ROOT, "zip-list"], capture_output=True, text=True)
    check(out.returncode == 0, "make zip-list runs")
    lines = out.stdout.split()
    std = [l[4:] for l in lines if l.startswith("zip/")]
    fb = [l[3:] for l in lines if l.startswith("fb/")]
    zips(std, "standard")
    zips(fb, "FireBee")
    mk = text("Makefile")
    check(re.search(r"^\tmv dist/fb/tlsfb\.ovl dist/fb/tls\.ovl$", mk, re.M), "dist renames the FireBee's tlsfb.ovl to tls.ovl")
    check(re.search(r"\$\(foreach f,\$\(FBDIST\),cp \$\(f\) dist/fb/\$\(call lc,\$\(f\)\)", mk), "dist copies FBDIST by the lc rule")
    # the names the code opens
    src = text("ui/echat.c")
    check(re.search(r'inf_path\(conn_cacert,[^;]*"cacert\.pem"\)', src), 'echat.c sets conn_cacert to "cacert.pem" beside the program')
    check(re.search(r'inf_path\(tls_roots_cache,[^;]*"roots\.dat"\)', src), 'echat.c sets tls_roots_cache to "roots.dat" beside the program')
    guide = text("docs/GUIDE.md")
    check("CACERT.PEM" in guide and "ROOTS.DAT" in guide, "the guide names CACERT.PEM and ROOTS.DAT")
    # the real zips, where `make dist` has made them
    for z, label in (("dist/echat-*-firebee.zip", "FireBee"), ("dist/echat-*.zip", "standard")):
        for p in sorted(glob.glob(os.path.join(ROOT, z))):
            if label == "standard" and p.endswith("-firebee.zip"):
                continue
            with zipfile.ZipFile(p) as f:
                print("(%s)" % os.path.basename(p))
                zips([n for n in f.namelist() if not n.endswith("/")], label)
    print("all passed" if not fails else "%d FAILED" % fails)
    sys.exit(1 if fails else 0)


main()
