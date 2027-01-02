#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""signal_standin.py - a stand-in Gateway for EChat's Signal service (docs/GATEWAY-PROTOCOL.md, protocol 1.0, and
docs/GATEWAY-SIGNAL.md): the lines and blocks of the spec over plain TCP on 127.0.0.1, so the Signal adapter can be tested with no signal-cli, no
account, no phone number and no contact with Signal. Python stdlib only. Fixed fake data only: contacts "Ann Test",
"Ben Sample", "Cleo Example", groups "Family group (fake)" and "Atari club (fake)", a Note to Self, a fake
sgnl://linkdevice text for the link flow, one fake pairing secret.

Logs (stderr, or --log FILE) carry the verbs and counts only: never a message, a name, a secret, a proof or a nonce.

usage: signal_standin.py [--port PORT] [--log FILE] [--secret S] [options]
  --unlinked          start with no linked account: LINK starts the link flow (default: linked and ready)
  --qr-seconds F      a link QR lasts this long and a fresh one follows (default 60)
  --scan-after F      the "phone" scans the first QR this many seconds after it was shown (default: never)
  --link-fail R       the link attempt ends with A LINKFAIL R after the first QR's life
  --link-fail-seq A,B the first attempt fails with reason A, the second with B, ... (the last one repeats): the rig's
                      refused, limit and other alerts in one run
  --trigger FILE      the scripted events below (push, unlink, expire, offline, silent, close) count their seconds from the moment
                      FILE exists instead of from AUTH (a rig that has more to do first than a clock can promise, on a busy machine)
  --push-after F      F seconds after AUTH: a new message from Ann (M when her chat is open, I always),
                      then R (our message read) and D (a message deleted), a few 0.1 s apart
  --unlink-after F    F seconds after AUTH: A OUT unlinked (the account is unlinked on the phone)
  --expire-after F    the same with A OUT expired
  --offline-after F   F seconds after AUTH: H offline 25 ... then H offline 0 0.3 s later
  --close-after F     the first connection that authenticates is closed F seconds after AUTH, once
  --drop-first N      the first N connections are closed at once without a word (a Gateway coming up)
  --slow-ms N         every answer waits N ms (a slow Gateway)
  --silent-after F    F seconds after AUTH the stand-in reads and says nothing more (a hung Gateway)
  --bad-proof         C carries a wrong proof (the adapter must refuse the Gateway)
  --lockout           AUTH is answered X 423 and the connection closed
  --oversize-line     one line of 5000 bytes is sent right after OK (the adapter must skip it)
  --oversize-photo    PIC is answered by a block bigger than the limit the stand-in announced
  --no-icons          an old Gateway: OK has no seventh field, I rows no picture version, ICON is not a verb it knows
  --icon-change       Ann's picture changes after the first ICON for it: a new version in her row (pushed), another picture
  --slow-icons MS     ICON is answered after MS milliseconds
  --no-photo          PIC is answered "the picture is gone" (P with 0x0 and a reason)
  --send-fail         SEND is answered X 403
  --rate-limit N      the first N SENDs are answered X 429 and Z 1
  --send-silent       SEND is never answered (the adapter's timeout)
  --max-put N         the largest PUT it takes, announced in OK (default 1048576, Signal's; Telegram's would be 8 MB). A PUT
                      over it is answered X 413 and the connection closed, the block unread (protocol 8.4)
  --no-aerapens       a pens PIC is answered "pictures for this screen are not available" (P with 0x0): the Gateway
                      without aerapens (protocol 8.3, open point 13)
  --pal-409 N         the first N PALs of a linked account are answered X 409 PAL (unlinked while running), then A READY
  --forget-pal N      the palette is forgotten after the first N pens PICs: the next is answered K need (the Gateway's
                      cache lost it), once
  --need-always       every pens PIC is answered K need (the adapter must give up, not loop)
  --hello-reject R    HELLO is answered X R HELLO and the connection closed (421: not served, 426: another version)
  HELLO's caps are read (machine, picture, colors, maxpic, lang, charset); the log says what it was told (picture and
  the number of colors only). A caps charset other than utf8 is X 426 HELLO; a network other than signal X 421 HELLO signal.
  PAL n hex (picture=pens) is answered K <crc>; PIC with pens=N;pal=CRC is answered with the EWPN fixture of N pens
  (tests/standin/ewpn_fixtures.py, made by mkpens.py with aerapens), or K need chat id when the palette is not held.
  prints "signal-standin tcp PORT" when it listens (PORT 0 = any free port).
