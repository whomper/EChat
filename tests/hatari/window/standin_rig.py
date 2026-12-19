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
    the reply line greyed and nothing typed into it, a post pushed live;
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
SCAN.update({"0": 0x0b, " ": 0x39, ",": 0x33, ".": 0x34, "+": 0x0d})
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
    def __init__(self, w, spec, transport, port):
        self.w = w
        self.hd = os.path.join(w, "hd")
        self.shots = os.path.join(w, "shots")
        self.fifo = os.path.join(w, "cmd.fifo")
        self.log = os.path.join(w, "hatari.log")
        self.notes = []
        self.ok = True
        self.seen = 0
        os.makedirs(self.hd, exist_ok=True)
        os.makedirs(self.shots, exist_ok=True)
        shutil.copy(os.path.join(ROOT, "build", "atari", "ECHATT.PRG"), os.path.join(self.hd, "ECHAT.PRG"))
        shutil.copy(os.path.join(COMMON, "tlsovl", "tls.ovl"), os.path.join(self.hd, "tls.ovl"))
        # tls060.ovl beside it, as the package has it: tls_ovl.c takes it on a 68060 (_CPU 60, no _CF_, not a
        # 68080), tls.ovl elsewhere. A CT63 stand-in has no 060 support package: tls.ovl's 64-bit mulu.l
        # stops it there (exception 61), so this file is what the machine's rows run on.
        if not os.environ.get("NO_TLS060"):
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
            f.write(INF % (transport, port))
        self.m = machines.Machine(spec, self.hd)

    def start(self):
        net = self.m.network()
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
            self.key(SCAN[c.lower()], shift=c.isupper())

    def shot(self, name):
        before = set(os.listdir(self.shots))
        self.cmd("hatari-shortcut screenshot")
        time.sleep(1.5)
        new = sorted(set(os.listdir(self.shots)) - before)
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
                print("  " + ls[i])
                if pred(ls[i]):
                    self.seen = i + 1
                    return ls[i]
            self.seen = len(ls)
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
        r.shot("1d-code-countdown")                 # "Send again in 0:5x", greyed
        r.type("11111")
        r.key(RETURN)
        r.expect(r.wait(lambda l: l.startswith("ECHAT alert") and "code" in l, 60), "a wrong code refused")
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
        # the Atari Club's file and voice message (opened on the way to Ann's), named in grey (DESIGN 3.3)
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
            r.expect(cm, "the chat's menu, Mute greyed: %s" % cm)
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
            # Settings > Notices: the bell unticked, alone of its settings changed (6.5: saved at once)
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
            r.expect(r.wait(lambda l: l == "ECHAT sign out cancelled", 20), "Return: Cancel, still signed in")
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
    r.expect(b"\nBELL=0\r\n" in opts, "Notices' bell unticked: BELL=0 in [OPTIONS] at once")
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


def alert_button(r, text, labels, first):
    """an alert's first button, clicked where alert.c puts it (its lines as they are, an icon, the buttons
    centred in the box, the widest label and one cell wide, two cells apart, the box centred in the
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
    r.click(x0 + bx * cw + blen * cw // 2, y0 + by * ch + ch // 2, png)


def run_chats(work, spec, transport):
    """Delete chat and Leave (DESIGN 5.2), from the chat list's menu: a group deleted (an alert: Cancel first,
    then the first button: it is left, then deleted), a one-to-one chat deleted for both (the family's box and
    its tick), a channel left; each row goes from the list and the calls reach the stand-in"""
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
        r.expect(r.wait(lambda l: l == "ECHAT delete cancelled", 20), "Return: Cancel, the chat stays")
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
        # Ann (one-to-one): the family's box with its tick, "Also delete for Ann Levi"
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
            r.shot("c4-delete-box-ticked")
        if okb:                                     # Delete (Cancel is the default)
            r.click(int(okb.split()[4]), int(okb.split()[5]), os.path.join(r.shots, "c3-delete-box.png"))
        r.expect(r.wait(lambda l: l in ("ECHAT delete u2001 both", "ECHAT delete cancelled"), 20) ==
                 "ECHAT delete u2001 both", "the tick ticked: deleted for both")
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
        r.expect(r.wait(lambda l: l == "ECHAT find cancelled", 20), "Esc cancels")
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


def main():
    transport = opt("--transport", "tcp")
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    specs = sys.argv[2:] or ["Falcon-4"]
    bad = [s for s in specs if not (run(sys.argv[1], s, transport) & run_qr(sys.argv[1], s, transport) &
                                    run_pw(sys.argv[1], s, transport) & run_chats(sys.argv[1], s, transport) &
                                    run_links(sys.argv[1], s, transport) &
                                    run_find(sys.argv[1], s, transport) &
                                    log_ok(sys.argv[1], s))]
    print("window with the stand-in: %s" % ("FAIL on " + ", ".join(bad) if bad else "PASS"))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
