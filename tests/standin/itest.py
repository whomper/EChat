#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""itest.py - make itest: EChat's Telegram adapter (build/itest_live, mtplive
built with the stand-in's key) against standin.py, on the TCP transport and
on the HTTP one: the key made, then the kept key. usage: itest.py PROGRAM"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import standin  # noqa: E402

tcp, http = standin.serve()
standin.LOG = open(os.devnull, "w") if not os.environ.get("ITEST_VERBOSE") else sys.stdout
bad = 0
for kind, port in (("tcp", tcp), ("http", http)):
    env = dict(os.environ, MTPLIVE_STANDIN="1", MTPLIVE_TRANSPORT=kind)
    env.pop("TG_API_ID", None)
    r = subprocess.run([sys.argv[1], "127.0.0.1:%d" % port], env=env, capture_output=True, text=True, timeout=120)
    ok = r.returncode == 0 and "Online" in r.stdout
    print("itest %s: %s" % (kind, "PASS" if ok else "FAIL"))
    if not ok:
        print(r.stdout + r.stderr)
    bad += not ok
    # Dana's photo, both sizes: the bytes the stand-in has, the big one in 64 KB parts
    f = standin.photo_files()
    same = all(open(os.path.join("build", "mtplive_%s.jpg" % t), "rb").read() == f[t][2] for t in ("m", "x"))
    xs = sorted({c[2] for c in standin.DCS.calls if c[0] == "file" and c[1] == "x"})
    ok = same and "photos: 4 asked for, 4 came whole" in r.stdout and xs == [0, 65536, 131072]
    print("itest %s photos: %s" % (kind, "PASS" if ok else "FAIL"))
    bad += not ok
    for t in ("m", "x"):
        os.remove(os.path.join("build", "mtplive_%s.jpg" % t))
# signing in by a QR code instead (TCP): the token shown, "the phone" scans it, signed in
env = dict(os.environ, MTPLIVE_STANDIN="1", MTPLIVE_TRANSPORT="tcp", MTPLIVE_QR="1")
env.pop("TG_API_ID", None)
r = subprocess.run([sys.argv[1], "127.0.0.1:%d" % tcp], env=env, capture_output=True, text=True, timeout=120)
ok = r.returncode == 0
print("itest qr: %s" % ("PASS" if ok else "FAIL"))
if not ok:
    print(r.stdout + r.stderr)
bad += not ok
# a DC 3 number: PHONE_MIGRATE_3, a key made there, signed in there, and there on the second start
env = dict(os.environ, MTPLIVE_STANDIN="1", MTPLIVE_TRANSPORT="tcp", MTPLIVE_DC3="1")
env.pop("TG_API_ID", None)
r = subprocess.run([sys.argv[1], "127.0.0.1:%d" % tcp], env=env, capture_output=True, text=True, timeout=120)
moved = [c for c in standin.DCS.calls if c[0] == "migrate" and c[1] == 3]
ok = r.returncode == 0 and len(moved) == 1
print("itest another DC: %s" % ("PASS" if ok else "FAIL"))
if not ok:
    print(r.stdout + r.stderr)
bad += not ok
# two-step verification: a number with a password, a wrong one first, then the right one
env = dict(os.environ, MTPLIVE_STANDIN="1", MTPLIVE_TRANSPORT="tcp", MTPLIVE_PW="1")
env.pop("TG_API_ID", None)
r = subprocess.run([sys.argv[1], "127.0.0.1:%d" % tcp], env=env, capture_output=True, text=True, timeout=180)
pw = [c[0] for c in standin.DCS.calls if c[0].startswith("password_")]
ok = r.returncode == 0 and "password_wrong" in pw and "password_right" in pw
print("itest two-step verification: %s" % ("PASS" if ok else "FAIL"))
if not ok:
    print(r.stdout + r.stderr)
bad += not ok
keys = [c for c in standin.DCS.calls if c[0] == "auth_key"]
reads = [c for c in standin.DCS.calls if c[0] == "read" and c[1:] == ("u", 2001, 11)]
print("itest: Ann's chat marked read up to 11: %s" % ("yes" if reads else "NO"))
bad += not reads
print("itest: %d auth keys made (one a run), %s" % (len(keys), "PASS" if not bad and len(keys) == 6 else "FAIL"))
sys.exit(1 if bad or len(keys) != 6 else 0)