"""
import argparse
import os
import hashlib
import hmac
import select
import socket
import socketserver
import sys
import threading
import time
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ewpn_fixtures  # noqa: E402

PROTO_MAJOR = 1
MAX_LINE = 4096
MAX_TEXT = 2000
GW_VERSION = "standin-1"
NETWORK = "signal"
MAX_PHOTO = 196608
MAX_ICON = 24576
SECRET = "ABCDEFGHJKMNPQRS"	# fake; the adapter is given "ABCD-EFGH-JKMN-PQRS"

JPEG = bytes.fromhex(
    "ffd8ffe000104a46494600010100000100010000ffdb004300100b0c0e0c0a100e0d0e1211101318281a181616183123"
    "251d283a333d3c3933383740485c4e404457453738506d51575f626768673e4d71797064785c656763ffdb0043011112"
    "121815182f1a1a2f63423842636363636363636363636363636363636363636363636363636363636363636363636363"
    "6363636363636363636363636363ffc00011080030004003012200021101031101ffc4001f0000010501010101010100"
    "000000000000000102030405060708090a0bffc400b5100002010303020403050504040000017d010203000411051221"
    "31410613516107227114328191a1082342b1c11552d1f02433627282090a161718191a25262728292a3435363738393a"
    "434445464748494a535455565758595a636465666768696a737475767778797a838485868788898a9293949596979899"
    "9aa2a3a4a5a6a7a8a9aab2b3b4b5b6b7b8b9bac2c3c4c5c6c7c8c9cad2d3d4d5d6d7d8d9dae1e2e3e4e5e6e7e8e9eaf1"
    "f2f3f4f5f6f7f8f9faffc4001f0100030101010101010101010000000000000102030405060708090a0bffc400b51100"
    "020102040403040705040400010277000102031104052131061241510761711322328108144291a1b1c109233352f015"
    "6272d10a162434e125f11718191a262728292a35363738393a434445464748494a535455565758595a63646566676869"
    "6a737475767778797a82838485868788898a92939495969798999aa2a3a4a5a6a7a8a9aab2b3b4b5b6b7b8b9bac2c3c4"
    "c5c6c7c8c9cad2d3d4d5d6d7d8d9dae2e3e4e5e6e7e8e9eaf2f3f4f5f6f7f8f9faffda000c03010002110311003f00e1"
    "d62a9962a9d62a9562a498a9d52058aa658aa758aa658aa933b69d52058aa658aa658aa658aad33ba9d52058aa658aa7"
    "58aa658aa933ba9d530d62a9962a9d62a9962ae34cf85a7548162a9562a9d62a9962aa4ceda7548162a9962a9d62a956"
    "2ab4ceea7548562a9562a9d62a9962aa4ceea754c458aa558aa758aa658ab8d33e169d52058aa658aa758aa558aa933b"
    "69d52058aa658aa758aa658aad33ba9d52058aa658aa658aa658aa933ba9d53fffd9")
JPEG_W, JPEG_H = 64, 48
OPTS = None
PAL409 = [0]
LOGF = None
LOGLOCK = threading.Lock()


def log(s):
    with LOGLOCK:
        (LOGF or sys.stderr).write(s + "\n")
        (LOGF or sys.stderr).flush()


# ---- the lines of the spec ----
def esc(s):
    return s.replace("\\", "\\\\").replace("\t", "\\t").replace("\n", "\\n").replace("\r", "\\r")


def unesc(s):
    out = []
    i = 0
    while i < len(s):
        c = s[i]
        if c == "\\" and i + 1 < len(s):
            i += 1
            c = {"t": "\t", "n": "\n", "r": "\r"}.get(s[i], s[i])
        out.append(c)
        i += 1
    return "".join(out)


def mkline(*fields):
    return ("\t".join(esc(str(f)) for f in fields) + "\n").encode("utf-8")


def proof(secret, kind, network, a, b):
    """HMAC-SHA256(secret, kind ":" network ":" a ":" b), lower case hex (GATEWAY-PROTOCOL 3.2): kind gw1 or at1"""
    return hmac.new(secret.encode(), ("%s:%s:%s:%s" % (kind, network, a, b)).encode(), hashlib.sha256).hexdigest()


def parse_caps(s):
    """HELLO's caps field: key=value pairs joined by ';' (keys lower case, unknown ones ignored)"""
    d = {}
    for part in s.split(";"):
        if "=" in part:
            k, v = part.split("=", 1)
            d[k.strip()] = v.strip()
    return d


