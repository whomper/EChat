#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""Self-test of signal_standin.py with a minimal client written from docs/GATEWAY-SIGNAL.md alone: the opening
(HELLO, the proofs both ways, AUTH, a wrong one), the list, history pages, send and reply, read marks, pictures down
and up, the link flow with a scripted scan, pushed events, and the log rule (no text, names or secret in its log).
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


def hm(kind, a, b):
    return hmac.new(SECRET.encode(), ("%s:%s:%s" % (kind, a, b)).encode(), hashlib.sha256).hexdigest()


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

    def open(self, secret_ok=True):
        cn = "00112233445566778899aabbccddeeff"
        self.tx("HELLO", 1, "signal", "0.9", cn)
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
        check(ok and ok[0] == "OK" and ok[2:] == ["4096", "2000", "1048576", "196608", "60", "24576"], "OK carries the limits (and the pictures' last)")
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

    print("signal stand-in selftest: %s" % ("all passed" if not fails else "%d failure(s)" % fails))
    sys.exit(1 if fails else 0)


main()
