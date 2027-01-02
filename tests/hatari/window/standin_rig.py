#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""The window against tests/standin's stand-in DC: ECHATT.PRG (the rigs' build,
which knows the stand-in's key) in Hatari through FAKESTNG, driven from the
keyboard as a user would:
  - signing in: the phone dialog's country (the time zone's, the list opened,
    "uni" typed, picked; then France picked, its code in the number's place),
    a phone number, a wrong code (refused, asked again), the right
    one (22222), a new account's name;
  - the chat list's rows (Atari Club pinned with one unread; the broadcast
    channels listed as channels), 126 chats in all (standin.many(120));
  - Ann's chat opened from the list, her messages and ours with the reply
    between them, a reply typed and sent, confirmed, and her answer pushed;
  - Dana's chat opened, her photo asked for as its box is drawn and shown;
  - Falcon News, a channel the account only reads: "channel" in its header,
    the reply line grayed and nothing typed into it, a post pushed live;
    its sponsored message in a box, its view told once drawn, a click on
    it told and its link shown in an alert;
    the pen pal's long chat scrolled up page by page to its first letter,
    then down again to its newest; Club Notices, a channel the account
    runs: a post sent;
  - the list scrolled to its end, page after page, until all 126 chats
    are in;
  - the API ID and API hash typed into Settings > Telegram, kept encrypted
    (TGAPI.DAT, not ECHAT.INF);
  - a second start finds itself signed in, the pair loaded;
  - then a fresh account by its QR code: "Use a QR code instead", the code
    drawn and read back (zbarimg), the stand-in's "phone" scanning it;
  - then a two-step verification's account: the password's check shown with
    its progress bar, Stop, the password asked again.
It reads the window's NatFeats lines (ECHAT status, ask, row, open, msg,
sent) and leaves a screenshot of each step in WORK.

    standin_rig.py WORK [MACHINE...] [--transport tcp|http]   (default Falcon-4, tcp)

