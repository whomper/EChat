#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""run.py - the Signal adapter against the stand-in Gateway (make itest): build/sglive's scenarios, each with a stand-in
started the way it needs, plain TCP on 127.0.0.1 only, the stand-in's fake secret and fake chats only. Afterwards
the stand-in's own log is checked for what the adapter did on the wire (one AUTH, the verbs, no block of a stopped
picture). usage: run.py build/sglive"""
import os
import socket
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
STANDIN = os.path.join(HERE, "..", "standin", "signal_standin.py")

# scenario: (name, stand-in options, checks on its log: (substring, minimum count, maximum count))
SCENARIOS = [
    ("list", [], [("auth ok", 1, 1), ("rx LIST", 1, 1), ("hello picture=jpeg colors=- machine=other maxpic=640x400", 1, 1)]),
    ("history", [], [("rx OPEN", 4, 4), ("rx NEXT", 1, 1)]),
    ("photo", [], [("rx PIC", 2, 2)]),
    ("photofail", ["--no-photo"], [("rx PIC", 1, 1)]),
    ("send", [], [("rx SEND", 5, 5), ("rx READ", 1, 1)]),
    ("sendphoto", [], [("rx PUT block", 1, 1)]),
    ("link", ["--unlinked", "--qr-seconds", "0.4", "--scan-after", "1.3"], [("rx LINK", 1, 1), ("tx A QR", 3, 9), ("tx A READY", 1, 1)]),
    ("linkfail", ["--unlinked", "--qr-seconds", "0.2", "--link-fail", "refused"], [("rx LINK", 2, 2), ("tx A LINKFAIL", 2, 2)]),
    ("linkfail_timeout", ["--unlinked", "--qr-seconds", "0.2", "--link-fail", "timeout"], [("tx A LINKFAIL", 1, 2)]),
    ("linkfail_limit", ["--unlinked", "--qr-seconds", "0.2", "--link-fail", "limit"], [("tx A LINKFAIL", 1, 2)]),
    ("linkfail_other", ["--unlinked", "--qr-seconds", "0.2", "--link-fail", "toolong"], [("tx A LINKFAIL", 1, 2)]),
    ("push", ["--push-after", "0.8"], [("tx push M/I", 1, 1), ("tx R", 1, 1), ("tx D", 1, 1)]),
    ("unlink", ["--unlink-after", "0.8"], [("tx A OUT unlinked", 1, 1), ("rx LINK", 1, 1)]),
    ("expire", ["--expire-after", "0.8"], [("tx A OUT expired", 1, 1)]),
    ("offline", ["--offline-after", "0.5"], [("tx H offline", 2, 2)]),
    ("secret", [], [("auth ok", 1, 1), ("rx AUTH", 1, 1)]),
    ("newsecret", [], [("auth ok", 2, 2)]),
    ("badproof", ["--bad-proof"], [("rx AUTH", 0, 0), ("auth ok", 0, 0)]),
    ("lockout", ["--lockout"], [("conn open", 1, 2)]),
    ("askserver", [], [("auth ok", 1, 1)]),
    ("reconnect", ["--close-after", "1.0"], [("auth ok", 2, 2), ("closing the connection", 1, 1)]),
    ("dropfirst", ["--drop-first", "2"], [("dropped", 2, 2), ("auth ok", 1, 1)]),
    ("down", None, []),
    ("slow", ["--slow-ms", "400"], [("rx SEND", 1, 1)]),
    ("oversize", ["--oversize-line"], [("auth ok", 1, 1)]),
    ("oversizephoto", ["--oversize-photo"], [("rx PIC", 1, 1), ("rx LIST", 1, 1)]),
    ("ratelimit", ["--rate-limit", "1"], [("rx SEND", 2, 2)]),
    ("silent", ["--silent-after", "0.5"], [("silent now", 1, 1), ("auth ok", 2, 2)]),
    ("sendsilent", ["--send-silent"], [("rx SEND", 2, 2)]),
    ("putstop", [], [("rx PUT block", 0, 0), ("auth ok", 2, 2)]),
    ("icons", [], [("rx ICON", 3, 3)]),
    ("iconchange", ["--icon-change"], [("rx ICON", 2, 2), ("tx I (a new picture version)", 1, 1)]),
    ("noicons", ["--no-icons"], [("rx ICON", 0, 0)]),
    # pictures as pens (picture=pens: an ST or STE), the palette sent once, the Gateway's K, the EWPN pens back
    ("pens2", [], [("hello picture=pens colors=2 machine=st maxpic=640x400", 1, 1), ("rx PAL 2", 1, 1), ("rx PIC pens=2", 2, 2)]),
    ("pens4", [], [("hello picture=pens colors=4 machine=st maxpic=640x400", 1, 1), ("rx PAL 4", 1, 1), ("rx PIC pens=4", 2, 2)]),
    ("pens16", [], [("hello picture=pens colors=16 machine=st maxpic=640x400", 1, 1), ("rx PAL 16", 1, 1), ("rx PIC pens=16", 2, 2),
                    ("tx K need", 0, 0)]),
    ("pens256", [], [("hello picture=pens colors=256", 1, 1), ("rx PAL 256", 1, 1), ("rx PIC pens=256", 2, 2)]),
    ("pensneed", ["--forget-pal", "1"], [("rx PAL 16", 2, 2), ("tx K need", 1, 1), ("rx PIC pens=16", 3, 3)]),
    # the screen's pens changed while linked: the same count (PAL again with another CRC before the next picture is asked for), or
    # another count (a new HELLO)
    ("pensrepal", [], [("rx PAL 4 crc", 2, 2), ("tx K need", 0, 0), ("rx PIC pens=4", 2, 2), ("auth ok", 1, 1)]),
    ("pensresize", ["--forget-pal", "1"], [("hello picture=pens colors=4", 1, 1), ("hello picture=pens colors=16", 1, 1), ("rx PAL 16", 1, 1),
                                           ("rx PIC pens=16", 1, 1), ("auth ok", 2, 2)]),
    ("pensgiveup", ["--need-always"], [("rx PIC pens=16", 3, 3), ("tx K need", 3, 3), ("auth ok", 1, 1)]),
    # the pens are not sent before the account is linked (X 409 PAL, no alert over the QR dialog), and once it is; X 409 PAL while
    # running (unlinked): no alert, the pens again after the state
    ("penslink", ["--unlinked", "--qr-seconds", "0.4", "--scan-after", "1.3"], [("tx X 409 PAL", 0, 0), ("rx PAL 4", 1, 1), ("rx PIC pens=4", 1, 2), ("tx A READY", 1, 1)]),
    ("palunlink", ["--pal-409", "1"], [("tx X 409 PAL", 1, 1), ("rx PAL 4", 1, 1), ("rx PIC pens=4", 1, 2)]),
    ("noaerapens", ["--no-aerapens"], [("rx PIC pens=16", 1, 1), ("auth ok", 1, 1)]),
    ("pensnopal", [], [("hello picture=jpeg colors=-", 1, 1), ("rx PAL", 0, 0), ("rx PIC", 1, 1)]),
    ("pensmismatch", [], [("hello picture=jpeg colors=-", 1, 1), ("rx PAL", 0, 0), ("rx PIC", 1, 1)]),
    # HELLO refused (X 421: the network is not served, X 426: another version): one alert, no more tries
    ("hello421", ["--hello-reject", "421"], [("hello refused 421", 1, 1), ("conn open", 1, 1)]),
    ("hello426", ["--hello-reject", "426"], [("hello refused 426", 1, 1), ("conn open", 1, 1)]),
    # PUT up to what OK announces: 8 MB (Telegram's) is taken, Signal's 1 MB is not exceeded
    ("put5", ["--max-put", "8388608"], [("rx PUT block 5242880 bytes", 1, 1)]),
    ("put5capped", [], [("rx PUT block", 0, 0)]),
]


def jpeg_file():
    """a JPEG for the send scenario: the stand-in's own (its module is imported, not run)"""
    import importlib.util
    spec = importlib.util.spec_from_file_location("signal_standin", STANDIN)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    f = tempfile.NamedTemporaryFile("wb", suffix=".jpg", delete=False)
    f.write(mod.JPEG)
    f.close()
    return f.name


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


