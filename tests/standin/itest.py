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
    # Tom's, kept at DC 1: through a second connection, its authorization brought once and kept
    at1 = {c[4] for c in standin.DCS.calls if c[0] == "file" and c[5] == 1}
    ex = [c for c in standin.DCS.calls if c[0] in ("export", "import")]
    ok = (same and "photos: 8 asked for, 8 came whole" in r.stdout and xs == [0, 65536, 131072] and
          at1 == {7002} and ex == [("export", 1), ("import", 1)])
    if not ok:
        print("  photos at DC 1: %s; export and import: %s" % (sorted(at1), ex))
    standin.DCS.calls[:] = [c for c in standin.DCS.calls if c[0] not in ("file", "export", "import")]
    print("itest %s photos: %s" % (kind, "PASS" if ok else "FAIL"))
    bad += not ok
    # the blurred thumbnail made from the stripped size: a JPEG of 40x30 that decodes
    try:
        from PIL import Image
        im = Image.open(os.path.join("build", "mtplive_thumb.jpg"))
        im.load()
        thumb = im.size == (40, 30)
    except Exception:  # noqa: BLE001
        thumb = False
    print("itest %s thumbnail: %s" % (kind, "PASS" if thumb else "FAIL"))
    bad += not thumb
    for t in ("m", "x", "thumb"):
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
# a line that takes the bytes and brings nothing back (EChat 0.2 stayed on "Connecting to Telegram..."
# for good, saying nothing): after the wait, an error naming it, and the adapter tries again
import socket, threading
silent = socket.socket()
silent.bind(("127.0.0.1", 0))
silent.listen(4)
held = []
def swallow():
    while True:
        try:
            c, _ = silent.accept()
        except OSError:
            return
        held.append(c)
        threading.Thread(target=lambda c=c: [c.recv(65536) for _ in iter(int, 1)], daemon=True).start()
threading.Thread(target=swallow, daemon=True).start()
env = dict(os.environ, MTPLIVE_STANDIN="1", MTPLIVE_TRANSPORT="tcp", MTPLIVE_TIMEOUT_MS="2000")
env.pop("TG_API_ID", None)
p = subprocess.Popen([sys.argv[1], "127.0.0.1:%d" % silent.getsockname()[1]], env=env, stdout=subprocess.PIPE,
                     stderr=subprocess.STDOUT, text=True)
try:
    out = p.communicate(timeout=12)[0]
except subprocess.TimeoutExpired:
    p.kill()
    out = p.communicate()[0]
silent.close()
ok = "doesn't answer" in out and "Offline: trying again" in out
print("itest a line that never answers: %s" % ("PASS" if ok else "FAIL"))
if not ok:
    print(out)
bad += not ok
# a filter on port 443 that answers in TLS (an alert: 15 03 03 00 02 ...), whose first bytes read as
# some 200 KB to come (EChat 0.3 waited for them, saying nothing): refused at once, its bytes named
tlsf = socket.socket()
tlsf.bind(("127.0.0.1", 0))
tlsf.listen(4)
def alert():
    while True:
        try:
            c, _ = tlsf.accept()
        except OSError:
            return
        held.append(c)
        try:
            c.recv(64)
            c.sendall(bytes([0x15, 0x03, 0x03, 0x00, 0x02, 0x02, 0x28]))
        except OSError:
            pass
threading.Thread(target=alert, daemon=True).start()
env = dict(os.environ, MTPLIVE_STANDIN="1", MTPLIVE_TRANSPORT="tcp", MTPLIVE_TIMEOUT_MS="20000")
env.pop("TG_API_ID", None)
p = subprocess.Popen([sys.argv[1], "127.0.0.1:%d" % tlsf.getsockname()[1]], env=env, stdout=subprocess.PIPE,
                     stderr=subprocess.STDOUT, text=True)
try:
    out = p.communicate(timeout=6)[0]
except subprocess.TimeoutExpired:
    p.kill()
    out = p.communicate()[0]
tlsf.close()
ok = "it starts 15 03 03 00 02 02 28" in out and "Offline: trying again" in out
print("itest a filter that answers in TLS: %s" % ("PASS" if ok else "FAIL"))
if not ok:
    print(out)
