#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""Self-test of discord_standin.py with a minimal REST and websocket client:
every endpoint, the gateway handshake (plain and zlib-stream), a pushed message,
heartbeat, RESUME, a bad token, and the log rule. python3 test_discord_standin.py"""
import base64
import http.client
import json
import os
import socket
import struct
import sys
import tempfile
import threading
import time
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import discord_standin as D  # noqa: E402

fails = 0


def check(cond, what):
    global fails
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        fails += 1


class WS:
    def __init__(self, port, zs=False):
        self.s = socket.create_connection(("127.0.0.1", port), timeout=5)
        self.zs = zs
        self.z = zlib.decompressobj() if zs else None
        key = base64.b64encode(os.urandom(16)).decode()
        path = "/?v=10&encoding=json" + ("&compress=zlib-stream" if zs else "")
        self.s.sendall(("GET %s HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                        "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n" % (path, key)).encode())
        self.f = self.s.makefile("rb")
        self.status = self.f.readline()
        self.hdrs = {}
        while True:
            l = self.f.readline().strip()
            if not l:
                break
            k, v = l.decode().split(":", 1)
            self.hdrs[k.lower()] = v.strip()
        import hashlib
        self.accept_ok = self.hdrs.get("sec-websocket-accept") == base64.b64encode(
            hashlib.sha1((key + D.WS_GUID).encode()).digest()).decode()

    def send(self, obj):
        p = json.dumps(obj).encode()
        m = os.urandom(4)
        n = len(p)
        h = bytes([0x81, 0x80 | n]) if n < 126 else bytes([0x81, 0x80 | 126]) + struct.pack(">H", n)
        self.s.sendall(h + m + bytes(c ^ m[i & 3] for i, c in enumerate(p)))

    def recv(self):
        """a JSON object, or ('close', code)"""
        b0, b1 = self.f.read(2)
        n = b1 & 0x7f
        if n == 126:
            n = struct.unpack(">H", self.f.read(2))[0]
        elif n == 127:
            n = struct.unpack(">Q", self.f.read(8))[0]
        p = self.f.read(n)
        op = b0 & 0xf
        if op == 8:
            return ("close", struct.unpack(">H", p[:2])[0])
        if self.zs:
            assert op == 2 and p[-4:] == b"\x00\x00\xff\xff"
            p = self.z.decompress(p)
        else:
            assert op == 1
        return json.loads(p)


def rest(port, method, path, body=None, auth=True):
    c = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
    h = {"Authorization": "Bot " + D.TOKEN} if auth else {}
    if body is not None:
        h["Content-Type"] = "application/json"
        body = json.dumps(body)
    c.request(method, path, body, h)
    r = c.getresponse()
    d = json.loads(r.read())
    c.close()
    return r.status, d


def handshake(port, zs):
    w = WS(port, zs)
    check(b"101" in w.status and w.accept_ok, "ws upgrade, accept key (zlib=%d)" % zs)
    hello = w.recv()
    check(hello["op"] == 10 and hello["d"]["heartbeat_interval"] == 1000, "HELLO with heartbeat_interval")
    w.send({"op": 1, "d": None})
    check(w.recv() == {"op": 11}, "heartbeat -> ACK")
    w.send({"op": 2, "d": {"token": D.TOKEN, "intents": 33281,
                           "properties": {"os": "atari", "browser": "echat", "device": "echat"}}})
    ready = w.recv()
    check(ready["op"] == 0 and ready["t"] == "READY" and ready["s"] == 1 and
          ready["d"]["user"]["id"] == D.BOT_ID and ready["d"]["session_id"], "READY")
    gc = w.recv()
    check(gc["t"] == "GUILD_CREATE" and gc["s"] == 2 and gc["d"]["name"] == "Studio Atari" and
          len(gc["d"]["channels"]) == 3, "GUILD_CREATE")
    return w, ready["d"]["session_id"]


def user_mode():
    """--user: a person's own account: its token sent bare, a user READY, direct messages, a read state, no intents"""
    global fails
    logf = tempfile.NamedTemporaryFile("w+", suffix=".log", delete=False)
    logf.close()
    srv, port = D.make_server(0, heartbeat_ms=1000, logfile=logf.name, user=True, extra_guilds=2)
    threading.Thread(target=srv.serve_forever, daemon=True).start()

    def urest(path, tok=D.USER_TOKEN, body=None):
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
        h = {"Authorization": tok} if tok else {}
        if body is not None:
            h["Content-Type"] = "application/json"
            body = json.dumps(body)
        c.request("POST" if body is not None else "GET", path, body, h)
        r = c.getresponse()
        d = json.loads(r.read())
        c.close()
        return r.status, d

    st, me = urest("/api/v10/users/@me")
    check(st == 200 and me["id"] == D.ME_ID and me["bot"] is False, "--user: GET /users/@me is the account, not a bot")
    st, _ = urest("/api/v10/users/@me", "Bot " + D.TOKEN)
    check(st == 401, "--user: the bot's \"Bot ...\" form is refused")
    st, _ = urest("/api/v10/users/@me", D.TOKEN)
    check(st == 401, "--user: the bot's token bare is refused")
    st, dm = urest("/api/v10/users/@me/channels")
    check(st == 200 and [c["type"] for c in dm] == [1, 3, 3] and dm[0]["recipients"][0]["username"] == "falcon_fan",
          "--user: /users/@me/channels lists a direct message and two group chats")
    st, ms = urest("/api/v10/channels/%s/messages?limit=5" % D.CH_DM)
    check(st == 200 and len(ms) == 2, "--user: a direct message has its history")
    st, m = urest("/api/v10/channels/%s/messages" % D.CH_DM, body={"content": "from me"})
    check(st == 200 and m["author"]["id"] == D.ME_ID and not m["author"]["bot"], "--user: a POST is the account's own message")
    time.sleep(1.0)
    for zs in (False, True):
        w = WS(port, zs)
        w.recv()
        w.send({"op": 2, "d": {"token": D.USER_TOKEN, "capabilities": 16365, "properties": {"os": "x"},
                               "presence": {"status": "invisible", "since": 0, "activities": [], "afk": False}}})
        r = w.recv()
        d = r["d"]
        names = [g.get("name") or g.get("properties", {}).get("name") for g in d["guilds"]]
        check(r["t"] == "READY" and d["user"]["id"] == D.ME_ID and d["session_id"], "--user: READY (zlib=%d)" % zs)
        check(len(d["private_channels"]) == 3 and d["private_channels"][1]["name"] == "Atari club" and
              d["private_channels"][2]["name"] is None, "--user: READY has private_channels, one group chat without a name")
        check(names == ["Studio Atari", "Extra 1", "Extra 2"] and all("channels" in g for g in d["guilds"]) and
              "name" not in d["guilds"][0] and "properties" in d["guilds"][0], "--user: READY has the guilds with their channels, Studio Atari's name under properties")
        check(d["read_state"]["entries"][0]["id"] == D.CH_GENERAL and d["read_state"]["entries"][2]["mention_count"] == 2,
              "--user: READY has a read state with entries")
        w.s.close()
    w = WS(port)
    w.recv()
    w.send({"op": 2, "d": {"token": D.TOKEN, "intents": 1}})
    check(w.recv() == ("close", 4004), "--user: the bot's token is refused at the gateway")
    w.s.close()
    time.sleep(0.2)
    srv.shutdown()
    log = open(logf.name).read()
    os.unlink(logf.name)
    check("user ident WRONG" not in log and log.count("user ident ok") == 2, "--user: both IDENTIFYs were what a client sends")
    check("REST gap short" in log, "--user: calls less than 0.9 s apart are logged")
    bad = [t for t in ("from me", "falcon_fan", "spare_acct", "Spare Account", "Atari club", D.USER_TOKEN) if t in log]
    check(not bad, "--user: the log carries no text, names or token %s" % bad)
    srv2, port2 = D.make_server(0, heartbeat_ms=1000, user=True, invalid_always=True)
    threading.Thread(target=srv2.serve_forever, daemon=True).start()
    w = WS(port2)
    w.recv()
    w.send({"op": 2, "d": {"token": D.USER_TOKEN, "capabilities": 1, "properties": {}}})
    check(w.recv() == {"op": 9, "d": False}, "--invalid-always: INVALID_SESSION, no READY")
    w.s.close()
    srv2.shutdown()
    srv3, port3 = D.make_server(0, heartbeat_ms=1000, user=True, post_check=True)
    threading.Thread(target=srv3.serve_forever, daemon=True).start()
    c = http.client.HTTPConnection("127.0.0.1", port3, timeout=5)
    c.request("POST", "/api/v10/channels/%s/messages" % D.CH_DM, json.dumps({"content": "x"}),
              {"Authorization": D.USER_TOKEN, "Content-Type": "application/json"})
    r = c.getresponse()
    e = json.loads(r.read())
    check(r.status == 403 and e["code"] == 40002, "--post-check: a POST is answered 403, code 40002")
    srv3.shutdown()