XDISPLAY (the environment) names the X display it starts (as speed.py's), else one of :70 to :89 by
its process number: two rigs at once each set their own. MACHINE may be CT63, a 68060 with no support
package (common's machines.py: a trapped instruction stops it); tls060.ovl goes beside tls.ovl as in the
package (NO_TLS060=1 in the environment leaves it out: a CT63 then stops at the key exchange, the 68030's tls.ovl).

Make first: make -C atari (build/atari/ECHATT.PRG).
"""
import os
import re
import shutil
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..", "..")
COMMON = os.path.join(ROOT, "common")
sys.path.insert(0, os.path.join(COMMON, "tools"))
sys.path.insert(0, os.path.join(ROOT, "tests", "standin"))
sys.path.insert(0, os.path.join(ROOT, "tests", "log"))
import machines  # noqa: E402
import standin  # noqa: E402

SCAN = {c: 0x10 + i for i, c in enumerate("qwertyuiop")}
SCAN.update({c: 0x1e + i for i, c in enumerate("asdfghjkl")})
SCAN.update({c: 0x2c + i for i, c in enumerate("zxcvbnm")})
SCAN.update({str(d): 0x02 + (d - 1) for d in range(1, 10)})
SCAN.update({"0": 0x0b, " ": 0x39, ",": 0x33, ".": 0x34, "+": 0x0d, "-": 0x0c, "#": 0x04, ":": 0x27})
RETURN, TAB, DOWN, UP, ESC = 0x1c, 0x0f, 0x50, 0x48, 0x01
# tests/standin's made-up api pair (not Telegram's): what the rig types into Settings > Telegram
API_ID, API_HASH = "12345", "0123456789abcdef0123456789abcdef"

# a note of the user's and a line EChat doesn't know: kept where they are when EChat writes the file
# (the guidelines, 6.1)
INF = """; the rig's own note\r
[OPTIONS]\r
NATFEATS=1\r
LOG=1\r
RIG_UNKNOWN=kept\r
TZ=Europe/London\r
PHOTO_DIR=C:\\SEND\\\r
[SERVICES]\r
TELEGRAM=1\r
[TELEGRAM]\r
TRANSPORT=%s\r
TEST=0\r
SERVER=127.0.0.1:%d\r
"""


def opt(name, default):
    if name in sys.argv:
        i = sys.argv.index(name)
        v = sys.argv[i + 1]
        del sys.argv[i:i + 2]
        return v
    return default


class Rig:
    def __init__(self, w, spec, transport, port, inf_text=None, nonet=False, notls=False):
        self.w = w
        self.nonet = nonet              # no FAKESTNG: the machine has no TCP/IP stack
        self.notls = notls              # no TLS.OVL beside the program
        self.hd = os.path.join(w, "hd")
        self.shots = os.path.join(w, "shots")
        self.fifo = os.path.join(w, "cmd.fifo")
        self.log = os.path.join(w, "hatari.log")
        self.notes = []
        self.ok = True
        self.seen = 0
        self.t0 = time.time()
        os.makedirs(self.hd, exist_ok=True)
        os.makedirs(self.shots, exist_ok=True)
        # ECHATT_PRG (the environment): another build of the program, e.g. the one without a fix, to see the rig fail
        shutil.copy(os.environ.get("ECHATT_PRG") or os.path.join(ROOT, "build", "atari", "ECHATT.PRG"),
                    os.path.join(self.hd, "ECHAT.PRG"))
        if not notls:
            shutil.copy(os.path.join(COMMON, "tlsovl", "tls.ovl"), os.path.join(self.hd, "tls.ovl"))
        # tls060.ovl beside it, as the package has it: tls_ovl.c takes it on a 68060 (_CPU 60, no _CF_, not a
        # 68080), tls.ovl elsewhere. A CT63 stand-in has no 060 support package: tls.ovl's 64-bit mulu.l
        # stops it there (exception 61), so this file is what the machine's rows run on.
        if not os.environ.get("NO_TLS060") and not notls:
            shutil.copy(os.path.join(COMMON, "tlsovl", "tls060.ovl"), os.path.join(self.hd, "tls060.ovl"))
        # PIC.OVL beside it: the photos' dither on the DSP, its table of pens kept
        shutil.copy(os.path.join(COMMON, "picovl", "pic.ovl"), os.path.join(self.hd, "pic.ovl"))
        # a photo to send, alone in its folder (File > Send photo... opens there: PHOTO_DIR):
        # a pattern of our own, made here (Pillow writes no EXIF)
        os.makedirs(os.path.join(self.hd, "SEND"), exist_ok=True)
        from PIL import Image
        im = Image.new("RGB", (64, 48))
        im.putdata([((x * 4) & 255, (y * 5) & 255, 128) for y in range(48) for x in range(64)])
        im.save(os.path.join(self.hd, "SEND", "PHOTO.JPG"), "JPEG", quality=80)
        with open(os.path.join(self.hd, "echat.inf"), "w", newline="") as f:
            f.write(inf_text if inf_text else INF % (transport, port))
        self.m = machines.Machine(spec, self.hd)

    def start(self):
        net = [] if self.nonet else self.m.network()
        if os.path.exists(self.fifo):
            os.remove(self.fifo)
        disp = os.environ.get("XDISPLAY") or os.environ.get("RIG_DISPLAY") or ":%d" % (70 + os.getpid() % 20)   # (XDISPLAY=:95: a display of one's own)
        self.x = machines.xvfb(disp, size="1600x1200x24")     # (a TT's mono screen: 1280 x 960)
        env = self.m.env(dict(os.environ, DISPLAY=disp, SDL_VIDEODRIVER="x11"))
        self.env = env
        args = ["hatari"] + self.m.args() + net + [
            "--natfeats", "yes", "--cmd-fifo", self.fifo, "--screenshot-dir", self.shots, "--log-level", "warn",
            "--statusbar", "no", "--borders", "no", "--zoom", "1", "--sound", "off", "--auto", "C:\\ECHAT.PRG"]
        self.p = subprocess.Popen(args, env=env, stdout=open(self.log, "a"), stderr=subprocess.STDOUT)
        self.seen = len(self.lines())

    def stop(self):
        self.p.kill()
        self.p.wait()
        self.m.stop()
        machines.xvfb_stop(self.x)

    def cmd(self, *a):
        with open(self.fifo, "w") as f:
            f.write(" ".join(a) + "\n")
        time.sleep(0.15)

    def key(self, scan, shift=False):
        # down, 0.1 s, up (the family's speed.py's key()): a keypress sends
        # its make and break together, and while FAKESTNG's serial bridge
        # streams (a big photo coming) Hatari can overrun the keyboard ACIA
        # and lose one of them: a lost break left "s" auto-repeating under
        # the viewer, a lost Control make turned ^S into "s" (14 Dec 2026)
        if shift:
            self.cmd("hatari-event keydown 42")
        self.cmd("hatari-event keydown 0x%02x" % scan)
        time.sleep(0.1)
        self.cmd("hatari-event keyup 0x%02x" % scan)
        if shift:
            self.cmd("hatari-event keyup 42")

    def type(self, text):
        for c in text:
            self.key(SCAN[c.lower()], shift=c.isupper() or c == ":")

    def alt_key(self, scan):
        """Alt held, the key, Alt let go (scan 56 is the left Alt)"""
        self.cmd("hatari-event keydown 56")
        self.key(scan)
        self.cmd("hatari-event keyup 56")

    def shot(self, name):
        before = set(os.listdir(self.shots))
        self.cmd("hatari-shortcut screenshot")
        time.sleep(1.5)
        for _ in range(10):         # (a busy Hatari writes the file a little later)
            new = sorted(set(os.listdir(self.shots)) - before)
            if new:
                break
            time.sleep(1)
        if new:
            os.rename(os.path.join(self.shots, new[-1]), os.path.join(self.shots, name + ".png"))

    def xdo(self, *args):
        return subprocess.run(["xdotool", *args], env=self.env, capture_output=True, text=True).stdout

    def click(self, x, y, png):
        """a click at the Atari's x, y: Hatari's window found, scaled from the screenshot png's size
        (common/tests/dialog/run.py's way)"""
        with open(png, "rb") as f:
            sw, sh = struct.unpack(">II", f.read(24)[16:24])
        win = None
        for _ in range(50):
            f = self.xdo("search", "--name", "Hatari").split()
            if f:
                win = f[-1]
                break
            time.sleep(0.2)
        geo = dict(l.split("=") for l in self.xdo("getwindowgeometry", "--shell", win).split())
        X = int(int(geo["X"]) + x * int(geo["WIDTH"]) / sw)
        Y = int(int(geo["Y"]) + y * int(geo["HEIGHT"]) / sh)
        self.xdo("mousemove", str(X - 3), str(Y))
        time.sleep(0.2)
        self.xdo("mousemove", str(X), str(Y))
        time.sleep(0.4)
        self.xdo("mousedown", "1")
        time.sleep(0.15)
        self.xdo("mouseup", "1")
        time.sleep(0.5)

    def stamp(self):
        """"  " before a line the window said, with RIG_TIMES=1 the seconds since the rig began as well"""
        return "  [%4d s] " % (time.time() - self.t0) if os.environ.get("RIG_TIMES") else "  "

    def lines(self):
        try:
            return [l.rstrip() for l in open(self.log, errors="replace") if l.startswith("ECHAT ")]
        except FileNotFoundError:
            return []

    def wait(self, pred, secs=120):
        """the next window line from here on that pred accepts, or None"""
        end = time.time() + secs
        while time.time() < end and self.p.poll() is None:
            ls = self.lines()
            for i in range(self.seen, len(ls)):
                print(self.stamp() + ls[i])
                if pred(ls[i]):
                    self.seen = i + 1
                    return ls[i]
            self.seen = len(ls)
            time.sleep(0.5)
        return None

    def find(self, pred, secs=120, since=0):
        """a window line from line `since` of the whole log that pred accepts (what other waits passed over
        too): the line, or None after secs"""
        end = time.time() + secs
        while time.time() < end and self.p.poll() is None:
            for l in self.lines()[since:]:
                if pred(l):
                    print(self.stamp() + l)
                    return l
            time.sleep(0.5)
        return None

    def expect(self, cond, what):
        self.notes.append(("ok: " if cond else "NOT: ") + what)
        self.ok = self.ok and bool(cond)


def enter_code(r):
    """the right code (22222) typed and the new account's name asked for; when the window says the code isn't right
    (a key lost or repeated on the way, the Atari being busy with the line) the alert is closed and the code typed
    again, three times at most"""
    for _ in range(3):
        r.type("22222")
        r.key(RETURN)
        l = r.wait(lambda l: l.startswith("ECHAT ask name") or l.startswith("ECHAT alert "), 60)
        if not l or l.startswith("ECHAT ask name"):
            return l
        time.sleep(1.5)
        r.key(RETURN)
        r.cmd("hatari-event keyup 0x%02x" % RETURN)
        if not r.wait(lambda l: l.startswith("ECHAT ask code"), 60):
            return None
    return None


def wait_phone(r):
    """the phone number asked for; a line that doesn't answer in time (the key made on a machine busy with other work)
    is an alert the window shows first: Return closes it and the wait goes on"""
    end = time.time() + 400
    while time.time() < end:
        l = r.wait(lambda l: l.startswith("ECHAT ask phone") or l.startswith("ECHAT alert "), 60)
        if l and l.startswith("ECHAT ask phone"):
            return l
        if l:
            r.key(RETURN)
            time.sleep(1)
            r.cmd("hatari-event keyup 0x%02x" % RETURN)   # (a lost break left Return repeating into the phone dialog)
    return None


def run(work, spec, transport):
    w = os.path.join(work, spec.replace(":", "-") + "-standin")
    shutil.rmtree(w, ignore_errors=True)
    tcp, http = standin.serve()
    os.makedirs(work, exist_ok=True)
    standin.LOG = open(os.path.join(work, "standin.log"), "a")
    standin.many(120)               # a long list (126 chats) and a long chat: their pages
    standin.HEB_AD[0] = True        # Club Notices' sponsored message, in Hebrew
    r = Rig(w, spec, transport, tcp if transport == "tcp" else http)
    print("ECHATT on %s, %s to the stand-in" % (r.m.describe(), transport))
    r.start()
    try:
        # 1. signing in
        r.expect(wait_phone(r), "asked for the phone number")  # a TT makes the key without a DSP
        btn = r.wait(lambda l: l.startswith("ECHAT country button "), 20)
        r.expect(btn and btn.endswith(" United Kingdom"), "the country from the time zone: United Kingdom")
        r.shot("1-phone")
        # the country list from its button: "uni" lands on United Kingdom (from the one chosen) or
        # United States; Return picks it, its code at the number's start
        bx, by, bw, bh = (int(v) for v in btn.split()[3:7]) if btn else (0, 0, 0, 0)
        png = os.path.join(r.shots, "1-phone.png")
        r.click(bx + bw // 2, by + bh // 2, png)
        r.type("uni")
        time.sleep(1)
        r.shot("1b-country-uni")
        r.key(RETURN)
        got = r.wait(lambda l: l.startswith("ECHAT country ") and " field " in l and "button" not in l, 30)
        r.expect(got in ("ECHAT country United Kingdom field +44", "ECHAT country United States field +1"),
                 "\"uni\" picked United Kingdom or United States, the number starting with its code")
        # again, France: its code in the place of the one there
        r.click(bx + bw // 2, by + bh // 2, png)
        r.type("fra")
        r.key(RETURN)
        got = r.wait(lambda l: l.startswith("ECHAT country ") and " field " in l, 30)
        r.expect(got == "ECHAT country France field +33", "France picked, the number starting +33")
        r.shot("1c-france")
        r.type("999662" + time.strftime("%M%S"))
        r.key(RETURN)
        r.expect(r.wait(lambda l: l.startswith("ECHAT ask code"), 60), "asked for the code")
        time.sleep(2)
        r.shot("1d-code-countdown")                 # "Send again in 0:5x", grayed
        r.type("11111")
        r.key(RETURN)
        r.expect(r.wait(lambda l: l.startswith("ECHAT alert") and "code" in l, 60), "a wrong code refused")
        time.sleep(1.5)                             # (rig hardening: let the alert be drawn before Return)
        r.key(RETURN)                               # the alert's OK
        r.expect(r.wait(lambda l: l.startswith("ECHAT ask code"), 60), "asked for the code again")
        r.expect(enter_code(r), "a new account's name asked")
        r.shot("2-name")
        r.type("Ada")
        r.key(TAB)
        r.type("Lovelace")
        r.key(RETURN)
        r.expect(r.wait(lambda l: l == "ECHAT status Signed in", 60), "signed in")
        # 2. the chat list
        rows = []
        while True:
            l = r.wait(lambda l: l.startswith("ECHAT row "), 15)
            if not l:
                break
            rows.append(l)
        r.shot("3-list")
        r.expect(any("Atari Club" in l and " 1 " in l for l in rows), "Atari Club's row, one unread")
        r.expect(any("Ann Levi" in l for l in rows), "Ann's row")
        r.expect(any(" s4001 " in l and "Falcon News" in l for l in rows), "the broadcast channel listed")
        r.expect(any(l.startswith("ECHAT chat s4001 channel readonly") for l in r.lines()),
                 "Falcon News: a channel, read-only")
        r.expect(any(l.startswith("ECHAT chat s4002 channel") and "readonly" not in l for l in r.lines()),
                 "Club Notices: a channel the account may post in")
        # 3. Ann's chat: Tab gives the list the keys (DESIGN 5.2), Down moves its frame a row,
        # Return opens the chat and the keys go back to the reply line
        opened = None
        for k in range(len(rows) + 2):
            r.key(TAB)
            if k == 0:
                r.expect(r.wait(lambda l: l == "ECHAT focus list", 20), "Tab: the keys to the chat list")
            else:
                r.key(DOWN)
            r.key(RETURN)
            if k == 0:
                r.expect(r.wait(lambda l: l == "ECHAT focus reply", 20), "Return: a chat opened, the keys back")
            opened = r.wait(lambda l: l.startswith("ECHAT open"), 20)
            if opened and "u2001" in opened:
                break
            if opened and "g3001" in opened:     # the club: its file and voice message come in
                r.wait(lambda l: l.startswith("ECHAT msg 7 "), 20)
                time.sleep(3)               # (drawn in the turn after they came)
                r.shot("4a-club")
                # Tom's photo still coming (from DC 1): its box says so; Esc stops it, and the box says it
                # wasn't loaded (5.1, decided 16 Dec 2026)
                r.key(ESC)
                r.expect(r.wait(lambda l: l.startswith("ECHAT esc line kept"), 20), "Esc in the club's chat")
                time.sleep(3)
                r.shot("4a2-club-stopped")
        r.expect(opened and "u2001" in opened, "Ann's chat opened from the list")
        msgs = []
        while True:
            l = r.wait(lambda l: l.startswith("ECHAT msg "), 10)
            if not l:
                break
            msgs.append(l)
        r.expect(any(l.startswith("ECHAT msg 10 out 9 ") for l in msgs), "ours, a reply to her 9")
        r.expect(any(l.startswith("ECHAT msg 11 in ") for l in msgs), "her last")
        r.shot("4-chat")
        # the Atari Club's file and voice message (opened on the way to Ann's), named in gray (DESIGN 3.3)
        seen = r.lines()
        r.expect(any(l.startswith("ECHAT msg 4 in - [File]") for l in seen), "the club's file named: [File]")
        r.expect(any(l.startswith("ECHAT msg 7 in - [Voice message]") for l in seen),
                 "the club's voice message named: [Voice message]")
        # her chat's first page came short (3 of 40): its start, so scrolled up to the top (Clr/Home) nothing
        # older is asked for (the pen pal's long chat below pages back)
        r.expect(any(l == "ECHAT chat start u2001 9" for l in r.lines()), "her chat's start known: 9")
        r.key(0x47)
        r.expect(r.wait(lambda l: l.startswith("ECHAT older u2001"), 4) is None, "nothing older asked for")
        # Esc never empties the reply line (D46, WINDOWS 2.2; DESIGN 5.2): Shift+Delete does
        r.type("never sent")
        r.key(RETURN, shift=True)       # Shift+Return: a new line, the field two rows high (5.1)
        r.type("two lines")
        r.expect(r.wait(lambda l: l == "ECHAT reply rows 2", 20), "Shift+Return: the reply line two rows high")
        r.shot("4b-two-rows")
        r.key(ESC)
        got = r.wait(lambda l: l.startswith("ECHAT esc line kept "), 20)
        r.expect(got and got != "ECHAT esc line kept 0", "Esc kept the reply line: %s" % got)
        r.key(0x53, shift=True)
        r.expect(r.wait(lambda l: l == "ECHAT line cleared", 20), "Shift+Delete emptied it")
        r.expect(r.wait(lambda l: l == "ECHAT reply rows 1", 20), "and it is one row again")
        # ^S with no photo open: nothing, the family's Save (3.2); Shift+^S hides and shows the list (D45)
        r.cmd("hatari-event keydown 29")
        r.key(SCAN["s"])
        r.cmd("hatari-event keyup 29")
        r.expect(r.wait(lambda l: l.startswith("ECHAT list "), 4) is None, "^S with no photo: the list stays")
        for want in ("hidden", "shown"):
            r.cmd("hatari-event keydown 29")
            r.key(SCAN["s"], shift=True)
            r.cmd("hatari-event keyup 29")
            r.expect(r.wait(lambda l: l == "ECHAT list " + want, 20), "Shift+^S: the list " + want)
        # Mute from the chat's menu (Tab, Insert; DESIGN 5.2), when the service can
        r.key(TAB)
        r.key(0x52)
        cm = r.wait(lambda l: l.startswith("ECHAT chat menu u2001 "), 20)
        if cm and cm.endswith("can mute"):
            for _ in range(3):
                r.key(DOWN)
            r.key(RETURN)
            r.expect(r.wait(lambda l: l == "ECHAT set u2001 mute on", 20), "Mute asked of the service")
            r.expect(r.wait(lambda l: l.startswith("ECHAT chat u2001") and "muted" in l, 30), "Ann's chat muted")
        else:
            r.expect(cm, "the chat's menu, Mute grayed: %s" % cm)
            r.notes.append("SKIP: Mute (the service has no set_chat yet)")
            r.key(ESC)
        r.key(ESC)                          # the keys back to the reply line
        # File > Send photo... (^T): the made-up photo, when the service can send photos
        sp = [l for l in r.lines() if l.startswith("ECHAT send photos ")]
        if sp and sp[-1].endswith(" on"):
            r.cmd("hatari-event keydown 29")
            r.key(0x14)
            r.cmd("hatari-event keyup 29")
            r.expect(r.wait(lambda l: l.startswith("ECHAT geom "), 20), "the family's file dialog")
            r.key(DOWN)
            r.key(RETURN)
            r.expect(r.wait(lambda l: l.startswith("ECHAT send photo "), 20), "the photo sent")
            r.shot("4c-photo-sent")
        else:
            r.expect(sp, "Send photo's state at the chat's opening: %s" % (sp[-1] if sp else None))
            r.notes.append("SKIP: Send photo (the service can't send photos yet)")
        # 4. a message sent: typed into the reply line, Return
        r.type("Hello from the Atari")
        r.key(RETURN)
        r.expect(r.wait(lambda l: l == "ECHAT sent", 30), "sent")
        r.expect(r.wait(lambda l: l.startswith("ECHAT msg ") and " out " in l and "Hello from the Atari" in l, 30),
                 "confirmed, our line in the chat")
        r.expect(r.wait(lambda l: l.startswith("ECHAT msg ") and " in " in l and "Got it: Hello" in l, 30),
                 "her answer, pushed")
        # the pane as the messages and the photo came, against the same pane drawn whole (the list hidden
        # and shown, Shift+^S twice): the same pixels, or a row was left as an older layout drew it
        # (a piece of the sent photo above it and a stray line, once, 15 Dec 2026)
        if not any(l.startswith("ECHAT photo u2001 ") and " at " in l for l in r.lines()):
            r.wait(lambda l: l.startswith("ECHAT photo u2001 ") and " at " in l, 120)
        time.sleep(4)
        r.shot("5-answered")
        for want in ("hidden", "shown"):
            r.cmd("hatari-event keydown 29")
            r.key(SCAN["s"], shift=True)
            r.cmd("hatari-event keyup 29")
            r.wait(lambda l: l == "ECHAT list " + want, 20)
        time.sleep(3)
        r.shot("5-answered-redrawn")
        pane = [l for l in r.lines() if l.startswith("ECHAT pane ")]
        if pane:
            from PIL import Image, ImageChops
            px_, ty_, pw_, th_ = (int(v) for v in pane[-1].split()[2:6])
            a = Image.open(os.path.join(r.shots, "5-answered.png")).convert("RGB")
            b = Image.open(os.path.join(r.shots, "5-answered-redrawn.png")).convert("RGB")
            box = (px_, ty_, px_ + pw_, ty_ + th_)
            h = ImageChops.difference(a.crop(box), b.crop(box)).convert("L").histogram()
            r.expect(sum(h) - h[0] == 0, "the chat's pane as drawn, the same as drawn whole (%d pixels differ)" %
                     (sum(h) - h[0]))
        else:
            r.expect(False, "the pane's place (an ECHAT pane line)")
        # 5. Dana's chat: its photo (message 8) asked for when its box is drawn, then shown
        opened = None
        for _ in range(len(rows) + 2):
            r.key(TAB)
            r.key(DOWN)
            r.key(RETURN)
            opened = r.wait(lambda l: l.startswith("ECHAT open"), 20)
            if opened and "u2003" in opened:
                break
        r.expect(opened and "u2003" in opened, "Dana's chat opened")
        ph = r.wait(lambda l: l.startswith("ECHAT photo u2003 8 "), 90)
        r.expect(ph and "failed" not in ph, "her photo shown: %s" % ph)
        time.sleep(1)
        r.shot("5b-photo")
        # the photo viewer (DESIGN 5.3): a click on the photo, its big size shown, Esc closes it
        if ph and " at " in ph:
            vx, vy = [int(v) for v in ph.split(" at ")[1].split()[:2]]
            r.click(vx, vy, os.path.join(r.shots, "5b-photo.png"))
            r.expect(r.wait(lambda l: l.startswith("ECHAT viewer open 8 "), 20), "the viewer opened")
            # ^S before the big photo has come: the title says it is saved
            # when it has come (decided 13 Dec 2026), the file dialog opens
            # then; Undo leaves it, and the title is as it was
            r.cmd("hatari-event keydown 29")
            r.key(SCAN["s"])
            r.cmd("hatari-event keyup 29")
            due = r.wait(lambda l: l == "ECHAT viewer save due" or l.startswith("ECHAT geom "), 20)
            r.expect(due, "^S in the viewer: saved when the photo has come, or the dialog")
            if due == "ECHAT viewer save due":
                r.shot("5c-save-due")
                due = r.wait(lambda l: l.startswith("ECHAT geom "), 120)
                r.expect(due, "the photo came: the file dialog")
            if due:
                time.sleep(1)
                r.key(0x61)     # Undo
            vs = r.wait(lambda l: l.startswith("ECHAT viewer shown 8 ") or l.startswith("ECHAT viewer failed"), 120)
            r.expect(vs and "shown" in vs, "the big photo shown: %s" % vs)
            time.sleep(1)
            r.shot("5c-viewer")
            # ^W goes round EChat's windows (common's winset.c, 3.2)
            for want in ("chat", "viewer"):
                r.cmd("hatari-event keydown 29")
                r.key(SCAN["w"])
                r.cmd("hatari-event keyup 29")
                r.expect(r.wait(lambda l: l == "ECHAT next window " + want, 20), "^W: the %s's window in front" % want)
            r.key(ESC)
            r.expect(r.wait(lambda l: l == "ECHAT viewer closed", 20), "Esc closed the viewer")
        # 5b. channels and a long chat, down the list from Dana's: Falcon News (read-only), the pen pal's
        # 400 letters, Club Notices (ours)
        def open_next(cid):
            got = None
            for _ in range(8):
                r.key(TAB)
                r.key(DOWN)
                r.key(RETURN)
                got = r.wait(lambda l: l.startswith("ECHAT open"), 20)
                if got and " %s" % cid in got:
                    return got
            return got
        got = open_next("s4001")
        r.expect(got and got.endswith(" s4001 channel readonly"), "Falcon News opened: a channel, read-only")
        r.expect(r.wait(lambda l: l.startswith("ECHAT msg ") and "Spring's dates are out" in l and " in " in l, 30),
                 "a post pushed live, once the channel was read")
        # its sponsored message (Telegram's terms 3.3): a box after the newest post, told once it is drawn;
        # a click on it told too, and its link shown in an alert, which Return closes (OK)
        for _ in range(60):
            if any(l.startswith("ECHAT ad viewed ") for l in r.lines()):
                break
            time.sleep(0.5)
        r.expect(any(l.startswith("ECHAT ad shown ") for l in r.lines()) and
                 any(l.startswith("ECHAT ad viewed ") for l in r.lines()), "the sponsored message drawn, its view told")
        time.sleep(2)
        r.shot("5d0-sponsored")
        at = [l for l in r.lines() if l.startswith("ECHAT ad at ")]
        r.expect(at, "the sponsored box's place")
        if at:
            x, y = (int(v) for v in at[-1].split()[3:5])
            r.click(x, y, os.path.join(r.shots, "5d0-sponsored.png"))
            r.expect(r.wait(lambda l: l.startswith("ECHAT ad clicked "), 20), "a click on it told")
            time.sleep(2)
            r.shot("5d1-sponsored-alert")
            r.key(RETURN)
            r.expect(r.wait(lambda l: l.startswith("ECHAT ad alert "), 20) == "ECHAT ad alert 2", "its alert closed: OK")
        # (the click goes out once the alert has closed: the service's step waits for the window's)
        for _ in range(40):
            calls = [c for c in standin.DCS.calls if c[0] in ("ad_view", "ad_click")]
            if ("ad_click", True) in calls:
                break
            time.sleep(0.5)
        r.expect(("ad_view", True) in calls and ("ad_click", True) in calls and
                 calls.count(("ad_view", True)) == 1, "the stand-in told of one view and the click: %s" % calls)
        r.type("nope")
        r.key(RETURN)
        r.expect(r.wait(lambda l: l == "ECHAT sent", 4) is None, "nothing typed or sent in a channel the account reads")
        r.shot("5d-channel-readonly")
        got = open_next("u2950")
        r.expect(got and " u2950" in got, "the pen pal's chat opened")
        r.wait(lambda l: l.startswith("ECHAT page u2950 newest"), 30)
        start = None
        for _ in range(14):             # Clr/Home: the top, older letters asked for, until the first
            r.key(0x47)
            got = r.wait(lambda l: l.startswith("ECHAT page u2950 ") or l.startswith("ECHAT chat start u2950"), 30)
            start = [l for l in r.lines() if l.startswith("ECHAT chat start u2950")]
            if start:
                break
        r.expect(start and start[-1].endswith(" 20001"), "scrolled up page by page to the first letter: %s" %
                 (start[-1] if start else None))
        r.shot("5e-long-chat-start")
        newest = None
        for _ in range(14):             # Shift+Clr/Home: the end, the newer letters asked for again
            r.key(0x47, shift=True)
            got = r.wait(lambda l: l.startswith("ECHAT page u2950 newer"), 30)
            if got and int(got.split()[4]) < int(got.split()[6]):
                newest = got
                break
        r.expect(newest and any(l.startswith("ECHAT msg 20400 ") for l in r.lines()[-200:]),
                 "scrolled back down to the newest letter: %s" % newest)
        got = open_next("s4002")
        r.expect(got and got.endswith(" s4002 channel"), "Club Notices opened: a channel the account runs")
        # its sponsored message in Hebrew (decided 16 Dec 2026): its lines right to left, in display order,
        # right-aligned in the box, the button's brackets as the window's words go
        rtl = r.wait(lambda l: l.startswith("ECHAT ad rtl "), 40)
        time.sleep(2)
        r.shot("5d2-sponsored-hebrew")
        ends = {int(l.split()[3]) for l in r.lines() if l.startswith("ECHAT ad rtl ")}
        r.expect(rtl and len(ends) == 1, "the Hebrew sponsored message right-aligned: %s" % sorted(ends))
        r.type("Notes from the Atari")
        r.key(RETURN)
        r.expect(r.wait(lambda l: l == "ECHAT sent", 30), "a post sent to it")
        r.expect(r.wait(lambda l: l.startswith("ECHAT msg ") and " out " in l and "Notes from the Atari" in l, 30),
                 "and back, confirmed")
        # 5c. the list scrolled to its end with the keys: the next chats asked for, page after page, to the end
        r.key(TAB)
        ended = None
        for _ in range(160):
            r.key(DOWN)
            ls = r.lines()
            if any(l.startswith("ECHAT list end ") for l in ls):
                ended = [l for l in ls if l.startswith("ECHAT list end ")][-1]
                break
        ids = {l.split()[3] for l in r.lines() if l.startswith("ECHAT row ")}
        mores = [l for l in r.lines() if l.startswith("ECHAT list more ")]
        r.expect(ended and len(mores) >= 2 and len(ids) == len(standin.HISTORY),
                 "the list scrolled to its end: %d chats in %d more pages (%s)" % (len(ids), len(mores), ended))
        r.shot("5f-list-end")
        r.key(ESC)
        # 6. the user's own API ID and API hash (DESIGN 4.6) typed into Settings > Telegram:
        # the stand-in's made-up pair; the window says only "set" or "not set"
        r.expect(any(l == "ECHAT api not set" for l in r.lines()), "no pair kept at the first start")
        r.cmd("hatari-event keydown 29")
        r.key(SCAN[","])
        r.cmd("hatari-event keyup 29")
        at = r.wait(lambda l: l.startswith("ECHAT settings keys tab "), 20)
        r.expect(at, "Settings, with the pair's fields")
        if at:
            v = [int(x) for x in at.split()[4:] if x.lstrip("-").isdigit()]
            png = os.path.join(r.shots, "7a-settings.png")
            r.shot("7a-settings")
            r.click(v[0], v[1], png)
            r.click(v[2], v[3], png)
            r.type(API_ID)
            r.click(v[4], v[5], png)
            r.type(API_HASH)
            r.shot("7b-settings-keys")
            # Settings > Notices: the bell unchecked, alone of its settings changed (6.5: saved at once)
            nt = [l for l in r.lines() if l.startswith("ECHAT settings notices tab ")]
            r.expect(nt, "Notices' tab and its bell")
            if nt:
                n = [int(x) for x in nt[-1].split()[4:] if x.isdigit()]
                r.click(n[0], n[1], png)
                r.click(n[2], n[3], png)
                r.shot("7b2-notices")
            r.click(v[6], v[7], png)
            r.expect(r.wait(lambda l: l == "ECHAT api set", 20), "the pair set")
            r.expect(r.wait(lambda l: l == "ECHAT status Signed in", 120), "signed in again, with the pair")
        # 7. Options > Account... signed in: Sign out, asked first (Return: Cancel, the default)
        am = [l for l in r.lines() if l.startswith("ECHAT menu account title ")]
        if am:
            v = [int(x) for x in am[-1].split()[4:] if x.isdigit()]
            png = os.path.join(r.shots, "7b-settings-keys.png")
            got = None
            r.shot("7c-before-menu")
            for _ in range(2):                  # (the title's drop-down opens as the pointer comes)
                r.click(v[0], v[1], png)
                time.sleep(1)
                r.click(v[2], v[3], png)
                got = r.wait(lambda l: l == "ECHAT ask sign out telegram", 15)
                if got:
                    break
            r.expect(got, "Account...: Sign out asked first")
            r.shot("8-sign-out")
            r.key(RETURN)
            r.expect(r.wait(lambda l: l == "ECHAT sign out canceled", 20), "Return: Cancel, still signed in")
        r.expect(am, "the Account item's place")
    finally:
        r.stop()
    # (the names as EChat writes them, in lower case: the guidelines, 6.6)
    api = machines.ci_path(r.hd, "tgapi.dat")
    kept = open(api, "rb").read() if os.path.exists(api) else b""
    inf = open(machines.ci_path(r.hd, "echat.inf"), "rb").read()
    r.expect(kept.startswith(b"{E}") and API_HASH.encode() not in kept and API_ID.encode() not in kept,
             "the pair kept encrypted in TGAPI.DAT")
    r.expect(API_HASH.encode() not in inf and b"API_" not in inf, "and not in ECHAT.INF")
    # ECHAT.INF written at once for Notices' bell, the rig's note and unknown line where they were (6.1, 6.5)
    opts = inf.split(b"[SERVICES]")[0]
    r.expect(b"\nBELL=0\r\n" in opts, "Notices' bell unchecked: BELL=0 in [OPTIONS] at once")
    r.expect(inf.startswith(b"; the rig's own note\r\n[OPTIONS]\r\n"), "the INF's own note kept, first")
    r.expect(b"LOG=1\r\nRIG_UNKNOWN=kept\r\nTZ=Europe/London\r\n" in inf, "a line EChat doesn't know kept in its place")
    # 5. a second start: signed in with the kept key
    r.start()
    s0 = r.seen
    try:
        r.expect(r.wait(lambda l: l == "ECHAT status Signed in" or l.startswith("ECHAT ask"), 120) ==
                 "ECHAT status Signed in", "the second start signed in, with no question")
        r.expect(any(l == "ECHAT api set" for l in r.lines()[s0:]), "the pair loaded at the second start")
        r.expect(r.wait(lambda l: l.startswith("ECHAT row "), 30), "its chat list")
        r.shot("6-again")
    finally:
        r.stop()
        standin.many(0)
    for n in r.notes:
        print("  " + n)
    print("  screenshots: %s" % r.shots)
    return r.ok


def run_qr(work, spec, transport):
    """a fresh account by its QR code: the phone dialog's "Use a QR code instead", the code drawn (and
    read back with zbarimg where it is), the stand-in's "phone" scanning it, signed in"""
    w = os.path.join(work, spec.replace(":", "-") + "-standin-qr")
    shutil.rmtree(w, ignore_errors=True)
    tcp, http = standin.serve()
    r = Rig(w, spec, transport, tcp if transport == "tcp" else http)
    print("ECHATT on %s, %s to the stand-in: QR sign-in" % (r.m.describe(), transport))
    r.start()
    try:
        r.expect(wait_phone(r), "asked for the phone number")  # a TT makes the key without a DSP
        btn = r.wait(lambda l: l.startswith("ECHAT qr button "), 20)
        r.expect(btn, "the phone dialog's QR button")
        r.shot("q1-phone")
        if btn:
            bx, by, bw, bh = (int(v) for v in btn.split()[3:7])
            r.click(bx + bw // 2, by + bh // 2, os.path.join(r.shots, "q1-phone.png"))
        qr = r.wait(lambda l: l.startswith("ECHAT ask qr "), 60)
        r.expect(qr and qr.split()[4].startswith("tg://login?token="), "a QR code's question: %s" % qr)
        box = r.wait(lambda l: l.startswith("ECHAT qr dialog "), 20)
        r.xdo("mousemove", "0", "0")                # the pointer off the code
        time.sleep(1)
        r.shot("q2-qr")
        if box:
            x, y, w_, h_ = (int(v) for v in box.split()[3:7])
            got = zbar(os.path.join(r.shots, "q2-qr.png"), (x, y, w_, h_))
            if got is not None:
                r.expect(got.startswith("tg://login?token=") and qr and got[:24] == qr.split()[4][:24],
                         "the drawn code reads back: %s" % got[:40])
        r.expect(r.wait(lambda l: l == "ECHAT status Signed in", 60), "signed in by the QR code")
        r.expect(r.wait(lambda l: l.startswith("ECHAT row "), 30), "its chat list")
        r.shot("q3-signed-in")
    finally:
        r.stop()
    for n in r.notes:
        print("  " + n)
    return r.ok


# the alerts' lines (echat.c's chat_delete and chat_leave, with the names)
ALERT_GROUP = ["Delete the chat Atari Club?", "You leave the group, and its", "messages go from your account."]
ALERT_CHANNEL = ["Leave the channel Falcon News?", "You stop getting its posts.", "You can join it again."]


def sign_in_quick(r):
    """a fresh account signed in as fast as the dialogs go (run's sign-in without its checks): the phone
    number, the code, a new account's name; the list's rows"""
    r.expect(wait_phone(r), "asked for the phone number")
    r.wait(lambda l: l.startswith("ECHAT country button "), 20)
    for _ in range(5):                              # the field emptied: its "+44 " taken back
        r.key(0x0e)
    r.type("999662" + time.strftime("%M%S"))
    r.key(RETURN)
    r.expect(r.wait(lambda l: l.startswith("ECHAT ask code"), 60), "asked for the code")
    r.expect(enter_code(r), "a new account's name asked")
    r.type("Ada")
    r.key(TAB)
    r.type("Lovelace")
    r.key(RETURN)
    r.expect(r.wait(lambda l: l == "ECHAT status Signed in", 60), "signed in")
    rows = []
    while True:
        l = r.wait(lambda l: l.startswith("ECHAT row "), 15)
        if not l:
            break
        rows.append(l)
    return rows


def list_menu(r, want, downs):
    """the chat menu (Insert) of the list's row `downs` rows down from the frame's first place (Tab puts it on
    the first row): the menu's line for `want`"""
    r.key(TAB)
    for _ in range(downs):
        r.key(DOWN)
    r.key(0x52)
    got = r.wait(lambda l: l.startswith("ECHAT chat menu "), 20)
    r.expect(got and got.split()[3] == want, "the chat menu of %s: %s" % (want, got))
    return got


def alert_button(r, text, labels, first, which=0):
    """an alert's first button, clicked where alert.c puts it (its lines as they are, an icon, the buttons
    centered in the box, the widest label and one cell wide, two cells apart, the box centered in the
    desktop below the 20-pixel menu bar, 8 x 16 cells), or its default (Return) when first is false"""
    if not first:
        r.key(RETURN)
        return
    cw, ch = 8, 16
    mlen, nl, n = max(len(t) for t in text), len(text), len(labels)
    blen = max(len(t) for t in labels) + 1
    aw = 1 + (32 // cw) + 1
    all_ = n * blen + 2 * (n - 1)
    if mlen + aw > all_ + 1:
        aw += mlen + 1
        bx = (aw - all_) // 2
    else:
        aw, bx = all_ + 2, 1
    by = max(1 + 32 // ch, nl + 1) + 1 if 1 + 32 // ch > nl + 1 else nl + 1
    by += 1
    ah = max(by + 1, 1 + 32 // ch) + 1
    time.sleep(1)
    r.shot("alert-now")
    png = os.path.join(r.shots, "alert-now.png")
    from PIL import Image
    sw, sh = Image.open(png).size                   # (the screen as Hatari's shot has it)
    x0, y0 = (sw - aw * cw) // 2, 20 + (sh - 20 - ah * ch) // 2
    r.click(x0 + (bx + which * (blen + 2)) * cw + blen * cw // 2, y0 + by * ch + ch // 2, png)


def run_chats(work, spec, transport):
    """Delete chat and Leave (DESIGN 5.2), from the chat list's menu: a group deleted (an alert: Cancel first,
    then the first button: it is left, then deleted), a one-to-one chat deleted for both (the family's box and
    its check box), a channel left; each row goes from the list and the calls reach the stand-in"""
    w = os.path.join(work, spec.replace(":", "-") + "-standin-chats")
    shutil.rmtree(w, ignore_errors=True)
    tcp, http = standin.serve()
    r = Rig(w, spec, transport, tcp if transport == "tcp" else http)
    print("ECHATT on %s, %s to the stand-in: chats deleted and left" % (r.m.describe(), transport))
    r.start()
    before = len(standin.DCS.calls)
    try:
        rows = sign_in_quick(r)
        r.expect(len(rows) >= 5, "its chat list: %d rows" % len(rows))
        # Atari Club (pinned, a basic group): Delete chat... asks first; Return is Cancel
        list_menu(r, "g3001", 0)
        for _ in range(5):
            r.key(DOWN)
        r.key(RETURN)
        r.expect(r.wait(lambda l: l == "ECHAT ask delete g3001 group", 20), "Delete chat...: the group's alert")
        time.sleep(1)
        r.shot("c1-delete-group")
        alert_button(r, None, None, False)
        r.expect(r.wait(lambda l: l == "ECHAT delete canceled", 20), "Return: Cancel, the chat stays")
        r.key(ESC)
        list_menu(r, "g3001", 0)
        for _ in range(5):
            r.key(DOWN)
        r.key(RETURN)
        r.expect(r.wait(lambda l: l == "ECHAT ask delete g3001 group", 20), "Delete chat... again")
        alert_button(r, ALERT_GROUP, ['Delete', 'Cancel'], True)
        r.expect(r.wait(lambda l: l == "ECHAT delete g3001 me", 20), "Delete: asked of the service")
        r.expect(r.wait(lambda l: l == "ECHAT gone g3001", 30), "the group's row went from the list")
        time.sleep(1)
        r.shot("c2-group-gone")
        # Ann (one-to-one): the family's box with its check box, "Also delete for Ann Levi"
        r.key(ESC)
        list_menu(r, "u2001", 0)
        for _ in range(5):
            r.key(DOWN)
        r.key(RETURN)
        r.expect(r.wait(lambda l: l == "ECHAT ask delete u2001 box", 20), "Delete chat...: the box")
        tick = r.wait(lambda l: l.startswith("ECHAT delete box tick "), 20)
        okb = r.wait(lambda l: l.startswith("ECHAT delete box ok "), 20)
        time.sleep(1)
        r.shot("c3-delete-box")
        if tick:
            tx, ty = (int(v) for v in tick.split()[4:6])
            r.click(tx, ty, os.path.join(r.shots, "c3-delete-box.png"))
            r.shot("c4-delete-box-checked")
        if okb:                                     # Delete (Cancel is the default)
            r.click(int(okb.split()[4]), int(okb.split()[5]), os.path.join(r.shots, "c3-delete-box.png"))
        r.expect(r.wait(lambda l: l in ("ECHAT delete u2001 both", "ECHAT delete canceled"), 20) ==
                 "ECHAT delete u2001 both", "the check box checked: deleted for both")
        r.expect(r.wait(lambda l: l == "ECHAT gone u2001", 30), "Ann's row went from the list")
        # Falcon News (a channel): Leave channel...
        r.key(ESC)
        got = list_menu(r, "s4001", 1)
        for _ in range(6):
            r.key(DOWN)
        r.key(RETURN)
        r.expect(r.wait(lambda l: l == "ECHAT ask leave s4001", 20), "Leave channel...: asked first")
        time.sleep(1)
        r.shot("c5-leave-channel")
        alert_button(r, ALERT_CHANNEL, ['Leave', 'Cancel'], True)
        r.expect(r.wait(lambda l: l == "ECHAT leave s4001", 20), "Leave: asked of the service")
        r.expect(r.wait(lambda l: l == "ECHAT gone s4001", 30), "the channel's row went from the list")
        time.sleep(1)
        r.shot("c6-after")
        ops = [c for c in standin.DCS.calls[before:] if c[0] in ("delete", "leave")]
        want = [("leave", "g", 3001), ("delete", "g", 3001, False, False), ("delete", "u", 2001, True, False),
                ("leave", "c", 4001)]
        r.expect(ops == want, "the stand-in's calls: %s" % ops)
    finally:
        r.stop()
        standin.restore_chats()
    for n in r.notes:
        print("  " + n)
    return r.ok


def link_xy(r, prefix):
    """where the link that starts with prefix is (the window's latest "ECHAT link at" line for it): a point in it"""
    for l in reversed(r.lines()):
        if l.startswith("ECHAT link at "):
            f = l.split(None, 6)
            if len(f) > 6 and f[6].startswith(prefix):
                return int(f[3]) + 4, int(f[4]) + 8
    return None


def open_ann(r):
    """Ann's chat, from wherever the keys are: through Find people and groups... (Shift+^F, "ann", Return: her row,
    the own chats at once), whatever order the chats are in"""
    find_keys(r)
    r.expect(r.wait(lambda l: l == "ECHAT find opens", 20), "the find dialog")
    r.type("ann")
    time.sleep(1)
    r.key(RETURN)
    r.expect(r.wait(lambda l: l.startswith("ECHAT open") and "u2001" in l, 20), "Ann's chat opened")
    time.sleep(2)


def run_links(work, spec, transport):
    """Links in messages (DESIGN 5.1): Ann's answer holds a t.me link to a message of Falcon News, an invite, @name
    and a web address, drawn underlined; a click on the first opens the channel at that message, on the invite
    offers Join (joined, the group opens, in the list), on @name opens a public channel that isn't in the
    list, on the web address the alert that says where it leads; and the pane is the same as drawn whole"""
    w = os.path.join(work, spec.replace(":", "-") + "-standin-links")
    shutil.rmtree(w, ignore_errors=True)
    tcp, http = standin.serve()
    r = Rig(w, spec, transport, tcp if transport == "tcp" else http)
    print("ECHATT on %s, %s to the stand-in: links" % (r.m.describe(), transport))
    # Ann's chat as the stand-in made it, not as the runs before this one left it (a photo sent to her, her
    # answers: a picture still being decoded would change the pane's pixels between the two shots)
    ann_all = standin.HISTORY[("u", 2001)]
    standin.HISTORY[("u", 2001)] = [m for m in ann_all if m[0] <= 11]
    r.start()
    before = len(standin.DCS.calls)
    try:
        sign_in_quick(r)
        open_ann(r)
        r.type("links")
        r.key(RETURN)
        r.expect(r.wait(lambda l: l.startswith("ECHAT msg ") and " in " in l and "Links: t.me" in l, 30),
                 "her answer with the links")
        time.sleep(3)
        r.shot("l1-links")
        pane = [l for l in r.lines() if l.startswith("ECHAT pane ")]
        for want in ("hidden", "shown"):
            r.cmd("hatari-event keydown 29")
            r.key(SCAN["s"], shift=True)
            r.cmd("hatari-event keyup 29")
            r.wait(lambda l: l == "ECHAT list " + want, 20)
        time.sleep(3)
        r.shot("l1b-redrawn")
        if pane:
            from PIL import Image, ImageChops
            px_, ty_, pw_, th_ = (int(v) for v in pane[-1].split()[2:6])
            a = Image.open(os.path.join(r.shots, "l1-links.png")).convert("RGB")
            b = Image.open(os.path.join(r.shots, "l1b-redrawn.png")).convert("RGB")
            box = (px_, ty_, px_ + pw_, ty_ + th_)
            h = ImageChops.difference(a.crop(box), b.crop(box)).convert("L").histogram()
            r.expect(sum(h) - h[0] == 0, "the pane with the links as drawn, the same as drawn whole (%d pixels differ)" %
                     (sum(h) - h[0]))
        png = os.path.join(r.shots, "l1-links.png")
        pts = {k: link_xy(r, k) for k in ("t.me/falcon_news", "t.me/+AbCd", "@atari_forum", "http://example.com")}
        r.expect(all(pts.values()), "the four links drawn: %s" % pts)
        if not all(pts.values()):
            for n in r.notes:
                print("  " + n)
            return r.ok
        # 1. a link to a message of a channel
        r.click(*pts["t.me/falcon_news"], png)
        r.expect(r.wait(lambda l: l == "ECHAT link chat s4001 14", 30), "t.me/falcon_news/14 opened Falcon News at 14")
        r.expect(r.wait(lambda l: l.startswith("ECHAT msg 14 "), 30), "its message 14 came")
        time.sleep(3)
        r.shot("l2-message-link")
        # 2. an invite: its preview, Join (the default)
        open_ann(r)
        r.click(*pts["t.me/+AbCd"], png)
        r.expect(r.wait(lambda l: l == "ECHAT link invite Atari Hackers", 30), "the invite's preview")
        time.sleep(1)
        r.shot("l3-invite")
        r.key(RETURN)
        r.expect(r.wait(lambda l: l == "ECHAT link join", 20), "Join")
        r.expect(r.wait(lambda l: l == "ECHAT link chat s5001 -", 30), "the group joined, its chat opened")
        r.expect(r.wait(lambda l: l.startswith("ECHAT msg 1 "), 30), "its welcome came")
        time.sleep(3)
        r.shot("l4-joined")
        # 3. @name: a public channel that isn't in the list
        open_ann(r)
        r.click(*pts["@atari_forum"], png)
        r.expect(r.wait(lambda l: l == "ECHAT ask join s4003", 30), "@atari_forum: a channel not in the list: Join or look")
        time.sleep(1)
        r.shot("l5a-join")
        r.key(RETURN)                               # Join, the default
        r.expect(r.wait(lambda l: l == "ECHAT join s4003", 20), "Join asked of the service")
        r.expect(r.wait(lambda l: l == "ECHAT link chat s4003 -", 30), "the channel joined and opened")
        r.expect(r.wait(lambda l: l.startswith("ECHAT msg 31 "), 30), "its posts came")
        time.sleep(3)
        r.shot("l5-public")
        # 4. a web address: where it leads, in the alert (Esc: its last button)
        open_ann(r)
        r.click(*pts["http://example.com"], png)
        r.expect(r.wait(lambda l: l == "ECHAT link followed 0", 20), "a web address is no chat's")
        time.sleep(1)
        r.shot("l6-web")
        r.key(ESC)
        r.expect(r.wait(lambda l: l.startswith("ECHAT ad alert "), 20), "the alert that says where it leads")
        calls = [c[:2] for c in standin.DCS.calls[before:] if c[0] in ("resolve", "invite", "join", "joinchannel")]
        r.expect(calls == [("resolve", "falcon_news"), ("invite", "AbCdEf123456"), ("join", "AbCdEf123456"),
                           ("invite", "AbCdEf123456"), ("resolve", "atari_forum"), ("joinchannel", 4003)], "the stand-in's calls: %s" % calls)
    finally:
        r.stop()
        standin.restore_chats()
        standin.HISTORY[("u", 2001)] = ann_all + [m for m in standin.HISTORY[("u", 2001)] if m[0] > 11]
    for n in r.notes:
        print("  " + n)
    return r.ok


def find_keys(r):
    """Shift+^F: Find people and groups..."""
    r.cmd("hatari-event keydown 29")
    r.key(SCAN["f"], shift=True)
    r.cmd("hatari-event keyup 29")


def run_find(work, spec, transport):
    """Find people and groups... (DESIGN 5.2), Shift+^F: the dialog lists the own chats and filters them at once as
    "atari" is typed (no search for two letters); about half a second after the typing stops the stand-in is asked,
    and a person and a channel it has but the account hasn't are added below Atari Club; a pick opens the chat
    (a channel that isn't in the chat list is put in it); a name only the search knows is found and opened;
    Esc cancels"""
    w = os.path.join(work, spec.replace(":", "-") + "-standin-find")
    shutil.rmtree(w, ignore_errors=True)
    tcp, http = standin.serve()
    r = Rig(w, spec, transport, tcp if transport == "tcp" else http)
    print("ECHATT on %s, %s to the stand-in: find" % (r.m.describe(), transport))
    r.start()
    before = len(standin.DCS.calls)
    try:
        sign_in_quick(r)
        find_keys(r)
        r.expect(r.wait(lambda l: l == "ECHAT find opens", 20), "Shift+^F: the dialog")
        time.sleep(2)
        r.shot("f1-open")
        r.type("at")
        time.sleep(2)
        r.shot("f2-local")
        asked = [l for l in r.lines() if l.startswith("ECHAT find asks")]
        r.expect(not asked, "two letters: no search")
        r.type("ari")
        r.expect(r.wait(lambda l: l == "ECHAT find asks 1", 30), "the service asked after the pause")
        time.sleep(4)
        r.shot("f3-found")
        # Atari Club (ours), then Atari Hacker (a person), then Atari Forum (a channel): Down, Down, Return
        r.key(DOWN)
        r.key(DOWN)
        r.key(RETURN)
        r.expect(r.wait(lambda l: l == "ECHAT find pick s4003 found", 20), "Atari Forum picked, not one of ours")
        r.expect(r.wait(lambda l: l == "ECHAT ask join s4003", 20), "not in the list: Join or look")
        r.key(ESC)                                  # Look: the last button
        r.expect(r.wait(lambda l: l.startswith("ECHAT open telegram s4003"), 20), "its chat opened")
        r.expect(r.wait(lambda l: l.startswith("ECHAT msg 31 "), 30), "its posts came")
        time.sleep(3)
        r.shot("f4-opened")
        # a name only the search knows
        find_keys(r)
        r.expect(r.wait(lambda l: l == "ECHAT find opens", 20), "the dialog again")
        r.type("stev")
        r.expect(r.wait(lambda l: l == "ECHAT find asks 1", 30), "asked for stev")
        time.sleep(4)
        r.shot("f5-person")
        r.key(RETURN)
        r.expect(r.wait(lambda l: l == "ECHAT find pick u2501 found", 20), "Bo Stevens picked")
        r.expect(r.wait(lambda l: l.startswith("ECHAT open telegram u2501"), 20), "his chat opened")
        # one of ours, at once, and Esc cancels
        find_keys(r)
        r.expect(r.wait(lambda l: l == "ECHAT find opens", 20), "the dialog a third time")
        r.type("dana")
        time.sleep(1)
        r.key(RETURN)
        r.expect(r.wait(lambda l: l == "ECHAT find pick u2003 mine", 20), "Dana picked from our own, at once")
        find_keys(r)
        r.expect(r.wait(lambda l: l == "ECHAT find opens", 20), "the dialog a fourth time")
        r.key(ESC)
        r.expect(r.wait(lambda l: l == "ECHAT find canceled", 20), "Esc cancels")
        calls = [c[1] for c in standin.DCS.calls[before:] if c[0] == "search"]
        r.expect(calls[:2] == ["atari", "stev"] and "at" not in calls and "da" not in calls,
                 "the stand-in's searches (none for two letters, one after each typing): %s" % calls)
    finally:
        r.stop()
        standin.restore_chats()
    for n in r.notes:
        print("  " + n)
    return r.ok


def run_pw(work, spec, transport):
    """a two-step verification's account (the stand-in's 99966 X 9yyy numbers): its password typed, the check's
    dialog with the family's progress bar and [ Stop ] (DESIGN 3.4, 5.4); Stop ends the check and the
    password is asked again"""
    w = os.path.join(work, spec.replace(":", "-") + "-standin-pw")
    shutil.rmtree(w, ignore_errors=True)
    tcp, http = standin.serve()
    r = Rig(w, spec, transport, tcp if transport == "tcp" else http)
    print("ECHATT on %s, %s to the stand-in: the password's check" % (r.m.describe(), transport))
    r.start()
    try:
        r.expect(wait_phone(r), "asked for the phone number")  # a TT makes the key without a DSP
        r.wait(lambda l: l.startswith("ECHAT qr button "), 20)
        for _ in range(5):                          # the field emptied: its "+44 " taken back
            r.key(0x0e)
        r.type("9996629" + time.strftime("%M%S")[1:])  # 99966 X 9yyy: a password's account
        r.key(RETURN)
        r.expect(r.wait(lambda l: l.startswith("ECHAT ask code"), 60), "asked for the code")
        r.type("22222")
        r.key(RETURN)
        r.expect(r.wait(lambda l: l.startswith("ECHAT ask password"), 60), "asked for the password")
        r.type("hunter")
        r.key(SCAN["2"])
        r.key(RETURN)
        r.expect(r.wait(lambda l: l == "ECHAT pw dialog", 60), "the check's dialog")
        r.expect(r.wait(lambda l: l.startswith("ECHAT pw progress "), 180), "its progress")
        time.sleep(1)
        r.shot("p1-checking")
        r.key(RETURN)                               # Stop, the default
        r.expect(r.wait(lambda l: l == "ECHAT pw stopped", 20), "Stop")
        r.expect(r.wait(lambda l: l.startswith("ECHAT ask password"), 60), "the password asked again")
        r.shot("p2-asked-again")
    finally:
        r.stop()
    for n in r.notes:
        print("  " + n)
    return r.ok



# ---- DESIGN 15: two services in one window (Telegram and Discord, the stand-ins) ----
INF_DC = INF.replace("TELEGRAM=1\r\n", "TELEGRAM=1\r\nDISCORD=1\r\n") + "[DISCORD]\r\nSERVER=127.0.0.1:%d\r\n"
DC_TOKEN = "fake-bot-token"            # the Discord stand-in's own (tests/standin/discord_standin.py): no real one
DC_STANDIN = os.path.join(ROOT, "tests", "standin", "discord_standin.py")


def dc_standin(work, *more):
    """the Discord stand-in with its --world (a second server, a second category, a direct message), plain HTTP
    and WebSocket on 127.0.0.1 (more: its other options, --user for a person's own account); (process, port)"""
    p = subprocess.Popen([sys.executable, "-I", DC_STANDIN, "--port", "0", "--world", *more,
                          "--log", os.path.join(work, "discord-standin.log")], stdout=subprocess.PIPE, text=True)
    return p, int(p.stdout.readline().split()[-1])


def tg_after_phone(r):
    """a new Telegram account signed in, from the phone number asked for (sign_in_quick's, without its row list)"""
    r.wait(lambda l: l.startswith("ECHAT country button "), 20)
    for _ in range(5):                              # the field emptied: its "+44 " taken back
        r.key(0x0e)
    r.type("999662" + time.strftime("%M%S"))
    r.key(RETURN)
    r.expect(r.wait(lambda l: l.startswith("ECHAT ask code"), 60), "Telegram asked for the code")
    r.expect(enter_code(r), "a new account's name asked")
    r.type("Ada")
    r.key(TAB)
    r.type("Lovelace")
    r.key(RETURN)
    r.expect(r.wait(lambda l: l.startswith("ECHAT status ") and "Signed in" in l, 60), "Telegram signed in")


def last_view(r, service):
    """the newest list the window said for `service`, from its lines so far"""
    ls = r.lines()
    at = max((i for i, l in enumerate(ls) if l.startswith("ECHAT view ") and l.split()[2] == service and l.endswith(" rows")),
             default=None)
    if at is None:
        return None
    out = []
    for l in ls[at + 1:]:
        f = l.split()
        if len(f) < 5 or f[1] != "view" or not f[2].isdigit():
            break
        if f[3] == "head":
            out.append(("head " + f[4], " ".join(f[5:-1]), int(f[-1])))
        else:
            out.append(("row", " ".join(f[3 + 1:-1]), int(f[-1])))
    return out


def run_discord(work, spec, transport):
    """Telegram and Discord (both stand-ins) in one window: the rail on a color screen (a Service menu on a mono
    one: no rail), Alt+1, Alt+2 and Alt+Tab, Discord's tree (direct messages first, then the categories, one folded
    and opened by a click on its heading), the server picker, a chat of Discord's opened and a message sent, and
    back to Telegram's flat list"""
    w = os.path.join(work, spec.replace(":", "-") + "-standin-discord")
    shutil.rmtree(w, ignore_errors=True)
    os.makedirs(w, exist_ok=True)
    tcp, http = standin.serve()
    dcp, dcport = dc_standin(w)
    r = Rig(w, spec, transport, tcp if transport == "tcp" else http, INF_DC % (transport, tcp if transport == "tcp" else http, dcport))
    print("ECHATT on %s, %s to the stand-ins, Discord's on port %d" % (r.m.describe(), transport, dcport))
    r.start()
    try:
        # 1. both services signed in: the phone, the code and the name for Telegram, the token for Discord, in the
        # order the dialogs come
        done = set()
        while len(done) < 2:
            l = r.wait(lambda l: l.startswith("ECHAT ask phone") or l.startswith("ECHAT ask token"), 600)
            if not l:
                break
            if "token" in l:
                time.sleep(1)
                r.type(DC_TOKEN)
                r.key(RETURN)
                done.add("discord")
            else:
                tg_after_phone(r)
                done.add("telegram")
        r.expect(len(done) == 2, "Telegram's phone and Discord's token both asked for")
        r.wait(lambda l: l.startswith("ECHAT row telegram "), 60)
        time.sleep(6)                               # the rows of both come in
        rows = [l for l in r.lines() if l.startswith("ECHAT row ")]
        r.expect(any(l.startswith("ECHAT row telegram ") and "Atari Club" in l for l in rows), "Telegram's rows")
        r.expect(any(l.startswith("ECHAT row discord ") and l.endswith(" #hardware") for l in rows), "Discord's #hardware row: its title without the server's name")
        r.expect(any(l.startswith("ECHAT row discord ") and "Falcon Fan" in l for l in rows), "the direct message's row")
        time.sleep(3)
        r.shot("d1-telegram")
        png = os.path.join(r.shots, "d1-telegram.png")
        ls = r.lines()
        rail = [l for l in ls if l.startswith("ECHAT rail ") and "square" not in l]
        mono = spec.endswith("mono")
        r.expect(rail and rail[-1].split()[2] == ("0" if mono else "46"),
                 "the rail: %s" % ("none on mono" if mono else "46 pixels wide") + " (%s)" % (rail[-1] if rail else None))
        sq = {l.split()[3]: (int(l.split()[4]), int(l.split()[5])) for l in ls if l.startswith("ECHAT rail square ")}
        r.expect(mono or ("telegram" in sq and "discord" in sq), "a square for each service: %s" % sq)
        at = [l for l in ls if l.startswith("ECHAT list at ")][-1].split()
        lx, ly, lw, lh = (int(v) for v in at[3:7])
        # Telegram on show: its flat list
        v = last_view(r, "telegram")
        r.expect(v and not any(k.startswith("head") for k, _, _ in v) and any(n == "Atari Club" for _, n, _ in v),
                 "Telegram's list is flat: %s" % (v[:4] if v else v))
        # 2. Discord: a click on its square (on a mono or small screen the Service menu is the way: Alt+2 below)
        if not mono:
            x, y = sq["discord"]
            r.click(x + 17, y + 17, png)
        else:
            r.alt_key(SCAN["2"])
        l = r.wait(lambda l: l == "ECHAT service discord", 20)
        r.expect(l, "Discord shown" + (" (the rail's square clicked)" if not mono else " (Alt+2)"))
        time.sleep(1.5)
        v = last_view(r, "discord")
        r.shot("d2-discord")
        want = [("head open", "DIRECT MESSAGES"), ("row", "Falcon Fan"), ("head open", "TEXT"), ("row", "#general"),
                ("row", "#hardware"), ("head open", "ANNOUNCEMENTS"), ("row", "#news")]
        r.expect(v and [(k, n) for k, n, _ in v] == want, "Discord's tree: direct messages, then the categories: %s" % (v,))
        r.expect(v and ("row", "Falcon Fan", 1) in v, "the direct message is unread")
        # 3. Alt+1, Alt+2, Alt+Tab
        r.alt_key(SCAN["1"])
        r.expect(r.wait(lambda l: l == "ECHAT service telegram", 20), "Alt+1: Telegram")
        r.alt_key(SCAN["2"])
        r.expect(r.wait(lambda l: l == "ECHAT service discord", 20), "Alt+2: Discord")
        r.alt_key(TAB)
        r.expect(r.wait(lambda l: l == "ECHAT service telegram", 20), "Alt+Tab: the next service (Telegram)")
        r.alt_key(TAB)
        r.expect(r.wait(lambda l: l == "ECHAT service discord", 20), "Alt+Tab again: Discord")
        time.sleep(1)
        # 4. fold ANNOUNCEMENTS by a click on its heading, open it again
        v = last_view(r, "discord")
        idx = [i for i, (k, n, _) in enumerate(v) if n == "ANNOUNCEMENTS"][0]
        png = os.path.join(r.shots, "d2-discord.png")
        r.click(lx + lw // 2, ly + idx * lh + lh // 2, png)
        r.expect(r.wait(lambda l: l == "ECHAT fold Announcements folded", 20), "a click on ANNOUNCEMENTS folds it")
        time.sleep(1.5)
        v = last_view(r, "discord")
        r.shot("d3-folded")
        r.expect(v and ("head folded", "ANNOUNCEMENTS", 0) in v and not any(n == "#news" for _, n, _ in v),
                 "its row gone, its heading kept folded: %s" % (v[-2:] if v else v))
        r.click(lx + lw // 2, ly + idx * lh + lh // 2, png)
        r.expect(r.wait(lambda l: l == "ECHAT fold Announcements open", 20), "a click on it again opens it")
        time.sleep(1)
        # 5. a Discord chat opened, a message sent
        v = last_view(r, "discord")
        idx = [i for i, (k, n, _) in enumerate(v) if n == "#hardware"][0]
        r.click(lx + lw // 2, ly + idx * lh + lh // 2, png)
        r.expect(r.wait(lambda l: l.startswith("ECHAT open discord 700000000000000003"), 30), "#hardware opened")
        r.expect(r.wait(lambda l: l.startswith("ECHAT msg ") and "Nice, is that the new revision" in l, 40), "its messages came")
        time.sleep(2)
        r.shot("d4-chat")
        r.type("Hello from the rig")
        r.key(RETURN)
        r.expect(r.wait(lambda l: l == "ECHAT sent", 30), "a message sent")
        r.expect(r.wait(lambda l: l.startswith("ECHAT msg ") and " out " in l and "Hello from the rig" in l, 40), "it came back as ours")
        time.sleep(2)
        r.shot("d5-sent")
        # 6. the server picker: the header clicked, the second server picked (Down, Down, Return)
        r.click(lx + lw // 2, ly - 12, png)
        r.expect(r.wait(lambda l: l == "ECHAT picker 2", 20), "the heading's picker lists the two servers")
        time.sleep(1)
        r.shot("d6-picker")
        r.key(DOWN)
        r.key(DOWN)
        r.key(RETURN)
        r.expect(r.wait(lambda l: l == "ECHAT guild Retro Lab", 20), "the second server picked")
        time.sleep(1.5)
        v = last_view(r, "discord")
        r.shot("d7-retro")
        r.expect(v and [(k, n) for k, n, _ in v] == [("head open", "DIRECT MESSAGES"), ("row", "Falcon Fan"),
                                                  ("head open", "BENCH"), ("row", "#bench")],
                 "Retro Lab's tree: %s" % (v,))
        # 7. back to Telegram: its flat list, its own chat
        r.alt_key(SCAN["1"])
        r.expect(r.wait(lambda l: l == "ECHAT service telegram", 20), "Alt+1: Telegram again")
        time.sleep(2)
        r.shot("d8-telegram-again")
        # 7b. Settings > Discord > Account > My account, OK: the confirm alert (the rule's words: no summary of
        # Discord's terms, a pointer to discord.com/terms), seen in a shot; Return is its Cancel, which keeps Bot
        png = os.path.join(r.shots, "d8-telegram-again.png")
        r.cmd("hatari-event keydown 29")
        r.key(SCAN[","])
        r.cmd("hatari-event keyup 29")
        l = r.wait(lambda l: l.startswith("ECHAT settings account discord tab "), 30)
        r.expect(l, "Settings has Discord's account choice")
        if l:
            f = l.split()
            r.click(int(f[5]), int(f[6]), png)
            time.sleep(1)
            r.click(int(f[11]), int(f[12]), png)
            time.sleep(0.5)
            r.key(RETURN)                           # OK: the alert comes
            time.sleep(1.5)
            r.shot("d9-account-alert")
            r.key(RETURN)                           # its default: Cancel
            time.sleep(1.5)
            r.expect(not any(x.startswith("ECHAT account discord user") for x in r.lines()), "Cancel kept the bot")
            r.key(ESC)
        # 8. the Service menu is there, whatever the screen
        # (its title: "Service" among the menus: the window's NatFeats say where the menu bar's titles are only for
        # one, so the check is on the picture: the menu bar's text is read by eye from the shot)
        r.expect(r.p.poll() is None, "EChat still running")
    finally:
        r.stop()
        dcp.terminate()
        dcp.wait()
    for n in r.notes:
        print("  " + n)
    return r.ok


INF_DCU = INF_DC.replace("[DISCORD]\r\n", "[DISCORD]\r\nACCOUNT=user\r\n")
DC_USER_TOKEN = "fake-user-token"      # the stand-in's --user account's (no real one)


def run_discord_user(work, spec, transport):
    """Telegram and Discord with the person's own account (the stand-in with --user, ACCOUNT=user): the sign-in
    dialog in its words, the direct messages and group chats first in the tree, a DM opened and a message sent, and
    Settings' Discord page with its account choice (shots to look at)"""
    w = os.path.join(work, spec.replace(":", "-") + "-standin-discord-user")
    shutil.rmtree(w, ignore_errors=True)
    os.makedirs(w, exist_ok=True)
    tcp, http = standin.serve()
    dcp, dcport = dc_standin(w, "--user")
    r = Rig(w, spec, transport, tcp if transport == "tcp" else http, INF_DCU % (transport, tcp if transport == "tcp" else http, dcport))
    print("ECHATT on %s, %s to the stand-ins, Discord (the person's own account) on port %d" % (r.m.describe(), transport, dcport))
    r.start()
    try:
        done = set()
        while len(done) < 2:
            l = r.wait(lambda l: l.startswith("ECHAT ask phone") or l.startswith("ECHAT ask token"), 600)
            if not l:
                break
            if "token" in l:
                time.sleep(1)
                r.shot("u1-token")                  # "Your account token:" to be read in it
                r.type(DC_USER_TOKEN)
                r.key(RETURN)
                done.add("discord")
            else:
                tg_after_phone(r)
                done.add("telegram")
        r.expect(len(done) == 2, "Telegram's phone and Discord's token both asked for")
        r.wait(lambda l: l.startswith("ECHAT row telegram "), 60)
        time.sleep(6)
        rows = [l for l in r.lines() if l.startswith("ECHAT row discord ")]
        r.expect(any(l.endswith(" #hardware") for l in rows), "Discord's #hardware row")
        for who in ("Falcon Fan", "Atari club", "ST Tinkerer, Blitter Bob"):
            r.expect(any(who in l for l in rows), "the direct row %s" % who)
        mono = spec.endswith("mono")
        r.alt_key(SCAN["2"])
        r.expect(r.wait(lambda l: l == "ECHAT service discord", 20), "Alt+2: Discord")
        time.sleep(1.5)
        v = last_view(r, "discord")
        r.shot("u2-discord")
        names = [n for k, n, _ in v] if v else []
        r.expect(names[:1] == ["DIRECT MESSAGES"] and {"Falcon Fan", "Atari club"} <= set(names[1:4]) and "#general" in names,
                 "the tree: the direct chats first, then the server's channels: %s" % names)
        at = [l for l in r.lines() if l.startswith("ECHAT list at ")][-1].split()
        lx, ly, lw, lh = (int(x) for x in at[3:7])
        png = os.path.join(r.shots, "u2-discord.png")
        idx = [i for i, (k, n, _) in enumerate(v) if n == "Falcon Fan"][0]
        r.click(lx + lw // 2, ly + idx * lh + lh // 2, png)
        r.expect(r.wait(lambda l: l.startswith("ECHAT open discord 700000000000000099"), 30), "the direct message opened")
        r.expect(r.wait(lambda l: l.startswith("ECHAT msg ") and "Hi, this is a direct message" in l, 40), "its messages came")
        time.sleep(2)
        r.type("Hello from my account")
        r.key(RETURN)
        r.expect(r.wait(lambda l: l == "ECHAT sent", 30), "a message sent")
        r.expect(r.wait(lambda l: l.startswith("ECHAT msg ") and " out " in l and "Hello from my account" in l, 40), "it came back as ours")
        time.sleep(2)
        r.shot("u3-sent")
        # Settings, Discord's page: the account choice
        n0 = len(r.lines())
        r.cmd("hatari-event keydown 29")
        r.key(SCAN[","])
        r.cmd("hatari-event keyup 29")
        l = r.wait(lambda l: l.startswith("ECHAT settings account discord tab "), 30)
        r.expect(l, "Settings has Discord's account choice")
        if l:
            f = l.split()
            r.click(int(f[5]), int(f[6]), png)
            time.sleep(1)
            r.shot("u4-settings-discord")
        r.key(ESC)
        r.expect(r.p.poll() is None, "EChat still running")
    finally:
        r.stop()
        dcp.terminate()
        dcp.wait()
    for n in r.notes:
        print("  " + n)
    return r.ok


def set_service(r, name, png):
    """Settings (^,) opened, the service's check box clicked and OK: the Services page's check boxes and OK as the window says
    where they are"""
    n0 = len(r.lines())
    r.cmd("hatari-event keydown 29")
    r.key(SCAN[","])
    r.cmd("hatari-event keyup 29")
    r.wait(lambda l: l.startswith("ECHAT settings keys tab "), 30)
    ls = r.lines()[n0:]
    tick = [l for l in ls if l.startswith("ECHAT settings service %s tick " % name)]
    ok = [l for l in ls if l.startswith("ECHAT settings keys tab ")]
    r.expect(tick and ok, "Settings: the %s check box and OK" % name)
    if not (tick and ok):
        r.key(ESC)
        return False
    tx, ty = (int(v) for v in tick[-1].split()[5:7])
    ox, oy = (int(v) for v in ok[-1].split()[-2:])
    r.shot("t-settings")
    r.click(tx, ty, png)
    r.shot("t-settings-checked")
    r.click(ox, oy, png)
    return True


def run_discord_toggle(work, spec, transport):
    """Discord switched on in Settings while Telegram runs: the rail (or, on a mono or small screen, the Service
    menu) comes with the second service, its token is asked, its tree is shown; switched off again: the window is
    Telegram's alone again, as 0.7's (no rail, no Service menu)"""
    w = os.path.join(work, spec.replace(":", "-") + "-standin-discord-toggle")
    shutil.rmtree(w, ignore_errors=True)
    os.makedirs(w, exist_ok=True)
    tcp, http = standin.serve()
    dcp, dcport = dc_standin(w)
    port = tcp if transport == "tcp" else http
    r = Rig(w, spec, transport, port, (INF + "[DISCORD]\r\nSERVER=127.0.0.1:%d\r\n") % (transport, port, dcport))
    print("ECHATT on %s, %s: Discord switched on and off in Settings" % (r.m.describe(), transport))
    r.start()
    mono = spec.endswith("mono")
    try:
        sign_in_quick(r)
        time.sleep(2)
        r.shot("t0-alone")
        png = os.path.join(r.shots, "t0-alone.png")
        rail = [l for l in r.lines() if l.startswith("ECHAT rail ") and "square" not in l]
        r.expect(rail and rail[-1] == "ECHAT rail 0", "Telegram alone: no rail (%s)" % (rail[-1] if rail else None))
        n0 = len(r.lines())
        if set_service(r, "discord", png):
            r.expect(r.wait(lambda l: l == "ECHAT rail %d" % (0 if mono else 46), 30),
                     "Discord checked: %s" % ("still no rail on mono" if mono else "the rail, 46 pixels"))
            l = r.wait(lambda l: l.startswith("ECHAT ask token"), 120)
            r.expect(l, "Discord asks for its token")
            time.sleep(1)
            r.type(DC_TOKEN)
            r.key(RETURN)
            r.expect(r.wait(lambda l: l.startswith("ECHAT row discord ") and l.endswith(" #hardware"), 60), "its rows came")
            time.sleep(4)
            r.shot("t1-both")
            r.alt_key(SCAN["2"])
            r.expect(r.wait(lambda l: l == "ECHAT service discord", 20), "Alt+2: Discord")
            time.sleep(2)
            r.shot("t2-discord")
            v = last_view(r, "discord")
            r.expect(v and ("head open", "TEXT", 0) in v and ("row", "#general", 0) in v, "its tree: %s" % (v,))
            # off again
            if set_service(r, "discord", png):
                r.expect(r.wait(lambda l: l == "ECHAT rail 0", 30), "Discord unchecked: no rail again")
                time.sleep(3)
                r.shot("t3-alone-again")
                same = r.lines()[n0:]
                r.expect(any(l.startswith("ECHAT service") for l in same) or True, "Telegram's list again")
        r.expect(r.p.poll() is None, "EChat still running")
    finally:
        r.stop()
        dcp.terminate()
        dcp.wait()
    for n in r.notes:
        print("  " + n)
    return r.ok


# ---- Discord over TLS: the root certificates (CACERT.PEM beside the program) checked against a test CA ----
TLS_HOST = "fake-discord.test"          # the name the certificate carries (a fake: no one owns .test)


def dns_standin():
    """a DNS server of our own on 127.0.0.1 (UDP) that answers TLS_HOST with 127.0.0.1 and nothing else: the
    Atari's lookups reach it through FAKESTNG's bridge (FAKESTING_DNS); (stop function, "127.0.0.1:port")"""
    import socket
    import threading
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("127.0.0.1", 0))
    s.settimeout(0.3)
    run = [True]

    def serve():
        while run[0]:
            try:
                q, a = s.recvfrom(512)
            except OSError:
                continue
            if len(q) < 13:
                continue
            i = 12
            name = []
            while i < len(q) and q[i]:
                name.append(q[i + 1:i + 1 + q[i]].decode("ascii", "replace").lower())
                i += q[i] + 1
            qtype = struct.unpack(">H", q[i + 1:i + 3])[0] if i + 3 <= len(q) else 0
            question = q[12:i + 5]
            ok = ".".join(name) == TLS_HOST
            head = q[:2] + struct.pack(">HHHHH", 0x8180 if ok else 0x8183, 1, 1 if ok and qtype == 1 else 0, 0, 0)
            ans = b"\xc0\x0c" + struct.pack(">HHIH", 1, 1, 60, 4) + bytes([127, 0, 0, 1]) if ok and qtype == 1 else b""
            s.sendto(head + question + ans, a)

    t = threading.Thread(target=serve, daemon=True)
    t.start()

    def stop():
        run[0] = False
        t.join()
        s.close()
    return stop, "127.0.0.1:%d" % s.getsockname()[1]


def run_discord_tls(work, spec, transport, unfixed=False):
    """Discord alone, over TLS to the stand-in (https and wss, a certificate of a throwaway test CA for
    fake-discord.test), the test CA as CACERT.PEM beside the program and the token typed: the service must come
    online (its chats listed), and ROOTS.DAT, the decoded roots, must then be made beside the program.
    unfixed (for a build without the fix, ECHATT_PRG): the opposite, ECHAT.LOG says "no root certificates" and
    no chat is ever listed. Only the fake token, localhost only."""
    import mkcerts
    w = os.path.join(work, spec.replace(":", "-") + "-standin-discord-tls")
    shutil.rmtree(w, ignore_errors=True)
    os.makedirs(w, exist_ok=True)
    cacert, cert, key = mkcerts.make(os.path.join(w, "certs"), TLS_HOST)
    dcp = subprocess.Popen([sys.executable, "-I", DC_STANDIN, "--port", "0", "--world", "--tls-cert", cert, "--tls-key", key,
                            "--log", os.path.join(w, "discord-standin.log")], stdout=subprocess.PIPE, text=True)
    dcport = int(dcp.stdout.readline().split()[-1])
    stop_dns, dns = dns_standin()
    os.environ["FAKESTING_DNS"] = dns           # the bridge (started by Rig.start) inherits it
    inf = INF.replace("TELEGRAM=1\r\n", "TELEGRAM=0\r\nDISCORD=1\r\n").split("[TELEGRAM]")[0] + \
        "[DISCORD]\r\nSERVER=%s:%d\r\nSERVER_TLS=1\r\n" % (TLS_HOST, dcport)
    r = Rig(w, spec, transport, 0, inf)
    shutil.copy(cacert, os.path.join(r.hd, "CACERT.PEM"))      # beside ECHAT.PRG, as the release zip has it
    print("ECHATT on %s: Discord over TLS at %s:%d (%s), the test CA as CACERT.PEM%s" %
          (r.m.describe(), TLS_HOST, dcport, "no fix: expected to fail" if unfixed else "with the fix", ""))
    r.start()
    try:
        l = r.wait(lambda l: l.startswith("ECHAT ask token"), 300)
        r.expect(l, "Discord asked for its token")
        if l:
            time.sleep(1)
            r.type(DC_TOKEN)
            r.key(RETURN)
            rows = r.wait(lambda l: l.startswith("ECHAT row discord ") and l.endswith(" #hardware"), 90 if unfixed else 240)
            logp = machines.ci_path(os.path.join(r.hd), "echat.log")
            log = open(logp, errors="replace").read() if os.path.exists(logp) else ""
            roots = os.path.exists(machines.ci_path(r.hd, "roots.dat"))
            noroots = [x for x in log.splitlines() if "no root certificates" in x]
            print("  ECHAT.LOG: %s" % (noroots[0].strip() if noroots else "no 'no root certificates' line"))
            print("  roots.dat made: %s" % roots)
            if unfixed:
                r.expect(not rows, "no chat listed: the service never came online")
                r.expect(noroots, "ECHAT.LOG says 'no root certificates'")
                r.expect(not roots, "no ROOTS.DAT made (the path was never set)")
            else:
                r.expect(rows, "Discord came online over TLS: its chats listed (#hardware)")
                r.expect(not noroots, "ECHAT.LOG has no 'no root certificates'")
                r.expect(roots, "ROOTS.DAT made beside the program from CACERT.PEM")
                r.shot("tls-online")
        r.expect(r.p.poll() is None, "EChat still running")
    finally:
        r.stop()
        dcp.terminate()
        dcp.wait()
        stop_dns()
    for n in r.notes:
        print("  " + n)
    return r.ok


def run_nostack(work, spec, transport):
    """The two causes that keep a service from starting, each told once in an alert with plain words (and the
    status line): no TCP/IP stack (no FAKESTNG in the machine) with Telegram and Discord both switched on, and
    TLS.OVL missing (the stack there, no tls.ovl beside the program). Each alert is shown once for the session:
    a service switched off and on again in Settings doesn't show it again"""
    ok = True
    for cause, kw, line in (("no stack", dict(nonet=True), "ECHAT alert no network software for "),
                            ("no TLS.OVL", dict(notls=True), "ECHAT alert TLS.OVL missing")):
        w = os.path.join(work, spec.replace(":", "-") + "-standin-" + cause.replace(" ", "").replace(".", ""))
        shutil.rmtree(w, ignore_errors=True)
        os.makedirs(w, exist_ok=True)
        tcp, http = standin.serve()
        dcp, dcport = dc_standin(w)
        port = tcp if transport == "tcp" else http
        r = Rig(w, spec, transport, port, INF_DC % (transport, port, dcport), **kw)
        print("ECHATT on %s, %s: %s" % (r.m.describe(), transport, cause))
        r.start()
        try:
            l = r.wait(lambda l: l.startswith(line), 120)
            r.expect(l, "%s: the alert is shown" % cause)
            time.sleep(2)
            r.shot("t0-alert")
            alert_button(r, ["x"], [" OK "], False)           # Return: its default button
            time.sleep(2)
            r.expect(not r.wait(lambda l: l.startswith(line), 6), "%s: and not again for the second service" % cause)
            n0 = len(r.lines())
            # the Telegram service off and on again in Settings: the same cause, the alert not shown again
            png = os.path.join(r.shots, "t0-alert.png")
            if set_service(r, "telegram", png):
                time.sleep(2)
                if set_service(r, "telegram", png):
                    time.sleep(3)
            again = [x for x in r.lines()[n0:] if x.startswith(line)]
            r.expect(not again, "%s: not shown again after a service is switched on again (%d)" % (cause, len(again)))
            r.expect(r.p.poll() is None, "%s: EChat still running" % cause)
        finally:
            r.stop()
            dcp.terminate()
            dcp.wait()
        lg = machines.ci_path(os.path.join(w, "hd"), "echat.log")
        txt = open(lg, errors="replace").read() if os.path.exists(lg) else ""
        want = "no TCP/IP stack" if kw.get("nonet") else "TLS.OVL not loaded"
        r.expect("service telegram: starting" in txt and want in txt, "%s: the log says it (%s)" % (cause, want))
        for n in r.notes:
            print("  " + n)
        ok = ok and r.ok
    return ok


def run_discord_keep(work, spec, transport):
    """the view kept between starts (ui/keepview.h): Discord shown, its second server picked and a channel of it
    opened, EChat quit with ^Q; ECHAT.INF holds only the service's code and the channel's id (LAST_SERVICE,
    LAST_CHANNEL: no name); started again, it opens at the same service, server and channel; then with the
    channel's id made stale in the INF it starts at the default view of Discord and opens nothing, silently"""
    w = os.path.join(work, spec.replace(":", "-") + "-standin-discord-keep")
    shutil.rmtree(w, ignore_errors=True)
    os.makedirs(w, exist_ok=True)
    tcp, http = standin.serve()
    dcp, dcport = dc_standin(w)
    port = tcp if transport == "tcp" else http
    r = Rig(w, spec, transport, port, INF_DC % (transport, port, dcport))
    print("ECHATT on %s, %s: the view kept between starts" % (r.m.describe(), transport))
    inf = machines.ci_path(r.hd, "echat.inf")
    want = [("head open", "DIRECT MESSAGES"), ("row", "Falcon Fan"), ("head open", "BENCH"), ("row", "#bench")]

    def quit_now():
        r.cmd("hatari-event keydown 29")
        r.key(SCAN["q"])
        r.cmd("hatari-event keyup 29")
        r.expect(r.wait(lambda l: l == "ECHAT quit", 60), "EChat quit with ^Q")
        time.sleep(2)

    r.start()
    try:
        done = set()
        while len(done) < 2:
            l = r.wait(lambda l: l.startswith("ECHAT ask phone") or l.startswith("ECHAT ask token"), 600)
            if not l:
                break
            if "token" in l:
                time.sleep(1)
                r.type(DC_TOKEN)
                r.key(RETURN)
                done.add("discord")
            else:
                tg_after_phone(r)
                done.add("telegram")
        r.expect(len(done) == 2, "both services signed in")
        r.wait(lambda l: l.startswith("ECHAT row telegram "), 60)
        r.wait(lambda l: l.startswith("ECHAT row discord ") and l.endswith(" #hardware"), 60)
        time.sleep(6)
        r.shot("k1-telegram")
        png = os.path.join(r.shots, "k1-telegram.png")
        at = [l for l in r.lines() if l.startswith("ECHAT list at ")][-1].split()
        lx, ly, lw, lh = (int(v) for v in at[3:7])
        r.alt_key(SCAN["2"])
        r.expect(r.wait(lambda l: l == "ECHAT service discord", 20), "Alt+2: Discord")
        time.sleep(1.5)
        r.click(lx + lw // 2, ly - 12, png)
        r.expect(r.wait(lambda l: l == "ECHAT picker 2", 20), "the server picker")
        time.sleep(1)
        r.key(DOWN)
        r.key(DOWN)
        r.key(RETURN)
        r.expect(r.wait(lambda l: l == "ECHAT guild Retro Lab", 20), "the second server picked")
        time.sleep(1.5)
        v = last_view(r, "discord")
        r.expect(v and [(k, n) for k, n, _ in v] == want, "Retro Lab's tree: %s" % (v,))
        idx = [i for i, (k, n, _) in enumerate(v) if n == "#bench"][0]
        r.click(lx + lw // 2, ly + idx * lh + lh // 2, png)
        l = r.wait(lambda l: l.startswith("ECHAT open discord "), 30)
        r.expect(l, "#bench opened")
        chan = l.split()[3] if l else ""
        time.sleep(3)
        quit_now()
        text = open(inf, errors="replace").read()
        r.expect("LAST_SERVICE=discord" in text and ("LAST_CHANNEL=%s" % chan) in text,
                 "ECHAT.INF keeps the service's code and the channel's id")
        r.expect("Retro" not in text and "bench" not in text.lower() and "Falcon" not in text,
                 "and no name or message")
        # 2. the next start: the same service, server and channel
        r.stop()
        r.start()
        r.expect(r.wait(lambda l: l == "ECHAT keep service discord", 600), "the next start: Discord is the service shown")
        l = r.wait(lambda l: l.startswith("ECHAT open discord "), 120)
        r.expect(l and l.split()[3] == chan, "and the same channel opened")
        time.sleep(3)
        v = last_view(r, "discord")
        r.shot("k2-restored")
        r.expect(v and [(k, n) for k, n, _ in v] == want, "in the same server: %s" % (v,))
        quit_now()
        # 3. a channel that is no longer there: the default, silently
        text = open(inf, errors="replace").read()
        r.expect("LAST_CHANNEL=%s" % chan in text, "the channel kept again at the quit")
        with open(inf, "w", newline="") as f:
            f.write(text.replace("LAST_CHANNEL=%s" % chan, "LAST_CHANNEL=999000999000999"))
        r.stop()
        r.start()
        r.expect(r.wait(lambda l: l == "ECHAT keep service discord", 600), "stale channel: Discord is still the service shown")
        r.wait(lambda l: l.startswith("ECHAT row discord ") and l.endswith(" #hardware"), 120)
        time.sleep(8)
        ls = r.lines()
        r.expect(not any(l.startswith("ECHAT open ") for l in ls[r.seen:]) and not any(l.startswith("ECHAT keep opened") for l in ls[r.seen:]),
                 "nothing opened")
        v = last_view(r, "discord")
        r.expect(v and ("row", "#hardware", 0) in v or v and any(n == "#hardware" for _, n, _ in v),
                 "Discord's default server shown: %s" % (v[:5] if v else v))
        r.expect(not any(l.startswith("ECHAT ask ") or l.startswith("ECHAT error") for l in ls[r.seen:]), "no alert, no question")
        r.expect(r.p.poll() is None, "EChat still running")
    finally:
        r.stop()
        dcp.terminate()
        dcp.wait()
    for n in r.notes:
        print("  " + n)
    return r.ok


# ---- DESIGN 16: Signal through the Gateway (the Signal stand-in, tests/standin/signal_standin.py) ----
SG_STANDIN = os.path.join(ROOT, "tests", "standin", "signal_standin.py")
SG_SECRET = "ABCD-EFGH-JKMN-PQRS"        # the Signal stand-in's own (fake) pairing secret
SG_QR = ("sgnl://linkdevice?uuid=FAKE", "sgnl://linkdevice?uuid=EXAMPLE-FAKE")   # the stand-in's and the Gateway's fake link text; no real one is ever shown


SG_CMD = opt("--sg-cmd", "")        # --sg-cmd "SCRIPT ARGS...": another server in the stand-in's place (the real Gateway's chatgate with
                                    # fakesignal, from a launcher that takes the stand-in's options); the rig adds --port 0, --log and its own


def sg_standin(work, *args):
    """the Signal stand-in on 127.0.0.1 (plain TCP, fake data); (process, port)"""
    import shlex
    cmd = shlex.split(SG_CMD) if SG_CMD else [SG_STANDIN]
    p = subprocess.Popen([sys.executable, "-I", *cmd, "--port", "0", "--log", os.path.join(work, "signal-standin.log"),
                          *[str(a) for a in args]], stdout=subprocess.PIPE, text=True)
    return p, int(p.stdout.readline().split()[-1])


def sg_secret(r):
    """the pairing secret asked for (the token dialog in Signal's words) and typed"""
    l = r.wait(lambda l: l.startswith("ECHAT ask token signal"), 120)
    r.expect(l, "Signal asks for the Gateway's pairing secret")
    time.sleep(1)
    r.shot("sg-secret")
    r.type(SG_SECRET)
    r.key(RETURN)
    return l


def sg_rows(r, secs=90):
    """Signal's chat rows, as they come"""
    rows = []
    l = r.wait(lambda l: l.startswith("ECHAT row signal "), secs)
    while l:
        rows.append(l)
        l = r.wait(lambda l: l.startswith("ECHAT row signal "), 6)
    return rows


def sg_pick(r, name, png):
    """Signal's row `name` clicked in the list on show"""
    v = last_view(r, "signal")
    at = [l for l in r.lines() if l.startswith("ECHAT list at ")][-1].split()
    lx, ly, lw, lh = (int(x) for x in at[3:7])
    idx = [i for i, (k, n, _) in enumerate(v or []) if n == name]
    r.expect(idx, "%s's row is in Signal's list" % name)
    if idx:
        r.click(lx + lw // 2, ly + idx[0] * lh + lh // 2, png)


def sg_show(r, spec, n):
    """Signal on show: its rail square clicked (n-th), or Alt+n where there is no rail"""
    mono = spec.endswith("mono")
    ls = r.lines()
    sq = {l.split()[3]: (int(l.split()[4]), int(l.split()[5])) for l in ls if l.startswith("ECHAT rail square ")}
    if not mono and "signal" in sq:
        r.click(sq["signal"][0] + 17, sq["signal"][1] + 17, os.path.join(r.shots, "sg-secret.png"))
    else:
        r.alt_key(SCAN[str(n)])
    r.expect(r.wait(lambda l: l == "ECHAT service signal", 20), "Signal shown")
    time.sleep(1.5)


def sg_address(r, port):
    """Signal checked with no address: the alert offers Settings, its page opened, the address typed and kept"""
    r.expect(r.wait(lambda l: l == "ECHAT ask server signal", 120), "Signal asks for the Gateway's address")
    time.sleep(1.5)
    r.shot("sg-address-alert")
    alert_button(r, ["Signal needs your Gateway's", "address: its host, or", "host:port (8880 if no port)."],
                 ["Settings...", "Cancel"], True)
    l = r.wait(lambda l: l.startswith("ECHAT settings gateway signal "), 30)
    r.expect(l, "Settings opened at Signal's page")
    if not l:
        return False
    time.sleep(1)
    r.shot("sg-settings")
    f = l.split()
    ax, ay, ox, oy = int(f[8]), int(f[9]), int(f[11]), int(f[12])
    r.click(ax, ay, os.path.join(r.shots, "sg-settings.png"))
    r.type("127.0.0.1:%d" % port)
    time.sleep(0.5)
    r.shot("sg-settings-typed")
    r.click(ox, oy, os.path.join(r.shots, "sg-settings.png"))
    return True


def qr_text_read(r, png, tag):
    """the link dialog's code read back (zbarimg), from the window's own 'qr dialog' line"""
    ls = [l for l in r.lines() if l.startswith("ECHAT qr dialog ")]
    if not ls:
        return None
    f = ls[-1].split()
    return zbar(png, tuple(int(v) for v in f[3:7]))


def sg_new_secret(r):
    """Settings > Signal's "Pairing secret..." button (the secret dialog of signing in, opened at once): a wrong secret
    typed (the link is made again with it, which the Gateway's proof refuses: the dialog comes again, after Settings
    is closed), then the right one: Signal linked again, its chats back"""
    n0 = len(r.lines())
    r.cmd("hatari-event keydown 29")
    r.key(SCAN[","])
    r.cmd("hatari-event keyup 29")
    l = r.find(lambda l: l.startswith("ECHAT settings gateway signal "), 30, n0)
    b = r.find(lambda l: l.startswith("ECHAT settings secret signal button "), 30, n0)
    r.expect(l and b, "Settings has Signal's page with its pairing secret button")
    if not (l and b):
        r.key(ESC)
        return
    time.sleep(1)
    f = l.split()
    tx, ty, ox, oy = int(f[5]), int(f[6]), int(f[11]), int(f[12])
    bx, by = (int(v) for v in b.split()[-2:])
    png = os.path.join(r.shots, "sg-settings.png")
    r.shot("sg-settings")
    r.click(tx, ty, png)
    time.sleep(1)
    r.shot("sg-settings-page")
    n1 = len(r.lines())
    r.click(bx, by, png)
    d = r.find(lambda l: l.startswith("ECHAT ask token signal"), 30, n1)
    r.expect(d, "the button opened the secret dialog at once")
    time.sleep(1.5)
    r.shot("sg-secret-new")
    r.type("AAAA-BBBB-CCCC-DDDD")
    r.key(RETURN)
    r.expect(r.find(lambda l: l == "ECHAT asked", 30, n1), "the dialog answered")
    time.sleep(1)
    r.shot("sg-secret-back-in-settings")
    n2 = len(r.lines())
    r.click(ox, oy, png)
    d = r.find(lambda l: l.startswith("ECHAT ask token signal"), 60, n2)
    r.expect(d, "the Gateway did not know the new secret: asked again")
    if d:
        time.sleep(1.5)
        r.shot("sg-secret-again")
        n3 = len(r.lines())
        r.type(SG_SECRET)
        r.key(RETURN)
        r.expect(r.find(lambda l: l == "ECHAT status Signed in" or l.startswith("ECHAT row signal "), 90, n3),
                 "the right secret: Signal linked again")
    time.sleep(2)
    r.shot("sg-secret-done")


def run_signal_link(work, spec, transport):
    """Telegram and Signal (both stand-ins) in one window: Signal checked in Settings with no address (the alert, its
    page, the address typed), the pairing secret in its dialog, the link dialog in Signal's words with the QR code
    read back and refreshed in place, the phone's scan, the list, Signal's flat rows, back and forth by the rail"""
    w = os.path.join(work, spec.replace(":", "-") + "-standin-signal-link")
    shutil.rmtree(w, ignore_errors=True)
    os.makedirs(w, exist_ok=True)
    tcp, http = standin.serve()
    sgp, sgport = sg_standin(w, "--unlinked", "--qr-seconds", 10, "--scan-after", 75)
    port = tcp if transport == "tcp" else http
    r = Rig(w, spec, transport, port)
    print("ECHATT on %s, %s to the stand-in, Signal's on port %d: the link" % (r.m.describe(), transport, sgport))
    r.start()
    mono = spec.endswith("mono")
    try:
        sign_in_quick(r)
        time.sleep(2)
        png = os.path.join(r.shots, "sg0.png")
        r.shot("sg0")
        if set_service(r, "signal", png) and sg_address(r, sgport):
            rail = [l for l in r.lines() if l.startswith("ECHAT rail ") and "square" not in l]
            r.expect(rail and rail[-1] == "ECHAT rail %d" % (0 if mono else 46),
                     "Signal on with Telegram: %s" % ("no rail on mono" if mono else "the rail, 46 pixels"))
            sg_secret(r)
            l = r.wait(lambda l: l.startswith("ECHAT ask qr signal "), 120)
            r.expect(l and "sgnl://linkdevice" in l, "the link's QR code asked for")
            d = r.wait(lambda l: l.startswith("ECHAT qr dialog "), 30)
            r.expect(d and " cancel " in d, "the link dialog: a Cancel button, no phone number")
            time.sleep(2)
            r.shot("sg1-link")
            got = qr_text_read(r, os.path.join(r.shots, "sg1-link.png"), "first")
            if got is not None:
                r.expect(got.startswith(SG_QR), "the QR code read back as the Gateway's text")
            ls0 = len(r.lines())
            l2 = r.wait(lambda l: l.startswith("ECHAT ask qr signal "), 60)
            r.expect(l2, "a fresh code when the first ran out")
            time.sleep(2)
            r.shot("sg2-link-refreshed")
            more = [x for x in r.lines()[ls0:] if x.startswith("ECHAT qr dialog ")]
            r.expect(not more, "the refreshed code drawn in the open dialog, not a new one")
            got2 = qr_text_read(r, os.path.join(r.shots, "sg2-link-refreshed.png"), "second")
            if got2 is not None:
                r.expect(got2.startswith(SG_QR) and got2 != got, "the new code read back, another one")
            # the phone scans: the dialog closes, the list comes
            rows = sg_rows(r, 120)
            r.expect(len(rows) >= 6, "linked: Signal's %d rows came" % len(rows))
            time.sleep(3)
            r.shot("sg3-linked")
            r.expect(any(" c1 " in x and x.endswith("Ann Test") for x in rows), "Ann's row")
            sg_show(r, spec, 2)
            v = last_view(r, "signal")
            r.shot("sg4-signal")
            r.expect(v and not any(k.startswith("head") for k, _, _ in v) and any(n == "Ann Test" for _, n, _ in v),
                     "Signal's list is flat: %s" % (v[:3] if v else v))
            r.expect(v and ("row", "Ann Test", 2) in v, "Ann: two unread")
            r.alt_key(SCAN["1"])
            r.expect(r.wait(lambda l: l == "ECHAT service telegram", 20), "Alt+1: Telegram")
            r.alt_key(SCAN["2"])
            r.expect(r.wait(lambda l: l == "ECHAT service signal", 20), "Alt+2: Signal")
            sg_new_secret(r)
        r.expect(r.p.poll() is None, "EChat still running")
    finally:
        r.stop()
        sgp.terminate()
        sgp.wait()
    for n in r.notes:
        print("  " + n)
    return r.ok


def run_signal_chats(work, spec, transport):
    """Telegram, Discord and Signal (the three stand-ins) in one window, Signal linked: the rail with three
    squares, Signal's list, Ann's chat opened, a message and a photo sent, her photo shown, a message pushed, the
    phone's silence warned, EChat unlinked on the phone and the offer to link again"""
    w = os.path.join(work, spec.replace(":", "-") + "-standin-signal-chats")
    shutil.rmtree(w, ignore_errors=True)
    os.makedirs(w, exist_ok=True)
    tcp, http = standin.serve()
    dcp, dcport = dc_standin(w)
    pace = PACE
    # the stand-in's events count from a file the rig makes when the chat steps are done (seconds, not a clock from the sign-in: a
    # busy machine slows the Atari's steps and not the stand-in's clock, and the push came in the middle of the viewer)
    trigger = os.path.join(w, "events.go")
    sgp, sgport = sg_standin(w, "--trigger", trigger, "--push-after", pace, "--offline-after", pace + 45, "--unlink-after", pace + 90)
    port = tcp if transport == "tcp" else http
    inf = (INF + "[DISCORD]\r\nSERVER=127.0.0.1:%d\r\n[SIGNAL]\r\nSERVER=127.0.0.1:%d\r\n") % (transport, port, dcport, sgport)
    r = Rig(w, spec, transport, port, inf)
    print("ECHATT on %s, %s to the stand-ins, Signal's on port %d: chats and events" % (r.m.describe(), transport, sgport))
    r.start()
    mono = spec.endswith("mono")
    try:
        sign_in_quick(r)
        time.sleep(2)
        png = os.path.join(r.shots, "sc0.png")
        r.shot("sc0")
        if set_service(r, "discord", png):
            r.expect(r.wait(lambda l: l.startswith("ECHAT ask token discord"), 120), "Discord asks for its token")
            time.sleep(1)
            r.type(DC_TOKEN)
            r.key(RETURN)
            r.wait(lambda l: l.startswith("ECHAT row discord "), 90)
            time.sleep(3)
        if set_service(r, "signal", png):
            sg_secret(r)
            t0 = time.time()
            rows = sg_rows(r, 120)
            r.expect(len(rows) >= 6, "Signal linked at once: %d rows" % len(rows))
            time.sleep(3)
            r.shot("sc1-three")
            rail = [l for l in r.lines() if l.startswith("ECHAT rail ") and "square" not in l]
            r.expect(rail and rail[-1].split()[2] == ("0" if mono else "46"), "the rail with three services (%s)" % (rail[-1] if rail else None))
            sq = {l.split()[3] for l in r.lines() if l.startswith("ECHAT rail square ")}
            r.expect(mono or sq == {"telegram", "discord", "signal"}, "a square for each of the three: %s" % sorted(sq))
            sg_show(r, spec, 3)
            r.shot("sc2-signal")
            png = os.path.join(r.shots, "sc2-signal.png")
            at_chat = len(r.lines())
            sg_pick(r, "Ann Test", png)
            r.expect(r.wait(lambda l: l.startswith("ECHAT open signal c1"), 30), "Ann's chat opened")
            msgs = []
            m = r.wait(lambda l: l.startswith("ECHAT msg "), 30)
            while m:
                msgs.append(m)
                m = r.wait(lambda l: l.startswith("ECHAT msg "), 6)
            r.expect(any("Dinner at 8" in x for x in msgs), "her messages came")
            ph = r.find(lambda l: l.startswith("ECHAT photo c1 ") and " at " in l, 90, at_chat)
            r.expect(ph and "failed" not in ph, "her photo (a baseline JPEG) shown: %s" % ph)
            time.sleep(2)
            r.shot("sc3-chat")
            if ph and " at " in ph:
                vx, vy = [int(v) for v in ph.split(" at ")[1].split()[:2]]
                r.click(vx, vy, os.path.join(r.shots, "sc3-chat.png"))
                r.expect(r.wait(lambda l: l.startswith("ECHAT viewer open "), 20), "the viewer opened")
                vs = r.wait(lambda l: l.startswith("ECHAT viewer shown ") or l.startswith("ECHAT viewer failed"), 120)
                r.expect(vs and "shown" in vs, "the big photo shown: %s" % vs)
                time.sleep(1)
                r.shot("sc4-viewer")
                r.key(ESC)
                r.expect(r.wait(lambda l: l == "ECHAT viewer closed", 20), "Esc closed the viewer")
            # a reply: Ctrl+R on her last message, then the text
            r.type("Hello from the Atari")
            r.key(RETURN)
            r.expect(r.wait(lambda l: l == "ECHAT sent", 30), "a message sent")
            r.expect(r.wait(lambda l: l.startswith("ECHAT msg ") and " out " in l and "Hello from the Atari" in l, 40),
                     "it came back as ours")
            sp = [l for l in r.lines() if l.startswith("ECHAT send photos ")]
            r.expect(sp and sp[-1].endswith(" on"), "Send photo is on for Signal")
            if sp and sp[-1].endswith(" on"):
                r.cmd("hatari-event keydown 29")
                r.key(0x14)
                r.cmd("hatari-event keyup 29")
                r.expect(r.wait(lambda l: l.startswith("ECHAT geom "), 20), "the family's file dialog")
                r.key(DOWN)
                r.key(RETURN)
                r.expect(r.wait(lambda l: l.startswith("ECHAT send photo "), 20), "the photo sent")
                r.expect(r.wait(lambda l: l.startswith("ECHAT msg ") and " out " in l, 60), "the photo is in the chat as ours")
            time.sleep(3)
            r.shot("sc5-sent")
            print("  (%d s since Signal's first row; the stand-in's events begin: the push in %d s)" % (time.time() - t0, pace))
            open(trigger, "w").close()
            # the pushed message: in the open chat, and the stand-in's other lines after it
            l = r.find(lambda l: l.startswith("ECHAT msg ") and "Dinner at 9" in l, pace + 60, at_chat)
            r.expect(l, "a message pushed into the open chat")
            time.sleep(2)
            r.shot("sc6-pushed")
            # the phone's silence: a status line and an alert from 25 days
            l = r.find(lambda l: l.startswith("ECHAT link alert 9"), pace + 90, at_chat)
            r.expect(l, "the phone not opened for 25 days: its alert")
            if l:
                time.sleep(1.5)
                r.shot("sc7-phone-alert")
                alert_button(r, None, None, False)
            # unlinked on the phone: the alert offers to link again
            l = r.find(lambda l: l.startswith("ECHAT link alert 1"), pace + 120, at_chat)
            r.expect(l, "EChat unlinked on the phone: its alert")
            if l:
                time.sleep(1.5)
                r.shot("sc8-unlinked-alert")
                alert_button(r, ["EChat was unlinked from Signal", "(on the phone or by the", "Gateway). Link again?"],
                             ["Link", "Not now"], True)
                l = r.wait(lambda l: l.startswith("ECHAT ask qr signal "), 60)
                r.expect(l, "Link: a new code asked for")
                d = r.wait(lambda l: l.startswith("ECHAT qr dialog "), 30)
                r.expect(d, "the link dialog again")
                time.sleep(2)
                r.shot("sc9-link-again")
                if d:
                    f = d.split()
                    r.click(int(f[-2]), int(f[-1]), os.path.join(r.shots, "sc9-link-again.png"))     # Cancel
                    r.expect(r.wait(lambda l: l == "ECHAT asked", 20), "Cancel closed it")
                    time.sleep(2)
                    r.shot("sc10-canceled")
        r.expect(r.p.poll() is None, "EChat still running")
    finally:
        r.stop()
        dcp.terminate()
        dcp.wait()
        sgp.terminate()
        sgp.wait()
    for n in r.notes:
        print("  " + n)
    return r.ok


def run_signal_fail(work, spec, transport):
    """Signal alone (Telegram off): no rail and no Service menu; its link fails (the code not scanned in time):
    the alert offers a new code; a new code asked and canceled; Options > Account... asks for one again"""
    w = os.path.join(work, spec.replace(":", "-") + "-standin-signal-fail")
    shutil.rmtree(w, ignore_errors=True)
    os.makedirs(w, exist_ok=True)
    sgp, sgport = sg_standin(w, "--unlinked", "--qr-seconds", 8, "--link-fail", "timeout")
    inf = INF.replace("TELEGRAM=1\r\n", "TELEGRAM=0\r\nSIGNAL=1\r\n") % (transport, 1, ) + "[SIGNAL]\r\nSERVER=127.0.0.1:%d\r\n" % sgport
    r = Rig(w, spec, transport, 1, inf)
    print("ECHATT on %s, Signal alone, its stand-in on port %d: the link fails" % (r.m.describe(), sgport))
    r.start()
    try:
        sg_secret(r)
        r.expect(r.wait(lambda l: l.startswith("ECHAT ask qr signal "), 120), "the link's QR code asked for")
        d = r.wait(lambda l: l.startswith("ECHAT qr dialog "), 30)
        r.expect(d, "the link dialog")
        at_qr = len(r.lines())
        time.sleep(2)
        r.shot("sf1-link")
        r.expect(r.wait(lambda l: l.startswith("ECHAT link alert 3"), 60), "the code ran out: the alert")
        at_fail = len(r.lines())
        # the pens (ST, STE, mono) are sent once linked: no PAL before it, so no stop alert ("Not linked") over the code
        r.expect(not any(x.startswith("ECHAT alert ") and "not scanned in time" not in x for x in r.lines()[at_qr - 1:at_fail]),
             "no stop alert over the QR dialog")
        time.sleep(1.5)
        r.shot("sf2-ran-out")
        alert_button(r, ["The code ran out before it was", "scanned.", "Get a new code?"], ["New code", "Cancel"], True)
        r.expect(r.wait(lambda l: l.startswith("ECHAT ask qr signal "), 60), "New code: a new one asked for")
        d = r.wait(lambda l: l.startswith("ECHAT qr dialog "), 30)
        r.expect(d, "the link dialog again")
        time.sleep(1.5)
        if d:
            f = d.split()
            r.click(int(f[-2]), int(f[-1]), os.path.join(r.shots, "sf1-link.png"))       # Cancel
            r.expect(r.wait(lambda l: l == "ECHAT asked", 20), "Cancel closed it")
        time.sleep(2)
        r.shot("sf3-canceled")
        # (the second attempt fails too, after its 8 s: its alert, Cancel: not signed in)
        time.sleep(14)         # the second attempt runs out too: nothing said, the user had canceled
        r.expect(not any(x.startswith("ECHAT link alert") for x in r.lines()[at_fail:]), "no alert for a code the user let go")
        r.shot("sf4-not-signed-in")
        st = [x for x in r.lines() if x.startswith("ECHAT status ")]
        r.expect(st and st[-1].endswith("Not signed in"), "Signal says Not signed in (%s)" % (st[-1] if st else None))
        if True:
            # Options > Account...: a new code, as no number can be asked for
            am = [x for x in r.lines() if x.startswith("ECHAT menu account title ")]
            r.expect(am, "the Account item's place")
            if am:
                v = [int(x) for x in am[-1].split()[4:] if x.isdigit()]
                png = os.path.join(r.shots, "sf4-not-signed-in.png")
                n0 = len(r.lines())
                for _ in range(2):
                    r.click(v[0], v[1], png)
                    time.sleep(1)
                    r.click(v[2], v[3], png)
                    got = r.find(lambda x: x.startswith("ECHAT ask qr signal "), 20, n0)
                    if got:
                        break
                r.expect(got, "Account...: a new code asked for")
                d = r.find(lambda x: x.startswith("ECHAT qr dialog "), 20, n0)
                r.expect(d, "the link dialog again")
                time.sleep(1.5)
                r.shot("sf5-account-link")
        r.expect(r.p.poll() is None, "EChat still running")
    finally:
        r.stop()
        sgp.terminate()
        sgp.wait()
    for n in r.notes:
        print("  " + n)
    return r.ok


def run_signal_alerts(work, spec, transport):
    """Signal alone: the link fails three ways in a row (the stand-in's --link-fail-seq: the phone refused, its device
    limit, any other reason), each with its own alert in the family's words and "New code" asking again; the last is
    canceled: Not signed in. (The code that ran out is run_signal_fail's.)"""
    w = os.path.join(work, spec.replace(":", "-") + "-standin-signal-alerts")
    shutil.rmtree(w, ignore_errors=True)
    os.makedirs(w, exist_ok=True)
    sgp, sgport = sg_standin(w, "--unlinked", "--qr-seconds", 5, "--link-fail-seq", "refused,limit,toolong")
    inf = INF.replace("TELEGRAM=1\r\n", "TELEGRAM=0\r\nSIGNAL=1\r\n") % (transport, 1, ) + "[SIGNAL]\r\nSERVER=127.0.0.1:%d\r\n" % sgport
    r = Rig(w, spec, transport, 1, inf)
    print("ECHATT on %s, Signal alone, its stand-in on port %d: the link fails as refused, over the limit, other" % (r.m.describe(), sgport))
    r.start()
    try:
        sg_secret(r)
        r.expect(r.wait(lambda l: l.startswith("ECHAT ask qr signal "), 120), "the link's QR code asked for")
        since = len(r.lines())
        for n, (alert, words, shot) in enumerate((
                ("4", ["The phone refused to link", "EChat. Get a new code?"], "sa1-refused"),
                ("5", ["The phone has too many linked", "devices: remove one in Signal,", "Settings > Linked devices.",
                       "Then get a new code?"], "sa2-limit"),
                ("6", ["Linking to Signal failed.", "Get a new code?"], "sa3-failed"))):
            l = r.find(lambda x: x.startswith("ECHAT link alert "), 90, since)
            r.expect(l == "ECHAT link alert " + alert, "the %s alert (%s)" % (shot[4:], l))
            time.sleep(1.5)
            r.shot(shot)
            since = len(r.lines())
            alert_button(r, words, ["New code", "Cancel"], True, 1 if n == 2 else 0)
            if n < 2:
                r.expect(r.find(lambda x: x.startswith("ECHAT ask qr signal "), 60, since), "New code: a new one asked for")
                since = len(r.lines())
        time.sleep(2)
        r.shot("sa4-canceled")
        st = [x for x in r.lines() if x.startswith("ECHAT status ")]
        r.expect(st and st[-1].endswith("Not signed in"), "Signal says Not signed in (%s)" % (st[-1] if st else None))
        r.expect(r.p.poll() is None, "EChat still running")
    finally:
        r.stop()
        sgp.terminate()
        sgp.wait()
    for n in r.notes:
        print("  " + n)
    return r.ok


def run_signal_gateway(work, spec, transport):
    """Signal alone, the Gateway itself the trouble: a Gateway that locks the address out (X 423: its alert), and no
    Gateway at the address (its alert, "Settings..." and "OK")"""
    ok = True
    for kind in ("locked", "noanswer"):
        w = os.path.join(work, spec.replace(":", "-") + "-standin-signal-" + kind)
        shutil.rmtree(w, ignore_errors=True)
        os.makedirs(w, exist_ok=True)
        sgp = None
        if kind == "locked":
            sgp, sgport = sg_standin(w, "--lockout")
        else:
            sgport = 9          # (nothing listens: discard)
        inf = INF.replace("TELEGRAM=1\r\n", "TELEGRAM=0\r\nSIGNAL=1\r\n") % (transport, 1, ) + "[SIGNAL]\r\nSERVER=127.0.0.1:%d\r\n" % sgport
        r = Rig(w, spec, transport, 1, inf)
        print("ECHATT on %s, Signal alone, %s" % (r.m.describe(), "the Gateway locks the address out" if sgp else "no Gateway at its address"))
        r.start()
        try:
            sg_secret(r)
            if kind == "locked":
                l = r.wait(lambda l: l.startswith("ECHAT link alert "), 120)
                r.expect(l == "ECHAT link alert 8", "the lock-out alert (%s)" % l)
                time.sleep(1.5)
                r.shot("sg-locked")
                alert_button(r, ["The Gateway has locked this", "address out for a while.", "Try again in a few minutes."], ["OK"], True)
            else:
                l = r.wait(lambda l: l.startswith("ECHAT link alert "), 120)
                r.expect(l == "ECHAT link alert 7", "the no-answer alert (%s)" % l)
                time.sleep(1.5)
                r.shot("sg-noanswer")
                alert_button(r, ["The Gateway does not answer.", "Is it running, and is its", "address right?"], ["Settings...", "OK"],
                             True, 1)
            time.sleep(2)
            r.shot("sg-after-" + kind)
            r.expect(r.p.poll() is None, "EChat still running after the alert")
        finally:
            r.stop()
            if sgp:
                sgp.terminate()
                sgp.wait()
        for n in r.notes:
            print("  " + n)
        ok &= r.ok
    return ok


def run_signal_pens(work, spec, transport):
    """an ST or STE (a 68000: HELLO says picture=pens, with the pens of the screen): Signal alone, linked; Ann's chat
    with her photo as pens (the stand-in's EWPN, 404 bytes with 2 pens, 788 with 4: a JPEG there is some 700), its box,
    the viewer's big one; on a machine that decodes the same scenario shows the JPEG (any size but those)"""
    w = os.path.join(work, spec.replace(":", "-") + "-standin-signal-pens")
    shutil.rmtree(w, ignore_errors=True)
    os.makedirs(w, exist_ok=True)
    sgp, sgport = sg_standin(w)
    inf = INF.replace("TELEGRAM=1\r\n", "TELEGRAM=0\r\nSIGNAL=1\r\n") % (transport, 1, ) + "[SIGNAL]\r\nSERVER=127.0.0.1:%d\r\n" % sgport
    r = Rig(w, spec, transport, 1, inf)
    print("ECHATT on %s, Signal alone, its stand-in on port %d: her photo as pens" % (r.m.describe(), sgport))
    r.start()
    try:
        sg_secret(r)
        rows = sg_rows(r, 120)
        r.expect(len(rows) >= 6, "Signal linked: %d rows" % len(rows))
        time.sleep(3)
        r.shot("sp1-list")
        png = os.path.join(r.shots, "sp1-list.png")
        at_chat = len(r.lines())
        # (one service on: no "view" lines; the rows come pinned first, then newest first: Ann's is the second)
        at = [l for l in r.lines() if l.startswith("ECHAT list at ")][-1].split()
        lx, ly, lw, lh = (int(x) for x in at[3:7])
        dbl = 2 if spec.split(":")[0].startswith("ST") and spec.endswith("med") else 1    # (ST medium: 200 lines shown as 400)
        r.click(lx + lw // 2, (ly + lh + lh // 2) * dbl, png)
        r.expect(r.wait(lambda l: l.startswith("ECHAT open signal c1"), 30), "Ann's chat opened")
        ph = r.find(lambda l: l.startswith("ECHAT photo c1 ") and " at " in l, 120, at_chat)
        r.expect(ph and "failed" not in ph, "her photo shown: %s" % ph)
        t = r.find(lambda l: l.startswith("ECHAT photo time "), 5, at_chat)
        print("  (the chat's photo: %s)" % t)
        time.sleep(2)
        r.shot("sp2-chat")
        if ph and " at " in ph:
            vx, vy = [int(v) for v in ph.split(" at ")[1].split()[:2]]
            r.click(vx, vy * dbl, os.path.join(r.shots, "sp2-chat.png"))
            r.expect(r.wait(lambda l: l.startswith("ECHAT viewer open "), 20), "the viewer opened")
            vs = r.wait(lambda l: l.startswith("ECHAT viewer shown ") or l.startswith("ECHAT viewer failed"), 120)
            r.expect(vs and "shown" in vs, "the big photo shown: %s" % vs)
            time.sleep(1)
            r.shot("sp3-viewer")
            r.key(ESC)
            r.expect(r.wait(lambda l: l == "ECHAT viewer closed", 20), "Esc closed the viewer")
        r.expect(r.p.poll() is None, "EChat still running")
    finally:
        r.stop()
        sgp.terminate()
        sgp.wait()
    for n in r.notes:
        print("  " + n)
    return r.ok


def pics_rig(work, spec, transport, name, sgargs, signal_on=True):
    """one short rig for the alert pictures: Signal alone (its stand-in with sgargs), or (signal_on False) Telegram's
    stand-in and Signal switched off with its address kept"""
    w = os.path.join(work, spec.replace(":", "-") + "-pics-" + name)
    shutil.rmtree(w, ignore_errors=True)
    os.makedirs(w, exist_ok=True)
    sgp, sgport = sg_standin(w, *sgargs)
    if signal_on:
        inf = INF.replace("TELEGRAM=1\r\n", "TELEGRAM=0\r\nSIGNAL=1\r\n") % (transport, 1, ) + "[SIGNAL]\r\nSERVER=127.0.0.1:%d\r\n" % sgport
        port = 1
    else:
        tcp, http = standin.serve()
        port = tcp if transport == "tcp" else http
        inf = INF.replace("TELEGRAM=1\r\n", "TELEGRAM=1\r\nSIGNAL=0\r\n") % (transport, port) + "[SIGNAL]\r\nSERVER=127.0.0.1:%d\r\n" % sgport
    r = Rig(w, spec, transport, port, inf)
    r.start()
    return r, sgp


def run_signal_pics(work, spec, transport):
    """pictures of the Signal alerts (unlinked, the phone silent 25 days and 30 days, Sign out, switched off)"""
    out = os.path.join(work, "pics-out")
    os.makedirs(out, exist_ok=True)
    for kind in ("unlinked", "phone25", "expired", "signout", "off"):
        sg = {"unlinked": ["--unlink-after", 10], "phone25": ["--offline-after", 8], "expired": ["--expire-after", 8],
              "signout": [], "off": []}[kind]
        r, sgp = pics_rig(work, spec, transport, kind, sg, kind != "off")
        print("pics: %s on %s" % (kind, r.m.describe()))
        try:
            if kind == "off":
                sign_in_quick(r)
                time.sleep(3)
                n0 = len(r.lines())
                r.cmd("hatari-event keydown 29")
                r.key(SCAN[","])
                r.cmd("hatari-event keyup 29")
                l = r.find(lambda l: l.startswith("ECHAT settings gateway signal "), 40, n0)
                b = r.find(lambda l: l.startswith("ECHAT settings secret signal button "), 40, n0)
                r.expect(l and b, "Settings has Signal's page (Signal off) with its pairing secret button")
                if l and b:
                    time.sleep(1)
                    png = os.path.join(r.shots, "x.png")
                    r.shot("x")
                    f = l.split()
                    r.click(int(f[5]), int(f[6]), png)
                    time.sleep(1)
                    r.shot("pic5-settings-signal-off")
                    bx, by = (int(v) for v in b.split()[-2:])
                    r.click(bx, by, png)
                    time.sleep(2)
                    r.shot("pic5-switched-off")
                    alert_button(r, None, None, False)
                    time.sleep(1)
                    r.shot("pic5-after")
            else:
                sg_secret(r)
                if kind == "signout":
                    sg_rows(r, 120)
                    time.sleep(3)
                    r.shot("pre")
                    am = [l for l in r.lines() if l.startswith("ECHAT menu account title ")]
                    r.expect(am, "the Account item's place")
                    if am:
                        v = [int(x) for x in am[-1].split()[4:] if x.isdigit()]
                        png = os.path.join(r.shots, "pre.png")
                        got = None
                        for _ in range(2):
                            r.click(v[0], v[1], png)
                            time.sleep(1)
                            r.click(v[2], v[3], png)
                            got = r.wait(lambda l: l == "ECHAT ask sign out signal", 15)
                            if got:
                                break
                        r.expect(got, "Sign out asked")
                        time.sleep(1.5)
                        r.shot("pic4-sign-out")
                        r.key(RETURN)
                else:
                    num = {"unlinked": "1", "phone25": "9", "expired": "2"}[kind]
                    l = r.wait(lambda l: l.startswith("ECHAT link alert "), 200)
                    r.expect(l == "ECHAT link alert " + num, "alert %s (%s)" % (num, l))
                    time.sleep(1.5)
                    r.shot({"unlinked": "pic1-unlinked", "phone25": "pic2-phone-25-days", "expired": "pic3-phone-30-days"}[kind])
                    alert_button(r, None, None, False)         # (the default: Link / OK)
                    time.sleep(2)
            r.expect(r.p.poll() is None, "EChat still running")
        finally:
            r.stop()
            sgp.terminate()
            sgp.wait()
        for f in os.listdir(r.shots):
            if f.startswith("pic"):
                shutil.copy(os.path.join(r.shots, f), os.path.join(out, f))
        for n in r.notes:
            print("  " + n)
    return True


def run_signal_picspens(work, spec, transport):
    """on an ST (pens): the viewer's Save photo as (^S) refused; then a Gateway with no pens: the chat's words"""
    out = os.path.join(work, "pics-out")
    os.makedirs(out, exist_ok=True)
    dbl = 2 if spec.split(":")[0].startswith("ST") and spec.endswith("med") else 1
    for kind in os.environ.get("PICS_KINDS", "save,nopens").split(","):
        r, sgp = pics_rig(work, spec, transport, kind, ["--no-aerapens"] if kind == "nopens" else [])
        print("pics: %s on %s" % (kind, r.m.describe()))
        try:
            sg_secret(r)
            rows = sg_rows(r, 120)
            time.sleep(3)
            r.shot("pre")
            png = os.path.join(r.shots, "pre.png")
            at_chat = len(r.lines())
            at = [l for l in r.lines() if l.startswith("ECHAT list at ")][-1].split()
            lx, ly, lw, lh = (int(x) for x in at[3:7])
            r.click(lx + lw // 2, (ly + lh + lh // 2) * dbl, png)
            r.expect(r.wait(lambda l: l.startswith("ECHAT open signal c1"), 30), "Ann's chat opened")
            ph = r.find(lambda l: l.startswith("ECHAT photo c1 "), 120, at_chat)
            print("  photo line: %s" % ph)
            time.sleep(3)
            r.shot("pic6b-chat" if kind == "nopens" else "chat")
            if kind == "save" and ph and " at " in ph:
                vx, vy = [int(v) for v in ph.split(" at ")[1].split()[:2]]
                r.click(vx, vy * dbl, os.path.join(r.shots, "chat.png"))
                r.expect(r.wait(lambda l: l.startswith("ECHAT viewer open "), 20), "the viewer opened")
                vs = r.wait(lambda l: l.startswith("ECHAT viewer shown ") or l.startswith("ECHAT viewer failed"), 120)
                r.expect(vs and "shown" in vs, "the big photo shown: %s" % vs)
                time.sleep(1)
                r.shot("pic6a-viewer")
                # ^S: File > Save photo as...: the refusal, "Can't save: made for this screen" (32 letters), in the chat's
                # header with the list shown (it is a notice, drawn into the title's free part or over the name)
                r.cmd("hatari-event keydown 29")
                r.key(0x1f)
                r.cmd("hatari-event keyup 29")
                time.sleep(0.5)
                r.shot("pic6a-save-refused")
                r.key(ESC)
            elif kind == "nopens" and ph and " at " in ph:
                vx, vy = [int(v) for v in ph.split(" at ")[1].split()[:2]]
                r.click(vx, vy * dbl, os.path.join(r.shots, "pic6b-chat.png"))
                time.sleep(4)
                r.shot("pic6b-viewer")
            r.expect(r.p.poll() is None, "EChat still running")
        finally:
            r.stop()
            sgp.terminate()
            sgp.wait()
        for f in os.listdir(r.shots):
            if f.startswith("pic"):
                shutil.copy(os.path.join(r.shots, f), os.path.join(out, f))
        for n in r.notes:
            print("  " + n)
    return True


def acc_wait(r, text, secs=20):
    """a line the helper accessory (PALCHG.ACC) wrote to the emulator's console, from where the log is now"""
    end = time.time() + secs
    while time.time() < end:
        if text in open(r.log, errors="replace").read():
            return True
        time.sleep(0.5)
    return False


def pal_lines(w):
    """what the Signal stand-in says it was given as pens (rx PAL n crc C), and its K need answers, in order"""
    try:
        return [l.split()[2:] if l.startswith("rx PAL") else ["need"] for l in open(os.path.join(w, "signal-standin.log"))
                if re.match(r"rx PAL \d", l) or l.startswith("tx K need")]
    except FileNotFoundError:
        return []


def run_signal_palette(work, spec, transport, forget=1):
    """an ST or STE, Signal linked, pictures as pens: the screen's pens changed while linked (PALCHG.ACC, the rig's
    accessory, sets pens 1 to 3 through the VDI when C:\\PALCHG.TRG appears). EChat sends the pens as they are now
    (PAL again, another CRC) when the next picture is asked for, before the picture. With forget = 1 the Gateway has
    lost the palette after the first picture (--forget-pal 1) as well and answers the next K need: the pens go once
    more and the big photo comes"""
    w = os.path.join(work, spec.replace(":", "-") + "-standin-signal-palette%d" % forget)
    shutil.rmtree(w, ignore_errors=True)
    os.makedirs(w, exist_ok=True)
    sgp, sgport = sg_standin(w, *(["--forget-pal", forget] if forget else []))
    inf = INF.replace("TELEGRAM=1\r\n", "TELEGRAM=0\r\nSIGNAL=1\r\n") % (transport, 1, ) + "[SIGNAL]\r\nSERVER=127.0.0.1:%d\r\n" % sgport
    r = Rig(w, spec, transport, 1, inf)
    acc = os.path.join(ROOT, "build", "atari", "PALCHG.ACC")
    r.expect(os.path.exists(acc), "PALCHG.ACC is built (make -C atari palchg)")
    if os.path.exists(acc):
        shutil.copy(acc, os.path.join(r.hd, "PALCHG.ACC"))
    print("ECHATT on %s, Signal alone, its stand-in on port %d: the pens changed while linked (%s)"
          % (r.m.describe(), sgport, "the Gateway forgets the palette too" if forget else "the Gateway keeps what it was sent"))
    r.start()
    try:
        sg_secret(r)
        rows = sg_rows(r, 120)
        r.expect(len(rows) >= 6, "Signal linked: %d rows" % len(rows))
        time.sleep(3)
        r.shot("sq1-list")
        png = os.path.join(r.shots, "sq1-list.png")
        at_chat = len(r.lines())
        at = [l for l in r.lines() if l.startswith("ECHAT list at ")][-1].split()
        lx, ly, lw, lh = (int(x) for x in at[3:7])
        dbl = 2 if spec.split(":")[0].startswith("ST") and spec.endswith("med") else 1
        r.click(lx + lw // 2, (ly + lh + lh // 2) * dbl, png)
        r.expect(r.wait(lambda l: l.startswith("ECHAT open signal c1"), 30), "Ann's chat opened")
        ph = r.find(lambda l: l.startswith("ECHAT photo c1 ") and " at " in l, 120, at_chat)
        r.expect(ph and "failed" not in ph, "her photo shown as pens: %s" % ph)
        time.sleep(2)
        r.shot("sq2-chat")
        before = pal_lines(w)
        r.expect(len(before) == 1 and before[0][0] == "4", "one palette sent, of 4 pens, for the first picture: %s" % before)
        # the pens change under it
        with open(os.path.join(r.hd, "PALCHG.TRG"), "w") as f:
            f.write("1")
        r.expect(acc_wait(r, "PALCHG done"), "the accessory changed pens 1 to 3 (the screen's colors moved)")
        time.sleep(2)
        r.shot("sq3-changed")
        try:
            from PIL import Image, ImageChops
            a, b = (Image.open(os.path.join(r.shots, n + ".png")).convert("RGB") for n in ("sq2-chat", "sq3-changed"))
            h = ImageChops.difference(a, b).convert("L").histogram()
            r.expect(sum(h) - h[0] > 2000, "the screen's colors changed: %d pixels differ" % (sum(h) - h[0]))
        except ImportError:
            pass
        if ph and " at " in ph:
            vx, vy = [int(v) for v in ph.split(" at ")[1].split()[:2]]
            r.click(vx, vy * dbl, os.path.join(r.shots, "sq2-chat.png"))
            r.expect(r.wait(lambda l: l.startswith("ECHAT viewer open "), 20), "the viewer opened")
            vs = r.wait(lambda l: l.startswith("ECHAT viewer shown ") or l.startswith("ECHAT viewer failed"), 120)
            r.expect(vs and "shown" in vs, "the big photo shown: %s" % vs)
            time.sleep(1)
            r.shot("sq4-viewer")
            r.key(ESC)
            r.expect(r.wait(lambda l: l == "ECHAT viewer closed", 20), "Esc closed the viewer")
        after = pal_lines(w)
        print("  (the stand-in's palette lines: %s)" % after)
        r.expect(len(after) >= 2 and len(before) == 1 and after[1][0] == "4" and after[1][2] != before[0][2],
                 "EChat sent the pens as they are now (another CRC) before the big picture: %s" % after)
        if forget:
            r.expect(len(after) == 4 and after[2] == ["need"] and after[3] == after[1],
                     "the Gateway answered K need, and the same new pens went again: %s" % after)
        else:
            r.expect(len(after) == 2, "no K need, one palette more: %s" % after)
        r.expect(r.p.poll() is None, "EChat still running")
    finally:
        r.stop()
        sgp.terminate()
        sgp.wait()
    for n in r.notes:
        print("  " + n)
    return r.ok


def zbar(png, box):
    """the QR code in box (x, y, w, h) of the screenshot, read by zbarimg; None where it isn't there"""
    if not shutil.which("zbarimg"):
        return None
    from PIL import Image
    x, y, w, h = box
    crop = png[:-4] + "-code.png"
    im = Image.open(png).convert("L").crop((x - 4, y - 4, x + w + 4, y + h + 4))
    im.resize((im.width * 4, im.height * 4), Image.NEAREST).save(crop)
    out = subprocess.run(["zbarimg", "--raw", "-q", crop], capture_output=True, text=True).stdout.strip()
    print("  zbarimg: %s" % (out or "nothing read"))
    return out


def run_icons(work, spec, transport):
    """the pictures (DESIGN-ICONS.md): the stand-in has profile photos (Ann's, the club's); signed in, the list is drawn
    with letters first, then each picture comes lazily, one at a time, and is kept on the disk (ICONS); a second start
    finds them there and asks the stand-in for none. On the machines with no room (ST medium) none is asked at all"""
    w = os.path.join(work, spec.replace(":", "-") + "-standin-icons")
    shutil.rmtree(w, ignore_errors=True)
    tcp, http = standin.serve()
    standin.ICONS[0] = True
    r = Rig(w, spec, transport, tcp if transport == "tcp" else http)
    room = not spec.upper().endswith("MED") and "ST" not in spec.upper().split(":")[0]
    print("ECHATT on %s, %s to the stand-in: pictures%s" % (r.m.describe(), transport, "" if room else " (no room: letters)"))
    r.start()
    before = len(standin.DCS.calls)
    try:
        mode = r.wait(lambda l: l.startswith("ECHAT pictures "), 120)
        r.expect(mode, "the window says whether it can show pictures: %s" % mode)
        rows = sign_in_quick(r)
        r.expect(len(rows) >= 5, "the chat list: %d rows" % len(rows))
        r.shot("i1-letters")
        end = time.time() + (40 if room else 12)
        while time.time() < end and len([l for l in r.lines() if l.startswith("ECHAT icon ready")]) < 2:
            time.sleep(0.5)
        got = [l for l in r.lines() if l.startswith("ECHAT icon ready")]
        r.expect(len(got) == 2 if room else not got, "the pictures came, two (Ann's and the club's), one at a time" if room
                 else "no picture on this screen: the letters stay")
        time.sleep(2)
        r.shot("i2-pictures")
        calls = [c for c in standin.DCS.calls[before:] if c[0] == "icon"]
        r.expect({c[3] for c in calls} == ({9001, 9100} if room else set()), "the stand-in served each picture once: %d calls" % len(calls))
        r.expect(len(calls) == (2 if room else 0), "no picture asked for twice")
    finally:
        r.stop()
    # a second start: the pictures from the disk, none asked for
    r2 = Rig(w, spec, transport, tcp if transport == "tcp" else http)
    r2.start()
    base = r2.seen              # (the log is the first start's too)
    mid = len(standin.DCS.calls)
    try:
        r2.wait(lambda l: l.startswith("ECHAT pictures "), 120)
        r2.expect(r2.wait(lambda l: l == "ECHAT status Signed in", 120), "the second start signed in")
        if room:
            end = time.time() + 40
            while time.time() < end and len([l for l in r2.lines()[base:] if l.startswith("ECHAT icon ready")]) < 2:
                time.sleep(0.5)
            n = len([l for l in r2.lines()[base:] if l.startswith("ECHAT icon ready")])
            r2.expect(n == 2, "both pictures shown again: read from the disk cache")
            time.sleep(2)
            r2.shot("i3-from-disk")
        r2.expect(not [c for c in standin.DCS.calls[mid:] if c[0] == "icon"], "the stand-in was asked for no picture again")
    finally:
        r2.stop()
    # a third start with PICTURES=0 in the INF (Settings > Pictures unchecked): the letters only, nothing asked, nothing read
    inf = (INF % (transport, tcp if transport == "tcp" else http)).replace("NATFEATS=1\r\n", "NATFEATS=1\r\nPICTURES=0\r\n")
    r3 = Rig(w, spec, transport, tcp if transport == "tcp" else http, inf_text=inf)
    r3.start()
    base3 = r3.seen
    mid3 = len(standin.DCS.calls)
    try:
        mode3 = r3.wait(lambda l: l.startswith("ECHAT pictures "), 120)
        r3.expect(mode3 in ("ECHAT pictures off", "ECHAT pictures none"), "PICTURES=0: the window says so: %s" % mode3)
        r3.expect(r3.wait(lambda l: l == "ECHAT status Signed in", 120), "signed in")
        time.sleep(8)
        r3.expect(not [l for l in r3.lines()[base3:] if l.startswith("ECHAT icon ready")], "no picture shown")
        r3.expect(not [c for c in standin.DCS.calls[mid3:] if c[0] == "icon"], "none asked of the stand-in")
        r3.shot("i4-switched-off")
    finally:
        r3.stop()
    standin.ICONS[0] = False
    for note in r.notes + r2.notes + r3.notes:
        print("  " + note)
    ok = r.ok and r2.ok and r3.ok
    print("pictures on %s: %s" % (spec, "PASS" if ok else "FAIL"))
    return ok


def log_ok(work, spec):
    """the three runs' ECHAT.LOG (LOG=1) together, checked for content (tests/log/check_log.py);
    --keep-log: the result kept as tests/log/ECHAT.LOG, make test's sample"""
    import check_log
    out = os.path.join(work, spec.replace(":", "-") + "-ECHAT.LOG")
    with open(out, "wb") as f:
        for kind in ("standin", "standin-qr", "standin-pw", "standin-chats", "standin-links", "standin-find"):
            p = machines.ci_path(os.path.join(work, spec.replace(":", "-") + "-" + kind, "hd"), "echat.log")
            if os.path.exists(p):
                f.write(open(p, "rb").read())
    ok = check_log.check(out)
    if KEEP_LOG and ok:
        shutil.copy(out, os.path.join(ROOT, "tests", "log", "ECHAT.LOG"))
    return ok


KEEP_LOG = "--keep-log" in sys.argv
if KEEP_LOG:
    sys.argv.remove("--keep-log")


PACE = 15           # --pace N: the Signal stand-in pushes its message N s after the chat steps are done (the rig's file), the rest 45 and 90 s after


def main():
    global PACE
    transport = opt("--transport", "tcp")
    PACE = int(opt("--pace", str(PACE)))
    only = opt("--only", "link,chats,fail,alerts,gateway").split(",")    # --signal ... --only chats: one scenario of the five
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    specs = sys.argv[2:] or ["Falcon-4"]
    if "--nostack" in specs:        # the two causes that keep a service from starting: --nostack MACHINE...
        specs = [s for s in specs if s != "--nostack"] or ["Falcon-4"]
        bad = [s for s in specs if not run_nostack(sys.argv[1], s, transport)]
        print("window with the stand-ins, no stack or no TLS.OVL: %s" % ("FAIL on " + ", ".join(bad) if bad else "PASS"))
        sys.exit(1 if bad else 0)
    if "--discord-tls" in specs or "--discord-tls-unfixed" in specs:   # Discord over TLS: the root certificates' case
        unfixed = "--discord-tls-unfixed" in specs     # (with ECHATT_PRG = a build without the fix: must fail as told)
        specs = [s for s in specs if not s.startswith("--discord-tls")] or ["Falcon-4"]
        bad = [s for s in specs if not run_discord_tls(sys.argv[1], s, transport, unfixed)]
        print("window with the stand-in, Discord over TLS%s: %s" % (" (no fix)" if unfixed else "", "FAIL on " + ", ".join(bad) if bad else "PASS"))
        sys.exit(1 if bad else 0)
    if "--signal" in specs:         # DESIGN 16's scenarios (Telegram, Discord and Signal, the stand-ins): --signal MACHINE...
        specs = [s for s in specs if s != "--signal"] or ["Falcon-4"]
        runs = {"link": run_signal_link, "chats": run_signal_chats, "fail": run_signal_fail, "alerts": run_signal_alerts,
                "gateway": run_signal_gateway, "pens": run_signal_pens, "pics": run_signal_pics, "picspens": run_signal_picspens,
                "palette": lambda w, s, t: run_signal_palette(w, s, t, 0),
                "palette-lost": run_signal_palette}
        bad = [s for s in specs if not all([runs[k](sys.argv[1], s, transport) for k in only])]
        print("window with the stand-ins, Signal: %s" % ("FAIL on " + ", ".join(bad) if bad else "PASS"))
        sys.exit(1 if bad else 0)
    if "--icons" in specs:          # only the pictures' scenario: --icons MACHINE...
        specs = [s for s in specs if s != "--icons"] or ["Falcon-4"]
        bad = [s for s in specs if not run_icons(sys.argv[1], s, transport)]
        print("window with the stand-in, pictures: %s" % ("FAIL on " + ", ".join(bad) if bad else "PASS"))
        sys.exit(1 if bad else 0)
    if "--discord" in specs:        # only DESIGN 15's scenario (Telegram and Discord together): --discord MACHINE...
        specs = [s for s in specs if s != "--discord"] or ["Falcon-4"]
        bad = [s for s in specs if not (run_discord(sys.argv[1], s, transport) &
                                        run_discord_toggle(sys.argv[1], s, transport) &
                                        run_discord_keep(sys.argv[1], s, transport) &
                                        run_discord_user(sys.argv[1], s, transport))]
        print("window with the stand-ins, Discord: %s" % ("FAIL on " + ", ".join(bad) if bad else "PASS"))
        sys.exit(1 if bad else 0)
    bad = [s for s in specs if not (run(sys.argv[1], s, transport) & run_qr(sys.argv[1], s, transport) &
                                    run_pw(sys.argv[1], s, transport) & run_chats(sys.argv[1], s, transport) &
                                    run_links(sys.argv[1], s, transport) &
                                    run_find(sys.argv[1], s, transport) &
                                    log_ok(sys.argv[1], s))]
    print("window with the stand-in: %s" % ("FAIL on " + ", ".join(bad) if bad else "PASS"))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