bad += not ok
# an answer slow to come (the code's sign-in, 5 s): the silence's ping answered, the line kept, the answer taken
# (a run that signs in and out, so that Ann's chat stays as the other runs expect it)
standin.SLOW[0] = 5.0
env = dict(os.environ, MTPLIVE_STANDIN="1", MTPLIVE_TRANSPORT="tcp", MTPLIVE_TIMEOUT_MS="2000", MTPLIVE_SIGNOUT="1")
env.pop("TG_API_ID", None)
r = subprocess.run([sys.argv[1], "127.0.0.1:%d" % tcp], env=env, capture_output=True, text=True, timeout=120)
slow = [c for c in standin.DCS.calls if c[0] == "slow"]
ok = (r.returncode == 0 and len(slow) == 1 and "a ping asked" in r.stdout and "doesn't answer" not in r.stdout)
standin.DCS.calls[:] = [c for c in standin.DCS.calls if c[0] != "logout"]   # (the sign-out case counts its own)
print("itest an answer slow to come: %s" % ("PASS" if ok else "FAIL"))
if not ok:
    print(r.stdout + r.stderr)
bad += not ok
# an Atari's clock in local time, 2 hours ahead of UTC: the kept key's start refused (17, too high), the clock
# taken from Telegram, a new session, online and signed in (EChat 0.3 sent its calls again 2 hours ahead, for good)
before = len(standin.DCS.calls)
env = dict(os.environ, MTPLIVE_STANDIN="1", MTPLIVE_TRANSPORT="tcp", MTPLIVE_CLOCK_OFF="7200", MTPLIVE_SIGNOUT="1")
env.pop("TG_API_ID", None)
r = subprocess.run([sys.argv[1], "127.0.0.1:%d" % tcp], env=env, capture_output=True, text=True, timeout=120)
refused = [c for c in standin.DCS.calls[before:] if c[0] == "clock_refused"]
ok = r.returncode == 0 and len(refused) >= 1 and "our clock is off by 7200 s" in r.stdout
standin.DCS.calls[:] = [c for c in standin.DCS.calls if c[0] != "logout"]
print("itest a clock 2 hours ahead: %s" % ("PASS" if ok else "FAIL"))
if not ok:
    print(r.stdout + r.stderr)
bad += not ok
# the line lost once, as Ann's chat is asked for: tried again after a pause, the call sent again, all as before;
# and a photo's file reference expired once: its message asked for again, the photo whole
standin.DROP[0], standin.PHOTO_FAIL[0] = 1, 1
env = dict(os.environ, MTPLIVE_STANDIN="1", MTPLIVE_TRANSPORT="tcp")
env.pop("TG_API_ID", None)
r = subprocess.run([sys.argv[1], "127.0.0.1:%d" % tcp], env=env, capture_output=True, text=True, timeout=120)
dropped = [c for c in standin.DCS.calls if c[0] == "dropped"]
ok = r.returncode == 0 and len(dropped) == 1 and "trying again in 1 s" in r.stdout
print("itest a lost connection: %s" % ("PASS" if ok else "FAIL"))
if not ok:
    print(r.stdout + r.stderr)
bad += not ok
# Telegram's pause before the code (FLOOD_WAIT_2): waited out, the number asked again; one photo refused
standin.FLOOD[0], standin.PHOTO_FAIL[0] = 1, 2      # the photo refused, asked for again, refused again
before = len(standin.DCS.calls)
env = dict(os.environ, MTPLIVE_STANDIN="1", MTPLIVE_TRANSPORT="tcp", MTPLIVE_FAULTS="1")
env.pop("TG_API_ID", None)
r = subprocess.run([sys.argv[1], "127.0.0.1:%d" % tcp], env=env, capture_output=True, text=True, timeout=120)
refetched = [c for c in standin.DCS.calls[before:] if c[0] == "getmessages"]
ok = (r.returncode == 0 and "Telegram asks for a pause: 2 s" in r.stdout and "has to be asked for again" in r.stdout
      and len(refetched) == 1)
print("itest a pause and a refused photo: %s" % ("PASS" if ok else "FAIL"))
if not ok:
    print(r.stdout + r.stderr)
