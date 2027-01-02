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

--user: the stand-in of a person's own account instead of a bot (what is known of Discord's side of it is from
memory, not verified): "Authorization: fake-user-token" (bare: "Bot ..." is refused), an IDENTIFY with capabilities
and properties and no intents, a READY with private_channels (a direct message, two group chats), guilds (their
channels inside, no GUILD_CREATE after it), read_state, and no members or roles to compute permissions from. The
REST calls are watched for their spacing ("REST gap short" in the log when two come less than 0.9 s apart).

Logs (stderr, or --log FILE) carry no message text, no names and no token: only the
method, the route's shape, the status and opcode numbers.

usage: discord_standin.py [--port PORT] [--log FILE] [--push-after SECONDS]
                          [--heartbeat-ms N] [--pad-guild BYTES] [--pad-random] [--break-zlib N] [--limit429 N] [--post403]
                          [--post429 N] [--no-ack] [--world]
                          [--close-after S:CODE] [--op7-after S] [--resume-invalid N] [--resume-invalid-true N]
                          [--user] [--invalid-always] [--post-check] [--post-captcha] [--extra-guilds N]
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
  --no-proxy         the media proxy (proxy_url) answers 404: the adapter must fall back to the original (url)
  --user             a person's own account (above)
  --invalid-always   (with --user) every IDENTIFY is answered INVALID_SESSION false and no READY follows: an account
                     that needs a check; the adapter must stop asking and say what to do
  --post-check       (with --user) the POSTs are answered 403, code 40002 ("verify your account")
  --post-captcha     (with --user) the POSTs are answered 400 with captcha_key (a captcha is wanted)
  --extra-guilds N   (with --user) N more servers in the READY, 30 channels each, newer the higher the number
  --no-ack           heartbeats get no ACK (a dead link: the adapter must reconnect)
  --icons            Studio Atari has an icon and Falcon Fan an avatar (hashes in the guild and the user objects); the CDN
                     serves /icons/<guild>/<hash>.jpg and /avatars/<user>/<hash>.jpg (32-pixel JPEGs of a flat color
                     and a disc: no real picture), no Authorization wanted (one sent is logged as a fault)
  --world            more to show a window (DESIGN 15's tree): a second category (Announcements, #news)
                     in the guild, a second guild "Retro Lab" (category Bench, #bench) and a direct
                     message pushed 1 s after the IDENTIFY (from falcon_fan, "Hello in a direct message.")
  --tls-cert CERT --tls-key KEY   serve TLS (TLS 1.2, Python's ssl) with that certificate chain and key
                     instead of plain HTTP: the gateway's URLs say wss:// and the attachments' https:// (the rig
                     that checks a client's root certificates makes a throwaway CA of its own: tests/hatari/window)
  prints "discord-standin http PORT" (or "https PORT" with TLS) when it listens (PORT 0 = any free port).
"""
import argparse
import base64
import hashlib
import json
import re
import socket
import ssl
import struct
import sys
import threading
import time
import zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse, parse_qs

TOKEN = "fake-bot-token"
USER_TOKEN = "fake-user-token"     # --user: the person's own account's token (sent bare, as Authorization)
TLS = False                # served over TLS (--tls-cert): the urls say wss:// and https://
HOST = "127.0.0.1"          # "host:port" the attachments' urls name: set when the server listens (the urls say @@HOST@@)

WS = "ws"                   # "wss" with TLS


def fix_urls(text):
    """the attachments' urls name this server: @@HOST@@ is its address (and its scheme https with TLS)"""
    if TLS:
        text = text.replace("http://@@HOST@@", "https://@@HOST@@")
    return text.replace("@@HOST@@", HOST)


WS_GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"

BOT_ID = "900000000000000001"
GUILD_ID = "800000000000000001"
CAT_ID = "700000000000000001"
CH_GENERAL = "700000000000000002"
CH_HARDWARE = "700000000000000003"
# --world's: a second category and channel, a second guild, a direct message channel
CAT_ANN = "700000000000000021"
CH_NEWS = "700000000000000022"
GUILD2_ID = "800000000000000002"
CAT_BENCH = "700000000000000031"
CH_BENCH = "700000000000000032"
CH_DM = "700000000000000099"
CH_GDM = "700000000000000098"       # --user: a named group chat
CH_GDM2 = "700000000000000097"      # --user: a group chat without a name (its members' names make one)
ME_ID = "900000000000000002"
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
ME = {"id": ME_ID, "username": "spare_acct", "discriminator": "0", "global_name": "Spare Account",
      "avatar": None, "bot": False, "verified": True, "mfa_enabled": False, "flags": 0}
ICON_G = "4f1c2a9e7b3d5a60918273645f0e1d2c"      # --icons: Studio Atari's icon hash, and Falcon Fan's avatar
ICON_U = "b7e0d3c4a5961827f0e1d2c3b4a59687"
BOT = {"id": BOT_ID, "username": "echat-standin", "discriminator": "0", "global_name": None,
       "avatar": None, "bot": True, "verified": True, "mfa_enabled": False, "flags": 0}

GUILD = {"id": GUILD_ID, "name": "Studio Atari", "icon": None, "owner": False,
         "permissions": "1024", "features": []}
GUILD2 = {"id": GUILD2_ID, "name": "Retro Lab", "icon": None, "owner": False,
          "permissions": "1024", "features": []}


# a 64x48 JPEG (what the media proxy gives for ?format=jpeg) and PNG (the attachment as it was uploaded)
JPEG = bytes.fromhex("ffd8ffe000104a46494600010100000100010000ffdb004300100b0c0e0c0a100e0d0e1211101318281a181616183123251d283a333d3c3933383740485c4e404457453738506d51575f626768673e4d71797064785c656763ffdb0043011112121815182f1a1a2f634238426363636363636363636363636363636363636363636363636363636363636363636363636363636363636363636363636363ffc00011080030004003012200021101031101ffc4001f0000010501010101010100000000000000000102030405060708090a0bffc400b5100002010303020403050504040000017d01020300041105122131410613516107227114328191a1082342b1c11552d1f02433627282090a161718191a25262728292a3435363738393a434445464748494a535455565758595a636465666768696a737475767778797a838485868788898a92939495969798999aa2a3a4a5a6a7a8a9aab2b3b4b5b6b7b8b9bac2c3c4c5c6c7c8c9cad2d3d4d5d6d7d8d9dae1e2e3e4e5e6e7e8e9eaf1f2f3f4f5f6f7f8f9faffc4001f0100030101010101010101010000000000000102030405060708090a0bffc400b51100020102040403040705040400010277000102031104052131061241510761711322328108144291a1b1c109233352f0156272d10a162434e125f11718191a262728292a35363738393a434445464748494a535455565758595a636465666768696a737475767778797a82838485868788898a92939495969798999aa2a3a4a5a6a7a8a9aab2b3b4b5b6b7b8b9bac2c3c4c5c6c7c8c9cad2d3d4d5d6d7d8d9dae2e3e4e5e6e7e8e9eaf2f3f4f5f6f7f8f9faffda000c03010002110311003f00e1d62a9962a9d62a9562a498a9d52058aa658aa758aa658aa933b69d52058aa658aa658aa658aad33ba9d52058aa658aa758aa658aa933ba9d530d62a9962a9d62a9962ae34cf85a7548162a9562a9d62a9962aa4ceda7548162a9962a9d62a9562ab4ceea7548562a9562a9d62a9962aa4ceea754c458aa558aa758aa658ab8d33e169d52058aa658aa758aa558aa933b69d52058aa658aa758aa658aad33ba9d52058aa658aa658aa658aa933ba9d53fffd9")


def make_png(w=64, h=48):
    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    raw = b"".join(b"\x00" + b"".join(bytes((x * 4, y * 5, (x + y) * 2)) for x in range(w)) for y in range(h))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


PNG = make_png()


def img_size(data):
    """(width, height) of a PNG or JPEG, else (0, 0)"""
    if data[:8] == b"\x89PNG\r\n\x1a\n":
        return struct.unpack(">II", data[16:24])
    if data[:2] == b"\xff\xd8":
        i = 2
        while i + 9 < len(data):
            if data[i] != 0xff:
                break
            mk, ln = data[i + 1], struct.unpack(">H", data[i + 2:i + 4])[0]
            if mk in (0xc0, 0xc1, 0xc2):
                h, w = struct.unpack(">HH", data[i + 5:i + 9])
                return (w, h)
            i += 2 + ln
    return (0, 0)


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
                                  "url": "http://@@HOST@@/attachments/board.png",
                                  "proxy_url": "http://@@HOST@@/proxy/attachments/board.png",
                                  "content_type": "image/png", "width": 640, "height": 480}]))
        h.append(mk(600000000000000012, CH_HARDWARE, "100000000000000003", "Nice, is that the new revision?", 5))
        if getattr(OPTS, "world", False):
            self.messages[CH_NEWS] = [mk(600000000000000021, CH_NEWS, "100000000000000001", "The studio opens on Monday.", 6)]
            self.messages[CH_BENCH] = [mk(600000000000000031, CH_BENCH, "100000000000000003", "Soldering iron is hot.", 7)]
            self.messages[CH_DM] = []
        h.append(mk(600000000000000013, CH_HARDWARE, "100000000000000002", "Datasheet attached.", 6,
                    attachments=[{"id": "500000000000000002", "filename": "notes.pdf", "size": 2048,
                                  "url": "http://@@HOST@@/attachments/notes.pdf", "content_type": "application/pdf"}]))
        if getattr(OPTS, "user", False):
            self.messages[CH_DM] = [
                mk(600000000000000041, CH_DM, "100000000000000001", "Hi, this is a direct message.", 8),
                mk(600000000000000042, CH_DM, "100000000000000001", "Are you coming on Saturday?", 9)]
            self.messages[CH_GDM] = [mk(600000000000000051, CH_GDM, "100000000000000002", "Group chat opens.", 8)]
            self.messages[CH_GDM2] = [mk(600000000000000061, CH_GDM2, "100000000000000003", "Unnamed group.", 7)]
        self.files = {}         # uploaded: message id -> (filename, bytes)
        self.last_rest = None   # --user: when the last REST call came (their spacing is watched)
        self.icon_gets = 0      # the CDN's pictures served (--icons)
        icons = bool(getattr(OPTS, "icons", False))
        USERS["100000000000000001"]["avatar"] = ICON_U if icons else None
        GUILD["icon"] = ICON_G if icons else None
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

    def world(self):
        return bool(getattr(OPTS, "world", False))

    def user(self):
        return bool(getattr(OPTS, "user", False))

    def me(self):
        return ME if self.user() else BOT

    def private_channels(self):
        u = USERS
        return [
            {"id": CH_DM, "type": 1, "last_message_id": self.messages[CH_DM][-1]["id"],
             "recipients": [u["100000000000000001"]]},
            {"id": CH_GDM, "type": 3, "name": "Atari club", "last_message_id": self.messages[CH_GDM][-1]["id"],
             "recipients": [u["100000000000000002"], u["100000000000000003"]], "owner_id": ME_ID},
            {"id": CH_GDM2, "type": 3, "name": None, "last_message_id": self.messages[CH_GDM2][-1]["id"],
             "recipients": [u["100000000000000002"], u["100000000000000003"]], "owner_id": ME_ID},
        ]

    def read_state(self):
        """what the person has read: #general up to its second message (two unread), #hardware all, the direct
        message not at all (it also has two mentions), and entries for channels this account does not show"""
        return {"version": 1, "partial": False, "entries": [
            {"id": CH_GENERAL, "last_message_id": "600000000000000002", "mention_count": 0},
            {"id": CH_HARDWARE, "last_message_id": "600000000000000013", "mention_count": 0},
            {"id": CH_DM, "last_message_id": "600000000000000010", "mention_count": 2},
            {"id": "700000000000000777", "last_message_id": "600000000000000001", "mention_count": 0},
            {"id": CH_GDM, "last_message_id": None, "mention_count": 0}]}

    def extra_guilds(self):
        """--extra-guilds N: N more servers in an own account's READY, 30 text channels each; the higher the number,
        the newer their messages (the adapter takes the newest servers first, and its table holds 256 rows)"""
        out = []
        for k in range(1, (getattr(OPTS, "extra_guilds", 0) or 0) + 1):
            base = 600000000000000000 + k * 10 ** 13
            cat = "70%02d00000000000000" % k
            chans = [{"id": cat, "type": 4, "name": "Cat", "position": 0, "parent_id": None,
                      "permission_overwrites": []}]
            for i in range(30):
                chans.append({"id": "71%02d%03d0000000000" % (k, i), "type": 0, "name": "c%d" % i, "position": i,
                              "parent_id": cat, "last_message_id": str(base + i), "permission_overwrites": []})
            g = {"id": "80%02d00000000000000" % k, "channels": chans, "roles": [], "owner_id": "1"}
            if k % 2:
                g["properties"] = {"name": "Extra %d" % k}
            else:
                g["name"] = "Extra %d" % k
            out.append(g)
        return out

    def user_guild(self, gid):
        """a guild as an own account's READY carries it: its channels inside; guild 1's name under properties"""
        g = self.guild_create(gid)
        for k in ("members", "presences", "threads", "unavailable"):
            g.pop(k, None)
        if gid == GUILD_ID:
            g["properties"] = {"name": g.pop("name"), "icon": None}
        return g

    def guilds(self):
        return [GUILD, GUILD2] if self.world() else [GUILD]

    def ow(self, rid, allow=0, deny=0, typ=0):
        return {"id": rid, "type": typ, "allow": str(allow), "deny": str(deny)}

    def channels(self, gid=GUILD_ID):
        if gid == GUILD2_ID:
            return [
                {"id": CAT_BENCH, "type": 4, "guild_id": GUILD2_ID, "name": "Bench", "position": 0,
                 "parent_id": None, "permission_overwrites": []},
                {"id": CH_BENCH, "type": 0, "guild_id": GUILD2_ID, "name": "bench", "position": 0,
                 "parent_id": CAT_BENCH, "topic": "Tools", "nsfw": False,
                 "last_message_id": "600000000000000031", "permission_overwrites": []},
            ]
        hw_ow = [self.ow(GUILD_ID, 0, SEND)] if self.hw_deny else []
        ch = [
            {"id": CAT_ID, "type": 4, "guild_id": GUILD_ID, "name": "Text", "position": 0,
             "parent_id": None, "permission_overwrites": []},
            {"id": CH_GENERAL, "type": 0, "guild_id": GUILD_ID, "name": "general", "position": 0,
             "parent_id": CAT_ID, "topic": "Chat", "nsfw": False, "last_message_id": "600000000000000004",
             "permission_overwrites": []},
            {"id": CH_HARDWARE, "type": 0, "guild_id": GUILD_ID, "name": "hardware", "position": 1,
             "parent_id": CAT_ID, "topic": "Boards and repairs", "nsfw": False,
             "last_message_id": "600000000000000013", "permission_overwrites": hw_ow},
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
        if self.world():
            ch += [
                {"id": CAT_ANN, "type": 4, "guild_id": GUILD_ID, "name": "Announcements", "position": 1,
                 "parent_id": None, "permission_overwrites": []},
                {"id": CH_NEWS, "type": 0, "guild_id": GUILD_ID, "name": "news", "position": 0,
                 "parent_id": CAT_ANN, "topic": "News", "nsfw": False,
                 "last_message_id": "600000000000000021", "permission_overwrites": []},
            ]
        return ch

    def roles(self):
        return [{"id": GUILD_ID, "name": "@everyone", "permissions": str(self.everyone), "position": 0},
                {"id": ROLE_BOT, "name": "echat-standin", "permissions": "0", "position": 1, "managed": True},
                {"id": "600000000000000502", "name": "Admins", "permissions": "8", "position": 2}]

    def members(self):
        return [{"user": USERS["100000000000000001"], "roles": ["600000000000000502"], "joined_at": snowflake_ts(T0)},
                {"user": BOT, "roles": [ROLE_BOT], "joined_at": snowflake_ts(T0)}]

    def guild_create(self, gid=GUILD_ID):
        name = "Retro Lab" if gid == GUILD2_ID else "Studio Atari"
        if gid == GUILD2_ID:
            roles = [{"id": GUILD2_ID, "name": "@everyone", "permissions": str(self.everyone), "position": 0}]
            members = [{"user": BOT, "roles": [], "joined_at": snowflake_ts(T0)}]
        else:
            roles, members = self.roles(), self.members()
        return {"id": gid, "name": name, "icon": ICON_G if gid == GUILD_ID and getattr(OPTS, "icons", False) else None,
                "owner_id": USERS["100000000000000001"]["id"],
                "member_count": 4, "large": False, "unavailable": False, "channels": self.channels(gid),
                "members": [] if getattr(OPTS, "no_member", False) else members, "roles": roles,
                "presences": [], "threads": [],
                "description": self.pad()}

    def dm(self, content, uid="100000000000000001"):
        """a direct message to the bot, pushed to the gateway (no guild_id): its first makes the adapter's row"""
        with self.lock:
            self.next_id += 1
            m = mk(self.next_id, CH_DM, uid, content, 11)
            m["timestamp"] = snowflake_ts(int(time.time() * 1000))
            self.messages[CH_DM].append(m)
        self.dispatch("MESSAGE_CREATE", dict(m))
        return m

    def pad(self):
        """the guild's padding: 'x' (packs to nothing), or with --pad-random fixed pseudo-random hex (packs to
        about half its size: a packed message that does not fit the adapter's buffer)"""
        n = getattr(OPTS, "pad_guild", 0) or 0
        if not getattr(OPTS, "pad_random", False):
            return "x" * n
        import random
        r = random.Random(1234)
        return "".join("%02x" % r.randrange(256) for _ in range((n + 1) // 2))[:n]

    def post(self, ch, content, uid=None, ref=None, upload=None):
        """a new message, the bot's own (what a REST POST by the bot makes) or, with uid, a user's
        (the other side of a test: POST with the header X-Standin-Author: a user's id)"""
        with self.lock:
            self.next_id += 1
            m = mk(self.next_id, ch, "100000000000000001", content, 10)
            m["author"] = USERS[uid] if uid in USERS else self.me()
            m["timestamp"] = snowflake_ts(int(time.time() * 1000))
            if ref:
                src = next((x for x in self.messages[ch] if x["id"] == ref), None)
                m["type"] = 19
                m["message_reference"] = {"message_id": ref, "channel_id": ch, "guild_id": GUILD_ID}
                m["referenced_message"] = src
            if upload:
                fn, data = upload
                w, h = img_size(data)
                self.files[str(self.next_id)] = (fn, data)
                m["attachments"] = [{"id": str(self.next_id + 7000), "filename": fn, "size": len(data),
                                     "url": "http://@@HOST@@/attachments/up/%d/%s" % (self.next_id, fn),
                                     "proxy_url": "http://@@HOST@@/proxy/attachments/up/%d/%s" % (self.next_id, fn),
                                     "content_type": "image/jpeg" if data[:2] == b"\xff\xd8" else "image/png",
                                     "width": w, "height": h}]
            self.messages[ch].append(m)
        gid = None if ch in (CH_DM, CH_GDM, CH_GDM2) else GUILD2_ID if ch == CH_BENCH else GUILD_ID
        self.dispatch("MESSAGE_CREATE", dict(m, guild_id=gid) if gid else dict(m))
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
        raw = fix_urls(json.dumps(obj, separators=(",", ":"))).encode()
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


def parse_multipart(ctype, body):
    """(payload_json as a dict, (filename, bytes) of files[0]); ValueError when it is not what Discord takes"""
    mt = re.search(r'boundary="?([^";]+)"?', ctype)
    if not mt:
        raise ValueError
    d, up = None, None
    for part in body.split(b"--" + mt.group(1).encode())[1:]:
        if part.startswith(b"--"):
            break
        head, _, data = part.partition(b"\r\n\r\n")
        if data.endswith(b"\r\n"):
            data = data[:-2]
        name = re.search(rb'name="([^"]*)"', head)
        fn = re.search(rb'filename="([^"]*)"', head)
        if name and name.group(1) == b"payload_json":
            d = json.loads(data.decode("utf-8"))
        elif name and name.group(1) == b"files[0]" and fn:
            up = (fn.group(1).decode("ascii", "replace"), data)
    if d is None or up is None:
        raise ValueError
    return d, up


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
        body = fix_urls(json.dumps(obj)).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def _auth(self):
        a = self.headers.get("Authorization", "")
        if a != (USER_TOKEN if STATE.user() else "Bot " + TOKEN):
            self._json(401, {"message": "401: Unauthorized", "code": 0})
            return False
        return True

    def do_GET(self):
        u = urlparse(self.path)
        if self.headers.get("Upgrade", "").lower() == "websocket":
            return self.gateway(parse_qs(u.query))
        if u.path.startswith("/attachments/") or u.path.startswith("/proxy/attachments/"):
            return self.cdn(u)
        if u.path.startswith("/icons/") or u.path.startswith("/avatars/"):
            return self.icon_cdn(u)
        self.route("GET", u)

    def icon_cdn(self, u):
        """the CDN's small pictures (--icons): a guild's icon and a user's avatar, by id and hash"""
        m = re.match(r"/(icons|avatars)/(\d+)/([0-9a-f]+)\.jpg$", u.path)
        ok = (m and getattr(OPTS, "icons", False) and
              ((m.group(1) == "icons" and m.group(2) == GUILD_ID and m.group(3) == ICON_G) or
               (m.group(1) == "avatars" and m.group(2) == "100000000000000001" and m.group(3) == ICON_U)))
        log("GET cdn icon -> %d%s" % (200 if ok else 404, " (Authorization sent!)" if self.headers.get("Authorization") else ""))
        if not ok:
            return self._json(404, {"message": "404: Not Found", "code": 0})
        import io
        from PIL import Image, ImageDraw
        c = (200, 60, 90) if m.group(1) == "icons" else (60, 120, 220)
        im = Image.new("RGB", (32, 32), c)
        ImageDraw.Draw(im).ellipse((8, 6, 24, 22), fill=(255, 255, 255))
        b = io.BytesIO()
        im.save(b, "JPEG", quality=85)
        data = b.getvalue()
        with STATE.lock:
            STATE.icon_gets += 1
        self.send_response(200)
        self.send_header("Content-Type", "image/jpeg")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def cdn(self, u):
        """the CDN and its media proxy: no Authorization wanted (and one sent is logged as a fault of the client)"""
        q = parse_qs(u.query)
        proxy = u.path.startswith("/proxy/")
        name = u.path.rsplit("/", 1)[-1]
        data, ctype, code = PNG, "image/png", 200
        up = re.match(r"(?:/proxy)?/attachments/up/(\d+)/", u.path)
        if up:
            f = STATE.files.get(up.group(1))
            if f:
                data = f[1]
                ctype = "image/jpeg" if data[:2] == b"\xff\xd8" else "image/png"
            else:
                code = 404
        elif name != "board.png":
            code = 404
        if proxy and getattr(OPTS, "no_proxy", False):
            code = 404
        if code == 200 and proxy and q.get("format", [""])[0] == "jpeg" and data[:2] != b"\xff\xd8":
            data, ctype = JPEG, "image/jpeg"
        log("GET %s%s -> %d%s" % ("proxy " if proxy else "cdn ", "attachment" if code == 200 else "missing", code,
                                  " (Authorization sent!)" if self.headers.get("Authorization") else ""))
        if code != 200:
            return self._json(code, {"message": "404: Not Found", "code": 0})
        self.send_response(200)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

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
            return self._json(200, {"url": "%s://%s/" % (WS, self.headers.get("Host", "127.0.0.1"))})
        if not self._auth():
            log("%s auth -> 401" % method)
            return
        code, obj, shape = 404, {"message": "404: Not Found", "code": 0}, "unknown"
        m = None
        if STATE.user():        # an own account is watched for its spacing: no two calls under 0.9 s apart
            now = time.monotonic()
            if STATE.last_rest is not None and now - STATE.last_rest < 0.9:
                log("REST gap short")
            STATE.last_rest = now
        if method == "GET" and p == "/users/@me":
            code, obj, shape = 200, STATE.me(), "users/@me"
        elif method == "GET" and p == "/users/@me/guilds":
            code, obj, shape = 200, STATE.guilds(), "users/@me/guilds"
        elif method == "GET" and p == "/users/@me/channels":
            code, obj, shape = 200, (STATE.private_channels() if STATE.user() else []), "users/@me/channels"
        elif method == "GET" and (m := re.fullmatch(r"/guilds/(\d+)/roles", p)):
            shape = "guilds/:id/roles"
            code, obj = (200, STATE.roles()) if m.group(1) == GUILD_ID else (404, {"message": "Unknown Guild", "code": 10004})
        elif method == "GET" and (m := re.fullmatch(r"/guilds/(\d+)/members/(\d+)", p)):
            shape = "guilds/:id/members/:id"
            mem = next((x for x in STATE.members() if x["user"]["id"] == m.group(2)), None)
            code, obj = (200, mem) if mem and m.group(1) == GUILD_ID else (404, {"message": "Unknown Member", "code": 10007})
        elif method == "GET" and (m := re.fullmatch(r"/guilds/(\d+)/channels", p)):
            shape = "guilds/:id/channels"
            if m.group(1) in (GUILD_ID, GUILD2_ID) and (m.group(1) == GUILD_ID or STATE.world()):
                code, obj = 200, STATE.channels(m.group(1))
            else:
                obj = {"message": "Unknown Guild", "code": 10004}
        elif method == "GET" and (m := re.fullmatch(r"/channels/(\d+)/messages/(\d+)", p)):
            shape = "channels/:id/messages/:id"
            one = next((x for x in STATE.messages.get(m.group(1), []) if x["id"] == m.group(2)), None)
            code, obj = (200, one) if one else (404, {"message": "Unknown Message", "code": 10008})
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
                if bot and getattr(OPTS, "post_check", False):
                    code, obj = 403, {"message": "You need to verify your account in order to perform this action.",
                                      "code": 40002}
                elif bot and getattr(OPTS, "post_captcha", False):
                    code, obj = 400, {"captcha_key": ["captcha-required"], "captcha_sitekey": "x",
                                      "captcha_service": "hcaptcha"}
                elif bot and getattr(OPTS, "post403", False):
                    code, obj = 403, {"message": "Missing Permissions", "code": 50013}
                elif bot and STATE.post429_left > 0:
                    STATE.post429_left -= 1
                    code, obj = 429, {"message": "You are being rate limited.", "retry_after": 0.4, "global": False}
                else:
                    try:
                        upload = None
                        if self.headers.get("Content-Type", "").startswith("multipart/form-data"):
                            d, upload = parse_multipart(self.headers["Content-Type"], body)
                            shape = "channels/:id/messages (multipart)"
                        else:
                            d = json.loads(body.decode("utf-8") or "{}")
                        c = d.get("content")
                        if upload and not isinstance(c, str):
                            c = ""
                        elif not isinstance(c, str) or not c.strip():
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
                        code, obj = 200, STATE.post(ch, c, self.headers.get("X-Standin-Author"), ref, upload)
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
                    if d.get("token") != (USER_TOKEN if STATE.user() else TOKEN):
                        c.send_close(4004)
                        break
                    if STATE.user():
                        pres = d.get("presence") or {}
                        if "intents" not in d and isinstance(d.get("capabilities"), int) and \
                                isinstance(d.get("properties"), dict) and pres.get("status") == "invisible":
                            log("user ident ok")
                        else:
                            log("user ident WRONG")
                        if getattr(OPTS, "invalid_always", False):
                            c.send_json({"op": 9, "d": False})
                            continue
                    if sess:
                        c.send_close(4005)
                        break
                    sess = self.start_session(c, d)
                elif code == 6:
                    d = msg.get("d") or {}
                    if STATE.user() and getattr(OPTS, "invalid_always", False):
                        c.send_json({"op": 9, "d": False})
                        continue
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
        if STATE.user():
            s.event("READY", {"v": 10, "user": ME, "users": [], "relationships": [], "user_settings": {},
                              "guilds": [STATE.user_guild(g["id"]) for g in STATE.guilds()] + STATE.extra_guilds(),
                              "private_channels": STATE.private_channels(), "read_state": STATE.read_state(),
                              "merged_members": [], "session_id": sid,
                              "resume_gateway_url": "%s://%s/" % (WS, self.headers.get("Host", "127.0.0.1"))})
        else:
            s.event("READY", {"v": 10, "user": BOT, "guilds": [{"id": g["id"], "unavailable": True} for g in STATE.guilds()],
                              "session_id": sid, "resume_gateway_url": "%s://%s/" % (WS, self.headers.get("Host", "127.0.0.1")),
                              "application": {"id": BOT_ID, "flags": 0}, "shard": [0, 1]})
            for g in STATE.guilds():
                s.event("GUILD_CREATE", STATE.guild_create(g["id"]))
        if STATE.world():
            threading.Timer(1.0, lambda: STATE.dm("Hello in a direct message.")).start()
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
        if d.get("token") != (USER_TOKEN if STATE.user() else TOKEN):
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


class TLSServer(ThreadingHTTPServer):
    """the same server, each accepted socket wrapped in TLS (its handshake done in the connection's own thread)"""
    ctx = None

    def get_request(self):
        sock, addr = super().get_request()
        return self.ctx.wrap_socket(sock, server_side=True, do_handshake_on_connect=False), addr


def tls_context(cert, key):
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.maximum_version = ssl.TLSVersion.TLSv1_2        # the Atari's TLS is 1.2
    ctx.load_cert_chain(cert, key)
    return ctx


def make_server(port=0, heartbeat_ms=41250, push_after=None, logfile=None, **more):
    """for the self-test: (server, port); the caller runs serve_forever in a thread"""
    global OPTS, LOGF, STATE
    OPTS = argparse.Namespace(heartbeat_ms=heartbeat_ms, push_after=push_after, **more)
    LOGF = open(logfile, "a") if logfile else open("/dev/null", "w")
    STATE = State()
    srv = ThreadingHTTPServer(("127.0.0.1", port), H)
    srv.daemon_threads = True
    global HOST
    HOST = "127.0.0.1:%d" % srv.server_address[1]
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
    ap.add_argument("--world", action="store_true")
    ap.add_argument("--user", action="store_true")
    ap.add_argument("--extra-guilds", type=int, default=0)
    ap.add_argument("--invalid-always", action="store_true")
    ap.add_argument("--post-check", action="store_true")
    ap.add_argument("--post-captcha", action="store_true")
    ap.add_argument("--icons", action="store_true")
    ap.add_argument("--no-proxy", action="store_true")
    ap.add_argument("--perms", action="store_true")
    ap.add_argument("--no-member", action="store_true")
    ap.add_argument("--channel-update-after", type=float)
    ap.add_argument("--role-update-after", type=float)
    ap.add_argument("--close-after")
    ap.add_argument("--op7-after", type=float)
    ap.add_argument("--resume-invalid", type=int, default=0)
    ap.add_argument("--resume-invalid-true", type=int, default=0)
    ap.add_argument("--tls-cert")
    ap.add_argument("--tls-key")
    OPTS = ap.parse_args()
    if bool(OPTS.tls_cert) != bool(OPTS.tls_key):
        sys.exit("discord_standin: --tls-cert and --tls-key go together")
    if OPTS.log:
        LOGF = open(OPTS.log, "a")
    STATE = State()
    global HOST, TLS, WS
    if OPTS.tls_cert:
        TLSServer.ctx = tls_context(OPTS.tls_cert, OPTS.tls_key)
        srv = TLSServer(("127.0.0.1", OPTS.port), H)
        TLS, WS = True, "wss"
    else:
        srv = ThreadingHTTPServer(("127.0.0.1", OPTS.port), H)
    srv.daemon_threads = True
    HOST = "127.0.0.1:%d" % srv.server_address[1]
    print("discord-standin %s %d" % ("https" if TLS else "http", srv.server_address[1]), flush=True)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