def run(sglive, name, opts, expect):
    t0 = time.time()
    env = dict(os.environ, SGLIVE_JPEG=JPEG)
    if opts is None:		# no Gateway at all: a port nothing listens on
        r = subprocess.run([sglive, str(free_port()), name], capture_output=True, text=True, timeout=90, env=env)
        sys.stdout.write(r.stdout)
        sys.stderr.write(r.stderr)
        print("%s: %.1f s" % (name, time.time() - t0))
        return r.returncode
    logf = tempfile.NamedTemporaryFile("r", suffix=".log", delete=False)
    p = subprocess.Popen([sys.executable, "-I", STANDIN, "--port", "0", "--log", logf.name] + opts,
                         stdout=subprocess.PIPE, text=True)
    try:
        line = p.stdout.readline()
        port = int(line.split()[-1])
        r = subprocess.run([sglive, str(port), name], capture_output=True, text=True, timeout=90, env=env)
        sys.stdout.write(r.stdout)
        sys.stderr.write(r.stderr)
        bad = r.returncode
        time.sleep(0.2)
        log = open(logf.name).read()
    finally:
        p.terminate()
        p.wait()
        os.unlink(logf.name)
    for sub, lo, hi in expect:
        n = log.count(sub)
        ok = lo <= n <= hi
        print("%s %s: the stand-in saw \"%s\" %d time(s)" % ("ok  " if ok else "FAIL", name, sub, n))
        bad += not ok
    # the stand-in's log (its own rule): no text, names or secret
    for secret in ("Ann", "Ben", "Hello", "group note", "ABCD", "FAKE", "photo.jpg"):
        if secret in log:
            print("FAIL %s: the stand-in's log has %s" % (name, secret))
            bad += 1
    print("%s: %.1f s" % (name, time.time() - t0))
    return bad


JPEG = ""


def main():
    global JPEG
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    JPEG = jpeg_file()
    bad = 0
    for name, opts, expect in SCENARIOS:
        bad += run(os.path.abspath(sys.argv[1]), name, opts, expect)
    os.unlink(JPEG)
    print("signal itest: %s" % ("all passed" if not bad else "%d failure(s)" % bad))
    sys.exit(1 if bad else 0)


main()