bad += not ok
env = dict(os.environ, MTPLIVE_STANDIN="1", MTPLIVE_TRANSPORT="tcp", MTPLIVE_QR="1")
env.pop("TG_API_ID", None)
# a photo sent: the stand-in's 188 KB JPEG in six 32 KB parts, then messages.sendMedia, its message back as a photo
photo = os.path.join("build", "itest_send.jpg")
open(photo, "wb").write(standin.photo_files()["x"][2])
env = dict(os.environ, MTPLIVE_STANDIN="1", MTPLIVE_TRANSPORT="tcp", MTPLIVE_SENDPHOTO=photo)
env.pop("TG_API_ID", None)
before = len(standin.DCS.calls)
r = subprocess.run([sys.argv[1], "127.0.0.1:%d" % tcp], env=env, capture_output=True, text=True, timeout=120)
parts = [c for c in standin.DCS.calls[before:] if c[0] == "part"]
sent = [c for c in standin.DCS.calls[before:] if c[0] == "sent_photo"]
ok = (r.returncode == 0 and len(parts) == 6 and len(sent) == 1 and sent[0][3] == len(standin.photo_files()["x"][2])
      and sent[0][4] == "The stand from the fair")
print("itest sending a photo: %s" % ("PASS" if ok else "FAIL"))
if not ok:
    print(r.stdout + r.stderr, parts, sent)
bad += not ok
# the same over HTTP, the salt changed as its second part comes (in a
# container with acknowledgements): that part refused (bad_server_salt names
# the container) and sealed again, the photo sent whole
standin.SALT_AT_PART[0] = 1
ann_before = len(standin.HISTORY[("u", 2001)])
env = dict(os.environ, MTPLIVE_STANDIN="1", MTPLIVE_TRANSPORT="http", MTPLIVE_SENDPHOTO=photo)
env.pop("TG_API_ID", None)
before = len(standin.DCS.calls)
r = subprocess.run([sys.argv[1], "127.0.0.1:%d" % http], env=env, capture_output=True, text=True, timeout=120)
calls = standin.DCS.calls[before:]
parts = [c[1] for c in calls if c[0] == "part"]
sent = [c for c in calls if c[0] == "sent_photo"]
changed = [c for c in calls if c[0] == "salt_changed"]
ok = (r.returncode == 0 and len(changed) == 1 and sorted(set(parts)) == list(range(6)) and len(sent) == 1 and
      sent[0][3] == len(standin.photo_files()["x"][2]))
print("itest a photo's part sent again after bad_server_salt: %s" % ("PASS" if ok else "FAIL"))
if not ok:
    print(r.stdout + r.stderr, parts, sent, changed)
bad += not ok
standin.SALT_AT_PART[0] = None
# what this run added to Ann's chat (the photo, "While you were away") taken out again: the runs after
# count her chat's last messages as they were
with standin.DCS.lock:
    h = standin.HISTORY[("u", 2001)]
    added = h[ann_before:]
    del h[ann_before:]
    for ev in standin.DCS.events.values():
        ev[:] = [e for e in ev if not any(e[3] is m for m in added)]
os.remove(photo)
# signing out: auth.logOut, the number asked for again
env = dict(os.environ, MTPLIVE_STANDIN="1", MTPLIVE_TRANSPORT="tcp", MTPLIVE_SIGNOUT="1")
env.pop("TG_API_ID", None)
r = subprocess.run([sys.argv[1], "127.0.0.1:%d" % tcp], env=env, capture_output=True, text=True, timeout=120)
outs = [c for c in standin.DCS.calls if c[0] == "logout" and c[1]]
ok = r.returncode == 0 and len(outs) == 1
print("itest sign out: %s" % ("PASS" if ok else "FAIL"))
if not ok:
    print(r.stdout + r.stderr)
bad += not ok
# a chat muted and another pinned: the calls made, the rows come back changed; then as they were
env = dict(os.environ, MTPLIVE_STANDIN="1", MTPLIVE_TRANSPORT="tcp", MTPLIVE_SETCHAT="1")
env.pop("TG_API_ID", None)
r = subprocess.run([sys.argv[1], "127.0.0.1:%d" % tcp], env=env, capture_output=True, text=True, timeout=120)
ok = r.returncode == 0 and "muted seen, pinned seen" in r.stdout
print("itest mute and pin: %s" % ("PASS" if ok else "FAIL"))
if not ok:
    print(r.stdout + r.stderr)