# ---- the fake world ----
class Chat:
    def __init__(self, cid, title, kind, flags=""):
        self.id, self.title, self.kind, self.flags = cid, title, kind, flags
        self.icon = ""	# the picture's version token (docs/PROPOSAL-GATEWAY-ICONS.md), "" none
        self.msgs = []	# dicts: id, time, flags, sender, reply, kind, extra, text
        self.unread = 0


class World:
    def __init__(self):
        self.lock = threading.Lock()
        self.linked = not OPTS.unlinked
        self.chats = []
        self.next_id = 5000
        self.conns = 0
        self.auth_bad = 0
        self.closed_once = False
        self.sends = 0
        self.link_attempts = 0
        t0 = 1796900000
        ann = self.add("c1", "Ann Test", "U")
        ben = self.add("c2", "Ben Sample", "U")
        fam = self.add("c3", "Family group (fake)", "G", "P")
        club = self.add("c4", "Atari club (fake)", "G", "R")
        self.add("c5", "Note to Self", "U", "N")
        cleo = self.add("c6", "Cleo Example", "U")
        ann.icon, fam.icon, cleo.icon = "k3f9a1", "g7b2c9", "n0pic1"       # Ben has none; Cleo has a version but no picture
        self.put(ann, t0 - 5000, "", "", "T", "", "Hello from Ann")
        self.put(ann, t0 - 4900, "or", "", "T", "", "Hi Ann")
        self.put(ann, t0 - 4000, "", "", "T", "", "\u05e9\u05dc\u05d5\u05dd Ann")
        m = self.put(ann, t0 - 3000, "", "", "T", "", "Dinner at 8?")
        m = self.put(ann, t0 - 2900, "", "", "P", "%dx%d" % (JPEG_W, JPEG_H), "Look at this")
        ann.unread = 2
        self.put(ben, t0 - 9000, "", "", "T", "", "ok")
        for i in range(1, 46):
            self.put(fam, t0 - 8000 + i * 10, "o" if i % 7 == 0 else "", "" if i % 7 == 0 else ("Ben" if i % 2 else "Cleo"),
                     "T", "", "group note %d" % i)
        self.put(club, t0 - 20000, "", "Ada", "X", "Voice message 0:12", "")

    def add(self, cid, title, kind, flags=""):
        c = Chat(cid, title, kind, flags)
        self.chats.append(c)
        return c

    def put(self, chat, t, flags, sender, kind, extra, text, reply=""):
        self.next_id += 1
        m = dict(id=str(self.next_id), time=t, flags=flags, sender=sender, reply=reply, kind=kind, extra=extra, text=text)
        chat.msgs.append(m)
        return m

    def chat(self, cid):
        for c in self.chats:
            if c.id == cid:
                return c
        return None

    def rows(self):
        return sorted(self.chats, key=lambda c: (-(c.msgs[-1]["time"] if c.msgs else 0), c.title))

    def row_line(self, c):
        last = c.msgs[-1] if c.msgs else None
        prev = ""
        if last:
            prev = last["text"] or last["extra"] or ""
            if c.kind == "G" and last["sender"]:
                prev = last["sender"].split()[0] + ": " + prev
        row = ["I", c.id, c.kind, c.flags or "-", last["time"] if last else 0, c.unread, c.title, prev]
        if not OPTS.no_icons:
            row.append(c.icon or "-")
        return mkline(*row)


_icons = {}


def icon_jpeg(ver):
    """a small fake picture for a version token: a flat color from the token and a white disc (no real face)"""
    if ver not in _icons:
        import io
        from PIL import Image, ImageDraw
        h = sum(ord(ch) * (i + 3) for i, ch in enumerate(ver))
        im = Image.new("RGB", (48, 48), (60 + h * 37 % 160, 60 + h * 91 % 160, 60 + h * 53 % 160))
        ImageDraw.Draw(im).ellipse((12, 8, 36, 32), fill=(255, 255, 255))
        b = io.BytesIO()
        im.save(b, "JPEG", quality=85)
        _icons[ver] = b.getvalue()
    return _icons[ver]


def msg_line(chat, m, tag="-"):
    return mkline("M", chat.id, m["id"], m["time"], m["flags"] or "-", m["sender"] or "-", m["reply"] or "-", m["kind"],
                  m["extra"] or "-", tag, m["text"])


