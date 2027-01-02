#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""run.py - the Discord adapter against the stand-in (make itest): build/dclive's scenarios, each with a stand-in
started the way it needs, plain HTTP and WebSocket on 127.0.0.1 only, the stand-in's fake token only. Afterwards
the stand-in's own log is checked for what the adapter did on the wire (one IDENTIFY, a RESUME, heartbeats).
usage: run.py build/dclive [scenario ...]   (no names: all of them)"""
import os
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
STANDIN = os.path.join(HERE, "..", "standin", "discord_standin.py")

# scenario: (name, stand-in options, checks on its log: (substring, minimum count, maximum count)[, dclive options])
# The adapter asks for the Gateway's zlib-stream compression unless the scenario ends in "-plain"
SCENARIOS = [
    ("basic", ["--heartbeat-ms", "400"], [("gateway op 2", 1, 1), ("GET channels/:id/messages -> 200", 5, 5)]),
    ("push", ["--push-after", "1.0", "--heartbeat-ms", "400"], [("gateway op 2", 1, 1), ("gateway op 1", 3, 999)]),
    ("resume", ["--heartbeat-ms", "400"], [("gateway op 2", 1, 1), ("gateway op 6", 1, 9), ("gateway open", 2, 9)]),
    ("badtoken", ["--heartbeat-ms", "400"], [("gateway op 2", 2, 2)]),
    ("kept", ["--heartbeat-ms", "400"], [("gateway op 2", 2, 2)]),
    ("big", ["--pad-guild", "200000"], [("gateway op 2", 1, 1)]),
    ("pad", ["--pad-guild", "100000"], [("gateway op 2", 1, 1)]),
    ("limit", ["--limit429", "1"], [("-> 429", 1, 1), ("GET channels/:id/messages -> 200", 1, 1)]),
    ("send", [], [("POST channels/:id/messages -> 200", 2, 2)]),
    ("hebrew", [], [("POST channels/:id/messages -> 200", 3, 3)]),
    ("toolong", [], [("POST channels/:id/messages -> 200", 1, 1), ("-> 400", 0, 0)]),
    ("send403", ["--post403"], [("POST channels/:id/messages -> 403", 1, 1)]),
    ("send429", ["--post429", "1"], [("POST channels/:id/messages -> 429", 1, 1), ("POST channels/:id/messages -> 200", 1, 1)]),
    ("zlib", ["--push-after", "1.0", "--heartbeat-ms", "400"], [("gateway open zlib=1", 1, 1), ("gateway open zlib=0", 0, 0)]),
    ("zlibresume", ["--heartbeat-ms", "400"], [("gateway open zlib=1", 2, 9), ("gateway open zlib=0", 0, 0), ("gateway op 6", 1, 9)]),
    ("zlibbig", ["--pad-guild", "70000", "--pad-random"], [("gateway open zlib=1", 1, 1), ("gateway open zlib=0", 1, 1), ("gateway op 2", 2, 2)]),
    ("zlibbad", ["--break-zlib", "2"], [("gateway open zlib=1", 1, 1), ("gateway open zlib=0", 1, 1)]),
    ("basic-plain", ["--heartbeat-ms", "400"], [("gateway open zlib=0", 1, 1), ("gateway open zlib=1", 0, 0)]),
    ("invalid", ["--heartbeat-ms", "400", "--resume-invalid", "1"],
     [("gateway op 6", 1, 1), ("gateway op 2", 2, 2), ("gateway open", 2, 2)]),
    ("invalidtrue", ["--heartbeat-ms", "400", "--resume-invalid-true", "1"],
     [("gateway op 6", 2, 2), ("gateway op 2", 1, 1)]),
    ("reconn-4000", ["--close-after", "1.0:4000"], [("gateway op 6", 1, 1), ("gateway op 2", 1, 1)]),
    ("reconn-4007", ["--close-after", "1.0:4007"], [("gateway op 6", 0, 0), ("gateway op 2", 2, 2)]),
    ("reconn-4009", ["--close-after", "1.0:4009"], [("gateway op 6", 0, 0), ("gateway op 2", 2, 2)]),
    ("reconn-1000", ["--close-after", "1.0:1000"], [("gateway op 6", 0, 0), ("gateway op 2", 2, 2)]),
    ("reconn-4003", ["--close-after", "1.0:4003"], [("gateway op 6", 0, 0), ("gateway op 2", 2, 2)]),
    ("reconn-op7", ["--op7-after", "1.0"], [("gateway op 6", 1, 1), ("gateway op 2", 1, 1)]),
    ("fatal", ["--close-after", "1.0:4014"], [("gateway open", 1, 1)]),
    ("perms", ["--perms"], [("POST channels/:id/messages -> 200", 1, 1), ("-> 403", 0, 0), ("guilds/:id/roles", 0, 0)]),
    ("permchan", ["--channel-update-after", "1.5"], [("-> 403", 0, 0), ("guilds/:id/roles", 0, 0)]),
    ("permrole", ["--perms", "--role-update-after", "1.5"],
     [("GET guilds/:id/members/:id -> 200", 1, 1), ("GET guilds/:id/roles -> 200", 1, 1), ("GET guilds/:id/channels -> 200", 1, 1)]),
    ("nomember", ["--perms", "--no-member"],
     [("GET guilds/:id/members/:id -> 200", 1, 1), ("GET guilds/:id/roles -> 200", 1, 1), ("GET guilds/:id/channels -> 200", 1, 1)]),
    ("photo", [], [("GET channels/:id/messages/:id -> 200", 2, 2), ("GET proxy attachment -> 200", 2, 2),
                   ("Authorization sent", 0, 0), ("GET cdn", 0, 0)]),
    ("photofallback", ["--no-proxy"], [("GET proxy missing -> 404", 1, 1), ("GET cdn attachment -> 200", 1, 1), ("Authorization sent", 0, 0)]),
    ("photofail", [], [("GET channels/:id/messages/:id -> 404", 1, 1), ("GET proxy", 0, 0), ("GET cdn", 0, 0)]),
    ("icons", ["--icons", "--world"], [("GET cdn icon -> 200", 2, 2), ("GET cdn icon -> 404", 0, 0), ("Authorization sent", 0, 0)]),
    ("sendphoto", ["--perms"], [("POST channels/:id/messages (multipart) -> 200", 1, 1), ("-> 403", 0, 0),
                                 ("GET proxy attachment -> 200", 1, 1)]),
    ("noack", ["--heartbeat-ms", "300", "--no-ack"], [("gateway op 6", 1, 99)]),
    # the person's own account (the stand-in with --user): the bare token, an IDENTIFY a client would send, a READY
    # with direct messages, servers and a read state, REST calls a second or more apart and only the ones a window
    # makes (no permission calls, nothing unknown: no typing sign, no acknowledgement)
    ("user", ["--user", "--heartbeat-ms", "400"],
     [("user ident ok", 1, 1), ("user ident WRONG", 0, 0), ("gateway op 2", 1, 1), ("auth -> 401", 0, 0), ("REST gap short", 0, 0),
      ("unknown", 0, 0), ("guilds/:id/roles", 0, 0), ("guilds/:id/members", 0, 0), ("POST channels/:id/messages -> 200", 1, 1)]),
    ("userpush", ["--user", "--push-after", "1.0", "--heartbeat-ms", "400"], [("user ident ok", 1, 1), ("REST gap short", 0, 0)]),
    ("userbad", ["--user"], [("user ident ok", 1, 1), ("gateway op 2", 2, 2)]),
    ("userinvalid", ["--user", "--invalid-always"], [("gateway op 2", 3, 3), ("gateway open", 1, 1)]),
    ("usercheck", ["--user", "--post-check"], [("POST channels/:id/messages -> 403", 2, 2), ("REST gap short", 0, 0)]),
    ("usercaptcha", ["--user", "--post-captcha"], [("POST channels/:id/messages -> 400", 2, 2)]),
    ("userbig", ["--user", "--pad-guild", "400000"],
     [("GET users/@me -> 200", 1, 1), ("GET users/@me/channels -> 200", 1, 1), ("REST gap short", 0, 0), ("unknown", 0, 0)]),
    ("userlimit", ["--user", "--extra-guilds", "30"], [("gateway op 2", 1, 1), ("unknown", 0, 0), ("REST gap short", 0, 0)]),
]


def jpeg_file():
    """a JPEG for the send scenario: the stand-in's own (its module is imported, not run)"""
    import importlib.util
    spec = importlib.util.spec_from_file_location("discord_standin", STANDIN)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    f = tempfile.NamedTemporaryFile("wb", suffix=".jpg", delete=False)
    f.write(mod.JPEG)
    f.close()
    return f.name


