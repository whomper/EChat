#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""standin.py - a stand-in Telegram data center for EChat's rigs: MTProto 2.0's
server side, on the TCP "intermediate" transport and the HTTP one, so the
adapter and the window can be tested without an api_id or an account.

What it does (more comes with each step of phase 1a):
  - the auth key's creation: resPQ with a pq of two 31-bit primes, RSA_PAD
    undone with its own RSA key (standin_key.pem: only a rig build of EChat,
    -DTG_STANDIN, knows it), server_DH_inner_data with Telegram's prime, the
    client's DH checked, dh_gen_ok;
  - the encrypted layer: msg_key checked both ways (MTProto 2.0), the salt,
    new_session_created, containers;
  - the service calls: get_future_salts, ping and ping_delay_disconnect
    (pong), msgs_ack, http_wait (the HTTP long poll);
  - signing in (auth.sendCode, signIn, signUp: the code is 22222) and a
    signed-in account's chat list (messages.getDialogs: three chats and a
    broadcast channel); answers over 300 bytes gzip_packed, as Telegram's;
  - anything else: rpc_error 400 METHOD_NOT_IN_STANDIN, with its constructor.

usage: standin.py [--tcp PORT] [--http PORT] [--log FILE]
  (defaults: TCP 0 and HTTP 0, i.e. any free port; it prints
   "standin tcp PORT http PORT" when it listens)