WORLD = None


class Conn:
    def __init__(self, sock):
        self.s = sock
        self.buf = b""
        self.open_chat = ""
        self.authed = False
        self.due = []	# (time, function)
        self.t_auth = 0
        self.silent = False
        self.nline = 0
        self.dead = False
        self.caps = {}
        self.pal = None	# the connection's palette (PAL): the colors' bytes
        self.pics = 0	# pens PICs answered
        self.forgot = False

    def send(self, data):
        try:
            self.s.sendall(data)
        except OSError:
            self.dead = True

    def after(self, secs, fn):
        self.due.append((time.time() + secs, fn))

    def readline(self, timeout):
        """one line (with its LF), or None on timeout; b"" when closed"""
        end = time.time() + timeout
        while b"\n" not in self.buf:
            left = end - time.time()
            if left <= 0:
                return None
            r, _, _ = select.select([self.s], [], [], left)
            if not r:
                return None
            try:
                d = self.s.recv(65536)
            except OSError:
                return b""
            if not d:
                return b""
            self.buf += d
            if len(self.buf) > 8192 and b"\n" not in self.buf:
                self.buf = self.buf[-100:]
        i = self.buf.index(b"\n")
        line, self.buf = self.buf[:i + 1], self.buf[i + 1:]
        return line

    def readn(self, n, timeout=10):
        end = time.time() + timeout
        while len(self.buf) < n:
            left = end - time.time()
            if left <= 0:
                return None
            r, _, _ = select.select([self.s], [], [], left)
            if not r:
                return None
            d = self.s.recv(65536)
            if not d:
                return None
            self.buf += d
        d, self.buf = self.buf[:n], self.buf[n:]
        return d


def a_state(conn):
    if WORLD.linked:
        conn.send(mkline("A", "READY"))
    else:
        conn.send(mkline("A", "UNLINKED"))


def start_link(conn, n=1):
    """a QR now, a fresh one every --qr-seconds, the scan or the failure as scripted"""
    st = conn.link
    if st["done"] or conn.dead:
        return
    life = OPTS.qr_seconds
    conn.send(mkline("A", "QR", int(round(life)) if life >= 1 else 1, "sgnl://linkdevice?uuid=FAKE%d&pub_key=FAKEKEY%d" % (n, n)))
    log("tx A QR %d" % n)
    t_scan = st["t_scan"]
    if t_scan is not None and time.time() + life > t_scan:
        conn.after(max(0.0, t_scan - time.time()), lambda: finish_link(conn))
    elif st.get("fail"):
        conn.after(life, lambda: fail_link(conn, st["fail"]))
    else:
        conn.after(life, lambda: start_link(conn, n + 1))


def finish_link(conn):
    st = conn.link
    if st["done"]:
        return
    st["done"] = True
    WORLD.linked = True
    conn.send(mkline("A", "WAIT", "Linking..."))
    conn.send(mkline("A", "READY"))
    conn.send(mkline("S", "Loading contacts..."))
    log("tx A READY (linked)")


def fail_link(conn, why):
    conn.link["done"] = True
    conn.send(mkline("A", "LINKFAIL", why))
    conn.send(mkline("A", "UNLINKED"))
    log("tx A LINKFAIL")


