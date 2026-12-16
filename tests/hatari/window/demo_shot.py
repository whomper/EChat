#!/usr/bin/env python3
"""demo_shot.py: the README's picture, a real screen of EChat with a conversation in it.

It fills the stand-in with a made-up account's chats (people and words of our own, no real
account), signs in on the emulated Atari, opens the conversation and takes the screen.

    demo_shot.py WORK [MACHINE]      (default Falcon-4; README: Falcon-4:256 with AERA_WITH_NVDI=1)

The picture lands in WORK as demo.png; the README's is docs/echat-window.png. Make first: make -C atari.
"""
import io
import math
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import standin_rig as rig  # noqa: E402
from standin_rig import standin, RETURN, TAB, DOWN  # noqa: E402

MAYA, BEN, NOA = 2001, 2002, 2003


def sunset():
    """a photo of our own: a sunset over the sea, drawn"""
    from PIL import Image, ImageDraw, ImageFilter
    w, h = 800, 600
    im = Image.new("RGB", (w, h))
    px = im.load()
    sea = int(h * 0.62)
    for y in range(h):
        for x in range(w):
            if y < sea:
                t = y / sea
                px[x, y] = (int(70 + 185 * t), int(40 + 120 * t * t), int(120 - 60 * t))
            else:
                t = (y - sea) / (h - sea)
                px[x, y] = (int(40 + 60 * (1 - t)), int(50 + 40 * (1 - t)), int(90 + 30 * t))
    d = ImageDraw.Draw(im)
    cx, cy, r = w // 2 + 90, sea - 40, 70
    d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=(255, 214, 120))
    d.rectangle((0, sea, w, h), fill=None)
    for k in range(14):                      # the sun on the water
        y = sea + 8 + k * 14
        half = int(80 - k * 4 + 10 * math.sin(k))
        d.rectangle((cx - half, y, cx + half, y + 4), fill=(255, 190, 110))
    d.polygon([(0, sea), (0, sea - 120), (120, sea - 170), (260, sea - 90), (330, sea - 60), (330, sea)],
              fill=(40, 30, 55))             # the headland
    d.polygon([(560, sea), (650, sea - 35), (800, sea - 55), (800, sea)], fill=(55, 40, 70))
    im = im.filter(ImageFilter.GaussianBlur(1.2))
    files = {}
    for t, size in (("s", (90, 68)), ("m", (320, 240)), ("x", (800, 600))):
        b = io.BytesIO()
        im.resize(size).save(b, "JPEG", quality=92, progressive=(t == "x"))
        files[t] = (size[0], size[1], b.getvalue())
    return files