"""
import gzip
import hashlib
import os
import socket
import socketserver
import struct
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

HERE = os.path.dirname(os.path.abspath(__file__))

# Telegram's 2048-bit safe prime (the one EChat accepts: mtp_keys.c), g = 3
DH_PRIME = int(
    "c71caeb9c6b1c9048e6c522f70f13f73980d40238e3e21c14934d037563d930f48198a0aa7c14058229493d22530f4dbfa336f6e0ac925139543aed44cce7c3720fd51f69458705ac68cd4fe6b6b13abdc9746512969328454f18faf8c595f642477fe96bb2a941d5bcd1d4ac8cc49880708fa9b378e3c4f3a9060bee67cf9a4a4a695811051907e162753b56b0f6b410dba74d8a84b2a14b3144e0ef1284754fd17ed950d5965b4b9dd46582db1178d169c6bc465b0d6ff9ca3928fef5b9ae4e418fc15e83ebea0f87fa9ff5eed70050ded2849f47bf959d956850ce929851f0d8115f635b105ee2e4e15d04b2454bf6f4fadf034b10403119cd8e3b92fcc5b",
    16)
G = 3

# ---------------- TL ----------------


def i32(v):
    return struct.pack("<I", v & 0xffffffff)


def i64(v):
    return struct.pack("<Q", v & 0xffffffffffffffff)


def tlbytes(b):
    if len(b) < 254:
        out = bytes([len(b)]) + b
    else:
        out = b"\xfe" + struct.pack("<I", len(b))[:3] + b
    return out + b"\0" * ((-len(out)) % 4)


class R:
    def __init__(self, b):
        self.b, self.p = b, 0

    def int(self):
        v = struct.unpack_from("<I", self.b, self.p)[0]
        self.p += 4
        return v

    def long(self):
        v = struct.unpack_from("<Q", self.b, self.p)[0]
        self.p += 8
        return v

    def raw(self, n):
        v = self.b[self.p:self.p + n]
        if len(v) != n:
            raise ValueError("short")
        self.p += n
        return v

    def bytes(self):
        n = self.b[self.p]
        if n < 254:
            v = self.raw_at(self.p + 1, n)
            self.p += 1 + n
            self.p += (-(1 + n)) % 4
        else:
            n = struct.unpack_from("<I", self.b, self.p)[0] >> 8
            v = self.raw_at(self.p + 4, n)
            self.p += 4 + n
            self.p += (-n) % 4
        return v

    def raw_at(self, at, n):
        v = self.b[at:at + n]
        if len(v) != n:
            raise ValueError("short")
        return v


def be(n, size=None):
    b = n.to_bytes((n.bit_length() + 7) // 8 or 1, "big")
    return b.rjust(size, b"\0") if size else b


# ---------------- crypto ----------------


def sha1(*p):
    return hashlib.sha1(b"".join(p)).digest()


def sha256(*p):
    return hashlib.sha256(b"".join(p)).digest()


def _aes(key, data, enc):
    c = Cipher(algorithms.AES(key), modes.ECB())
    op = c.encryptor() if enc else c.decryptor()
    return op.update(data) + op.finalize()


def ige(key, iv, data, enc):
    x, y = iv[16:], iv[:16]       # (x: the previous ciphertext; y: the previous plaintext), as Telegram lays the iv
    if enc:
        x, y = iv[:16], iv[16:]
    out = b""
    for i in range(0, len(data), 16):
        blk = data[i:i + 16]
        if enc:
            o = bytes(a ^ b for a, b in zip(_aes(key, bytes(a ^ b for a, b in zip(blk, x)), True), y))
            x, y = o, blk
        else:
            o = bytes(a ^ b for a, b in zip(_aes(key, bytes(a ^ b for a, b in zip(blk, x)), False), y))
            x, y = o, blk
        out += o
    return out


def kdf2(auth_key, msg_key, x):
    a = sha256(msg_key, auth_key[x:x + 36])
    b = sha256(auth_key[40 + x:76 + x], msg_key)
    return a[:8] + b[8:24] + a[24:32], b[:8] + a[8:24] + b[24:32]


def is_prime(n):
    if n < 2:
        return False
    for p in (2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37):
        if n % p == 0:
            return n == p
    d, s = n - 1, 0
    while d % 2 == 0:
        d //= 2
        s += 1
    for a in (2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37):
        x = pow(a, d, n)
        if x in (1, n - 1):
            continue
        for _ in range(s - 1):
            x = x * x % n
            if x == n - 1:
                break
        else:
            return False
    return True


def prime31():
    while True:
        p = int.from_bytes(os.urandom(4), "big") | 0x40000001
        p &= 0x7fffffff
        if is_prime(p):
            return p


KEY = serialization.load_pem_private_key(open(os.path.join(HERE, "standin_key.pem"), "rb").read(), None)
KN = KEY.public_key().public_numbers().n
KE = KEY.public_key().public_numbers().e
KD = KEY.private_numbers().d
FINGERPRINT = struct.unpack("<Q", sha1(tlbytes(be(KN)), tlbytes(be(KE)))[12:20])[0]

# ---------------- constructors ----------------

C = dict(
    req_pq_multi=0xbe7e8ef1, resPQ=0x05162463, req_DH_params=0xd712e4be, p_q_inner_data_dc=0xa9f55f95,
    server_DH_params_ok=0xd0e8075c, server_DH_inner_data=0xb5890dba, set_client_DH_params=0xf5045f1f,
    client_DH_inner_data=0x6643b654, dh_gen_ok=0x3bcbf734, vector=0x1cb5c415,
    msg_container=0x73f1f8dc, rpc_result=0xf35c6d01, rpc_error=0x2144ca19, msgs_ack=0x62d6b459,
    new_session_created=0x9ec20908, get_future_salts=0xb921bd04, future_salts=0xae500895,
    future_salt=0x0949d9dc, ping=0x7abe77ec, ping_delay_disconnect=0xf3427b8c, pong=0x347773c5,
    http_wait=0x9299359f, bad_server_salt=0xedab447b, bad_msg_notification=0xa7eff811, invokeWithLayer=0xda9b0d0d,
    initConnection=0xc1cd5ea9, auth_sendCode=0xa677244f, auth_signIn=0x8d52a951, auth_signUp=0xaac7b717,
    codeSettings=0xad253d78, auth_sentCode=0x5e002502, auth_sentCodeTypeApp=0x3dbb5986,
    auth_authorization=0x2ea2c0d4, auth_authorizationSignUpRequired=0x44747e9a, user=0xb1b8cc83,
    auth_exportLoginToken=0xb7e085fe, auth_loginToken=0x629f1980, auth_loginTokenSuccess=0x390d5c5e,
    updateShort=0x78d4dec1, updateLoginToken=0x564fe691,
    account_getPassword=0x548a30f5, account_password=0x957b50fb, auth_checkPassword=0xd18b4d16,
    passwordKdfAlgoModPow=0x3a912d4a, passwordKdfAlgoUnknown=0xd45ab096,
    securePasswordKdfAlgoUnknown=0x004a8537, inputCheckPasswordSRP=0xd27ff082,
    updates_getState=0xedd4882a, updates_state=0xa56c2a3e, updates_getDifference=0x19c2f763,
    updates_difference=0xb78fca40, updates_differenceEmpty=0x5d75a138,
    messages_readHistory=0x0e306d3a, messages_affectedMessages=0x84d19185, boolTrue=0x997275b5,
    messages_getHistory=0x4423e6c5, messages_messages=0x1d73e7ea, messages_sendMessage=0xfef48f62,
    updateShortSentMessage=0x9015e101, updateShortMessage=0x313bc7f8, messages_getDialogs=0xa0f4cb4f, messages_dialogs=0x2dfdd993, dialog=0xfc89f7f3, message=0x7600b9d3,
    peerUser=0x59511722, peerChat=0x36c6019a, peerChannel=0xa2a5371e, peerNotifySettings=0x99622c0c,
    chat=0x41cbf256, channel=0x7ad15240, chatPhotoEmpty=0x37c1011c, inputPeerEmpty=0x7f3b18ea,
)
# what a signed-in account finds: people, a group, two broadcast channels (one it only reads, one it
# runs: an admin who may post); words of our own, English only (no Hebrew in the fixtures)
PEOPLE = [(2001, "Ann", "Levi"), (2002, "Tom", "Baker"), (2003, "Dana", "Cohen")]
GROUP = (3001, "Atari Club")
CHANNEL = (4001, "Falcon News")
ADMIN_CHANNEL = (4002, "Club Notices")
# each chat's messages, oldest first: (message id, from user (0: the account), out?, minutes ago, text, reply to)
HISTORY = {
    ("u", 2001): [(9, 2001, False, 20, "Are you coming tonight?", 0), (10, 0, True, 15, "Yes, what time?", 9),
                  (11, 2001, False, 5, "See you at 8", 10)],
    ("g", 3001): [(4, 2001, False, 55, "", 0), (5, 2003, False, 50, "Welcome to the club!", 0),
                  (6, 2002, False, 45, "My Falcon's new case", 0), (7, 2003, False, 40, "", 0),
                  (12, 2002, False, 30, "Has anyone got a DSP56001 manual?\nMine is lost.", 0)],
    ("u", 2003): [(8, 2003, False, 700, "Our club's stand at the fair", 0), (13, 0, True, 600, "See you on Monday", 0)],
    ("c", 4001): [(14, 0, False, 900, "The new accelerator ships in spring", 0)],
    ("c", 4002): [(15, 0, True, 1100, "The next meeting is on Friday", 0)],
}
# Falcon News' sponsored message (Telegram's terms 3.3): its random_id, which views and clicks name
AD_RANDOM_ID = bytes(range(1, 17))
# Club Notices' (the bidi of the box): its title, words, button, sponsor and small print, in Hebrew
# (offered only with HEB_AD set: the itest's client counts Club Notices' as none)
HEB_AD = [False]
AD_RANDOM_ID_HE = bytes(range(17, 33))
AD_HE = ("\u05d7\u05dc\u05e7\u05d9\u05dd \u05dc-Falcon 030",
         "\u05de\u05d0\u05e8\u05d6\u05d9\u05dd \u05d5\u05d6\u05d9\u05db\u05e8\u05d5\u05df 14 MB, "
         "\u05de\u05e9\u05dc\u05d5\u05d7 \u05ea\u05d5\u05da 3 \u05d9\u05de\u05d9\u05dd.",
         "\u05dc\u05e2\u05e8\u05d5\u05e5",
         "\u05de\u05e4\u05e8\u05e1\u05dd: Atari Parts \u05d1\u05e2\"\u05de",
         "\u05de\u05de\u05d5\u05de\u05df")
# links (t.me names, invites): public names of chats and people, some of whom the account has no dialog with,
# an invite to a group it is not in (joining it puts it in its list), and what a public channel it only
# looks at shows (PREVIEW)
EXTRA_PEOPLE = [(2501, "Bo", "Stevens"), (2502, "Atari", "Hacker")]
PUBLIC_CHANNEL = (4003, "Atari Forum")
USERNAMES = {"falcon_news": ("c", 4001), "club_notices": ("c", 4002), "ann_levi": ("u", 2001),
             "atari_forum": ("c", 4003), "bo_stevens": ("u", 2501), "atari_hacker": ("u", 2502)}
INVITE = ("AbCdEf123456", 5001, "Atari Hackers", "A group for people who hack their Ataris.", 12)
PREVIEW = {("c", 4003): [(30, 0, False, 120, "Welcome to the forum", 0), (31, 0, False, 60, "New files this week", 0)]}
# what the stand-in answers to a message starting "links": links of every kind in one message (the window rig's)
LINKS_REPLY = ("Links: t.me/falcon_news/14 and t.me/+AbCdEf123456, @atari_forum, see (http://example.com/page).")
JOINED_CHATS = set()    # invites joined (importChatInvite)
# many(n): the account's list made long (the paging's tests): n quiet chats of made-up people, each older
# than the last, and a pen pal's chat of LONG_N messages (the history's paging); many(0) takes them out
MANY_PEOPLE = {}
LONG = (2950, "Rosa", "Mendes")
LONG_N = 400
MANY_FIRST = ["Abe", "Bea", "Cy", "Di", "Ed", "Flo", "Gus", "Ida", "Jon", "Kay", "Lou", "Max"]
MANY_LAST = ["Amos", "Bell", "Carr", "Dale", "Eden", "Ford", "Gale", "Hart", "Ives", "Judd"]


def pen_pal(newest=1000):
    """the pen pal's chat alone (many's; the speed rig's long chat of bubbles): her letters, oldest
    first, and every third one ours; the newest that many minutes ago"""
    MANY_PEOPLE[LONG[0]] = LONG[1:]
    HISTORY[("u", LONG[0])] = [(20000 + k, 0 if k % 3 == 0 else LONG[0], k % 3 == 0, newest + 3 * (LONG_N - k),
                                "Letter number %d" % k, 0) for k in range(1, LONG_N + 1)]


def many(n):
    for uid in list(MANY_PEOPLE):
        HISTORY.pop(("u", uid), None)
    MANY_PEOPLE.clear()
    if not n:
        return
    pen_pal()
    for k in range(n):
        uid = 2201 + k
        MANY_PEOPLE[uid] = (MANY_FIRST[k % len(MANY_FIRST)], MANY_LAST[k // len(MANY_FIRST) % len(MANY_LAST)])
        HISTORY[("u", uid)] = [(30000 + k, uid, False, 3000 + 60 * k, "A quiet chat, number %d" % k, 0)]


def user_hash(uid):
    return uid * 7919
NEXT_ID = [100]
QR_HOME = [2]
# the itest's: the salt changed as the packet with this part of a file being
# sent (upload.saveFilePart) comes, once: that packet gets bad_server_salt
# (naming its msg_id, a container's where it is in one) and must come again
SALT_AT_PART = [None]
DROP = [0]
SLOW = [0.0]            # >0: the next right auth.signIn answered that many seconds late (pings answered meanwhile)
FLOOD = [0]             # >0: that many sendCode calls answered FLOOD_WAIT_2
PHOTO_FAIL = [0]        # >0: that many getFile calls answered FILE_REFERENCE_EXPIRED              # >0: that many getHistory calls end the TCP connection unanswered (a lost line)           # the QR account's DC (itest sets 3: the sign-in moves there)
# photos, by message: Dana's picture of the stand (STANDIN_PROG=1: its 'm' progressive too, as
# Telegram's often is). Its sizes as Telegram gives them: a stripped
# thumbnail (no file), 's', 'm', and 'x' as a progressive JPEG with its scans' lengths
# and Tom's in the club, kept at DC 1, where no account lives: fetched through a second connection
PHOTO_MSG = {8: 7001, 6: 7002}
PHOTO_DC = {7001: 0, 7002: 1}         # 0: the account's own DC
PHOTO_REF = {7001: b"\x02stand-in-ref-7001", 7002: b"\x02stand-in-ref-7002"}
_photos = {}
# media EChat names instead of showing: Ann's file (a manual's PDF) and Dana's voice message
MEDIA_MSG = {4: "file", 7: "voice"}


def media_obj(kind):
    attrs = ([i32(0x15590068) + tlbytes(b"falcon-manual.pdf")] if kind == "file" else
             [i32(0x9852f9c6) + i32(1 << 10) + i32(12)])
    doc = (i32(0x8fd4c4d8) + i32(0) + i64(8001) + i64(8001 * 31) + tlbytes(b"\x02ref") + i32(int(time.time())) +
           tlbytes(b"application/pdf" if kind == "file" else b"audio/ogg") + i64(40000) + i32(2) + vec(attrs))
    return i32(0x52d8ccd9) + i32(1 | (1 << 8 if kind == "voice" else 0)) + doc


def photo_files():
    """the photo's JPEGs by size, made once: a pattern of our own (Pillow writes no EXIF)"""
    if not _photos:
        import io
        from PIL import Image, ImageDraw
        for t, (w, h) in (("s", (90, 68)), ("m", (320, 240)), ("x", (800, 600))):
            im = Image.new("RGB", (w, h))
            px = im.load()
            for y in range(h):
                for x in range(w):
                    px[x, y] = (x * 255 // w, y * 255 // h, (x * 7 + y * 13) % 256)
            d = ImageDraw.Draw(im)
            d.rectangle((w // 4, h // 4, w * 3 // 4, h * 3 // 4), outline=(255, 255, 255), width=max(1, w // 80))
            b = io.BytesIO()
            im.save(b, "JPEG", quality=95, progressive=(t == "x" or os.environ.get("STANDIN_PROG") == "1"))
            _photos[t] = (w, h, b.getvalue())
    return _photos


def stripped():
    """the photo's stripped size as Telegram sends it (0x01, height, width, the scan alone): a 40x30
    JPEG made with the tables of the header every stripped size shares, taken from tg_thumb.c"""
    if "strip" not in _photos:
        import io, re
        from PIL import Image
        c = open(os.path.join(HERE, "..", "..", "src", "net", "telegram", "tg_thumb.c")).read()
        h = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-f]{2})", c[c.index("header["):c.index("};")]))
        zz = [0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20,
              13, 6, 7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52,
              45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63]
        tables, k = [], 2
        while h[k + 1] != 0xda:
            n = h[k + 2] << 8 | h[k + 3]
            if h[k + 1] == 0xdb:
                d = h[k + 4:k + 2 + n]
                while d:
                    t = [0] * 64
                    for z, v in enumerate(d[1:65]):
                        t[zz[z]] = v
                    tables.append(t)
                    d = d[65:]
            k += 2 + n
        im = Image.new("RGB", (40, 30))
        px = im.load()
        for y in range(30):
            for x in range(40):
                px[x, y] = (x * 6, y * 8, 128)
        b = io.BytesIO()
        im.save(b, "JPEG", qtables=tables, subsampling=2, optimize=False)
        j, k = b.getvalue(), 2
        while j[k + 1] != 0xda:
            k += 2 + (j[k + 2] << 8 | j[k + 3])
        _photos["strip"] = bytes([1, 30, 40]) + j[k + 2 + (j[k + 2] << 8 | j[k + 3]):-2]
    return _photos["strip"]


def photo_obj(pid, home):
    dc = PHOTO_DC[pid] or home
    f = photo_files()
    sizes = [i32(0xe0b0bc2e) + tlbytes(b"i") + tlbytes(stripped())]
    for t in ("s", "m"):
        w, h, b = f[t]
        sizes.append(i32(0x75c78e60) + tlbytes(t.encode()) + i32(w) + i32(h) + i32(len(b)))
    w, h, b = f["x"]
    sizes.append(i32(0xfa3efb95) + tlbytes(b"x") + i32(w) + i32(h) +
                 vec([i32(len(b) // 4), i32(len(b) // 2), i32(len(b))]))
    return (i32(0xe216eb63) + i32(1) + i32(0xfb197a65) + i32(0) + i64(pid) + i64(pid * 31) +
            tlbytes(PHOTO_REF[pid]) + i32(int(time.time()) - 700 * 60) + vec(sizes) + i32(dc))
UNREAD = {2001: 2, 3001: 1}
PINNED = {3001}
MUTED = {}              # peer -> mute_until


# chats the account left or deleted: a basic group left is gone from its list but its messages stay
# (LEFT) until they are deleted too; GONE keeps what was taken out, for restore_chats (the window
# rig's runs share one process)
LEFT = set()
GONE = {}


def chat_gone(kind, pid):
    """a chat taken out of the account's list: its messages, pin and mute"""
    if (kind, pid) in HISTORY:
        GONE[(kind, pid)] = (HISTORY.pop((kind, pid)), pid in PINNED, MUTED.get(pid))
    PINNED.discard(pid)
    MUTED.pop(pid, None)
    LEFT.discard((kind, pid))


def restore_chats():
    for key in list(JOINED_CHATS):
        HISTORY.pop(key, None)
    JOINED_CHATS.clear()
    for (kind, pid), (msgs, pinned, muted) in GONE.items():
        HISTORY[(kind, pid)] = msgs
        if pinned:
            PINNED.add(pid)
        if muted:
            MUTED[pid] = muted
    GONE.clear()
    LEFT.clear()



# profile pictures (STANDIN_ICONS=1, the rigs'; off by default so that the speed rig has no lazy work): Ann's and
# Tom's, and the club group's, each a small generated JPEG (a flat colour and a white disc: no real picture)
ICONS = [os.environ.get("STANDIN_ICONS") == "1"]
ICON_PEOPLE = {2001: 9001, 2002: 9002}
ICON_GROUP = {3001: 9100}       # the club group's id (GROUP[0]) -> its photo id
ICON_COLOUR = {9001: (230, 120, 40), 9002: (40, 110, 200), 9100: (60, 160, 90)}
ICON_CHANGED = {}               # photo id -> a newer id once the account "changed" the picture (the refresh's test)
_icons = {}


def icon_jpeg(photo_id):
    """the small profile photo (160 x 160) of a photo id: a flat colour, a white disc and a mark that differs per id"""
    if photo_id not in _icons:
        import io
        from PIL import Image, ImageDraw
        c = ICON_COLOUR.get(photo_id, (120, 120, 120))
        im = Image.new("RGB", (160, 160), c)
        d = ImageDraw.Draw(im)
        d.ellipse((40, 30, 120, 110), fill=(255, 255, 255))
        d.rectangle((20 + photo_id % 7 * 12, 120, 140, 150), fill=(255, 255, 255))
        b = io.BytesIO()
        im.save(b, "JPEG", quality=85)
        _icons[photo_id] = b.getvalue()
    return _icons[photo_id]


def icon_photo_of(kind, pid):
    """the photo id an account's peer has now (0: none)"""
    if not ICONS[0]:
        return 0
    base = ICON_PEOPLE.get(pid, 0) if kind == "u" else ICON_GROUP.get(pid, 0) if kind == "g" else 0
    return ICON_CHANGED.get(base, base)


def photo_field(photo_id, dc=2):
    """userProfilePhoto / chatPhoto (flags 0, photo_id, dc_id)"""
    return i32(0x82d1f706) + i32(0) + i64(photo_id) + i32(dc)


def chat_photo(photo_id):
    return i32(0x1c6e1c11) + i32(0) + i64(photo_id) + i32(2) if photo_id else i32(C["chatPhotoEmpty"])


def user_obj(uid, first, last, phone="", self_=False):
    ph = icon_photo_of("u", uid)
    flags = 1 << 0 | 1 << 1 | 1 << 2 | (1 << 4 if phone else 0) | (1 << 5 if ph else 0) | (1 << 10 if self_ else 0)
    return (i32(C["user"]) + i32(flags) + i32(0) + i64(uid) + i64(user_hash(uid)) + tlbytes(first.encode()) +
            tlbytes(last.encode()) + (tlbytes(phone.encode()) if phone else b"") + (photo_field(ph) if ph else b""))


def peer_obj(kind, pid):
    return i32(C["peerUser" if kind == "u" else "peerChat" if kind == "g" else "peerChannel"]) + i64(pid)


def msg_obj(kind, pid, m, dc=2):
    mid, frm, out, ago, text, reply = m
    photo = mid in PHOTO_MSG
    media = mid in MEDIA_MSG
    flags = ((1 << 1 if out else 0) | (1 << 8 if frm else 0) | (1 << 3 if reply else 0) |
             (1 << 9 if photo or media else 0))
    return (i32(C["message"]) + i32(flags) + i32(0) + i32(mid) + (peer_obj("u", frm) if frm else b"") +
            peer_obj(kind, pid) + (i32(0xddb5ab75) + i32(1 << 4) + i32(reply) if reply else b"") +
            i32(int(time.time()) - ago * 60) + tlbytes(text.encode()) + (photo_obj(PHOTO_MSG[mid], dc) if photo else b"") +
            (media_obj(MEDIA_MSG[mid]) if media else b""))


def vec(items):
    return i32(C["vector"]) + i32(len(items)) + b"".join(items)


def channel_obj(pid, title, admin, now, mega=False):
    """a broadcast channel (flags.5; a megagroup, flags.8, when mega) with its access hash (13); one the
    account runs carries its admin_rights (14: chatAdminRights, post_messages and edit_messages)"""
    return (i32(C["channel"]) + i32((1 << 8 if mega else 1 << 5) | 1 << 13 | (1 << 14 if admin else 0)) + i32(0) + i64(pid) +
            i64(pid * 31) + tlbytes(title.encode()) + i32(C["chatPhotoEmpty"]) + i32(now - 86400) +
            (i32(0x5fb224d5) + i32(1 << 1 | 1 << 2) if admin else b""))


def chats_users(me, keys=()):
    """the account's chats and people; the long list's (many()) only those in keys"""
    c, u = chats_and_users(me, keys)
    return vec(c) + vec(u)


def users_chats(me, keys=()):
    """the same in Updates' order: users, then chats"""
    c, u = chats_and_users(me, keys)
    return vec(u) + vec(c)


def chats_and_users(me, keys=()):
    now = int(time.time())
    chats = [i32(C["chat"]) + i32(0) + i64(GROUP[0]) + tlbytes(GROUP[1].encode()) + chat_photo(icon_photo_of("g", GROUP[0])) +
             i32(4) + i32(now - 86400) + i32(1),
             channel_obj(CHANNEL[0], CHANNEL[1], False, now),
             channel_obj(ADMIN_CHANNEL[0], ADMIN_CHANNEL[1], True, now)]
    if ("c", INVITE[1]) in HISTORY:     # the invite's group, once joined
        chats.append(channel_obj(INVITE[1], INVITE[2], False, now, True))
    if ("c", PUBLIC_CHANNEL[0]) in HISTORY:     # the public channel, once joined
        chats.append(channel_obj(PUBLIC_CHANNEL[0], PUBLIC_CHANNEL[1], False, now))
    users = [user_obj(*p) for p in PEOPLE] + [user_obj(me["id"], me["first"], me["last"], "", True)]
    users += [user_obj(pid, *MANY_PEOPLE[pid]) for kind, pid in keys if kind == "u" and pid in MANY_PEOPLE]
    return chats, users


def dialog_order():
    """the account's dialogs in Telegram's order: (pinned, date, top message id, kind, peer), the pinned
    ones first, then by their top message's date, newest first"""
    now = int(time.time())
    ds = [(pid in PINNED, now - msgs[-1][3] * 60, msgs[-1][0], kind, pid) for (kind, pid), msgs in HISTORY.items() if (kind, pid) not in LEFT]
    return sorted(ds, key=lambda d: (d[0], d[1], d[2], d[3], d[4]), reverse=True)


def dialogs(me, offset=None, limit=100):
    """messages.getDialogs' answer as Telegram gives it: with no offset, the pinned dialogs first and the
    rest after them; with one (date, id, kind, peer: a page's last dialog), the dialogs after it in the
    order, pinned ones never again. The whole list fits: messages.dialogs; else messages.dialogsSlice
    with the count of all"""
    order = dialog_order()
    if offset is None:
        page = order[:limit]
    else:
        rest = sorted([d for d in order if not d[0]], key=lambda d: d[1:], reverse=True)
        page = [d for d in rest if d[1:] < offset][:limit]
    ds, ms = [], []
    for _pinned, _date, mid, kind, pid in page:
        msgs = HISTORY[(kind, pid)]
        ms.append(msg_obj(kind, pid, msgs[-1]))
        ds.append(i32(C["dialog"]) + i32(1 << 2 if pid in PINNED else 0) + peer_obj(kind, pid) + i32(mid) +
                  i32(mid) + i32(mid) + i32(UNREAD.get(pid, 0)) + i32(0) + i32(0) + i32(0) +
                  (i32(C["peerNotifySettings"]) + i32(1 << 2) + i32(MUTED[pid]) if pid in MUTED else
                   i32(C["peerNotifySettings"]) + i32(0)))
    body = vec(ds) + vec(ms) + chats_users(me, [(d[3], d[4]) for d in page])
    if offset is None and len(order) <= limit:
        return i32(C["messages_dialogs"]) + i32(0) + body
    return i32(0xd1747044) + i32(0) + i32(len(order)) + body     # messages.dialogsSlice: flags, count


class PeerInvalid(Exception):
    """an InputPeer whose access hash isn't the peer's (Telegram: PEER_ID_INVALID, CHANNEL_INVALID)"""


def read_input_peer(r, empty=False):
    cid = r.int()
    if cid == 0xdde8a54c:
        pid, h = r.long(), r.long()
        if h != user_hash(pid) and h != 0x5eed:
            raise PeerInvalid("PEER_ID_INVALID")
        return "u", pid
    if cid == 0x35a95cb9:
        return "g", r.long()
    if cid == 0x27bcbbfc:
        pid, h = r.long(), r.long()
        if h != pid * 31:
            raise PeerInvalid("CHANNEL_INVALID")
        return "c", pid
    if cid == C["inputPeerEmpty"] and empty:
        return None
    raise ValueError("an InputPeer the stand-in doesn't know: %08x" % cid)


# two-step verification: numbers 99966 X 9yyy have a password, as Telegram's test accounts can
PASSWORD = "hunter2"
PASSWORD_HINT = "a famous one"


def srp_x(password, salt1, salt2):
    sh = lambda d, s: sha256(s, d, s)
    ph1 = sh(sh(password, salt1), salt2)
    return int.from_bytes(sh(hashlib.pbkdf2_hmac("sha512", ph1, salt1, 100000), salt2), "big")


class SRP:
    """the server's side of one check: v from the password, B = k v + g^b"""
    def __init__(self, password):
        self.salt1, self.salt2 = os.urandom(8), os.urandom(16)
        self.v = pow(G, srp_x(password.encode(), self.salt1, self.salt2), DH_PRIME)
        self.k = int.from_bytes(sha256(be(DH_PRIME, 256), be(G, 256)), "big")
        self.b = int.from_bytes(os.urandom(256), "big") % DH_PRIME
        self.B = (self.k * self.v + pow(G, self.b, DH_PRIME)) % DH_PRIME
        self.id = int.from_bytes(os.urandom(8), "little")

    def check(self, A, M1):
        a = int.from_bytes(A, "big")
        if not 1 < a < DH_PRIME - 1:
            return False
        Ab, Bb = be(a, 256), be(self.B, 256)
        u = int.from_bytes(sha256(Ab, Bb), "big")
        S = pow(a * pow(self.v, u, DH_PRIME) % DH_PRIME, self.b, DH_PRIME)
        K = sha256(be(S, 256))
        hp, hg = sha256(be(DH_PRIME, 256)), sha256(be(G, 256))
        m = sha256(bytes(x ^ y for x, y in zip(hp, hg)), sha256(self.salt1), sha256(self.salt2), Ab, Bb, K)
        return m == M1


CODE = "22222"          # a DC 2 number's code: as Telegram's test DCs do, 99966 X yyyy's is X five times


def code_for(phone):
    return phone[5] * 5 if phone.startswith("99966") and phone[5:6] in ("1", "2", "3") else CODE
NAME = {v: k for k, v in C.items()}

LOG = sys.stdout


def log(*a):
    print(time.strftime("%H:%M:%S"), *a, file=LOG, flush=True)


# ---------------- the data center ----------------


class DC:
    """the server's state: auth keys by id, sessions, what waits to go"""

    def __init__(self):
        self.lock = threading.Lock()
        self.pending = {}           # handshake: server_nonce -> state
        self.keys = {}              # auth_key_id -> auth_key
        self.salts = {}             # auth_key_id -> salt
        self.sessions = {}          # (auth_key_id, session_id) -> Session
        self.last_id = 0
        self.calls = []             # what the client asked, for the rigs: (name, ...)
        self.accounts = {}          # phone -> dict(id, first, last)
        self.codes = {}             # phone_code_hash -> phone
        self.signed = {}            # auth_key_id -> the account's phone
        self.dc_of = {}             # auth_key_id -> the DC the key was made for
        self.pw_pending = {}        # auth_key_id -> the phone whose password is to be checked
        self.srp = {}               # auth_key_id -> the SRP check under way
        self.pts = {}               # phone -> the account's pts
        self.events = {}            # phone -> [(pts, kind, peer, message)] since the start
        self.uploads = {}           # file_id -> {part: bytes} (upload.saveFilePart)
        self.qr_moves = {}          # a moved QR sign-in's token -> the DC it is to be imported at
        self.exports = {}           # exportAuthorization's id -> (bytes, phone, the DC it is for)
        self.imported = set()       # keys signed in by importAuthorization (file connections)
        self.posted = set()         # accounts Falcon News has posted to, once read (channels.readHistory)

    def home_of(self, phone):
        """the account's DC: its number's (99966 X yyyy belongs to DC X)"""
        return int(phone[5]) if len(phone) > 5 and phone[5] in "12345" else 2

    def new_event(self, phone, kind, pid, m):
        """a message the account has: its pts moves on (the lock held by the caller)"""
        self.pts[phone] = self.pts.get(phone, 1) + 1
        self.events.setdefault(phone, []).append((self.pts[phone], kind, pid, m))

    def msg_id(self, answer):
        """a server's msg_id: 1 mod 4 for an answer, 3 for others, rising"""
        with self.lock:
            i = int(time.time()) << 32 | (int(time.time() * 1e6) & 0xfffffffc)
            i = (i & ~3) | (1 if answer else 3)
            if i <= self.last_id:
                i = ((self.last_id + 4) & ~3) | (1 if answer else 3)
            self.last_id = i
            return i

    # ---- the key exchange (unencrypted) ----

    def plain(self, body):
        r = R(body)
        cid = r.int()
        if cid == C["req_pq_multi"]:
            nonce = r.raw(16)
            p, q = sorted((prime31(), prime31()))
            sn = os.urandom(16)
            self.pending[sn] = dict(nonce=nonce, p=p, q=q)
            log("key: req_pq_multi -> resPQ")
            return i32(C["resPQ"]) + nonce + sn + tlbytes(be(p * q)) + i32(C["vector"]) + i32(1) + i64(FINGERPRINT)
        if cid == C["req_DH_params"]:
            nonce, sn = r.raw(16), r.raw(16)
            st = self.pending.get(sn)
            pb, qb, fp, enc = r.bytes(), r.bytes(), r.long(), r.bytes()
            if not st or st["nonce"] != nonce or fp != FINGERPRINT:
                raise ValueError("req_DH_params for a handshake we don't know")
            if int.from_bytes(pb, "big") != st["p"] or int.from_bytes(qb, "big") != st["q"]:
                raise ValueError("wrong p and q")
            # RSA_PAD undone
            x = be(pow(int.from_bytes(enc, "big"), KD, KN), 256)
            aes_enc = x[32:]
            temp_key = bytes(a ^ b for a, b in zip(x[:32], sha256(aes_enc)))
            dwh = ige(temp_key, b"\0" * 32, aes_enc, False)
            padded = dwh[:192][::-1]
            if sha256(temp_key, padded) != dwh[192:]:
                raise ValueError("RSA_PAD's hash is wrong")
            ir = R(padded)
            if ir.int() != C["p_q_inner_data_dc"]:
                raise ValueError("no p_q_inner_data_dc")
            ir.bytes(), ir.bytes(), ir.bytes()
            if ir.raw(16) != nonce or ir.raw(16) != sn:
                raise ValueError("inner data for another handshake")
            new_nonce = ir.raw(32)
            dc = ir.int()
            st["new_nonce"] = new_nonce
            st["dc"] = dc
            st["a"] = int.from_bytes(os.urandom(256), "big") % (DH_PRIME - 2) + 1
            g_a = pow(G, st["a"], DH_PRIME)
            inner = (i32(C["server_DH_inner_data"]) + nonce + sn + i32(G) + tlbytes(be(DH_PRIME, 256)) +
                     tlbytes(be(g_a, 256)) + i32(int(time.time())))
            data = sha1(inner) + inner
            data += os.urandom((-len(data)) % 16)
            key, iv = tmp_key(new_nonce, sn)
            log("key: req_DH_params (DC %d) -> server_DH_params_ok" % dc)
            return i32(C["server_DH_params_ok"]) + nonce + sn + tlbytes(ige(key, iv, data, True))
        if cid == C["set_client_DH_params"]:
            nonce, sn = r.raw(16), r.raw(16)
            st = self.pending.pop(sn, None)
            if not st or st["nonce"] != nonce:
                raise ValueError("set_client_DH_params for a handshake we don't know")
            key, iv = tmp_key(st["new_nonce"], sn)
            dec = ige(key, iv, r.bytes(), False)
            ir = R(dec[20:])
            if ir.int() != C["client_DH_inner_data"] or ir.raw(16) != nonce or ir.raw(16) != sn:
                raise ValueError("no client_DH_inner_data")
            ir.long()
            g_b = int.from_bytes(ir.bytes(), "big")
            if sha1(dec[20:20 + ir.p]) != dec[:20]:
                raise ValueError("client_DH_inner_data's hash is wrong")
            lo, hi = 1 << (2048 - 64), DH_PRIME - (1 << (2048 - 64))
            if not lo <= g_b <= hi:
                raise ValueError("g_b out of the safe range")
            auth_key = be(pow(g_b, st["a"], DH_PRIME), 256)
            aux = sha1(auth_key)
            kid = struct.unpack("<Q", aux[12:20])[0]
            with self.lock:
                self.keys[kid] = auth_key
                self.dc_of[kid] = st.get("dc", 2) % 10000
                self.salts[kid] = struct.unpack("<Q", bytes(a ^ b for a, b in zip(st["new_nonce"][:8], sn[:8])))[0]
            h = sha1(st["new_nonce"], b"\x01", aux[:8])[4:20]
            self.calls.append(("auth_key", kid))
            log("key: set_client_DH_params -> dh_gen_ok, key %016x" % kid)
            return i32(C["dh_gen_ok"]) + nonce + sn + h
        raise ValueError("an unencrypted %08x" % cid)

    # ---- the encrypted layer ----

    def packet(self, pkt):
        """one packet in; the packets to send back now (a list)"""
        r = R(pkt)
        kid = r.long()
        if kid == 0:
            r.long()
            n = r.int()
            out = self.plain(r.raw(n))
            return [i64(0) + i64(self.msg_id(True)) + i32(len(out)) + out], None
        auth_key = self.keys.get(kid)
        if not auth_key:
            log("an unknown auth key %016x: -404" % kid)
            return [struct.pack("<i", -404)], None
        msg_key = r.raw(16)
        k, iv = kdf2(auth_key, msg_key, 0)
        plain = ige(k, iv, pkt[24:], False)
        if sha256(auth_key[88:120], plain)[8:24] != msg_key:
            raise ValueError("a msg_key that is wrong")
        pr = R(plain)
        salt, sid, mid, seq, n = pr.long(), pr.long(), pr.long(), pr.int(), pr.int()
        body = pr.raw(n)
        with self.lock:
            s = self.sessions.get((kid, sid))
            if not s:
                if kid in self.signed and kid not in self.imported and any(k[0] == kid for k in self.sessions):
                    # a signed-in key back after a gap: Ann wrote meanwhile (getDifference's to give)
                    phone = self.signed[kid]
                    NEXT_ID[0] += 1
                    m = (NEXT_ID[0], 2001, False, 0, "While you were away", 0)
                    HISTORY.setdefault(("u", 2001), []).append(m)
                    self.new_event(phone, "u", 2001, m)
                    self.calls.append(("away", NEXT_ID[0]))
                s = self.sessions[(kid, sid)] = Session(self, kid, sid)
                s.out.append((False, i32(C["new_session_created"]) + i64(mid) + i64(sid & 0xffff) +
                              i64(self.salts[kid])))
        if SALT_AT_PART[0] is not None and SALT_AT_PART[0] == file_part(body):
            SALT_AT_PART[0] = None
            self.salts[kid] = struct.unpack("<Q", os.urandom(8))[0]
            self.calls.append(("salt_changed", mid))
            log("the salt changed at a file's part")
        t, now = mid >> 32, int(time.time())
        if t > now + 30 or t < now - 300:
            # a client clock off (an Atari's in local time): refused as Telegram's are, 17 too high, 16 too low
            s.out.append((True, i32(C["bad_msg_notification"]) + i64(mid) + i32(seq) + i32(17 if t > now else 16)))
            self.calls.append(("clock_refused", t - now))
            log("a msg_id %+d s off: bad_msg_notification" % (t - now))
        elif salt != self.salts[kid]:
            s.out.append((True, i32(C["bad_server_salt"]) + i64(mid) + i32(seq) + i32(48) + i64(self.salts[kid])))
            log("bad salt: bad_server_salt")
        else:
            s.waiting = False           # this packet's: an http_wait in it makes its POST the long poll
            s.handle(R(body), mid)
        return s.flush(), s


def file_part(body):
    """the part number of an upload.saveFilePart in a message's body (alone,
    in invokeWithLayer, or in a container), else None"""
    if len(body) < 4:
        return None
    cid = struct.unpack("<I", body[:4])[0]
    if cid == 0xb304a621 and len(body) >= 16:
        return struct.unpack("<i", body[12:16])[0]
    if cid == C["msg_container"]:
        r = R(body[4:])
        for _ in range(r.int()):
            r.long()
            r.int()
            got = file_part(r.raw(r.int()))
            if got is not None:
                return got
    return None


def tmp_key(new_nonce, server_nonce):
    a, b, c = sha1(new_nonce, server_nonce), sha1(server_nonce, new_nonce), sha1(new_nonce, new_nonce)
    return a + b[:12], b[12:] + c + new_nonce[:4]


class Session:
    def __init__(self, dc, kid, sid):
        self.dc, self.kid, self.sid = dc, kid, sid
        self.out = []               # (content?, body)
        self.seq = 0
        self.waiting = False        # an http_wait outstanding
        self.later = []             # (when, (content?, body)): answers held back (SLOW)
        self.delay = 0.0            # the next result held back this long

    def result(self, req, body, pack=True):
        if pack and len(body) > 300:    # as Telegram does: a big answer gzip_packed
            body = i32(0x3072cfa1) + tlbytes(gzip.compress(body))
        if self.delay:
            self.later.append((time.time() + self.delay, (True, i32(C["rpc_result"]) + i64(req) + body)))
            self.delay = 0.0
            return
        self.out.append((True, i32(C["rpc_result"]) + i64(req) + body))

    def error(self, req, code, text):
        self.result(req, i32(C["rpc_error"]) + i32(code) + tlbytes(text.encode()))

    def handle(self, r, mid):
        cid = r.int()
        name = NAME.get(cid, "%08x" % cid)
        if cid == C["msg_container"]:
            for _ in range(r.int()):
                imid, _seq, n = r.long(), r.int(), r.int()
                self.handle(R(r.raw(n)), imid)
            return
        if cid not in (C["msgs_ack"], C["http_wait"]):
            log("<- %s" % name)
        self.dc.calls.append((name,))
        if cid == C["get_future_salts"]:
            num = min(r.int(), 64)
            now = int(time.time())
            salts = b"".join(i32(C["future_salt"]) + i32(now + i * 1800) + i32(now + (i + 1) * 1800) +
                             i64(self.dc.salts[self.kid]) for i in range(num))
            self.out.append((False, i32(C["future_salts"]) + i64(mid) + i32(now) + i32(C["vector"]) + i32(num) + salts))
        elif cid in (C["ping"], C["ping_delay_disconnect"]):
            self.out.append((False, i32(C["pong"]) + i64(mid) + i64(r.long())))
        elif cid in (C["msgs_ack"], C["http_wait"]):
            self.waiting |= cid == C["http_wait"]
        elif cid in (C["invokeWithLayer"],):
            r.int()
            self.handle(r, mid)
        elif cid == C["initConnection"]:
            flags, api_id = r.int(), r.int()
            for _ in range(6):
                r.bytes()               # device, system, app version, languages
            if flags & 3:
                self.error(mid, 400, "INIT_CONNECTION_FIELDS_NOT_IN_STANDIN")
                return
            self.api_id = api_id
            self.handle(r, mid)
        elif cid == C["auth_sendCode"] and FLOOD[0] > 0:
            FLOOD[0] -= 1
            self.dc.calls.append(("flood",))
            self.error(mid, 420, "FLOOD_WAIT_2")
        elif cid == C["auth_sendCode"]:
            phone, api_id, api_hash = r.bytes().decode(), r.int(), r.bytes()
            if not api_id or len(api_hash) != 32:
                self.error(mid, 400, "API_ID_INVALID")
                return
            if not phone.isdigit() or len(phone) < 5:
                self.error(mid, 400, "PHONE_NUMBER_INVALID")
                return
            # as Telegram's test numbers 99966 X yyyy belong to DC X: elsewhere, PHONE_MIGRATE_X
            home = int(phone[5]) if phone.startswith("99966") and phone[5] in "12345" else 2
            if home != self.dc.dc_of.get(self.kid, 2):
                self.dc.calls.append(("migrate", home))
                self.error(mid, 303, "PHONE_MIGRATE_%d" % home)
                return
            h = os.urandom(9).hex()
            self.dc.codes[h] = phone
            self.result(mid, i32(C["auth_sentCode"]) + i32(0) + i32(C["auth_sentCodeTypeApp"]) + i32(len(CODE)) +
                        tlbytes(h.encode()))
        elif cid in (C["auth_signIn"], C["auth_signUp"]):
            flags = r.int()
            phone, h = r.bytes().decode(), r.bytes().decode()
            if self.dc.codes.get(h) != phone:
                self.error(mid, 400, "PHONE_CODE_EXPIRED")
                return
            if cid == C["auth_signIn"]:
                code = r.bytes().decode() if flags & 1 else ""
                if code != code_for(phone):
                    self.error(mid, 400, "PHONE_CODE_INVALID")
                    return
                if SLOW[0]:
                    self.delay, SLOW[0] = SLOW[0], 0.0
                    self.dc.calls.append(("slow", self.delay))
                if len(phone) > 6 and phone.startswith("99966") and phone[6] == "9":
                    # a password-protected account: signed in only after auth.checkPassword
                    self.dc.accounts.setdefault(phone, dict(id=1500, first="Ada", last="Locked"))
                    self.dc.pw_pending[self.kid] = phone
                    self.error(mid, 401, "SESSION_PASSWORD_NEEDED")
                    return
                if phone not in self.dc.accounts:
                    self.result(mid, i32(C["auth_authorizationSignUpRequired"]) + i32(0))
                    return
            else:
                first, last = r.bytes().decode(), r.bytes().decode()
                if not first.strip():
                    self.error(mid, 400, "FIRSTNAME_INVALID")
                    return
                self.dc.accounts[phone] = dict(id=1000 + len(self.dc.accounts), first=first, last=last)
            a = self.dc.accounts[phone]
            self.dc.codes.pop(h, None)
            self.dc.signed[self.kid] = phone
            self.dc.calls.append(("signed_in", phone))
            user = (i32(C["user"]) + i32(1 << 0 | 1 << 1 | 1 << 2 | 1 << 4 | 1 << 10) + i32(0) + i64(a["id"]) +
                    i64(0x5eed) + tlbytes(a["first"].encode()) + tlbytes(a["last"].encode()) +
                    tlbytes(phone.encode()))
            self.result(mid, i32(C["auth_authorization"]) + i32(0) + user)
        elif cid == C["messages_getHistory"]:
            phone = self.dc.signed.get(self.kid)
            if not phone:
                self.error(mid, 401, "AUTH_KEY_UNREGISTERED")
                return
            try:
                kind, pid = read_input_peer(r)
            except PeerInvalid as e:
                self.error(mid, 400, str(e))
                return
            offset_id, _, add_offset, limit = r.int(), r.int(), r.int(), r.int()
            add_offset -= (add_offset & 0x80000000) << 1        # (an int: negative ones too)
            self.dc.calls.append(("history", kind, pid, offset_id, add_offset, limit))
            if DROP[0] > 0:
                DROP[0] -= 1
                self.dc.calls.append(("dropped",))
                self.drop = True
                return
            whole = HISTORY.get((kind, pid)) or PREVIEW.get((kind, pid), [])
            # Telegram's: newest first, from the first message before offset_id (0: the newest), moved by
            # add_offset (negative: that many newer ones first), limit of them
            desc = whole[::-1]
            at = next((i for i, m in enumerate(desc) if m[0] < offset_id), len(desc)) if offset_id else 0
            at += add_offset            # the window [at, at + limit), cut at the newest
            msgs = desc[max(0, at):max(0, at + max(0, min(limit, 100)))]
            home = self.dc.dc_of.get(self.kid, 2)
            mv = vec([msg_obj(kind, pid, m, home) for m in msgs])
            cu = chats_users(self.dc.accounts[phone], [(kind, pid)])
            if kind == "c":             # messages.channelMessages: flags, pts, count, messages, topics
                self.result(mid, i32(0xc776ba4e) + i32(0) + i32(1) + i32(len(whole)) + mv + vec([]) + cu)
            elif len(whole) > limit:    # messages.messagesSlice: flags, count, messages, topics
                self.result(mid, i32(0x5f206716) + i32(0) + i32(len(whole)) + mv + vec([]) + cu)
            else:
                self.result(mid, i32(C["messages_messages"]) + mv + vec([]) + cu)
        elif cid in (0x63c66506, 0xad8c9a23):   # messages.getMessages, channels.getMessages: by id
            phone = self.dc.signed.get(self.kid)
            if not phone:
                self.error(mid, 401, "AUTH_KEY_UNREGISTERED")
                return
            if cid == 0xad8c9a23:
                r.int(), r.long(), r.long()     # inputChannel
            if r.int() != C["vector"]:
                raise ValueError("getMessages: not a vector")
            ids = []
            for _ in range(r.int()):
                if r.int() != 0xa676a322:
                    raise ValueError("an InputMessage the stand-in doesn't know")
                ids.append(r.int())
            home = self.dc.dc_of.get(self.kid, 2)
            found = [msg_obj(k, p, m, home) for (k, p), ms in HISTORY.items() for m in ms if m[0] in ids]
            self.dc.calls.append(("getmessages", tuple(ids)))
            self.result(mid, i32(C["messages_messages"]) + vec(found) + vec([]) +
                        chats_users(self.dc.accounts[phone]))
        elif cid == 0xb304a621:         # upload.saveFilePart: a part of a file being sent
            fid, part, data = r.long(), r.int(), r.bytes()
            if len(data) > 512 * 1024 or part < 0 or part > 4000:
                self.error(mid, 400, "FILE_PART_INVALID")
                return
            self.dc.uploads.setdefault(fid, {})[part] = data
            self.dc.calls.append(("part", part, len(data)))
            self.result(mid, i32(C["boolTrue"]))
        elif cid == 0x330e77f:          # messages.sendMedia: an uploaded photo sent, as Telegram answers it
            phone = self.dc.signed.get(self.kid)
            if not phone:
                self.error(mid, 401, "AUTH_KEY_UNREGISTERED")
                return
            r.int()                     # flags
            kind, pid = read_input_peer(r)
            if r.int() != 0x7d8375da:
                raise ValueError("an InputMedia the stand-in doesn't know")
            r.int()
            if r.int() != 0xf52ff27f:
                raise ValueError("an InputFile the stand-in doesn't know")
            fid, parts, name, _md5 = r.long(), r.int(), r.bytes(), r.bytes()
            caption, rid = r.bytes().decode(), r.long()
            got = self.dc.uploads.pop(fid, {})
            if sorted(got) != list(range(parts)):
                self.error(mid, 400, "FILE_PARTS_INVALID")
                return
            data = b"".join(got[i] for i in range(parts))
            if data[:2] != b"\xff\xd8" or data[-2:] != b"\xff\xd9":
                self.error(mid, 400, "PHOTO_INVALID")
                return
            self.dc.calls.append(("sent_photo", kind, pid, len(data), caption))
            with self.dc.lock:
                NEXT_ID[0] += 1
                nid = NEXT_ID[0]
                PHOTO_MSG[nid] = 7001       # Telegram makes the sizes itself: the stand-in shows its own photo
                m = (nid, 0, True, 0, caption, 0)
                HISTORY.setdefault((kind, pid), []).append(m)
                self.dc.new_event(phone, kind, pid, m)
                pts = self.dc.pts[phone]
            home = self.dc.dc_of.get(self.kid, 2)
            ups = [i32(0x4e90bfd6) + i32(nid) + i64(rid),
                   i32(0x1f2b0afd) + msg_obj(kind, pid, m, home) + i32(pts) + i32(1)]
            self.result(mid, i32(0x74ae4240) + vec(ups) + vec([]) + vec([]) + i32(int(time.time())) + i32(0))
        elif cid == 0x3e72ba19:         # auth.logOut: this key signed in no more
            self.dc.calls.append(("logout", self.dc.signed.pop(self.kid, None)))
            self.result(mid, i32(0xc3a2835f) + i32(0))
        elif cid == 0x84be5b93:         # account.updateNotifySettings: a chat muted or not
            if r.int() != 0xb8bc5b0c:
                raise ValueError("an InputNotifyPeer the stand-in doesn't know")
            kind, pid = read_input_peer(r)
            if r.int() != 0xcacb6ae2:
                raise ValueError("an InputPeerNotifySettings the stand-in doesn't know")
            fl = r.int()
            until = r.int() if fl & 4 else 0
            if until > time.time():
                MUTED[pid] = until
            else:
                MUTED.pop(pid, None)
            self.dc.calls.append(("mute", kind, pid, until > time.time()))
            self.result(mid, i32(C["boolTrue"]))
        elif cid == 0xa731e257:         # messages.toggleDialogPin
            fl = r.int()
            if r.int() != 0xfcaafeb7:
                raise ValueError("an InputDialogPeer the stand-in doesn't know")
            kind, pid = read_input_peer(r)
            (PINNED.add if fl & 1 else PINNED.discard)(pid)
            self.dc.calls.append(("pin", kind, pid, bool(fl & 1)))
            self.result(mid, i32(C["boolTrue"]))
        elif cid == 0xb08f922a:         # messages.deleteHistory: the chat's messages gone (and its row)
            fl = r.int()
            kind, pid = read_input_peer(r)
            r.int()                     # max_id
            if fl & 12:
                raise ValueError("a deleteHistory with dates: the stand-in doesn't know")
            self.dc.calls.append(("delete", kind, pid, bool(fl & 2), bool(fl & 1)))
            if (kind, pid) in HISTORY and not fl & 1:
                chat_gone(kind, pid)
            self.result(mid, i32(0xb45c69d1) + i32(self.dc.pts.get(self.dc.signed.get(self.kid), 0)) + i32(0) + i32(0))
        elif cid == 0xa2185cab:         # messages.deleteChatUser: the account leaves a basic group
            fl = r.int()
            gid = r.long()
            if r.int() != 0xf7c1b13f:
                raise ValueError("a deleteChatUser of someone else: the stand-in doesn't know")
            self.dc.calls.append(("leave", "g", gid))
            if ("g", gid) in HISTORY:
                LEFT.add(("g", gid))
            self.result(mid, i32(0x74ae4240) + vec([]) + vec([]) + vec([]) + i32(int(time.time())) + i32(0))
        elif cid == 0xf836aa95:         # channels.leaveChannel
            if r.int() != 0xf35aec28:
                raise ValueError("an InputChannel the stand-in doesn't know")
            pid, h = r.long(), r.long()
            if h != pid * 31:
                self.error(mid, 400, "CHANNEL_INVALID")
                return
            self.dc.calls.append(("leave", "c", pid))
            if ("c", pid) in HISTORY:
                chat_gone("c", pid)
            self.result(mid, i32(0x74ae4240) + vec([]) + vec([]) + vec([]) + i32(int(time.time())) + i32(0))
        elif cid == 0x725afbbc:         # contacts.resolveUsername
            fl = r.int()
            name = r.bytes().decode()
            if fl & 1:
                r.bytes()
            self.dc.calls.append(("resolve", name))
            hit = USERNAMES.get(name)
            if not hit:
                self.error(mid, 400, "USERNAME_NOT_OCCUPIED")
                return
            kind, pid = hit
            now = int(time.time())
            if kind == "u":
                nm = next(p for p in PEOPLE + EXTRA_PEOPLE if p[0] == pid)
                chats, users = [], [user_obj(*nm)]
            else:
                title = {4001: CHANNEL[1], 4002: ADMIN_CHANNEL[1], 4003: PUBLIC_CHANNEL[1]}[pid]
                chats, users = [channel_obj(pid, title, pid == 4002, now)], []
            self.result(mid, i32(0x7f077ad9) + peer_obj(kind, pid) + vec(chats) + vec(users))
        elif cid in (0x3eadb1bb, 0xde91436e):   # messages.checkChatInvite, messages.importChatInvite
            token = r.bytes().decode()
            self.dc.calls.append(("invite" if cid == 0x3eadb1bb else "join", token))
            if token != INVITE[0]:
                self.error(mid, 400, "INVITE_HASH_EXPIRED")
                return
            now = int(time.time())
            if cid == 0xde91436e:
                if ("c", INVITE[1]) in JOINED_CHATS:
                    self.error(mid, 400, "USER_ALREADY_PARTICIPANT")
                    return
                with self.dc.lock:
                    JOINED_CHATS.add(("c", INVITE[1]))
                    HISTORY[("c", INVITE[1])] = [(1, 2001, False, 5, "Welcome to Atari Hackers", 0)]
                self.result(mid, i32(0x445663a7) + i32(0x74ae4240) + vec([]) + vec([]) + vec([]) + i32(now) + i32(0))
            elif ("c", INVITE[1]) in JOINED_CHATS:
                self.result(mid, i32(0x5a686d7c) + channel_obj(INVITE[1], INVITE[2], False, now, True))
            else:
                self.result(mid, i32(0x5c9d3702) + i32(1 << 3 | 1 << 5) + tlbytes(INVITE[2].encode()) +
                            tlbytes(INVITE[3].encode()) + i32(0x2331b22d) + i64(0) + i32(INVITE[4]) + i32(0))
        elif cid == 0x05f58d0f:         # contacts.search
            r.int()                     # flags
            q = r.bytes().decode().lower()
            limit = r.int()
            self.dc.calls.append(("search", q))
            now = int(time.time())
            names = [("u", p[0], p[1] + " " + p[2], None) for p in PEOPLE + EXTRA_PEOPLE]
            names += [("g", GROUP[0], GROUP[1], None), ("c", CHANNEL[0], CHANNEL[1], "falcon_news"),
                      ("c", ADMIN_CHANNEL[0], ADMIN_CHANNEL[1], "club_notices"),
                      ("c", PUBLIC_CHANNEL[0], PUBLIC_CHANNEL[1], "atari_forum")]
            if ("c", INVITE[1]) in JOINED_CHATS:
                names.append(("c", INVITE[1], INVITE[2], None))
            names = [(k, pid, nm, un) for k, pid, nm, un in names
                     if any(w.startswith(q) for w in nm.lower().split()) or (un and un.startswith(q))]
            mine = [e for e in names if (e[0], e[1]) in HISTORY and (e[0], e[1]) not in LEFT]
            rest = [e for e in names if e not in mine][:limit]
            chats, users = [], []
            for k, pid, nm, un in mine + rest:
                if k == "u":
                    users.append(user_obj(pid, *next(p[1:] for p in PEOPLE + EXTRA_PEOPLE if p[0] == pid)))
                elif k == "g":
                    chats.append(i32(C["chat"]) + i32(0) + i64(pid) + tlbytes(nm.encode()) + i32(C["chatPhotoEmpty"]) +
                                 i32(4) + i32(now - 86400) + i32(1))
                else:
                    chats.append(channel_obj(pid, nm, pid == 4002, now, pid == INVITE[1]))
            self.result(mid, i32(0xb3134d9d) + vec([peer_obj(k, pid) for k, pid, _, _ in mine]) +
                        vec([peer_obj(k, pid) for k, pid, _, _ in rest]) + vec(chats) + vec(users))
        elif cid == 0x416cb50c:         # channels.joinChannel: a public channel joined (it gets its messages)
            r.int()
            if r.int() != 0xf35aec28:
                raise ValueError("an InputChannel the stand-in doesn't know")
            pid, h = r.long(), r.long()
            self.dc.calls.append(("joinchannel", pid))
            if h != pid * 31 or pid != PUBLIC_CHANNEL[0]:
                self.error(mid, 400, "CHANNEL_INVALID")
                return
            if ("c", pid) in JOINED_CHATS:
                self.error(mid, 400, "USER_ALREADY_PARTICIPANT")
                return
            with self.dc.lock:
                JOINED_CHATS.add(("c", pid))
                HISTORY[("c", pid)] = list(PREVIEW[("c", pid)])
            self.result(mid, i32(0x445663a7) + i32(0x74ae4240) + vec([]) + vec([]) + vec([]) + i32(int(time.time())) + i32(0))
        elif cid == 0xe5bfffcd:         # auth.exportAuthorization: for another DC of this account
            phone = self.dc.signed.get(self.kid)
            to = r.int()
            if not phone:
                self.error(mid, 401, "AUTH_KEY_UNREGISTERED")
            elif to == self.dc.dc_of.get(self.kid, 2) or not 1 <= to <= 5:
                self.error(mid, 400, "DC_ID_INVALID")
            else:
                eid, eb = int.from_bytes(os.urandom(8), "little"), os.urandom(128)
                self.dc.exports[eid] = (eb, phone, to)
                self.dc.calls.append(("export", to))
                self.result(mid, i32(0xb434e2b8) + i64(eid) + tlbytes(eb))
        elif cid == 0xa57a7dad:         # auth.importAuthorization: this key becomes the account's here
            eid, eb = r.long(), r.bytes()
            e = self.dc.exports.pop(eid, None)
            if not e or e[0] != eb or e[2] != self.dc.dc_of.get(self.kid, 2):
                self.error(mid, 400, "AUTH_BYTES_INVALID")
            else:
                phone = e[1]
                a = self.dc.accounts[phone]
                self.dc.signed[self.kid] = phone
                self.dc.imported.add(self.kid)
                self.dc.calls.append(("import", e[2]))
                user = (i32(C["user"]) + i32(1 << 0 | 1 << 1 | 1 << 2 | 1 << 4 | 1 << 10) + i32(0) + i64(a["id"]) +
                        i64(0x5eed) + tlbytes(a["first"].encode()) + tlbytes(a["last"].encode()) +
                        tlbytes(phone.encode()))
                self.result(mid, i32(C["auth_authorization"]) + i32(0) + user)
        elif cid == 0xbe5335be:         # upload.getFile: a photo's part, by Telegram's rules for parts
            phone = self.dc.signed.get(self.kid)
            if not phone:
                self.error(mid, 401, "AUTH_KEY_UNREGISTERED")
                return
            r.int()                     # flags
            loc = r.int()
            if loc == 0x37257e99:       # inputPeerPhotoFileLocation: a profile photo (no file reference)
                r.int()                 # its flags (big)
                kind, who = read_input_peer(r)
                photo_id = r.long()
                offset, limit = r.long(), r.int()
                if photo_id != icon_photo_of("u" if kind == "u" else kind, who) or not photo_id:
                    self.error(mid, 400, "LOCATION_INVALID")
                else:
                    data = icon_jpeg(photo_id)[offset:offset + limit]
                    self.dc.calls.append(("icon", offset, len(data), photo_id))
                    self.result(mid, i32(0x096a18d5) + i32(0x007efe0e) + i32(int(time.time())) + tlbytes(data), pack=False)
                return
            if loc != 0x40181ffe:
                raise ValueError("an InputFileLocation the stand-in doesn't know")
            pid, ph, ref, t = r.long(), r.long(), r.bytes(), r.bytes().decode()
            offset, limit = r.long(), r.int()
            f = photo_files()
            here = self.dc.dc_of.get(self.kid, 2)
            if pid not in PHOTO_REF or ph != pid * 31 or t not in f:
                self.error(mid, 400, "LOCATION_INVALID")
            elif (PHOTO_DC[pid] or self.dc.home_of(phone)) != here:
                self.error(mid, 303, "FILE_MIGRATE_%d" % (PHOTO_DC[pid] or self.dc.home_of(phone)))
            elif ref != PHOTO_REF[pid] or PHOTO_FAIL[0] > 0:
                if PHOTO_FAIL[0] > 0:
                    PHOTO_FAIL[0] -= 1
                    self.dc.calls.append(("photo_fail",))
                self.error(mid, 400, "FILE_REFERENCE_EXPIRED")
            elif limit <= 0 or limit % 4096 or limit > 1048576 or 1048576 % limit:
                self.error(mid, 400, "LIMIT_INVALID")
            elif offset % 4096 or offset // 1048576 != (offset + limit - 1) // 1048576:
                self.error(mid, 400, "OFFSET_INVALID")
            else:
                data = f[t][2][offset:offset + limit]
                self.dc.calls.append(("file", t, offset, len(data), pid, here))
                self.result(mid, i32(0x096a18d5) + i32(0x007efe0e) + i32(int(time.time())) + tlbytes(data), pack=False)
        elif cid == C["messages_sendMessage"]:
            phone = self.dc.signed.get(self.kid)
            if not phone:
                self.error(mid, 401, "AUTH_KEY_UNREGISTERED")
                return
            flags = r.int()
            kind, pid = read_input_peer(r)
            reply = 0
            if flags & 1:
                if r.int() != 0x75c1ad70:
                    raise ValueError("a reply_to the stand-in doesn't know")
                rf = r.int()
                reply = r.int()
                if rf:
                    raise ValueError("reply_to's extra fields")
            text = r.bytes().decode()
            rid = r.long()              # random_id
            if kind == "c" and pid != ADMIN_CHANNEL[0]:
                self.dc.calls.append(("refused", kind, pid))
                self.error(mid, 403, "CHAT_WRITE_FORBIDDEN")
                return
            with self.dc.lock:
                NEXT_ID[0] += 1
                nid = NEXT_ID[0]
                HISTORY.setdefault((kind, pid), []).append((nid, 0, True, 0, text, reply))
                if kind != "c":         # (a channel's messages have their own pts, not the account's)
                    self.dc.new_event(phone, kind, pid, (nid, 0, True, 0, text, reply))
            self.dc.calls.append(("sent", kind, pid, text))
            if kind == "c":             # a channel's post comes back whole: updateMessageID, updateNewChannelMessage
                home = self.dc.dc_of.get(self.kid, 2)
                ups = [i32(0x4e90bfd6) + i32(nid) + i64(rid),
                       i32(0x62ba04d9) + msg_obj(kind, pid, HISTORY[(kind, pid)][-1], home) + i32(nid) + i32(1)]
                self.result(mid, i32(0x74ae4240) + vec(ups) + users_chats(self.dc.accounts[phone], [(kind, pid)]) +
                            i32(int(time.time())) + i32(0))
                return
            self.result(mid, i32(C["updateShortSentMessage"]) + i32(1 << 1) + i32(nid) + i32(self.dc.pts[phone]) +
                        i32(1) + i32(int(time.time())))
            if kind == "u":             # a second later the other side answers: a pushed update
                threading.Timer(1.0, self.answer, (pid, text)).start()
        elif cid == C["auth_exportLoginToken"]:
            api_id, api_hash = r.int(), r.bytes()
            if not api_id or len(api_hash) != 32:
                self.error(mid, 400, "API_ID_INVALID")
                return
            if getattr(self, "qr_scanned", False) and QR_HOME[0] != self.dc.dc_of.get(self.kid, 2):
                # the phone took it, but the account lives at another DC: the client moves there
                t = os.urandom(32)
                self.dc.qr_moves[t] = QR_HOME[0]
                self.dc.calls.append(("qr_migrate", QR_HOME[0]))
                self.result(mid, i32(0x068e9916) + i32(QR_HOME[0]) + tlbytes(t))
                return
            if getattr(self, "qr_scanned", False):
                # the phone took it: this key is the QR account's
                phone = "99966qr"
                self.dc.accounts.setdefault(phone, dict(id=1999, first="Grace", last="Hopper"))
                a = self.dc.accounts[phone]
                self.dc.signed[self.kid] = phone
                self.dc.calls.append(("signed_in", phone))
                user = (i32(C["user"]) + i32(1 << 0 | 1 << 1 | 1 << 2 | 1 << 10) + i32(0) + i64(a["id"]) +
                        i64(0x5eed) + tlbytes(a["first"].encode()) + tlbytes(a["last"].encode()))
                self.result(mid, i32(C["auth_loginTokenSuccess"]) + i32(C["auth_authorization"]) + i32(0) + user)
                return
            token = os.urandom(32)
            self.dc.calls.append(("qr_token",))
            self.result(mid, i32(C["auth_loginToken"]) + i32(int(time.time()) + 30) + tlbytes(token))
            if not getattr(self, "qr_timer", None):
                # two seconds later "the phone" scans it: updateLoginToken pushed
                self.qr_timer = threading.Timer(2.0, self.qr_scan)
                self.qr_timer.start()
        elif cid == 0x95ac5ce4:         # auth.importLoginToken: a moved QR sign-in, finished here
            t = r.bytes()
            if self.dc.qr_moves.pop(t, None) != self.dc.dc_of.get(self.kid, 2):
                self.error(mid, 400, "AUTH_TOKEN_INVALID")
                return
            phone = "99966qr"
            self.dc.accounts.setdefault(phone, dict(id=1999, first="Grace", last="Hopper"))
            a = self.dc.accounts[phone]
            self.dc.signed[self.kid] = phone
            self.dc.calls.append(("signed_in", phone))
            user = (i32(C["user"]) + i32(1 << 0 | 1 << 1 | 1 << 2 | 1 << 10) + i32(0) + i64(a["id"]) +
                    i64(0x5eed) + tlbytes(a["first"].encode()) + tlbytes(a["last"].encode()))
            self.result(mid, i32(C["auth_loginTokenSuccess"]) + i32(C["auth_authorization"]) + i32(0) + user)
        elif cid in (C["updates_getState"], C["updates_getDifference"]):
            phone = self.dc.signed.get(self.kid)
            if not phone:
                self.error(mid, 401, "AUTH_KEY_UNREGISTERED")
                return
            now = int(time.time())
            with self.dc.lock:
                pts = self.dc.pts.get(phone, 1)
                state = i32(C["updates_state"]) + i32(pts) + i32(0) + i32(now) + i32(0) + i32(0)
                if cid == C["updates_getState"]:
                    self.result(mid, state)
                    return
                r.int()
                since = r.int()
                new = [e for e in self.dc.events.get(phone, []) if e[0] > since]
            self.dc.calls.append(("difference", since, len(new)))
            if not new:
                self.result(mid, i32(C["updates_differenceEmpty"]) + i32(now) + i32(0))
                return
            self.result(mid, i32(C["updates_difference"]) + i32(0) + vec([msg_obj(k, p, m) for _, k, p, m in new]) +
                        vec([]) + vec([]) + chats_users(self.dc.accounts[phone]) + state)
        elif cid == C["account_getPassword"]:
            if self.kid not in self.dc.pw_pending:
                self.error(mid, 400, "PASSWORD_NOT_SET_IN_STANDIN")
                return
            srp = self.dc.srp[self.kid] = SRP(PASSWORD)
            algo = (i32(C["passwordKdfAlgoModPow"]) + tlbytes(srp.salt1) + tlbytes(srp.salt2) + i32(G) +
                    tlbytes(be(DH_PRIME, 256)))
            self.dc.calls.append(("password_asked",))
            self.result(mid, i32(C["account_password"]) + i32(1 << 2 | 1 << 3) + algo + tlbytes(be(srp.B, 256)) +
                        i64(srp.id) + tlbytes(PASSWORD_HINT.encode()) + i32(C["passwordKdfAlgoUnknown"]) +
                        i32(C["securePasswordKdfAlgoUnknown"]) + tlbytes(os.urandom(32)))
        elif cid == C["auth_checkPassword"]:
            if r.int() != C["inputCheckPasswordSRP"]:
                raise ValueError("a password check the stand-in doesn't know")
            sid, A, M1 = r.long(), r.bytes(), r.bytes()
            srp = self.dc.srp.pop(self.kid, None)
            if not srp or srp.id != sid:
                self.error(mid, 400, "SRP_ID_INVALID")
                return
            if not srp.check(A, M1):
                self.dc.calls.append(("password_wrong",))
                self.error(mid, 400, "PASSWORD_HASH_INVALID")
                return
            phone = self.dc.pw_pending.pop(self.kid)
            a = self.dc.accounts[phone]
            self.dc.signed[self.kid] = phone
            self.dc.calls.append(("signed_in", phone))
            self.dc.calls.append(("password_right",))
            user = (i32(C["user"]) + i32(1 << 0 | 1 << 1 | 1 << 2 | 1 << 10) + i32(0) + i64(a["id"]) +
                    i64(0x5eed) + tlbytes(a["first"].encode()) + tlbytes(a["last"].encode()))
            self.result(mid, i32(C["auth_authorization"]) + i32(0) + user)
        elif cid == 0x3d6ce850:         # messages.getSponsoredMessages: Falcon News has one, Club Notices none
            flags = r.int()
            try:
                kind, pid = read_input_peer(r)
            except PeerInvalid as e:
                self.error(mid, 400, str(e))
                return
            if flags & 1:
                r.int()                 # msg_id
            self.dc.calls.append(("ads", kind, pid))
            if (kind, pid) == ("c", ADMIN_CHANNEL[0]) and HEB_AD[0]:  # Club Notices' in Hebrew (the window rig's)
                ad = (i32(0x7dbf8673) + i32(1 << 7 | 1 << 8) + tlbytes(AD_RANDOM_ID_HE) +
                      tlbytes(b"https://t.me/atari_he") + tlbytes(AD_HE[0].encode()) + tlbytes(AD_HE[1].encode()) +
                      tlbytes(AD_HE[2].encode()) + tlbytes(AD_HE[3].encode()) + tlbytes(AD_HE[4].encode()))
                self.result(mid, i32(0x9aa4ce9f) + i32(0) + vec([ad]) + vec([]) + vec([]))
                return
            if (kind, pid) != ("c", CHANNEL[0]):
                self.result(mid, i32(0x1839490f))      # messages.sponsoredMessagesEmpty
                return
            ad = (i32(0x7dbf8673) + i32(1 << 7 | 1 << 8) + tlbytes(AD_RANDOM_ID) + tlbytes(b"https://t.me/falcon_parts") +
                  tlbytes(b"Falcon Parts") + tlbytes(b"Cases, fans and memory for your Falcon, sent from our shop.") +
                  tlbytes(b"View channel") + tlbytes(b"Advertiser: Falcon Parts Ltd") +
                  tlbytes(b"Paid for by the sponsor"))
            self.result(mid, i32(0x9aa4ce9f) + i32(0) + vec([ad]) + vec([]) + vec([]))
        elif cid in (0x269e3643, 0x8235057e):  # messages.viewSponsoredMessage, clickSponsoredMessage
            if cid == 0x8235057e:
                r.int()                 # flags
            rid = r.bytes()
            self.dc.calls.append(("ad_view" if cid == 0x269e3643 else "ad_click", rid == AD_RANDOM_ID))
            self.result(mid, i32(C["boolTrue"]))
        elif cid == 0xcc104937:         # channels.readHistory: a channel read; Falcon News posts again a second later
            if r.int() != 0xf35aec28:
                raise ValueError("an InputChannel the stand-in doesn't know")
            pid, h = r.long(), r.long()
            upto = r.int()
            if h != pid * 31:
                self.error(mid, 400, "CHANNEL_INVALID")
                return
            UNREAD.pop(pid, None)
            self.dc.calls.append(("read", "c", pid, upto))
            self.result(mid, i32(C["boolTrue"]))
            phone = self.dc.signed.get(self.kid)
            if pid == CHANNEL[0] and phone not in self.dc.posted:     # (once an account: reading it again posts nothing)
                self.dc.posted.add(phone)
                threading.Timer(1.0, self.post, (pid,)).start()
        elif cid == C["messages_readHistory"]:
            kind, pid = read_input_peer(r)
            upto = r.int()
            UNREAD.pop(pid, None)
            self.dc.calls.append(("read", kind, pid, upto))
            self.result(mid, i32(C["messages_affectedMessages"]) + i32(NEXT_ID[0]) + i32(1))
        elif cid == C["messages_getDialogs"]:
            phone = self.dc.signed.get(self.kid)
            if not phone:
                self.error(mid, 401, "AUTH_KEY_UNREGISTERED")
                return
            flags = r.int()
            if flags & 2:
                r.int()                 # folder_id
            odate, oid = r.int(), r.int()
            try:
                peer = read_input_peer(r, empty=True)
            except PeerInvalid as e:
                self.error(mid, 400, str(e))
                return
            limit = r.int()
            r.long()                    # hash
            if flags & 1:
                raise ValueError("exclude_pinned: not in the stand-in")
            offset = None if not odate and not oid and peer is None else (odate, oid) + (peer or ("", 0))
            self.dc.calls.append(("dialogs", offset, limit))
            self.result(mid, dialogs(self.dc.accounts[phone], offset, max(1, min(limit, 100))))
        else:
            self.error(mid, 400, "METHOD_NOT_IN_STANDIN")

    def qr_scan(self):
        with self.dc.lock:
            self.qr_scanned = True
            self.out.append((False, i32(C["updateShort"]) + i32(C["updateLoginToken"]) + i32(int(time.time()))))
        log("-> pushed: the QR code was scanned")

    def post(self, pid):
        """a channel's new post, pushed as Telegram pushes it (updates: updateNewChannelMessage)"""
        with self.dc.lock:
            NEXT_ID[0] += 1
            m = (NEXT_ID[0], 0, False, 0, "Spring's dates are out", 0)
            HISTORY[("c", pid)].append(m)
            phone = self.dc.signed.get(self.kid)
            if not phone:
                return
            ups = [i32(0x62ba04d9) + msg_obj("c", pid, m) + i32(m[0]) + i32(1)]
            self.out.append((True, i32(0x74ae4240) + vec(ups) + users_chats(self.dc.accounts[phone], [("c", pid)]) +
                             i32(int(time.time())) + i32(0)))
        self.dc.calls.append(("posted", pid))
        log("-> pushed: a post in channel %d" % pid)

    def answer(self, pid, text):
        with self.dc.lock:
            NEXT_ID[0] += 1
            nid = NEXT_ID[0]
            reply = LINKS_REPLY if text.startswith("links") else "Got it: " + text[:40]
            HISTORY.setdefault(("u", pid), []).append((nid, pid, False, 0, reply, 0))
            phone = self.dc.signed.get(self.kid)
            if phone:
                self.dc.new_event(phone, "u", pid, (nid, pid, False, 0, reply, 0))
            self.out.append((True, i32(C["updateShortMessage"]) + i32(0) + i32(nid) + i64(pid) +
                             tlbytes(reply.encode()) + i32(self.dc.pts.get(phone, 1)) + i32(1) +
                             i32(int(time.time()))))
        log("-> pushed: an answer from %d" % pid)

    def flush(self):
        """what waits, as one packet (a container when there are several)"""
        with self.dc.lock:
            now = time.time()
            self.out += [m for t, m in self.later if t <= now]
            self.later = [(t, m) for t, m in self.later if t > now]
            out, self.out = self.out, []
        if not out:
            return []
        msgs = []
        for content, body in out:
            if content:
                seq = self.seq * 2 + 1
                self.seq += 1
            else:
                seq = self.seq * 2
            msgs.append((self.dc.msg_id(content), seq, body))
        if len(msgs) == 1:
            mid, seq, body = msgs[0]
        else:
            body = i32(C["msg_container"]) + i32(len(msgs)) + b"".join(
                i64(m) + i32(s) + i32(len(b)) + b for m, s, b in msgs)
            mid, seq = self.dc.msg_id(False), self.seq * 2
        auth_key = self.dc.keys[self.kid]
        plain = i64(self.dc.salts[self.kid]) + i64(self.sid) + i64(mid) + i32(seq) + i32(len(body)) + body
        plain += os.urandom(12 + (-(len(plain) + 12)) % 16)
        msg_key = sha256(auth_key[96:128], plain)[8:24]
        k, iv = kdf2(auth_key, msg_key, 8)
        return [i64(self.kid) + msg_key + ige(k, iv, plain, True)]


DCS = DC()

# ---------------- transports ----------------


class TCP(socketserver.BaseRequestHandler):
    def handle(self):
        s = self.request
        if self.recv(4) != b"\xee" * 4:
            return
        sess = None
        while True:
            s.settimeout(0.2)
            try:
                h = s.recv(4, socket.MSG_PEEK)
            except socket.timeout:
                if sess:                # pushed while the client was quiet
                    for out in sess.flush():
                        s.sendall(struct.pack("<I", len(out)) + out)
                continue
            except OSError:
                return
            s.settimeout(None)
            if not h:
                return
            h = self.recv(4)
            if not h:
                return
            n = struct.unpack("<I", h)[0]
            pkt = self.recv(n)
            if pkt is None:
                return
            try:
                outs, got = DCS.packet(pkt)
                sess = got or sess
                if sess and getattr(sess, "drop", False):
                    sess.drop = False
                    return              # the line lost: closed, the call unanswered
                for out in outs:
                    s.sendall(struct.pack("<I", len(out)) + out)
            except Exception as e:      # noqa: BLE001 - a rig's server says what went wrong and closes
                log("error:", e)
                return

    def recv(self, n):
        b = b""
        while len(b) < n:
            k = self.request.recv(n - len(b))
            if not k:
                return None
            b += k
        return b


class HTTP(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_POST(self):
        n = int(self.headers.get("Content-Length") or 0)
        pkt = self.rfile.read(n)
        try:
            out, sess = DCS.packet(pkt)
            # the long poll: with nothing to say, wait a while for something pushed (or answered on
            # another connection's POST)
            wait = sess and sess.waiting
            end = time.time() + 3
            while not out and wait and time.time() < end:
                time.sleep(0.05)
                out = sess.flush()
        except Exception as e:          # noqa: BLE001
            log("error:", e)
            self.send_response(400)
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        if out and len(out[0]) == 4:    # a transport error: 404
            self.send_response(404)
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        body = out[0] if out else b""
        self.send_response(200)
        self.send_header("Content-Type", "application/octet-stream")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *a):
        pass


class TCPServer(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True

    def handle_error(self, request, client_address):
        log("a connection ended:", sys.exc_info()[1])


class HTTPServer(ThreadingHTTPServer):
    daemon_threads = True

    def handle_error(self, request, client_address):
        pass                        # a client that closes a kept connection: nothing to say


def serve(tcp_port=0, http_port=0):
    """start both in threads; (tcp_port, http_port)"""
    t = TCPServer(("127.0.0.1", tcp_port), TCP)
    h = HTTPServer(("127.0.0.1", http_port), HTTP)
    for srv in (t, h):
        threading.Thread(target=srv.serve_forever, daemon=True).start()
    return t.server_address[1], h.server_address[1]


def main():
    global LOG
    a = sys.argv[1:]

    def opt(name, d):
        if name in a:
            i = a.index(name)
            v = a[i + 1]
            del a[i:i + 2]
            return v
        return d
    tcp, http = int(opt("--tcp", 0)), int(opt("--http", 0))
    lf = opt("--log", None)
    if lf:
        LOG = open(lf, "a")
    tcp, http = serve(tcp, http)
    print("standin tcp %d http %d" % (tcp, http), flush=True)
    try:
        while True:
            time.sleep(3600)
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