def main():
    logf = tempfile.NamedTemporaryFile("w+", suffix=".log", delete=False)
    logf.close()
    srv, port = D.make_server(0, heartbeat_ms=1000, logfile=logf.name)
    threading.Thread(target=srv.serve_forever, daemon=True).start()

    st, me = rest(port, "GET", "/api/v10/users/@me")
    check(st == 200 and me["id"] == D.BOT_ID and me["bot"] is True, "GET /users/@me")
    st, _ = rest(port, "GET", "/api/v10/users/@me", auth=False)
    check(st == 401, "no token -> 401")
    st, g = rest(port, "GET", "/api/v10/users/@me/guilds")
    check(st == 200 and [x["name"] for x in g] == ["Studio Atari"], "GET /users/@me/guilds")
    st, d = rest(port, "GET", "/api/v10/users/@me/channels")
    check(st == 200 and d == [], "GET /users/@me/channels is empty")
    st, ch = rest(port, "GET", "/api/v10/guilds/%s/channels" % D.GUILD_ID)
    check(st == 200 and {c["name"] for c in ch if c["type"] == 0} == {"general", "hardware"}, "GET guild channels")
    st, _ = rest(port, "GET", "/api/v10/guilds/1/channels")
    check(st == 404, "unknown guild -> 404")
    st, ms = rest(port, "GET", "/api/v10/channels/%s/messages?limit=50" % D.CH_GENERAL)
    ids = [int(m["id"]) for m in ms]
    check(st == 200 and len(ms) == 4 and ids == sorted(ids, reverse=True), "messages newest first")
    check(ms[1]["type"] == 19 and ms[1]["referenced_message"]["id"] == ms[2]["id"], "a reply")
    check(ms[0]["reactions"][0]["count"] == 2, "a reaction")
    st, hm = rest(port, "GET", "/api/v10/channels/%s/messages" % D.CH_HARDWARE)
    att = hm[2]["attachments"][0]
    check(st == 200 and att["url"].endswith("/attachments/board.png") and att["url"].startswith("http://127.0.0.1:%d/" % port)
          and att["width"] == 640 and att["content_type"] == "image/png", "an attachment: its url names the stand-in, a size, a type")
    check(hm[0]["attachments"][0]["content_type"] == "application/pdf", "a non-image attachment")
    st, one = rest(port, "GET", "/api/v10/channels/%s/messages/%s" % (D.CH_HARDWARE, hm[2]["id"]))
    check(st == 200 and one["id"] == hm[2]["id"], "GET one message")
    st, _ = rest(port, "GET", "/api/v10/channels/%s/messages/1" % D.CH_HARDWARE)
    check(st == 404, "an unknown message -> 404")
    c = http.client.HTTPConnection("127.0.0.1", port)
    c.request("GET", "/attachments/board.png")
    r = c.getresponse()
    png = r.read()
    check(r.status == 200 and png[:8] == b"\x89PNG\r\n\x1a\n" and D.img_size(png) == (64, 48), "the CDN gives the PNG, no Authorization needed")
    c.request("GET", "/proxy/attachments/board.png?ex=1&format=jpeg&width=320&height=240")
    r = c.getresponse()
    jpg = r.read()
    check(r.status == 200 and jpg[:3] == b"\xff\xd8\xff" and D.img_size(jpg) == (64, 48), "the media proxy gives a JPEG for format=jpeg")
    c.request("GET", "/proxy/attachments/board.png")
    r = c.getresponse()
    check(r.status == 200 and r.read()[:4] == b"\x89PNG", "and the PNG without it")
    c.request("GET", "/attachments/nothing.png")
    r = c.getresponse()
    r.read()
    check(r.status == 404, "an unknown attachment -> 404")
    # a multipart upload (files[0] and payload_json): an attachment on the new message, its bytes served back
    bd = "----testboundary"
    body = (("--%s\r\nContent-Disposition: form-data; name=\"payload_json\"\r\nContent-Type: application/json\r\n\r\n" % bd).encode() +
            json.dumps({"content": "a caption", "attachments": [{"id": 0, "filename": "p.jpg"}]}).encode() +
            ("\r\n--%s\r\nContent-Disposition: form-data; name=\"files[0]\"; filename=\"p.jpg\"\r\nContent-Type: image/jpeg\r\n\r\n" % bd).encode() +
            D.JPEG + ("\r\n--%s--\r\n" % bd).encode())
    c.request("POST", "/api/v10/channels/%s/messages" % D.CH_GENERAL, body,
              {"Authorization": "Bot " + D.TOKEN, "Content-Type": "multipart/form-data; boundary=" + bd})
    r = c.getresponse()
    up = json.loads(r.read())
    a = up["attachments"][0] if r.status == 200 else {}
    check(r.status == 200 and up["content"] == "a caption" and a.get("filename") == "p.jpg" and a.get("width") == 64 and
          a.get("size") == len(D.JPEG), "a multipart POST: a message with its attachment")
    c.request("GET", a["url"].split(str(port), 1)[1])
    r = c.getresponse()
    check(r.status == 200 and r.read() == D.JPEG, "the uploaded bytes come back")
    c.request("POST", "/api/v10/channels/%s/messages" % D.CH_GENERAL, b"junk",
              {"Authorization": "Bot " + D.TOKEN, "Content-Type": "multipart/form-data; boundary=" + bd})
    r = c.getresponse()
    r.read()
    check(r.status == 400, "a damaged multipart body -> 400")
    st, ms2 = rest(port, "GET", "/api/v10/channels/%s/messages?limit=2&before=%s" % (D.CH_GENERAL, ms[1]["id"]))
    check(st == 200 and [m["id"] for m in ms2] == [ms[2]["id"], ms[3]["id"]], "limit and before")
    st, _ = rest(port, "GET", "/api/v10/channels/%s/messages?limit=0" % D.CH_GENERAL)
    check(st == 400, "limit=0 -> 400")
    st, _ = rest(port, "POST", "/api/v10/channels/%s/messages" % D.CH_GENERAL, {"content": ""})
    check(st == 400, "empty post -> 400")

    for zs in (False, True):
        w, sid = handshake(port, zs)
        st, m = rest(port, "POST", "/api/v10/channels/%s/messages" % D.CH_HARDWARE, {"content": "pushed test text"})
        check(st == 200 and m["content"] == "pushed test text" and m["author"]["bot"], "POST message")
        ev = w.recv()
        check(ev["t"] == "MESSAGE_CREATE" and ev["s"] == 3 and ev["d"]["id"] == m["id"] and
              ev["d"]["guild_id"] == D.GUILD_ID, "MESSAGE_CREATE pushed (zlib=%d)" % zs)
        w.s.close()
        # while it is gone, one more message; then RESUME gets it and RESUMED
        st, m2 = rest(port, "POST", "/api/v10/channels/%s/messages" % D.CH_GENERAL, {"content": "missed text"})
        w2 = WS(port, zs)
        w2.recv()
        w2.send({"op": 6, "d": {"token": D.TOKEN, "session_id": sid, "seq": 2}})
        e1, e2, e3 = w2.recv(), w2.recv(), w2.recv()
        check(e1["d"]["id"] == m["id"] and e2["d"]["id"] == m2["id"] and e3["t"] == "RESUMED",
              "RESUME replays missed events (zlib=%d)" % zs)
        w2.s.close()

    w = WS(port)
    w.recv()
    w.send({"op": 6, "d": {"token": D.TOKEN, "session_id": "nope", "seq": 1}})
    check(w.recv() == {"op": 9, "d": False}, "RESUME unknown session -> INVALID_SESSION")
    w.s.close()
    w = WS(port)
    w.recv()
    w.send({"op": 2, "d": {"token": "wrong", "intents": 1}})
    check(w.recv() == ("close", 4004), "bad token -> close 4004")
    w.s.close()

    # sending: Hebrew intact, a reply's reference, the 2000-character limit
    heb = "\u05e9\u05dc\u05d5\u05dd \u05e2\u05d5\u05dc\u05dd"
    st, m = rest(port, "POST", "/api/v10/channels/%s/messages" % D.CH_GENERAL, {"content": heb})
    check(st == 200 and m["content"] == heb, "Hebrew text round-trips")
    st, m = rest(port, "POST", "/api/v10/channels/%s/messages" % D.CH_GENERAL,
                 {"content": "re", "message_reference": {"message_id": "600000000000000002"}})
    check(st == 200 and m["type"] == 19 and m["message_reference"]["message_id"] == "600000000000000002" and
          m["referenced_message"]["id"] == "600000000000000002", "a POST with message_reference is a reply")
    st, _ = rest(port, "POST", "/api/v10/channels/%s/messages" % D.CH_GENERAL, {"content": "x" * 2000})
    check(st == 200, "2000 characters are taken")
    st, e = rest(port, "POST", "/api/v10/channels/%s/messages" % D.CH_GENERAL, {"content": "x" * 2001})
    check(st == 400 and e["code"] == 50035, "2001 characters -> 400")

    srv.shutdown()
    srv, port = D.make_server(0, heartbeat_ms=1000, post403=True)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    st, e = rest(port, "POST", "/api/v10/channels/%s/messages" % D.CH_GENERAL, {"content": "no"})
    check(st == 403 and e["code"] == 50013, "--post403: the bot's POST -> 403")
    srv.shutdown()
    srv, port = D.make_server(0, heartbeat_ms=1000, post429=1)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    st, e = rest(port, "POST", "/api/v10/channels/%s/messages" % D.CH_GENERAL, {"content": "no"})
    check(st == 429 and e["retry_after"] == 0.4, "--post429: the first POST -> 429")
    st, _ = rest(port, "POST", "/api/v10/channels/%s/messages" % D.CH_GENERAL, {"content": "yes"})
    check(st == 200, "and the next one goes")
    srv.shutdown()
    user_mode()
    log = open(logf.name).read()
    os.unlink(logf.name)
    bad = [t for t in ("pushed test text", "missed text", "Falcon", "falcon_fan", "Studio", D.TOKEN, "Tinkerer")
           if t in log]
    check(log and not bad, "log carries no text, names or token %s" % bad)
    print("%s" % ("all passed" if not fails else "%d FAILED" % fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
