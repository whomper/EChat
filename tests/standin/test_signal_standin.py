#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""Self-test of signal_standin.py with a minimal client written from docs/GATEWAY-PROTOCOL.md alone: the opening
(HELLO with its caps, the proofs both ways with the network's name and the document's fixed test vectors, AUTH, a wrong
one; X 421 and X 426), the list, history pages, send and reply, read marks, pictures down
and up (pens: PAL, K, PIC with pens=N;pal=CRC, K need, the Gateway without aerapens; a PUT over the cap), the link flow
with a scripted scan, pushed events, and the log rule (no text, names or secret in its log).
python3 test_signal_standin.py"""
import hashlib
import hmac
import os
import socket
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
STANDIN = os.path.join(HERE, "signal_standin.py")
SECRET = "ABCDEFGHJKMNPQRS"
fails = 0


def check(cond, what):
    global fails
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        fails += 1


def unesc(s):
    out, i = [], 0
    while i < len(s):
        c = s[i]
        if c == "\\" and i + 1 < len(s):
            i += 1
            c = {"t": "\t", "n": "\n", "r": "\r"}.get(s[i], s[i])
        out.append(c)
        i += 1
    return "".join(out)


def esc(s):
    return s.replace("\\", "\\\\").replace("\t", "\\t").replace("\n", "\\n").replace("\r", "\\r")


def hm(kind, a, b, net="signal", secret=SECRET):
    return hmac.new(secret.encode(), ("%s:%s:%s:%s" % (kind, net, a, b)).encode(), hashlib.sha256).hexdigest()


class Client:
    def __init__(self, port):
        self.s = socket.create_connection(("127.0.0.1", port), timeout=5)
        self.buf = b""

    def tx(self, *fields):
        self.s.sendall(("\t".join(esc(str(f)) for f in fields) + "\n").encode())

    def raw(self, b):
        self.s.sendall(b)

    def line(self, timeout=5):
        self.s.settimeout(timeout)
        while b"\n" not in self.buf:
            try:
                d = self.s.recv(65536)
            except socket.timeout:
                return None
            if not d:
                return None
            self.buf += d
        i = self.buf.index(b"\n")
        l, self.buf = self.buf[:i], self.buf[i + 1:]
        return [unesc(x) for x in l.decode().split("\t")]

    def block(self, n):
        while len(self.buf) < n + 1:
            self.buf += self.s.recv(65536)
        d, self.buf = self.buf[:n], self.buf[n + 1:]
        return d

    def until(self, verb, timeout=5):
        end = time.time() + timeout
        got = []
        while time.time() < end:
            l = self.line(max(0.05, end - time.time()))
            if l is None:
                break
            got.append(l)
            if l[0] == verb:
                return got
        return got

    def open(self, secret_ok=True, caps=None, net="signal", major=1):
        cn = "00112233445566778899aabbccddeeff"
        self.tx("HELLO", major, net, "0.9", cn, *([caps] if caps is not None else []))
        c = self.line()
        if not c or c[0] != "C":
            return c
        self.c = c
        if c[4] != hm("gw1", cn, c[3]):
            return ["badproof"]
        self.tx("AUTH", hm("at1", c[3], cn) if secret_ok else "0" * 64)
        return self.line()


class Standin:
    def __init__(self, *opts):
        self.log = tempfile.NamedTemporaryFile("r", suffix=".log", delete=False)
        self.p = subprocess.Popen([sys.executable, "-I", STANDIN, "--port", "0", "--log", self.log.name] + list(opts),
                                  stdout=subprocess.PIPE, text=True)
        self.port = int(self.p.stdout.readline().split()[-1])

    def stop(self):
        self.p.terminate()
        self.p.wait()
        text = open(self.log.name).read()
        os.unlink(self.log.name)
        return text


def main():
    # the opening, the list, history, send
    s = Standin()
    try:
        c = Client(s.port)
        ok = c.open()
        check(ok and ok[0] == "OK" and ok[1] == "1.0" and ok[2:7] == ["4096", "2000", "1048576", "196608", "60"], "OK carries the limits")
        check(len(ok) == 9 and ok[7] == "24576" and ok[8].startswith("net=signal;caps=") and "gw=" in ok[8], "and the pictures' limit, then the extras (net, caps, gw), as the real Gateway sends them")
        check(c.until("S")[0] == ["A", "READY"], "linked: A READY")
        c.tx("PING")
        check(c.line() == ["p"], "PING answered p")
        c.tx("LIST", 0, 50)
        got = c.until("E")
        check(got[0] == ["L", "6", "1"], "L: six rows, one chat with unread")
        rows = [g for g in got if g[0] == "I"]
        check([r[1] for r in rows] == ["c1", "c3", "c2", "c4", "c6", "c5"], "rows newest first, those without messages by name")
        check(rows[0][2:7] == ["U", "-", "1796897100", "2", "Ann Test"] or rows[0][2:6] == ["U", "-", "1796897100", "2"], "Ann's row: unread 2")
        check(rows[1][3] == "P" and rows[3][3] == "R" and rows[5][3] == "N", "flags P, R, N")
        check(got[-1] == ["E", "0", "6"], "E ends the page")
        check([r[8] for r in rows] == ["k3f9a1", "g7b2c9", "-", "-", "n0pic1", "-"], "each row ends with its picture's version (or -)")
        c.tx("ICON", "c1", "64x64", 24576)
        n = c.line()
        check(n[0] == "N" and n[1] == "c1" and n[2] == "k3f9a1" and int(n[5]) > 100, "ICON: N with the version and the bytes' count")
        check(c.block(int(n[5]))[:2] == b"\xff\xd8", "then a JPEG")
        c.tx("ICON", "c2", "64x64", 24576)
        check(c.line()[:6] == ["N", "c2", "-", "0x0", "No picture", "0"], "a chat with none: N with no block")
        c.tx("ICON", "zz", "64x64", 24576)
        check(c.line()[:3] == ["X", "404", "ICON"], "an unknown chat: X 404")
        c.tx("LIST", 4, 50)
        check(c.until("E")[-1] == ["E", "4", "2"], "a later page")
        c.tx("OPEN", "c3", 0, 30)
        got = c.until("G")
        ms = [g for g in got if g[0] == "M"]
        check(len(ms) == 30 and got[-1] == ["G", "c3", "N", "30", "30"], "OPEN: the newest 30, then G")
        check(ms[0][10] == "group note 16" and ms[-1][10] == "group note 45", "oldest first")
        check(len(ms[0]) == 11, "M has ten fields after its verb")
        first = ms[0][2]
        c.tx("OPEN", "c3", first, 30)
        got = c.until("G")
        check(got[-1] == ["G", "c3", "O", "30", "15"], "older: the 15 that remain")
        c.tx("NEXT", "c3", ms[-1][2], 30)
        check(c.until("G")[-1] == ["G", "c3", "W", "30", "0"], "newer: none")
        c.tx("SEND", "c3", ms[-1][2], "t1", "Hi\nthere \u05e9\u05dc\u05d5\u05dd\tend")
        got = c.until("I")
        m = got[0]
        check(m[0] == "M" and m[4] == "o" and m[6] == ms[-1][2] and m[9] == "t1" and m[10] == "Hi\nthere \u05e9\u05dc\u05d5\u05dd\tend",
              "SEND: the message comes back with the tag, the reply and the text unchanged")
        check(got[-1][0] == "I" and got[-1][1] == "c3", "and the row")
        c.tx("SEND", "c4", 0, "t2", "x")
        check(c.line()[:3] == ["X", "403", "SEND:t2"], "a read-only group: X 403")
        c.tx("SEND", "c1", 0, "t3", "y" * 2001)
        check(c.line()[:2] == ["X", "413"], "too long: X 413")
        c.tx("READ", "c1", 99999)
        r = c.line()
        check(r[:3] == ["I", "c1", "U"] and r[5] == "0", "READ gives the row with no unread")
        c.tx("PIC", "c1", "x", 0, "320x240", 32768)
        p = c.line()
        check(p[0] == "P" and p[3] == "64x48" and int(p[5]) > 100, "PIC: P and its size")
        data = c.block(int(p[5]))
        check(data[:2] == b"\xff\xd8" and data[-2:] == b"\xff\xd9", "a JPEG block")
        body = b"\xff\xd8" + os.urandom(100) + b"\xff\xd9"
        c.tx("PUT", "c1", 0, "t4", "photo.jpg", "cap", len(body))
        c.raw(body + b"\n")
        got = c.until("I")
        check(got[0][0] == "M" and got[0][7] == "P" and got[0][9] == "t4" and got[0][10] == "cap", "PUT: the picture's message with the tag")
        c.tx("PUT", "c1", 0, "t5", "x.gif", "", 6)
        c.raw(b"GIF89a\n")
        check(c.line()[:3] == ["X", "415", "PUT:t5"], "a GIF: X 415")
        c.tx("NOPE")
        check(c.line()[:2] == ["X", "405"], "an unknown verb: X 405")
        c.tx("LINK")
        check(c.line()[:2] == ["X", "409"], "LINK while linked: X 409")
        bad = Client(s.port)
        r = bad.open(secret_ok=False)
        check(r and r[:2] == ["X", "401"], "a wrong AUTH: X 401")
    finally:
        text = s.stop()
    for secret in ("Ann", "Ben", "Hi", "group note", "ABCD", "FAKE", "0011"):
        check(secret not in text, "the log has no %r" % secret)

    # before AUTH nothing is given
    s = Standin()
    try:
        c = Client(s.port)
        c.tx("LIST", 0, 50)
        check(c.line()[:2] == ["X", "401"], "no list before AUTH")
    finally:
        s.stop()

    # a bad proof from the Gateway side is visible to the client
    s = Standin("--bad-proof")
    try:
        c = Client(s.port)
        check(c.open() == ["badproof"], "--bad-proof: the client sees the wrong proof")
    finally:
        s.stop()

    # the link flow
    s = Standin("--unlinked", "--qr-seconds", "0.3", "--scan-after", "0.8")
    try:
        c = Client(s.port)
        c.open()
        check(c.line() == ["A", "UNLINKED"], "unlinked: A UNLINKED")
        c.tx("LIST", 0, 5)
        check(c.until("X", 1)[-1][:3] == ["X", "409", "LIST"], "no list while unlinked: X 409")
        c.tx("PAL", 2, "000000ffffff")
        check(c.until("X", 1)[-1][:3] == ["X", "409", "PAL"], "no PAL while unlinked: X 409 (the program sends none before READY)")
        c.tx("LINK")
        got = c.until("S", 3)
        qrs = [g for g in got if g[:2] == ["A", "QR"]]
        check(len(qrs) >= 2 and all(q[3].startswith("sgnl://linkdevice?") and len(q[3]) <= 150 for q in qrs), "QR codes, refreshed")
        check(["A", "WAIT", "Linking..."] in got and ["A", "READY"] in got, "scanned: WAIT then READY")
    finally:
        s.stop()

    s = Standin("--unlinked", "--qr-seconds", "0.2", "--link-fail", "refused")
    try:
        c = Client(s.port)
        c.open()
        c.until("S", 1)
        c.tx("LINK")
        got = c.until("A", 2)
        check(["A", "LINKFAIL", "refused"] in c.until("A", 2) + got, "LINKFAIL")
    finally:
        s.stop()

    # pushed events, a scripted unlink, the phone offline
    s = Standin("--push-after", "0.3", "--unlink-after", "1.0", "--offline-after", "0.6")
    try:
        c = Client(s.port)
        c.open()
        c.until("S")
        c.tx("OPEN", "c1", 0, 30)
        c.until("G")
        got = c.until("A", 3)
        verbs = [g[0] for g in got]
        check("M" in verbs and "I" in verbs and "R" in verbs and "D" in verbs, "pushed M, I, R and D for the open chat")
        check(any(g[:3] == ["H", "offline", "25"] for g in got), "H offline 25")
        check(got[-1][:3] == ["A", "OUT", "unlinked"], "A OUT unlinked")
    finally:
        s.stop()

    # the document's fixed test vectors (GATEWAY-PROTOCOL 3.2), which the Gateway's own tests copy
    cn, gn = "000102030405060708090a0b0c0d0e0f", "f0e1d2c3b4a5968778695a4b3c2d1e0f"
    k7 = "K7M2Q9XA4HBTR3WD"
    check(hm("gw1", cn, gn, "signal", k7) == "3cdeea4e812a2f3e0ef3d26f7fb460c57c7db00b91b8071a32ae53f5a47c4244", "vector: gproof, signal")
    check(hm("at1", gn, cn, "signal", k7) == "d59b3cd7a2860d058fd90268a4994f2229fd0dfc878378efdbcd775bd00efc13", "vector: proof, signal")
    check(hm("gw1", cn, gn, "telegram", k7) == "231fe12badf15b4256bdb6f8e7947da12bad03beb439451fe13c7963c1b30291", "vector: gproof, telegram")
    check(hm("at1", gn, cn, "telegram", k7) == "84046a77eca92bef2f1307b65a66cc09dbea2e8e4c7ff0b572ebac8ae1babc82", "vector: proof, telegram")
    import importlib.util
    spec = importlib.util.spec_from_file_location("signal_standin", STANDIN)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    check(mod.proof(k7, "gw1", "signal", cn, gn) == hm("gw1", cn, gn, "signal", k7) and
          mod.proof(k7, "at1", "telegram", gn, cn) == hm("at1", gn, cn, "telegram", k7), "the stand-in makes the same proofs")

    # HELLO: a network not served, another major, a caps charset it cannot speak, the old HELLO without caps
    s = Standin()
    try:
        c = Client(s.port)
        c.tx("HELLO", 1, "telegram", "0.9", "00112233445566778899aabbccddeeff", "picture=jpeg")
        check(c.line() == ["X", "421", "HELLO", "signal"], "HELLO telegram: X 421 HELLO signal")
        c = Client(s.port)
        c.tx("HELLO", 2, "signal", "0.9", "00112233445566778899aabbccddeeff")
        check(c.line() == ["X", "426", "HELLO", "1"], "HELLO 2: X 426 HELLO 1")
        c = Client(s.port)
        c.tx("HELLO", 1, "signal", "0.9", "00112233445566778899aabbccddeeff", "machine=st;charset=latin1")
        check(c.line() == ["X", "426", "HELLO", "1"], "charset=latin1: X 426")
        c = Client(s.port)
        check(c.open(caps="") and True, "an empty caps field is taken")
        c = Client(s.port)
        ok = c.open()
        check(ok and ok[0] == "OK", "no caps field at all (an older client): taken")
        c.until("S")
        c.tx("PAL", 16, "00" * 48)
        check(c.line()[:3] == ["X", "409", "PAL"], "PAL without picture=pens: X 409")
        c.tx("PIC", "c1", "x", 0, "320x240", 32768)
        check(c.line()[0] == "P", "no caps: PIC gives a JPEG (picture defaults to jpeg)")
    finally:
        s.stop()
    s = Standin("--hello-reject", "421")
    try:
        c = Client(s.port)
        c.tx("HELLO", 1, "signal", "0.9", "00112233445566778899aabbccddeeff")
        check(c.line()[:3] == ["X", "421", "HELLO"], "--hello-reject 421")
    finally:
        s.stop()

    # pens: PAL, K, PIC with pens=N;pal=CRC, an EWPN block; K need; a Gateway without aerapens
    def pal(n):
        return bytes(v for i in range(n) for v in [i * 255 // (n - 1)] * 3)
    import zlib
    for n in (2, 4, 16, 256):
        s = Standin()
        try:
            c = Client(s.port)
            check(c.open(caps="machine=st;picture=pens;colors=%d;maxpic=640x400;lang=en;charset=utf8" % n)[0] == "OK", "pens, %d: opened" % n)
            c.until("S")
            rgb = pal(n)
            crc = "%08x" % (zlib.crc32(rgb) & 0xffffffff)
            c.tx("PAL", n, rgb.hex())
            check(c.line() == ["K", crc], "PAL %d: K with the CRC-32 of the colors" % n)
            c.tx("PIC", "c1", "x", 0, "240x180", 32768, "pens=%d;pal=%s" % (n, crc))
            p = c.line()
            check(p[0] == "P" and p[3] == "64x48" and int(p[5]) > 20, "PIC pens=%d: P" % n)
            d = c.block(int(p[5]))
            check(d[:4] == b"EWPN" and d[7] == n - 1 and d[16:20] == bytes.fromhex(crc) and d[4] == 1, "an EWPN block with the palette's CRC")
            rowbytes = (64 * {2: 1, 4: 2, 16: 4, 256: 8}[n] + 7) // 8
            check(len(d) == 20 + rowbytes * 48, "its size is the header and the rows")
            c.tx("PIC", "c1", "x", 0, "240x180", 32768, "pens=%d;pal=%08x" % (n, 0))
            check(c.line() == ["K", "need", "c1", "x"], "another palette's CRC: K need chat id")
        finally:
            text = s.stop()
        check("hello picture=pens colors=%d" % n in text, "the log says the picture class and the colors, no more")
    s = Standin("--no-aerapens")
    try:
        c = Client(s.port)
        c.open(caps="picture=pens;colors=16")
        c.until("S")
        c.tx("PAL", 16, pal(16).hex())
        crc = c.line()[1]
        c.tx("PIC", "c1", "x", 0, "240x180", 32768, "pens=16;pal=" + crc)
        p = c.line()
        check(p[0] == "P" and p[3] == "0x0" and p[5] == "0" and "not available" in p[4], "no aerapens: P 0x0 with the Gateway's text")
    finally:
        s.stop()
    s = Standin("--forget-pal", "1")
    try:
        c = Client(s.port)
        c.open(caps="picture=pens;colors=4")
        c.until("S")
        c.tx("PAL", 4, pal(4).hex())
        crc = c.line()[1]
        c.tx("PIC", "c1", "x", 0, "240x180", 32768, "pens=4;pal=" + crc)
        c.block(int(c.line()[5]))
        c.tx("PIC", "c1", "y", 0, "240x180", 32768, "pens=4;pal=" + crc)
        check(c.line() == ["K", "need", "c1", "y"], "--forget-pal: K need after the first picture")
        c.tx("PAL", 4, pal(4).hex())
        check(c.line() == ["K", crc], "PAL again: K")
        c.tx("PIC", "c1", "y", 0, "240x180", 32768, "pens=4;pal=" + crc)
        check(c.line()[0] == "P", "and the picture comes")
    finally:
        s.stop()

    # PUT: the cap is announced and kept (X 413, the connection closed, the block unread)
    s = Standin("--max-put", "8388608")
    try:
        c = Client(s.port)
        ok = c.open()
        check(ok[4] == "8388608", "--max-put 8388608 is announced in OK")
        c.until("S")
        c.tx("PUT", "c1", 0, "t9", "big.jpg", "", 8388609)
        check(c.line()[:3] == ["X", "413", "PUT:t9"], "a PUT over the cap: X 413")
        check(c.line(2) is None, "and the Gateway closes the connection")
    finally:
        s.stop()

    print("signal stand-in selftest: %s" % ("all passed" if not fails else "%d failure(s)" % fails))
    sys.exit(1 if fails else 0)


main()