bad += not ok
standin.MUTED.clear()
standin.PINNED.clear()
standin.PINNED.add(3001)
env = dict(os.environ, MTPLIVE_STANDIN="1", MTPLIVE_TRANSPORT="tcp", MTPLIVE_QR="1")
env.pop("TG_API_ID", None)
# the same with the QR account at DC 3: loginTokenMigrateTo, a key made there, importLoginToken
standin.QR_HOME[0] = 3
r = subprocess.run([sys.argv[1], "127.0.0.1:%d" % tcp], env=env, capture_output=True, text=True, timeout=120)
standin.QR_HOME[0] = 2
moved = [c for c in standin.DCS.calls if c[0] == "qr_migrate" and c[1] == 3]
ok = r.returncode == 0 and len(moved) == 1
print("itest qr at another DC: %s" % ("PASS" if ok else "FAIL"))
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
# a long chat list (120 quiet chats and a pen pal's 400 letters more, 126 in all), paged to its end: each chat
# once, the pages asked from the last one's last dialog (its date, id and peer with its access hash), none after
# the end; the channels: listed as channels, the one the account only reads refused here (nothing reaches the
# stand-in), a post to the one it runs sent and back, a post pushed live; the pen pal's chat paged back to its
# first letter (no gaps, none twice), then the newer ones asked for again after a letter
standin.many(120)
before = len(standin.DCS.calls)
env = dict(os.environ, MTPLIVE_STANDIN="1", MTPLIVE_TRANSPORT="tcp", MTPLIVE_PAGING="1",
           MTPLIVE_PAGING_CHATS=str(len(standin.HISTORY)))
env.pop("TG_API_ID", None)
r = subprocess.run([sys.argv[1], "127.0.0.1:%d" % tcp], env=env, capture_output=True, text=True, timeout=180)
calls = standin.DCS.calls[before:]
pages = [c for c in calls if c[0] == "dialogs"]
first = [c for c in pages if c[1] is None]
later = [c for c in pages if c[1] is not None]
refused = [c for c in calls if c[0] in ("refused", "sent") and c[1:3] == ("c", 4001)]
# the sponsored messages (terms 3.3): asked for the two channels only (one call at a time: Club Notices' when it is
# opened again), Falcon News' viewed once and clicked once, Club Notices' none
ads = sorted(c[1:] for c in calls if c[0] == "ads")
seen = [c for c in calls if c[0] in ("ad_view", "ad_click")]
ok_ads = ads == [("c", 4001), ("c", 4002)] and seen == [("ad_view", True), ("ad_click", True)]
print("itest sponsored messages in channels: %s" % ("PASS" if ok_ads else "FAIL"))
if not ok_ads:
    print(ads, seen)
bad += not ok_ads
ok = (r.returncode == 0 and len(later) == 3 and len(first) == 2 and not refused and
      any(c[0] == "sent" and c[1:3] == ("c", 4002) for c in calls) and ("read", "c", 4001, 0) in calls)
print("itest a long chat list, channels and a long chat paged: %s" % ("PASS" if ok else "FAIL"))
if not ok or os.environ.get("ITEST_VERBOSE"):
    print(r.stdout[-6000:] + r.stderr, pages)
bad += not ok
standin.many(0)
# (after the runs that count Ann's messages: each run adds one to her chat)
# people, groups and channels found by name: two searches asked at once (the first's answer is dropped), then
# one that finds nothing; a name of two letters isn't asked
before = len(standin.DCS.calls)
env = dict(os.environ, MTPLIVE_STANDIN="1", MTPLIVE_TRANSPORT="tcp", MTPLIVE_FIND="1")
env.pop("TG_API_ID", None)
r = subprocess.run([sys.argv[1], "127.0.0.1:%d" % tcp], env=env, capture_output=True, text=True, timeout=120)
got = [l.strip() for l in r.stdout.splitlines() if l.startswith("  found")]
want = ["found  g3001 Atari Club 1 (ours)", "found  u2502 Atari Hacker 0", "found  s4003 Atari Forum 48", "found end", "found end"]
calls = [c for c in standin.DCS.calls[before:] if c[0] == "search"]
ok = r.returncode == 0 and got == want and calls == [("search", "ata"), ("search", "atari"), ("search", "zzzz")]
print("itest find: %s" % ("PASS" if ok else "FAIL"))
if not ok:
    print(got, calls)
    print(r.stdout + r.stderr)
bad += not ok
# links followed: a name (with a message), @name, a public channel the account isn't in, a name nobody has,
# an invite (its preview, then joined, which puts the group in the list), links that are no chat's
before = len(standin.DCS.calls)
env = dict(os.environ, MTPLIVE_STANDIN="1", MTPLIVE_TRANSPORT="tcp", MTPLIVE_LINKS="1")
env.pop("TG_API_ID", None)
r = subprocess.run([sys.argv[1], "127.0.0.1:%d" % tcp], env=env, capture_output=True, text=True, timeout=120)
got = [l.split(None, 1)[1] for l in r.stdout.splitlines() if l.startswith("  link ")]
want = ["1 s4001 14 Falcon News (0) ", "1 u2001  Ann Levi (0) ", "1 s4003  Atari Forum (0) ",
        "3    (0) That name isn't on Telegram.",
        "2   Atari Hackers (12) A group for people who hack their Ataris.", "1 s5001  Atari Hackers (0) ",
        "1 s4002 15 Club Notices (0) ", "3    (0) That chat isn't one of yours.", "1 s4003  Atari Forum (0) "]