def demo_data():
    s = standin
    s.PEOPLE[:] = [(MAYA, "Maya", "Klein"), (BEN, "Ben", "Archer"), (NOA, "Noa", "Shapiro")]
    s.GROUP = (3001, "Falcon030 Owners")
    s.CHANNEL = (4001, "Atari Scene News")
    s.ADMIN_CHANNEL = (4002, "Saturday Meet")
    s.HISTORY.clear()
    s.HISTORY.update({
        ("u", MAYA): [
            (51, MAYA, False, 95, "Did the Falcon survive the trip?", 0),
            (52, 0, True, 92, "It did! The accelerator is in and it boots fine.", 0),
            (53, MAYA, False, 88, "Great. Are you coming to the meet on Saturday?", 0),
            (54, 0, True, 85, "Wouldn't miss it. I'll bring the TT as well.", 53),
            (55, MAYA, False, 41, "Sunset from the hall's roof last time", 0),
            (56, MAYA, False, 40, "Bring a long SCSI cable if you have one, mine died.", 0),
            (57, 0, True, 22, "I'll pack two. I'm writing this in EChat, on the Falcon.", 0),
            (58, MAYA, False, 19, "On the Falcon itself? That's brilliant!", 57),
        ],
        ("g", 3001): [(41, NOA, False, 200, "Has anyone tried NVDI's new fonts?", 0),
                      (42, BEN, False, 31, "Yes, they look great in 256 colours", 41)],
        ("u", NOA): [(61, 0, True, 400, "Can you lend me the MIDI cable?", 0),
                     (62, NOA, False, 380, "Sure, I'll bring it on Saturday", 0)],
        ("u", BEN): [(71, BEN, False, 1500, "Thanks for the floppy images", 0),
                     (72, 0, True, 1490, "Any time. The second disk was the tricky one.", 0)],
        ("c", 4001): [(81, 0, False, 260, "Issue 42 is out: a Falcon demo special", 0)],
        ("c", 4002): [(91, 0, True, 600, "Doors open at 10:00. Bring your own power strips!", 0)],
    })
    s.MANY_PEOPLE.clear()
    extra = [(2101, "Jonas", "Weber", 2900, "The printer works again"),
             (2102, "Lena", "Fischer", 3100, "Photos from the party are up"),
             (2103, "Sam", "Park", 4400, "OK, tomorrow then"),
             (2104, "Iris", "Novak", 5800, "Ha, nice one"),
             (2105, "Omar", "Haddad", 7300, "Did you get the ROM chips?"),
             (2106, "Dad", "", 8800, "Call me when you're home")]
    for uid, first, last, ago, text in extra:
        s.MANY_PEOPLE[uid] = (first, last)
        s.HISTORY[("u", uid)] = [(30000 + uid, uid, False, ago, text, 0)]
    s.UNREAD.clear()
    s.UNREAD.update({3001: 12, 4001: 3})
    s.PINNED.clear()
    s.PINNED.add(3001)
    s.PHOTO_MSG.clear()
    s.PHOTO_MSG.update({55: 7001})
    s.MEDIA_MSG.clear()
    pics = sunset()
    s.photo_files = lambda: pics


def park(r, png):
    """the mouse moved to the status bar's right end, out of the picture's way (no click)"""
    import struct
    with open(png, "rb") as f:
        sw, sh = struct.unpack(">II", f.read(24)[16:24])
    win = r.xdo("search", "--name", "Hatari").split()[-1]
    geo = dict(l.split("=") for l in r.xdo("getwindowgeometry", "--shell", win).split())
    x, y = sw - 30, sh - 12
    r.xdo("mousemove", str(int(int(geo["X"]) + x * int(geo["WIDTH"]) / sw)),
          str(int(int(geo["Y"]) + y * int(geo["HEIGHT"]) / sh)))
    time.sleep(1.5)


def main():
    work = sys.argv[1]
    spec = sys.argv[2] if len(sys.argv) > 2 else "Falcon-4"
    demo_data()
    w = os.path.join(work, spec.replace(":", "-") + "-demo")
    tcp, http = standin.serve()
    os.makedirs(work, exist_ok=True)
    standin.LOG = open(os.path.join(work, "standin.log"), "a")
    r = rig.Rig(w, spec, "tcp", tcp)
    r.start()
    try:
        assert r.wait(lambda l: l.startswith("ECHAT ask phone"), 400), "no phone dialog"
        r.type("7700900" + time.strftime("%M%S"))
        r.key(RETURN)
        assert r.wait(lambda l: l.startswith("ECHAT ask code"), 60), "no code dialog"
        r.type("22222")
        r.key(RETURN)
        if r.wait(lambda l: l.startswith("ECHAT ask name"), 60):
            r.type("Alex")
            r.key(TAB)
            r.type("Morgan")
            r.key(RETURN)
        assert r.wait(lambda l: l == "ECHAT status Signed in", 60), "not signed in"
        time.sleep(4)
        opened = None
        for k in range(12):
            r.key(TAB)
            if k:
                r.key(DOWN)
            r.key(RETURN)
            opened = r.wait(lambda l: l.startswith("ECHAT open"), 20)
            if opened and "u%d" % MAYA in opened:
                break
        assert opened and "u%d" % MAYA in opened, "Maya's chat not opened"
        r.wait(lambda l: l.startswith("ECHAT photo") and "done" in l, 60)
        time.sleep(8)               # the photo decoded and drawn, the screen still
        r.shot("pre")
        park(r, os.path.join(r.shots, "pre.png"))
        r.shot("demo")
        print("demo: %s" % os.path.join(r.shots, "demo.png"))
    finally:
        r.stop()


if __name__ == "__main__":
    main()