def script_after_auth(conn):
    o = OPTS
    if o.trigger and not os.path.exists(o.trigger):
        def poll():
            if os.path.exists(o.trigger):
                log("trigger")
                script_after_auth(conn)
            else:
                conn.after(0.5, poll)
        conn.after(0.5, poll)
        return
    if o.push_after is not None:
        def push():
            w = WORLD
            with w.lock:
                ann = w.chat("c1")
                m = w.put(ann, 1796900300, "", "", "T", "", "Dinner at 9? (pushed)")
                ann.unread += 1
                if conn.open_chat == "c1":
                    conn.send(msg_line(ann, m))
                conn.send(w.row_line(ann))
            log("tx push M/I")
            conn.after(0.15, lambda: (conn.send(mkline("R", "c1", WORLD.chat("c1").msgs[1]["id"])), log("tx R")))
            conn.after(0.3, lambda: (conn.send(mkline("D", "c1", WORLD.chat("c1").msgs[0]["id"])), log("tx D")))
        conn.after(o.push_after, push)
    if o.unlink_after is not None:
        def out():
            WORLD.linked = False
            conn.send(mkline("A", "OUT", "unlinked"))
            conn.send(mkline("A", "UNLINKED"))
            log("tx A OUT unlinked")
        conn.after(o.unlink_after, out)
    if o.expire_after is not None:
        def exp():
            WORLD.linked = False
            conn.send(mkline("A", "OUT", "expired"))
            log("tx A OUT expired")
        conn.after(o.expire_after, exp)
    if o.offline_after is not None:
        conn.after(o.offline_after, lambda: (conn.send(mkline("H", "offline", 25, "Phone not seen for 25 days: open Signal on it")), log("tx H offline")))
        conn.after(o.offline_after + 0.3, lambda: (conn.send(mkline("H", "offline", 0, "Phone seen again")), log("tx H offline 0")))
    if o.silent_after is not None:
        def hush():
            conn.silent = True
            log("silent now")
        conn.after(o.silent_after, hush)
    if o.close_after is not None and not WORLD.closed_once:
        def cl():
            WORLD.closed_once = True
            log("closing the connection (scripted)")
            conn.dead = True
        conn.after(o.close_after, cl)


def pic_pens(conn, f):
    """PIC in pens: <chat> <id> <big> <WxH> <bytes> pens=N;pal=CRC (protocol 8.3)"""
    opts = parse_caps(f[6]) if len(f) > 6 else {}
    n = int(opts.get("pens", "0")) if opts.get("pens", "0").isdigit() else 0
    log("rx PIC pens=%d" % n)
    if OPTS.no_aerapens:
        conn.send(mkline("P", f[1], f[2], "0x0", "Pictures for this screen are not available on the Gateway (no aerapens)", 0))
        return
    if OPTS.forget_pal and conn.pics >= OPTS.forget_pal and not conn.forgot:
        conn.pal, conn.forgot = None, True	# once
    held = conn.pal is not None and not OPTS.need_always
    if n not in ewpn_fixtures.EWPN:
        conn.send(mkline("X", 400, "PIC", "pens= is 2, 4, 16 or 256"))
        return
    if not held or "%08x" % (zlib.crc32(conn.pal) & 0xffffffff) != opts.get("pal", "") or len(conn.pal) != 3 * n:
        conn.send(mkline("K", "need", f[1], f[2]))
        log("tx K need")
        return
    conn.pics += 1
    data = bytearray(ewpn_fixtures.EWPN[n])
    data[16:20] = (zlib.crc32(conn.pal) & 0xffffffff).to_bytes(4, "big")
    conn.send(mkline("P", f[1], f[2], "%dx%d" % (JPEG_W, JPEG_H), "-", len(data)))
    conn.send(bytes(data) + b"\n")