def run(dclive, name, opts, expect):
    logf = tempfile.NamedTemporaryFile("r", suffix=".log", delete=False)
    p = subprocess.Popen([sys.executable, "-I", STANDIN, "--port", "0", "--log", logf.name] + opts,
                         stdout=subprocess.PIPE, text=True)
    try:
        line = p.stdout.readline()
        port = int(line.split()[-1])
        t0 = time.time()
        env = dict(os.environ, DCLIVE_JPEG=JPEG)
        r = subprocess.run([dclive, str(port), name], capture_output=True, text=True, timeout=90, env=env)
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
    # the stand-in's log (its own rule): no text, names or token
    for secret in ("fake-bot-token", "fake-user-token", "Welcome", "Falcon", "Studio", "spare_acct", "Spare Account"):
        if secret in log:
            print("FAIL %s: the stand-in's log has %s" % (name, secret))
            bad += 1
    print("%s: %.1f s" % (name, time.time() - t0))
    return bad


JPEG = ""


def main():
    global JPEG
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    JPEG = jpeg_file()
    bad = 0
    for name, opts, expect in SCENARIOS:
        if len(sys.argv) > 2 and name not in sys.argv[2:]:
            continue
        bad += run(os.path.abspath(sys.argv[1]), name, opts, expect)
    os.unlink(JPEG)
    print("discord itest: %s" % ("all passed" if not bad else "%d failure(s)" % bad))
    sys.exit(1 if bad else 0)


main()
