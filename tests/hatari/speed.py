#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""EChat's speed rig (the guidelines' Speed), on the family's
common/tests/speed/speed.py:

    speed.py WORK [MACHINE...]     (default: Falcon-4:16 Falcon-4:256 TT:mono)
    AERA_WITH_NVDI=1 speed.py WORK Falcon-4:256   (the gate's reference 256-colour row, with NVDI)

EChat runs only on the TT and the Falcon (a 68030: TLS.OVL), so there is no
ST here. XDISPLAY (the environment) names the display, else :93.

It drives build/atari/aprof/ECHAT.PRG (make -C atari speed: ECHATT.PRG,
the stand-in's build, with -DAES_PROFILE=20, laid out as ECHAT.PRG) against
tests/standin's stand-in DC, served from this process, with 40 more chats
of our own so that the list scrolls. For each machine:
  - an account signed in first with ECHATT.PRG (tests/hatari/window's
    standin_rig.Rig: the phone, the code 22222, a new account's name);
  - its disk taken over, the profiled build in ECHAT.PRG's place, and
    started again, signed in with the key it kept: the start is AESSTART and
    every stretch until the chat list is drawn and the screen is still;
  - then each of the user's actions, its longest stretch against the
    guidelines' time, and a check that it did what its name says (an ECHAT
    line, or the screen's pixels: the guidelines' "the speed rig proves
    what it times"). Dialogs are closed with Undo (3.5). The two photos'
    rows (a chat with a photo, the viewer) are sliced jobs: the click's or
    key's own stretch, and a second row for the turns after it (JOB_030).
Where a row's time goes: common/tests/speed/gemprof.py, or Hatari's
profiler as the family's speed.py says, with build/atari/aprof/echat.elf.
Screenshots of each step are left in WORK/MACHINE/shots.
"""
import importlib.util
import os
import shutil
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(HERE, "window"))
import standin_rig  # noqa: E402 (and through it: machines, standin)
from standin_rig import machines, standin, RETURN, TAB  # noqa: E402

# common's speed.py by its path: this file has its name
_spec = importlib.util.spec_from_file_location("aera_speed", os.path.join(ROOT, "common", "tests", "speed", "speed.py"))
speed = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(speed)

PRG = os.path.join(ROOT, "build", "atari", "aprof", "ECHAT.PRG")
SIGNIN_PRG = os.path.join(ROOT, "build", "atari", "ECHATT.PRG")
UNDO, INSERT = 0x61, 0x52
# the machines' screens (Hatari's window is made this size, so clicks land
# at the Atari's own places)
SCREEN = {"Falcon-4:16": (640, 480), "Falcon-4:256": (640, 480), "TT:mono": (1280, 960)}
# a menu command or a dialog changes the screen by more than the pointer does
CHANGED = 2000

FIRST = ["Alma", "Ben", "Cleo", "Dov", "Eli", "Fay", "Gil", "Hana", "Ivo", "Jo"]
LAST = ["Adler", "Brook", "Cole", "Dorn", "Ellis", "Frost", "Grey", "Hale"]


def more_chats(n=40):
    """n chats of our own added to the stand-in's (made-up names, older than
    its own three, so those stay at the list's top)"""
    if any(p[0] == 2101 for p in standin.PEOPLE):
        return
    for k in range(n):
        uid = 2101 + k
        standin.PEOPLE.append((uid, FIRST[k % len(FIRST)], LAST[k // len(FIRST) % len(LAST)]))
        standin.HISTORY[("u", uid)] = [(500 + k, uid, False, 1000 + 120 * k, "A line of our own, number %d" % k, 0)]


def differ(a, b, box=None):
    """pixels that differ between two shots (in box (x, y, w, h), if given)"""
    from PIL import Image, ImageChops
    ia, ib = Image.open(a).convert("RGB"), Image.open(b).convert("RGB")
    if box:
        x, y, w, h = box
        ia, ib = ia.crop((x, y, x + w, y + h)), ib.crop((x, y, x + w, y + h))
    h = ImageChops.difference(ia, ib).convert("L").histogram()
    return sum(h) - h[0]


def sign_in(work, spec, port):
    """a new account signed in with ECHATT.PRG (standin_rig's Rig); its disk"""
    w = os.path.join(work, spec.replace(":", "_") + "-signin")
    shutil.rmtree(w, ignore_errors=True)
    sr = standin_rig.Rig(w, spec, "tcp", port)
    print("signing in on %s (ECHATT.PRG)" % sr.m.describe(), flush=True)
    sr.start()
    try:
        # a TT makes the key without a DSP: minutes
        if not sr.wait(lambda l: l.startswith("ECHAT ask phone"), 600):
            sys.exit("speed: the phone number wasn't asked for")
        sr.wait(lambda l: l.startswith("ECHAT country button "), 20)
        sr.type("999662" + time.strftime("%M%S"))     # 99966 2 yyyy: a DC 2 number (+44 before it)
        sr.key(RETURN)
        if not sr.wait(lambda l: l.startswith("ECHAT ask code"), 60):
            sys.exit("speed: the code wasn't asked for")
        sr.type(standin.CODE)
        sr.key(RETURN)
        got = sr.wait(lambda l: l.startswith("ECHAT ask name") or l == "ECHAT status Signed in", 60)
        if got and got.startswith("ECHAT ask name"):
            sr.type("Ada")
            sr.key(TAB)
            sr.type("Lovelace")
            sr.key(RETURN)
            got = sr.wait(lambda l: l == "ECHAT status Signed in", 60)
        if not got:
            sys.exit("speed: not signed in")
        sr.wait(lambda l: l.startswith("ECHAT row "), 30)
        time.sleep(5)
    finally:
        sr.stop()
    return sr.hd


class Run:
    """one machine's run: the family's Rig, and what each row proved"""

    def __init__(self, work, spec, display):
        nvdi = os.environ.get("AERA_WITH_NVDI") == "1" and spec.startswith("Falcon")
        self.r = speed.Rig(os.path.join(work, spec.replace(":", "_") + ("_nvdi" if nvdi else "")), spec, nvdi=nvdi,
                           display=display)
        self.fifo = os.path.join(self.r.work, "cmd.fifo")
        self.faults = []

    def size(self):
        return os.path.getsize(self.r.log)

    def since(self, at):
        with open(self.r.log, "rb") as f:
            f.seek(at)
            return f.read().decode("latin-1")

    def lines(self, at, head="ECHAT "):
        return [l for l in self.since(at).splitlines() if l.startswith(head)]

    def wait(self, at, pred, secs, head="ECHAT "):
        """the first line from at on that pred accepts, or None after secs"""
        end = time.time() + secs
        while time.time() < end:
            for l in self.lines(at, head):
                if pred(l):
                    return l
            time.sleep(0.5)
        return None

    def scan(self, code):
        """a key by its Atari scan code, through Hatari's command FIFO (Undo
        and Insert have no sure X key)"""
        with open(self.fifo, "w") as f:
            f.write("hatari-event keypress 0x%02x\n" % code)
        time.sleep(0.15)

    def row(self, what, budget, do, check, job=False):
        """r.act, then check(new console text, shot before, shot after)
        tells whether it did what its name says; a row that didn't is a
        fault of the run, whatever its figure"""
        r = self.r
        at = self.size()
        before = shutil.copy(r.shot("before"), os.path.join(r.shots, "before-%02d.png" % (r.n + 1)))
        r.act(what, budget, do, job=job)
        after = os.path.join(r.shots, sorted(f for f in os.listdir(r.shots) if f.startswith("%02d-" % r.n))[0])
        why = check(self.since(at), before, after)
        if why:
            self.faults.append("%s: %s" % (what, why))


def changed(n=CHANGED, box=None):
    def check(new, before, after):
        d = differ(before, after, box)
        return None if d >= n else "the screen changed by %d pixels only" % d
    return check


def has(text):
    def check(new, before, after):
        return None if any(l.startswith(text) for l in new.splitlines()) else "no %r line" % text
    return check


def run(work, spec, display, port):
    hd = sign_in(work, spec, port)
    x = machines.xvfb(display, size="1600x1200x24")   # (the TT's mono screen: 1280 x 960)
    ru = Run(work, spec, display)
    r = ru.r
    try:
        for name in os.listdir(hd):
            s, d = os.path.join(hd, name), os.path.join(r.hd, name)
            if os.path.isdir(s):
                shutil.copytree(s, d, dirs_exist_ok=True)   # (NVDI's BTFONTS may be there already)
            else:
                shutil.copy(s, d)
        shutil.copy(PRG, os.path.join(r.hd, "ECHAT.PRG"))
        # the whole screen in Hatari's window, one pixel for one: the clicks
        # are at the Atari's places (the TT's mono 1280 x 960 was cut to
        # 1120 x 800 by Hatari's own limit; a bigger limit doubles a Falcon's)
        sw, sh = SCREEN[spec]
        r.extra = r.m.network() + ["--cmd-fifo", ru.fifo, "--max-width", str(sw), "--max-height", str(sh)]
        print("speed: %s" % r.describe(), flush=True)
        # the start: AESSTART and every stretch until the list is drawn and
        # the screen still (the window comes before the chats)
        r.start("C:\\ECHAT.PRG")
        if not ru.wait(0, lambda l: l == "ECHAT status Signed in", 120):
            ru.faults.append("the start: not signed in with the kept key")
        if not ru.wait(0, lambda l: l.startswith("ECHAT row "), 60):
            ru.faults.append("the start: no chat list")
        r.still()
        r.start_end = ru.size()
        nrows = len(ru.lines(0, "ECHAT row "))
        bar = ru.wait(0, lambda l: True, 5, head="LISTBAR ")
        if not bar:
            sys.exit("speed: no LISTBAR line: is ECHAT.PRG the profiled build (make -C atari speed)?")
        bx, by, bw, bh = (int(v) for v in ru.lines(0, "LISTBAR ")[-1].split()[1:5])
        listbox = (0, by, bx, bh)
        from PIL import Image
        if Image.open(r.shot("size")).size != (sw, sh):
            sys.exit("speed: Hatari's window is %dx%d, not the screen's %dx%d" % (Image.open(r.shot("size")).size + (sw, sh)))
        # the list's bar: its down arrow (its box as long as the bar is
        # wide) a line, the track above that arrow a page
        ru.row("the list scrolled a line", speed.LINE, lambda: r.click(bx + bw // 2, by + bh - bw // 2),
               changed(1, listbox))
        ru.row("the list scrolled a page", speed.PAGE, lambda: r.click(bx + bw // 2, by + bh - bw - 6),
               changed(1, listbox))
        # back to the top, not timed: the track under the up arrow (pages,
        # until the slider reaches the pointer), then the arrow for the rest
        for y in [by + bw + 6] * 2 + [by + bw // 2] * 3:
            r.click(bx + bw // 2, y)
            r.still()
        # Tab: the keys to the list, its frame on its first chat (the
        # Atari Club, pinned); Down: Ann's; Return opens it
        r.key("Tab")
        r.key("Down")
        r.still()
        ru.row("a chat opened", speed.WINDOW, lambda: r.key("Return"),
               lambda new, b, a: None if any(l.startswith("ECHAT open") and "u2001" in l for l in new.splitlines())
               else "Ann's chat not opened")
        ru.row("a key typed in the reply line", speed.KEY, lambda: r.key("a"), changed(1))
        ru.row("Settings", speed.DIALOG, lambda: r.key("ctrl+comma"), changed())
        ru.row("Settings closed (Undo)", speed.WINDOW, lambda: ru.scan(UNDO), changed())
        # the About box: the first item under " EChat ", found from Options'
        # place (the window says where Options > Account... is): its title
        # starts 284 pixels before Options' middle (" EChat File Edit View
        # Chat " and half of " Options ", 8 pixels a character)
        acc = [l for l in ru.lines(0) if l.startswith("ECHAT menu account title ")]
        if acc:
            v = [int(n) for n in acc[-1].split()[4:] if n.isdigit()]
            ru.row("About box", r.about, lambda: r.menu(v[0] - 284 + 28, v[3]), changed())
            ru.row("About box closed (Undo)", speed.WINDOW, lambda: ru.scan(UNDO), changed())
        else:
            ru.faults.append("About box: no menu line to find it by")
        ru.row("a context menu (Insert)", speed.DIALOG, lambda: ru.scan(INSERT), has("ECHAT chat menu "))
        ru.row("the context menu closed (Undo)", speed.WINDOW, lambda: ru.scan(UNDO), changed())
        # the main window drawn whole: the list hidden and shown (Shift+^S)
        ru.row("the window drawn: the list hidden", speed.WINDOW, lambda: r.key("shift+ctrl+s"), changed())
        ru.row("the window drawn: the list shown", speed.WINDOW, lambda: r.key("shift+ctrl+s"), changed())
        # Dana's chat, with a photo: Tab (the frame on Ann's), Down, Return;
        # its photo decoded in slices as its box is drawn
        r.key("Tab")
        r.key("Down")
        r.still()
        at = ru.size()

        def open_dana():
            r.key("Return")
            ru.wait(at, lambda l: l.startswith("ECHAT photo u2003 8 "), 180)
        ru.row("a chat with a photo opened", speed.WINDOW, open_dana,
               has("ECHAT photo u2003 8 "), job=True)
        ph = [l for l in ru.lines(at) if l.startswith("ECHAT photo u2003 8 ") and " at " in l]
        if ph:
            vx, vy = (int(n) for n in ph[-1].split(" at ")[1].split()[:2])
            at = ru.size()

            def open_viewer():
                r.click(vx, vy)
                ru.wait(at, lambda l: l.startswith("ECHAT viewer shown") or l.startswith("ECHAT viewer failed"), 240)
            # the viewer's window, its photo decoded in slices (JOB_030)
            ru.row("the photo viewer opened", speed.WINDOW, open_viewer, has("ECHAT viewer shown 8 "), job=True)
            ru.row("the photo viewer closed (Undo)", speed.WINDOW, lambda: ru.scan(UNDO), has("ECHAT viewer closed"))
        else:
            ru.faults.append("the photo viewer: Dana's photo wasn't shown in its chat")
        bad = r.report()
        if not any(w.endswith(": its turns") for w, _, _ in r.results):
            ru.faults.append("no sliced job's turns over 20 ms seen (a decode's turns all under the build's floor)")
        print("  %d chats listed" % nrows)
        for f in ru.faults:
            print("  FAILED: %s" % f)
        print("  screenshots: %s" % r.shots, flush=True)
        return bad or bool(ru.faults)
    finally:
        r.stop()
        machines.xvfb_stop(x)


def main(argv):
    if not argv:
        sys.exit(__doc__)
    if not os.path.exists(PRG) or not os.path.exists(SIGNIN_PRG):
        sys.exit("speed: make -C atari speed (and make) first")
    work, specs = argv[0], argv[1:] or list(SCREEN)
    if any(s not in SCREEN for s in specs):
        sys.exit("speed: the machines are %s" % ", ".join(SCREEN))
    more_chats()
    tcp, _ = standin.serve()
    os.makedirs(work, exist_ok=True)
    standin.LOG = open(os.path.join(work, "standin.log"), "a")
    display = os.environ.get("XDISPLAY", ":93")
    bad = [s for s in specs if run(work, s, display, tcp)]
    print("speed: %s" % ("FAILED on " + ", ".join(bad) if bad else "passed"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