def handle(conn, line):
    """one request line from the Atari (bytes); the answers are sent"""
    raw = line.rstrip(b"\n")
    if len(line) > MAX_LINE:
        conn.send(mkline("X", 400, "-", "Line too long"))
        log("rx line too long")
        return
    try:
        f = [unesc(x) for x in raw.decode("utf-8").split("\t")]
    except UnicodeDecodeError:
        conn.send(mkline("X", 400, "-", "Not UTF-8"))
        return
    verb = f[0]
    log("rx %s" % (verb if len(verb) < 12 and verb.isalpha() else "?"))
    w = WORLD
    if OPTS.slow_ms and verb != "HELLO":
        time.sleep(OPTS.slow_ms / 1000.0)
    if not conn.authed:
        if verb == "HELLO":
            if len(f) < 5 or OPTS.hello_reject:
                conn.send(mkline("X", OPTS.hello_reject or 400, "HELLO", "signal" if OPTS.hello_reject == 421 else "1"))
                log("hello refused %s" % (OPTS.hello_reject or 400))
                conn.dead = True
                return
            if f[1] != str(PROTO_MAJOR):
                conn.send(mkline("X", 426, "HELLO", str(PROTO_MAJOR)))
                log("hello refused 426")
                conn.dead = True
                return
            if f[2] != NETWORK:
                conn.send(mkline("X", 421, "HELLO", NETWORK))
                log("hello refused 421")
                conn.dead = True
                return
            conn.caps = parse_caps(f[5]) if len(f) > 5 else {}
            if conn.caps.get("charset", "utf8") != "utf8":
                conn.send(mkline("X", 426, "HELLO", str(PROTO_MAJOR)))
                log("hello refused 426")
                conn.dead = True
                return
            conn.picture = conn.caps.get("picture", "jpeg")
            if not (len(f[4]) == 32 and all(c in "0123456789abcdef" for c in f[4])):
                conn.send(mkline("X", 400, "HELLO", "Bad nonce"))
                conn.dead = True
                return
            log("hello picture=%s colors=%s machine=%s maxpic=%s" % (conn.picture[:5], conn.caps.get("colors", "-")[:3],
                                                                    conn.caps.get("machine", "-")[:6], conn.caps.get("maxpic", "-")[:9]))
            conn.cnonce = f[4]
            conn.gnonce = hashlib.sha256((conn.cnonce + "gnonce").encode()).hexdigest()[:32]
            gp = proof(SECRET, "gw1", NETWORK, conn.cnonce, conn.gnonce)
            if OPTS.bad_proof:
                gp = "0" * 64
            conn.send(mkline("C", "1.0", GW_VERSION, conn.gnonce, gp))
        elif verb == "AUTH":
            if OPTS.lockout:
                conn.send(mkline("X", 423, "AUTH", "Locked out for 60 s"))
                conn.dead = True
                return
            want = proof(SECRET, "at1", NETWORK, conn.gnonce, conn.cnonce) if hasattr(conn, "gnonce") else ""
            if len(f) < 2 or not hmac.compare_digest(f[1], want):
                w.auth_bad += 1
                log("auth bad")
                conn.send(mkline("X", 401, "AUTH", "That is not the pairing secret"))
                conn.dead = True
                return
            conn.authed = True
            conn.t_auth = time.time()
            log("auth ok")
            # the real Gateway's order (28 Dec 2026): the pictures' limit (0: none) 7th, the net words after it
            conn.send(mkline("OK", "1.0", MAX_LINE, MAX_TEXT, OPTS.max_put, MAX_PHOTO, int(OPTS.qr_seconds),
                             0 if OPTS.no_icons else MAX_ICON,
                             "net=signal;caps=groups,photos,sendphotos,reply,receipts,note;gw=" + GW_VERSION))
            if OPTS.oversize_line:
                conn.send(b"X\t400\t-\t" + b"y" * 5000 + b"\n")
            a_state(conn)
            conn.send(mkline("S", "Online"))
            script_after_auth(conn)
        else:
            conn.send(mkline("X", 401, verb[:12], "Say HELLO and AUTH first"))
        return
    if verb == "PING":
        conn.send(b"p\n")
    elif verb == "BYE":
        conn.dead = True
    elif verb == "STOP":
        pass
    elif verb == "LINK":
        if w.linked:
            conn.send(mkline("X", 409, "LINK", "Already linked"))
        else:
            seq = OPTS.link_fail_seq.split(",") if OPTS.link_fail_seq else []
            fail = seq[min(w.link_attempts, len(seq) - 1)] if seq else OPTS.link_fail
            w.link_attempts += 1
            conn.link = dict(done=False, fail=fail,
                             t_scan=time.time() + OPTS.scan_after if OPTS.scan_after is not None else None)
            start_link(conn)
    elif verb == "SIGNOUT":
        w.linked = False
        conn.send(mkline("A", "OUT", "signout"))
        log("tx A OUT signout")
    elif not w.linked:
        conn.send(mkline("X", 409, verb[:12], "Not linked"))
        log("tx X 409 %s (not linked)" % verb[:12])
    elif verb == "PAL" and PAL409[0] > 0:
        PAL409[0] -= 1	# unlinked while running: the refusal, then the account's state again (READY)
        conn.send(mkline("X", 409, "PAL", "Not linked"))
        log("tx X 409 PAL (unlinked while running)")
        a_state(conn)
    elif verb == "LIST":
        off, n = int(f[1]), min(int(f[2]), 50)
        with w.lock:
            rows = w.rows()
            conn.send(mkline("L", len(rows), sum(1 for c in rows if c.unread)))
            part = rows[off:off + n]
            for c in part:
                conn.send(w.row_line(c))
            conn.send(mkline("E", off, len(part)))
    elif verb in ("OPEN", "NEXT"):
        c = w.chat(f[1])
        if not c:
            conn.send(mkline("X", 404, verb, "No such chat"))
            return
        n = min(int(f[3]), 30)
        ref = f[2]
        with w.lock:
            ms = c.msgs
            if verb == "NEXT":
                sel, d = [m for m in ms if int(m["id"]) > int(ref)][:n], "W"
            elif ref == "0":
                sel, d = ms[-n:], "N"
            else:
                sel, d = [m for m in ms if int(m["id"]) < int(ref)][-n:], "O"
            if verb == "OPEN":
                conn.open_chat = c.id
            for m in sel:
                conn.send(msg_line(c, m))
            conn.send(mkline("G", c.id, d, n, len(sel)))
    elif verb == "CLOSE":
        conn.open_chat = ""
    elif verb == "READ":
        c = w.chat(f[1])
        if c:
            with w.lock:
                c.unread = sum(1 for m in c.msgs if "o" not in m["flags"] and int(m["id"]) > int(f[2]))
                conn.send(w.row_line(c))
    elif verb == "SEND":
        c = w.chat(f[1])
        tag, text = f[3], f[4] if len(f) > 4 else ""
        w.sends += 1
        if OPTS.send_silent:
            return
        if not c:
            conn.send(mkline("X", 404, "SEND:" + tag, "No such chat"))
        elif len(text.encode()) > MAX_TEXT or not text:
            conn.send(mkline("X", 413 if text else 400, "SEND:" + tag, "Text too long or empty"))
        elif OPTS.send_fail or "R" in c.flags:
            conn.send(mkline("X", 403, "SEND:" + tag, "You can not write in this chat"))
        elif w.sends <= OPTS.rate_limit:
            conn.send(mkline("X", 429, "SEND:" + tag, "Signal asks for a pause"))
            conn.send(mkline("Z", 1, "Signal asks for a pause"))
        else:
            with w.lock:
                m = w.put(c, 1796900400 + w.sends, "o", "", "T", "", text, f[2] if f[2] != "0" else "")
                conn.send(msg_line(c, m, tag))
                conn.send(w.row_line(c))
    elif verb == "ICON" and not OPTS.no_icons:
        c = w.chat(f[1])
        if OPTS.slow_icons:
            time.sleep(OPTS.slow_icons / 1000.0)
        if not c:
            conn.send(mkline("X", 404, "ICON", "No such chat"))
        elif not c.icon or c.icon == "n0pic1":
            conn.send(mkline("N", f[1], "-", "0x0", "No picture", 0))
        else:
            data = icon_jpeg(c.icon)
            conn.send(mkline("N", f[1], c.icon, "48x48", "-", len(data)))
            conn.send(data + b"\n")
            if OPTS.icon_change and c.id == "c1" and c.icon == "k3f9a1":
                with w.lock:
                    c.icon = "k3f9a2"      # the contact changed her picture: a new version, her row pushed
                    conn.send(w.row_line(c))
                log("tx I (a new picture version)")
    elif verb == "PIC":
        c = w.chat(f[1])
        if not c:
            conn.send(mkline("X", 404, "PIC", "No such chat"))
        elif OPTS.no_photo:
            conn.send(mkline("P", f[1], f[2], "0x0", "The picture is no longer on the Gateway", 0))
        elif getattr(conn, "picture", "jpeg") == "pens":
            pic_pens(conn, f)
        elif OPTS.oversize_photo:
            n = MAX_PHOTO + 5000
            conn.send(mkline("P", f[1], f[2], "640x480", "-", n))
            conn.send(b"\xff\xd8" + b"\0" * (n - 2) + b"\n")
        else:
            conn.send(mkline("P", f[1], f[2], "%dx%d" % (JPEG_W, JPEG_H), "-", len(JPEG)))
            conn.send(JPEG + b"\n")
    elif verb == "PAL":
        n = int(f[1]) if len(f) > 2 and f[1].isdigit() else 0
        try:
            rgb = bytes.fromhex(f[2]) if len(f) > 2 else b""
        except ValueError:
            rgb = b""
        if getattr(conn, "picture", "jpeg") != "pens" or n not in (2, 4, 16, 256) or len(rgb) != 3 * n:
            conn.send(mkline("X", 400 if getattr(conn, "picture", "jpeg") == "pens" else 409, "PAL", "Not a palette"))
            return
        conn.pal = rgb
        conn.send(mkline("K", "%08x" % (zlib.crc32(rgb) & 0xffffffff)))
        log("rx PAL %d crc %08x" % (n, zlib.crc32(rgb) & 0xffffffff))
    elif verb == "PUT":
        n = int(f[6])
        if n > OPTS.max_put or n < 1:
            conn.send(mkline("X", 413 if n > 0 else 400, "PUT:" + f[3], "Too large"))
            log("rx PUT too large")
            conn.dead = True	# the Gateway will not read a block it cannot size (protocol 8.4)
            return
        data = conn.readn(n + 1)
        if data is None:
            conn.send(mkline("X", 408, "PUT:" + f[3], "The picture did not arrive"))
            return
        c = w.chat(f[1])
        tag = f[3]
        if not (data[:2] == b"\xff\xd8" or data[:4] == b"\x89PNG"):
            conn.send(mkline("X", 415, "PUT:" + tag, "Only JPEG and PNG"))
        elif not c or "R" in c.flags:
            conn.send(mkline("X", 403, "PUT:" + tag, "You can not write in this chat"))
        else:
            w.sends += 1
            with w.lock:
                m = w.put(c, 1796900500 + w.sends, "o", "", "P", "%dx%d" % (JPEG_W, JPEG_H), f[5])
                conn.send(msg_line(c, m, tag))
                conn.send(w.row_line(c))
            log("rx PUT block %d bytes" % n)
    else:
        conn.send(mkline("X", 405, verb[:12], "Unknown request"))