calls = [c for c in standin.DCS.calls[before:] if c[0] in ("resolve", "invite", "join", "joinchannel")]
wcalls = [("resolve", "falcon_news"), ("resolve", "ann_levi"), ("resolve", "atari_forum"), ("resolve", "nobody_here"),
          ("invite", "AbCdEf123456"), ("join", "AbCdEf123456"), ("invite", "AbCdEf123456")]
wcalls += [("joinchannel", 4003)]   # (the private link asks nobody; the public channel found above is joined last)
ok = r.returncode == 0 and got == want and calls[:len(wcalls)] == wcalls
print("itest links: %s" % ("PASS" if ok else "FAIL"))
if not ok:
    print(got, calls)
    print(r.stdout + r.stderr)
bad += not ok
standin.restore_chats()
# chats deleted and left: a one-to-one chat's history for both (revoke), a basic group left, then its
# history deleted, a channel left, another deleted (which is leaving it); a one-to-one chat isn't left
before = len(standin.DCS.calls)
env = dict(os.environ, MTPLIVE_STANDIN="1", MTPLIVE_TRANSPORT="tcp", MTPLIVE_CHATOPS="1")
env.pop("TG_API_ID", None)
r = subprocess.run([sys.argv[1], "127.0.0.1:%d" % tcp], env=env, capture_output=True, text=True, timeout=120)
ops = [c for c in standin.DCS.calls[before:] if c[0] in ("delete", "leave")]
want = [("delete", "u", 2003, True, False), ("leave", "g", 3001), ("delete", "g", 3001, False, False), ("leave", "c", 4001),
        ("leave", "c", 4002)]
gone = [l.split()[1] for l in r.stdout.splitlines() if l.startswith("  gone ")]
ok = r.returncode == 0 and ops == want and gone == ["u2003", "g3001", "s4001", "s4002"]
print("itest delete and leave: %s" % ("PASS" if ok else "FAIL"))
if not ok:
    print(ops, gone)
    print(r.stdout + r.stderr)
bad += not ok
standin.restore_chats()
keys = [c for c in standin.DCS.calls if c[0] == "auth_key"]
files = [c for c in keys if standin.DCS.dc_of.get(c[1]) == 1]
reads = [c for c in standin.DCS.calls if c[0] == "read" and c[1:] == ("u", 2001, 11)]
print("itest: Ann's chat marked read up to 11: %s" % ("yes" if reads else "NO"))
bad += not reads
# one key a run at home (two for the runs that move to DC 3), and one at DC 1 for each run that fetched Tom's photo
# (tcp, http, the lost line, the faults, another DC); the photo sent again after bad_server_salt is a run too,
# and so are the answer slow to come, the clock 2 hours ahead, the long list's and the chats deleted and left
ok = len(keys) - len(files) == 20 and len(files) == 5
print("itest: %d auth keys made (one a run, two for the moved QR sign-in), %d of them for photos at DC 1: %s" %
      (len(keys) - len(files), len(files), "PASS" if not bad and ok else "FAIL"))
bad += not ok

# profile pictures (the stand-in's STANDIN_ICONS): the rows carry a version, each asked for lazily comes whole, the
# location is the peer's photo id (no file reference), and a changed photo is a new version
standin.ICONS[0] = True
before = len(standin.DCS.calls)
env = dict(os.environ, MTPLIVE_STANDIN="1", MTPLIVE_TRANSPORT="tcp", MTPLIVE_ICONS="1")
env.pop("TG_API_ID", None)
r = subprocess.run([sys.argv[1], "127.0.0.1:%d" % tcp], env=env, capture_output=True, text=True, timeout=120)
got = {c[3] for c in standin.DCS.calls[before:] if c[0] == "icon"}
ok = r.returncode == 0 and "mtplive: PASS" in r.stdout and got == {9001, 9100}
print("itest profile pictures: %s" % ("PASS" if ok else "FAIL"))
if not ok:
    print(r.stdout + r.stderr)
bad += not ok
standin.ICONS[0] = False
sys.exit(1 if bad else 0)
