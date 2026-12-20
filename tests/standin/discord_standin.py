#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""discord_standin.py - a stand-in Discord for EChat's rigs: REST v10 (a subset)
and the Gateway WebSocket, over plain HTTP on one port, so a Discord adapter can
be tested without an account, a token or any contact with Discord. Python
stdlib only; fixed fake data only (guild "Studio Atari", #general, #hardware).

REST (header "Authorization: Bot fake-bot-token", else 401):
  GET  /api/v10/guilds/{id}/roles, /guilds/{id}/members/{user}   what the bot's permissions are made of
  GET  /api/v10/users/@me                      the bot
  GET  /api/v10/users/@me/guilds               the guild (partial)
  GET  /api/v10/users/@me/channels             [] (a bot has no DMs)
  GET  /api/v10/guilds/{id}/channels           #general, #hardware, a category
  GET  /api/v10/channels/{id}/messages?limit=&before=   newest first, as Discord
  POST /api/v10/channels/{id}/messages         {"content": ...}; the new message is
                                               pushed to the gateway as MESSAGE_CREATE
Gateway (GET /?v=10&encoding=json[&compress=zlib-stream], Upgrade: websocket):
  HELLO (op 10, heartbeat_interval) -> IDENTIFY (op 2: token, intents) -> READY and
  GUILD_CREATE (op 0, with s) ; heartbeat (op 1) -> ACK (op 11) ; RESUME (op 6) ->
  the missed events and RESUMED, or INVALID_SESSION (op 9, d false) ; a wrong token
  closes with 4004. With compress=zlib-stream the frames are binary: one zlib
  stream per connection, each message ends in a Z_SYNC_FLUSH (00 00 ff ff).

Logs (stderr, or --log FILE) carry no message text, no names and no token: only the
method, the route's shape, the status and opcode numbers.

usage: discord_standin.py [--port PORT] [--log FILE] [--push-after SECONDS]
                          [--heartbeat-ms N] [--pad-guild BYTES] [--pad-random] [--break-zlib N] [--limit429 N] [--post403]
                          [--post429 N] [--no-ack]
                          [--close-after S:CODE] [--op7-after S] [--resume-invalid N] [--resume-invalid-true N]
  --pad-guild BYTES  GUILD_CREATE carries a description that long (a big server: the
                     adapter's buffer skips what it can't hold)
  --pad-random       with --pad-guild: the padding is random hex, which packs to about half its size
  --break-zlib N     the Nth frame of the first zlib-stream connection is a damaged one (the adapter must fall
                     back to the plain gateway)
  --limit429 N       the first N message-list requests are answered 429 (retry_after 0.4)
  --post403          the bot's POSTs to a channel are answered 403 (Missing Permissions, code 50013)
  --post429 N        the first N of the bot's POSTs are answered 429 (retry_after 0.4)
  --close-after S:CODE   the first session's socket is closed S seconds after its IDENTIFY with that close code
                     (4000: resumable; 4007, 4009, 1000: a new session; 4004, 4014: fatal), once
  --op7-after S      the same with a RECONNECT (op 7) instead of a close
  --resume-invalid N the first N RESUMEs are answered INVALID_SESSION with d false (a new IDENTIFY follows)
  --resume-invalid-true N  the first N RESUMEs are answered INVALID_SESSION with d true (resumable: asked again)
  --perms            two more channels: #rules (@everyone may not send: read only) and #staff (the bot's role may)
  --no-member        GUILD_CREATE does not carry the bot's own member (the adapter asks for it)
  --channel-update-after S   S seconds after a session starts: CHANNEL_UPDATE, #hardware now denies @everyone sending
  --role-update-after S      the same with GUILD_ROLE_UPDATE: @everyone loses SEND_MESSAGES everywhere
  --no-ack           heartbeats get no ACK (a dead link: the adapter must reconnect)
  prints "discord-standin http PORT" when it listens (PORT 0 = any free port).
  TLS is not done here; run behind a TLS terminator if a client insists (--tls
  is reserved for that and refused for now).
"""
import argparse
import base64
import hashlib
import json
import re
import socket
import struct
import sys
import threading
import time
import zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse, parse_qs

TOKEN = "fake-bot-token"
WS_GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"

BOT_ID = "900000000000000001"
GUILD_ID = "800000000000000001"
CAT_ID = "700000000000000001"
CH_GENERAL = "700000000000000002"
CH_HARDWARE = "700000000000000003"
CH_RULES = "700000000000000004"     # --perms: @everyone may not send here: read only for the bot
CH_STAFF = "700000000000000005"     # --perms: @everyone may not send, the bot's role may: writable
ROLE_BOT = "600000000000000501"     # the bot's role (it has no permissions of its own)
SEND = 2048
VIEW = 1024

USERS = {
    "100000000000000001": {"id": "100000000000000001", "username": "falcon_fan", "discriminator": "0",
                           "global_name": "Falcon Fan", "avatar": None, "bot": False},
    "100000000000000002": {"id": "100000000000000002", "username": "st_tinkerer", "discriminator": "0",
                           "global_name": "ST Tinkerer", "avatar": None, "bot": False},
    "100000000000000003": {"id": "100000000000000003", "username": "blitter_bob", "discriminator": "0",
                           "global_name": "Blitter Bob", "avatar": None, "bot": False},
}
BOT = {"id": BOT_ID, "username": "echat-standin", "discriminator": "0", "global_name": None,
       "avatar": None, "bot": True, "verified": True, "mfa_enabled": False, "flags": 0}

GUILD = {"id": GUILD_ID, "name": "Studio Atari", "icon": None, "owner": False,
         "permissions": "1024", "features": []}


def snowflake_ts(ms):
    return time.strftime("%Y-%m-%dT%H:%M:%S.000000+00:00", time.gmtime(ms // 1000))


T0 = 1767225600000  # 2026-01-01T00:00:00Z, fixed so the fake data never changes


def mk(mid, ch, uid, content, minute, **extra):
    m = {"id": str(mid), "channel_id": ch, "author": USERS[uid], "content": content,
         "timestamp": snowflake_ts(T0 + minute * 60000), "edited_timestamp": None,
         "tts": False, "mention_everyone": False, "mentions": [], "mention_roles": [],
         "attachments": [], "embeds": [], "pinned": False, "type": 0}
    m.update(extra)
    return m


class State:
    """the fixed data plus what a test posts; all under one lock"""

    def __init__(self):
        self.lock = threading.Lock()
        self.next_id = 600000000000000100
        self.messages = {CH_GENERAL: [], CH_HARDWARE: [], CH_RULES: [], CH_STAFF: []}
        g = self.messages[CH_GENERAL]
        g.append(mk(600000000000000001, CH_GENERAL, "100000000000000001", "Welcome to the studio, ST fans.", 0))
        g.append(mk(600000000000000002, CH_GENERAL, "100000000000000002", "Anyone running a Falcon with a CT60?", 1))
        g.append(mk(600000000000000003, CH_GENERAL, "100000000000000003", "Yes, it is rock solid.", 2,
                    type=19,
                    message_reference={"message_id": "600000000000000002", "channel_id": CH_GENERAL,
                                       "guild_id": GUILD_ID},
                    referenced_message=None))
        g[2]["referenced_message"] = g[1]
        g.append(mk(600000000000000004, CH_GENERAL, "100000000000000001", "Great, thanks all.", 3,
                    reactions=[{"emoji": {"id": None, "name": "\U0001F44D"}, "count": 2, "me": False,
                                "me_burst": False, "burst_count": 0}]))
        h = self.messages[CH_HARDWARE]
        h.append(mk(600000000000000011, CH_HARDWARE, "100000000000000002", "Board photo attached.", 4,
                    attachments=[{"id": "500000000000000001", "filename": "board.png", "size": 12345,
                                  "url": "http://127.0.0.1/attachments/board.png",
                                  "proxy_url": "http://127.0.0.1/attachments/board.png",
                                  "content_type": "image/png", "width": 640, "height": 480}]))
        h.append(mk(600000000000000012, CH_HARDWARE, "100000000000000003", "Nice, is that the new revision?", 5))
        self.limit_left = getattr(OPTS, "limit429", 0) or 0
        self.post429_left = getattr(OPTS, "post429", 0) or 0
        self.resume_invalid = getattr(OPTS, "resume_invalid", 0) or 0
        self.resume_invalid_true = getattr(OPTS, "resume_invalid_true", 0) or 0
        self.scripted = True    # --close-after and --op7-after act once, on the first session
        self.everyone = 1071698660929     # @everyone's permissions: view, send, and the usual rest
        self.hw_deny = False
        self.breaks_left = 1    # --break-zlib damages one connection's frame only
        self.sessions = {}      # session_id -> Session (kept after the socket closes, for RESUME)
        self.live = set()       # Sessions with a socket
        self.nsess = 0

    def ow(self, rid, allow=0, deny=0, typ=0):
        return {"id": rid, "type": typ, "allow": str(allow), "deny": str(deny)}

    def channels(self):
        hw_ow = [self.ow(GUILD_ID, 0, SEND)] if self.hw_deny else []
        ch = [
            {"id": CAT_ID, "type": 4, "guild_id": GUILD_ID, "name": "Text", "position": 0,
             "parent_id": None, "permission_overwrites": []},
            {"id": CH_GENERAL, "type": 0, "guild_id": GUILD_ID, "name": "general", "position": 0,
             "parent_id": CAT_ID, "topic": "Chat", "nsfw": False, "last_message_id": "600000000000000004",
             "permission_overwrites": []},
            {"id": CH_HARDWARE, "type": 0, "guild_id": GUILD_ID, "name": "hardware", "position": 1,
             "parent_id": CAT_ID, "topic": "Boards and repairs", "nsfw": False,
             "last_message_id": "600000000000000012", "permission_overwrites": hw_ow},
        ]
        if getattr(OPTS, "perms", False):
            ch += [
                {"id": CH_RULES, "type": 0, "guild_id": GUILD_ID, "name": "rules", "position": 2,
                 "parent_id": CAT_ID, "topic": "Read only", "nsfw": False, "last_message_id": None,
                 "permission_overwrites": [self.ow(GUILD_ID, 0, SEND)]},
                {"id": CH_STAFF, "type": 0, "guild_id": GUILD_ID, "name": "staff", "position": 3,
                 "parent_id": CAT_ID, "topic": "Bots allowed", "nsfw": False, "last_message_id": None,
                 "permission_overwrites": [self.ow(GUILD_ID, 0, SEND), self.ow(ROLE_BOT, SEND, 0)]},
            ]
        return ch

    def roles(self):
        return [{"id": GUILD_ID, "name": "@everyone", "permissions": str(self.everyone), "position": 0},
                {"id": ROLE_BOT, "name": "echat-standin", "permissions": "0", "position": 1, "managed": True},
                {"id": "600000000000000502", "name": "Admins", "permissions": "8", "position": 2}]

    def members(self):
        return [{"user": USERS["100000000000000001"], "roles": ["600000000000000502"], "joined_at": snowflake_ts(T0)},
                {"user": BOT, "roles": [ROLE_BOT], "joined_at": snowflake_ts(T0)}]

    def guild_create(self):
        return {"id": GUILD_ID, "name": "Studio Atari", "icon": None, "owner_id": USERS["100000000000000001"]["id"],
                "member_count": 4, "large": False, "unavailable": False, "channels": self.channels(),
                "members": [] if getattr(OPTS, "no_member", False) else self.members(), "roles": self.roles(),
                "presences": [], "threads": [],
                "description": self.pad()}

    def pad(self):
        """the guild's padding: 'x' (packs to nothing), or with --pad-random fixed pseudo-random hex (packs to
        about half its size: a packed message that does not fit the adapter's buffer)"""
        n = getattr(OPTS, "pad_guild", 0) or 0
        if not getattr(OPTS, "pad_random", False):
            return "x" * n
        import random
        r = random.Random(1234)
        return "".join("%02x" % r.randrange(256) for _ in range((n + 1) // 2))[:n]

    def post(self, ch, content, uid=None, ref=None):
        """a new message, the bot's own (what a REST POST by the bot makes) or, with uid, a user's
        (the other side of a test: POST with the header X-Standin-Author: a user's id)"""
        with self.lock:
            self.next_id += 1
            m = mk(self.next_id, ch, "100000000000000001", content, 10)
            m["author"] = USERS[uid] if uid in USERS else BOT
            m["timestamp"] = snowflake_ts(int(time.time() * 1000))
            if ref:
                src = next((x for x in self.messages[ch] if x["id"] == ref), None)
                m["type"] = 19
                m["message_reference"] = {"message_id": ref, "channel_id": ch, "guild_id": GUILD_ID}
                m["referenced_message"] = src
            self.messages[ch].append(m)
        self.dispatch("MESSAGE_CREATE", dict(m, guild_id=GUILD_ID))
        return m

    def dispatch(self, name, data):
        with self.lock:
            targets = list(self.sessions.values())
        for s in targets:
            s.event(name, data)


class Session:
    """one gateway session: survives its socket (RESUME), buffers its events"""

    def __init__(self, state, sid):
        self.state, self.sid = state, sid
        self.seq = 0
        self.log = []           # (seq, name, data)
        self.conn = None        # the current Conn, or None while disconnected
        self.lock = threading.Lock()

    def event(self, name, data):
        with self.lock:
            self.seq += 1
            self.log.append((self.seq, name, data))
            del self.log[:-200]
            c, seq = self.conn, self.seq
        if c:
            c.send_json({"op": 0, "t": name, "s": seq, "d": data})


class Conn:
    """a websocket: RFC 6455 frames, optional zlib-stream"""

    def __init__(self, sock, rfile, zstream):
        self.sock, self.rfile = sock, rfile
        self.z = zlib.compressobj() if zstream else None
        self.wlock = threading.Lock()
        self.closed = False
        self.nsent = 0

    def _frame(self, opcode, payload):
        n = len(payload)
        h = bytes([0x80 | opcode])
        if n < 126:
            h += bytes([n])
        elif n < 65536:
            h += bytes([126]) + struct.pack(">H", n)
        else:
            h += bytes([127]) + struct.pack(">Q", n)
        return h + payload

    def send_json(self, obj):
        raw = json.dumps(obj, separators=(",", ":")).encode()
        with self.wlock:
            if self.closed:
                return
            if self.z:
                data = self.z.compress(raw) + self.z.flush(zlib.Z_SYNC_FLUSH)
                self.nsent += 1
                if getattr(OPTS, "break_zlib", 0) and self.nsent == OPTS.break_zlib and STATE.breaks_left > 0:
                    STATE.breaks_left -= 1
                    data = b"\x07\x00\x00\xff\xff"      # a block of the invalid type 3: a damaged stream
                fr = self._frame(0x2, data)
            else:
                fr = self._frame(0x1, raw)
            try:
                self.sock.sendall(fr)
            except OSError:
                self.closed = True

    def send_close(self, code):
        with self.wlock:
            if self.closed:
                return
            self.closed = True
            try:
                self.sock.sendall(self._frame(0x8, struct.pack(">H", code)))
            except OSError:
                pass

    def _read(self, n):
        b = b""
        while len(b) < n:
            c = self.rfile.read(n - len(b))
            if not c:
                raise EOFError
            b += c
        return b

    def recv(self):
        """one whole message: (opcode, payload); pings are answered here"""
        buf, op0 = b"", None
        while True:
            b0, b1 = self._read(2)
            fin, op = b0 & 0x80, b0 & 0x0f
            n = b1 & 0x7f
            if n == 126:
                n = struct.unpack(">H", self._read(2))[0]
            elif n == 127:
                n = struct.unpack(">Q", self._read(8))[0]
            mask = self._read(4) if b1 & 0x80 else None
            p = self._read(n)
            if mask:
                p = bytes(c ^ mask[i & 3] for i, c in enumerate(p))
            if op == 0x9:
                with self.wlock:
                    self.sock.sendall(self._frame(0xA, p))
                continue
            if op == 0xA:
                continue
            if op == 0x8:
                return 0x8, p
            if op != 0:
                op0 = op
            buf += p
            if fin:
                return op0, buf


def log(msg):
    out = LOGF or sys.stderr
    out.write("discord-standin: " + msg + "\n")
    out.flush()


LOGF = None
OPTS = None
STATE = State()


class H(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server_version = "DiscordStandin/1"

    def log_message(self, *a):
        pass

    def _json(self, code, obj):
        body = json.dumps(obj).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def _auth(self):
        a = self.headers.get("Authorization", "")
        if a != "Bot " + TOKEN:
            self._json(401, {"message": "401: Unauthorized", "code": 0})
            return False
        return True

    def do_GET(self):
        u = urlparse(self.path)
        if self.headers.get("Upgrade", "").lower() == "websocket":
            return self.gateway(parse_qs(u.query))
        self.route("GET", u)

    def do_POST(self):
        self.route("POST", urlparse(self.path))

    def route(self, method, u):
        p, q = u.path, parse_qs(u.query)
        n = int(self.headers.get("Content-Length") or 0)
        body = self.rfile.read(n) if n else b""
        if not p.startswith("/api/v10/") and not p.startswith("/api/"):
            log("%s other -> 404" % method)
            return self._json(404, {"message": "404: Not Found", "code": 0})
        p = re.sub(r"^/api(/v\d+)?", "", p)
        if method == "GET" and p == "/gateway":
            return self._json(200, {"url": "ws://%s/" % self.headers.get("Host", "127.0.0.1")})
        if not self._auth():
            log("%s auth -> 401" % method)
            return
        code, obj, shape = 404, {"message": "404: Not Found", "code": 0}, "unknown"
        m = None
        if method == "GET" and p == "/users/@me":
            code, obj, shape = 200, BOT, "users/@me"
        elif method == "GET" and p == "/users/@me/guilds":
            code, obj, shape = 200, [GUILD], "users/@me/guilds"
        elif method == "GET" and p == "/users/@me/channels":
            code, obj, shape = 200, [], "users/@me/channels"
        elif method == "GET" and (m := re.fullmatch(r"/guilds/(\d+)/roles", p)):
            shape = "guilds/:id/roles"
            code, obj = (200, STATE.roles()) if m.group(1) == GUILD_ID else (404, {"message": "Unknown Guild", "code": 10004})
        elif method == "GET" and (m := re.fullmatch(r"/guilds/(\d+)/members/(\d+)", p)):
            shape = "guilds/:id/members/:id"
            mem = next((x for x in STATE.members() if x["user"]["id"] == m.group(2)), None)
            code, obj = (200, mem) if mem and m.group(1) == GUILD_ID else (404, {"message": "Unknown Member", "code": 10007})
        elif method == "GET" and (m := re.fullmatch(r"/guilds/(\d+)/channels", p)):
            shape = "guilds/:id/channels"
            if m.group(1) == GUILD_ID:
                code, obj = 200, STATE.channels()
            else:
                obj = {"message": "Unknown Guild", "code": 10004}
        elif m := re.fullmatch(r"/channels/(\d+)/messages", p):
            ch = m.group(1)
            shape = "channels/:id/messages"
            if ch not in STATE.messages:
                obj = {"message": "Unknown Channel", "code": 10003}
            elif method == "GET" and STATE.limit_left > 0:
                STATE.limit_left -= 1
                code, obj = 429, {"message": "You are being rate limited.", "retry_after": 0.4, "global": False}
            elif method == "GET":
                try:
                    lim = int(q.get("limit", ["50"])[0])
                    if not 1 <= lim <= 100:
                        raise ValueError
                    before = int(q["before"][0]) if "before" in q else None
                except ValueError:
                    lim, before = 0, None
                if not lim:
                    code, obj = 400, {"message": "Invalid Form Body", "code": 50035}
                else:
                    with STATE.lock:
                        ms = [x for x in STATE.messages[ch] if before is None or int(x["id"]) < before]
                    code, obj = 200, list(reversed(ms))[:lim]
            else:
                bot = self.headers.get("X-Standin-Author") not in USERS
                if bot and getattr(OPTS, "post403", False):
                    code, obj = 403, {"message": "Missing Permissions", "code": 50013}
                elif bot and STATE.post429_left > 0:
                    STATE.post429_left -= 1
                    code, obj = 429, {"message": "You are being rate limited.", "retry_after": 0.4, "global": False}
                else:
                    try:
                        d = json.loads(body.decode("utf-8") or "{}")
                        c = d.get("content")
                        if not isinstance(c, str) or not c.strip():
                            raise ValueError
                        ref = d.get("message_reference")
                        ref = ref.get("message_id") if isinstance(ref, dict) else None
                        if len(c) > 2000:
                            code, obj = 400, {"message": "Invalid Form Body", "code": 50035,
                                              "errors": {"content": {"_errors": [{"code": "BASE_TYPE_MAX_LENGTH"}]}}}
                            raise OverflowError
                    except OverflowError:
                        pass
                    except ValueError:
                        code, obj = 400, {"message": "Cannot send an empty message", "code": 50006}
                    else:
                        code, obj = 200, STATE.post(ch, c, self.headers.get("X-Standin-Author"), ref)
        log("%s %s -> %d" % (method, shape, code))
        self._json(code, obj)

    # ---- gateway ----
    def gateway(self, q):
        key = self.headers.get("Sec-WebSocket-Key")
        if not key:
            return self._json(400, {"message": "bad upgrade"})
        acc = base64.b64encode(hashlib.sha1((key + WS_GUID).encode()).digest()).decode()
        self.send_response(101, "Switching Protocols")
        self.send_header("Upgrade", "websocket")
        self.send_header("Connection", "Upgrade")
        self.send_header("Sec-WebSocket-Accept", acc)
        self.end_headers()
        self.wfile.flush()
        self.close_connection = True
        zs = q.get("compress", [""])[0] == "zlib-stream"
        c = Conn(self.connection, self.rfile, zs)
        log("gateway open zlib=%d" % zs)
        sess = None
        try:
            c.send_json({"op": 10, "d": {"heartbeat_interval": OPTS.heartbeat_ms}})
            c.sock.settimeout(OPTS.heartbeat_ms / 1000.0 * 3 + 5)
            while True:
                op, pl = c.recv()
                if op == 0x8:
                    break
                try:
                    msg = json.loads(pl.decode())
                    code = msg["op"]
                except (ValueError, KeyError, UnicodeDecodeError):
                    c.send_close(4002)
                    break
                log("gateway op %s" % code)
                if code == 1:
                    if not getattr(OPTS, "no_ack", False):
                        c.send_json({"op": 11})
                elif code == 2:
                    d = msg.get("d") or {}
                    if d.get("token") != TOKEN:
                        c.send_close(4004)
                        break
                    if sess:
                        c.send_close(4005)
                        break
                    sess = self.start_session(c, d)
                elif code == 6:
                    d = msg.get("d") or {}
                    if STATE.resume_invalid_true > 0:
                        STATE.resume_invalid_true -= 1
                        c.send_json({"op": 9, "d": True})
                        continue
                    if STATE.resume_invalid > 0:
                        STATE.resume_invalid -= 1
                        c.send_json({"op": 9, "d": False})
                        continue
                    sess = self.resume(c, d)
                    if not sess:
                        c.send_json({"op": 9, "d": False})
                else:
                    c.send_close(4001)
                    break
        except (EOFError, OSError):
            pass
        finally:
            if sess:
                with sess.lock:
                    if sess.conn is c:
                        sess.conn = None
            c.closed = True
            log("gateway closed")

    def start_session(self, c, ident):
        with STATE.lock:
            STATE.nsess += 1
            sid = "standin-session-%d" % STATE.nsess
            s = Session(STATE, sid)
            STATE.sessions[sid] = s
        s.conn = c
        s.event("READY", {"v": 10, "user": BOT, "guilds": [{"id": GUILD_ID, "unavailable": True}],
                          "session_id": sid, "resume_gateway_url": "ws://%s/" % self.headers.get("Host", "127.0.0.1"),
                          "application": {"id": BOT_ID, "flags": 0}, "shard": [0, 1]})
        s.event("GUILD_CREATE", STATE.guild_create())
        if getattr(OPTS, "channel_update_after", None) is not None:
            def chan_update():
                STATE.hw_deny = True        # #hardware now denies @everyone the right to send
                STATE.dispatch("CHANNEL_UPDATE", next(x for x in STATE.channels() if x["id"] == CH_HARDWARE))
            threading.Timer(OPTS.channel_update_after, chan_update).start()
        if getattr(OPTS, "role_update_after", None) is not None:
            def role_update():
                STATE.everyone = VIEW       # @everyone loses the right to send, everywhere
                STATE.dispatch("GUILD_ROLE_UPDATE", {"guild_id": GUILD_ID, "role": STATE.roles()[0]})
            threading.Timer(OPTS.role_update_after, role_update).start()
        if STATE.scripted and (getattr(OPTS, "close_after", None) or getattr(OPTS, "op7_after", None) is not None):
            STATE.scripted = False
            if getattr(OPTS, "op7_after", None) is not None:
                threading.Timer(OPTS.op7_after, lambda: c.send_json({"op": 7, "d": None})).start()
            else:
                secs, code = OPTS.close_after.split(":")
                threading.Timer(float(secs), lambda: c.send_close(int(code))).start()
        if OPTS.push_after is not None:
            threading.Timer(OPTS.push_after, lambda: STATE.post(CH_GENERAL, "Pushed hello from the stand-in.", "100000000000000002")).start()
        return s

    def resume(self, c, d):
        if d.get("token") != TOKEN:
            c.send_close(4004)
            return None
        s = STATE.sessions.get(d.get("session_id"))
        seq = d.get("seq")
        if not s or not isinstance(seq, int):
            return None
        with s.lock:
            old = s.conn    # a half-dead socket is taken over, as Discord does
            if seq > s.seq or (s.log and seq < s.log[0][0] - 1):
                return None
            missed = [x for x in s.log if x[0] > seq]
            s.conn = c
        if old:
            old.closed = True
        for sq, name, data in missed:
            c.send_json({"op": 0, "t": name, "s": sq, "d": data})
        c.send_json({"op": 0, "t": "RESUMED", "s": s.seq, "d": {}})
        return s


def make_server(port=0, heartbeat_ms=41250, push_after=None, logfile=None, **more):
    """for the self-test: (server, port); the caller runs serve_forever in a thread"""
    global OPTS, LOGF, STATE
    OPTS = argparse.Namespace(heartbeat_ms=heartbeat_ms, push_after=push_after, **more)
    LOGF = open(logfile, "a") if logfile else open("/dev/null", "w")
    STATE = State()
    srv = ThreadingHTTPServer(("127.0.0.1", port), H)
    srv.daemon_threads = True
    return srv, srv.server_address[1]


def main():
    global OPTS, LOGF, STATE
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--port", type=int, default=0)
    ap.add_argument("--log")
    ap.add_argument("--push-after", type=float, default=None)
    ap.add_argument("--heartbeat-ms", type=int, default=41250)
    ap.add_argument("--pad-guild", type=int, default=0)
    ap.add_argument("--pad-random", action="store_true")
    ap.add_argument("--break-zlib", type=int, default=0)
    ap.add_argument("--limit429", type=int, default=0)
    ap.add_argument("--post403", action="store_true")
    ap.add_argument("--post429", type=int, default=0)
    ap.add_argument("--no-ack", action="store_true")
    ap.add_argument("--perms", action="store_true")
    ap.add_argument("--no-member", action="store_true")
    ap.add_argument("--channel-update-after", type=float)
    ap.add_argument("--role-update-after", type=float)
    ap.add_argument("--close-after")
    ap.add_argument("--op7-after", type=float)
    ap.add_argument("--resume-invalid", type=int, default=0)
    ap.add_argument("--resume-invalid-true", type=int, default=0)
    ap.add_argument("--tls", action="store_true", help="reserved: not implemented")
    OPTS = ap.parse_args()
    if OPTS.tls:
        sys.exit("discord_standin: --tls is not implemented (plain HTTP only)")
    if OPTS.log:
        LOGF = open(OPTS.log, "a")
    STATE = State()
    srv = ThreadingHTTPServer(("127.0.0.1", OPTS.port), H)
    srv.daemon_threads = True
    print("discord-standin http %d" % srv.server_address[1], flush=True)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