class H(socketserver.BaseRequestHandler):
    def handle(self):
        conn = Conn(self.request)
        w = WORLD
        with w.lock:
            w.conns += 1
            k = w.conns
        log("conn open %d" % k)
        if k <= OPTS.drop_first:
            log("dropped")
            return
        conn.t0 = time.time()
        try:
            while not conn.dead:
                now = time.time()
                if conn.due:
                    conn.due.sort(key=lambda x: x[0])
                    if conn.due[0][0] <= now:
                        _, fn = conn.due.pop(0)
                        fn()
                        continue
                wait = min(0.5, conn.due[0][0] - now) if conn.due else 0.5
                if not conn.authed and now - conn.t0 > 10:
                    break
                line = conn.readline(max(0.0, wait))
                if line is None:
                    continue
                if line == b"":
                    break
                if conn.silent:
                    continue
                handle(conn, line)
        finally:
            log("conn closed")


def main():
    global OPTS, LOGF, WORLD
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--port", type=int, default=0)
    ap.add_argument("--log")
    ap.add_argument("--unlinked", action="store_true")
    ap.add_argument("--qr-seconds", type=float, default=60.0)
    ap.add_argument("--scan-after", type=float, default=None)
    ap.add_argument("--link-fail")
    ap.add_argument("--link-fail-seq")
    ap.add_argument("--trigger")
    ap.add_argument("--push-after", type=float, default=None)
    ap.add_argument("--unlink-after", type=float, default=None)
    ap.add_argument("--expire-after", type=float, default=None)
    ap.add_argument("--offline-after", type=float, default=None)
    ap.add_argument("--close-after", type=float, default=None)
    ap.add_argument("--drop-first", type=int, default=0)
    ap.add_argument("--slow-ms", type=int, default=0)
    ap.add_argument("--silent-after", type=float, default=None)
    ap.add_argument("--bad-proof", action="store_true")
    ap.add_argument("--lockout", action="store_true")
    ap.add_argument("--oversize-line", action="store_true")
    ap.add_argument("--oversize-photo", action="store_true")
    ap.add_argument("--no-photo", action="store_true")
    ap.add_argument("--no-icons", action="store_true")
    ap.add_argument("--icon-change", action="store_true")
    ap.add_argument("--slow-icons", type=int, default=0)
    ap.add_argument("--send-fail", action="store_true")
    ap.add_argument("--rate-limit", type=int, default=0)
    ap.add_argument("--send-silent", action="store_true")
    ap.add_argument("--max-put", type=int, default=1048576)
    ap.add_argument("--no-aerapens", action="store_true")
    ap.add_argument("--forget-pal", type=int, default=0)
    ap.add_argument("--pal-409", type=int, default=0)
    ap.add_argument("--need-always", action="store_true")
    ap.add_argument("--hello-reject", type=int, default=0)
    OPTS = ap.parse_args()
    PAL409[0] = OPTS.pal_409
    if OPTS.log:
        LOGF = open(OPTS.log, "a")
    WORLD = World()
    srv = socketserver.ThreadingTCPServer(("127.0.0.1", OPTS.port), H)
    srv.daemon_threads = True
    srv.allow_reuse_address = True
    print("signal-standin tcp %d" % srv.server_address[1], flush=True)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
