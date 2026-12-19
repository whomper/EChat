#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""What a 68060 (and a 68040) may not run, in ECHAT.PRG's build (make check060).

A 68060 traps the 64-bit mulu.l/divu.l/muls.l/divs.l into its support
package, an exception where none is installed, and MOVEP likewise. ECHAT.PRG
is one program for every Atari and EChat has no assembly of its own, so:

 1. each object of the program is read by common's vdecovl/no060.py (its
    traps(): the 64-bit forms, the 060's FPU leftovers, CAS), and none may
    have one, except mtp_pq.o: the 68030's copy of pq's factoring, which
    mtp.c runs only where echat_host.c's mc_pq_nowide() says a 68030 or a
    68080 (mtp_pq_nw.o is the copy for the others, and is read like the rest);
 2. no libgcc member is linked (the cross compiler's libgcc is 68020 code,
    with a 64-bit mulu.l and divu.l in __muldi3 and __udivdi3: common's
    ll64.c stands in for them);
 3. no MOVEP in the sources the program is built from (a switch's table in the
    code reads as MOVEP in a disassembly, so the code isn't asked: the compiler
    never writes one, so a hit would be hand-written assembly);
 4. NatFeats stay off unless the INF says so: nf_on is 0 in the image.

    check060.py [BUILD_DIR]          (default build/atari; make -C atari first)"""
import os
import re
import subprocess
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
sys.path.insert(0, os.path.join(ROOT, "common", "vdecovl"))
import no060  # noqa: E402

OBJDUMP = "m68k-linux-gnu-objdump"
NM = "m68k-linux-gnu-nm"
ALLOWED = {"mtp_pq.o"}		# the 68030's copy, run only where mc_pq_nowide() is 0
MOVEP = re.compile(r"\bmovep\b", re.I)
# (where the program's sources are: EChat's and common's atari/, src/ and ui/; an object's name when not its source's)
RENAMED = {"crt0_prg": "crt0", "crash_s": "crash", "sting_s": "sting", "coro_s": "coro", "nf": "nf"}
SRC_DIRS = ["atari", "src", "ui", "common/atari", "common/src", "common/ui"]


def run(*a):
    return subprocess.run(a, capture_output=True, text=True, check=True).stdout


def linked_objects(build, elf):
    """the program's objects, from the link map, as paths under build"""
    text = open(os.path.join(build, elf + ".map")).read()
    objs = set()
    for m in re.finditer(r"^LOAD (\S+\.o)$", text, re.M):
        objs.add(m.group(1))
    # (the map lists the objects with the paths the link was given)
    return sorted(objs), text


def main():
    build = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "build", "atari")
    elf = "echat.elf"
    objs, text = linked_objects(build, elf)
    if not objs:
        sys.exit("check060: no objects in %s.map: make -C atari first" % elf)
    bad = 0
    for o in objs:
        path = o if os.path.isabs(o) or os.path.exists(o) else os.path.join(build, os.path.basename(o))
        name = os.path.basename(path)
        dump = run(OBJDUMP, "-d", "-r", "-m", "m68k:68030", path)
        t = no060.traps(dump)
        if t and name in ALLOWED:
            print("check060: %s: %d 64-bit forms, the 68030's copy (mtp.c runs it only where mc_pq_nowide() is 0)" %
                  (name, len(t)))
            continue
        for line in t:
            print("check060: %s: %s" % (name, line))
            bad += 1
    # libgcc members: the map's "Archive member included" part
    inc = text.split("Discarded input sections")[0]
    members = re.findall(r"^\S*libgcc\.a\((\S+)\)", inc, re.M)
    for m in members:
        print("check060: libgcc member %s is linked (68020 code): put common's ll64.c ahead of -lgcc" % m)
        bad += 1
    # MOVEP in the sources of the linked objects (common/net's EtherNEC driver has some, common/atari/snd.c
    # one: neither is part of this program)
    names = set(os.path.splitext(os.path.basename(o))[0] for o in objs)
    names = set(RENAMED.get(n, n) for n in names)
    for d in SRC_DIRS:
        for dp, _, fs in os.walk(os.path.join(ROOT, d)):
            for f in fs:
                base, ext = os.path.splitext(f)
                if base not in names or ext not in (".S", ".s", ".c"):
                    continue
                for n, line in enumerate(open(os.path.join(dp, f), errors="replace"), 1):
                    if MOVEP.search(line):
                        print("check060: MOVEP in %s:%d" % (os.path.relpath(os.path.join(dp, f), ROOT), n))
                        bad += 1
    # nf_on is 0 in the image
    nm = run(NM, os.path.join(build, elf))
    m = re.search(r"^([0-9a-f]+) [WwDdBb] nf_on$", nm, re.M)
    if not m:
        print("check060: nf_on not found in %s" % elf)
        bad += 1
    else:
        addr = int(m.group(1), 16)
        dump = run(OBJDUMP, "-s", "--start-address=0x%x" % addr, "--stop-address=0x%x" % (addr + 4),
                   os.path.join(build, elf))
        hexs = "".join(re.findall(r"^ [0-9a-f]+ ((?:[0-9a-f]{2,8} ?)+)", dump, re.M)).replace(" ", "")[:8]
        if hexs != "00000000":
            print("check060: nf_on starts as %s, not 0: the shipping build would probe NatFeats" % hexs)
            bad += 1
    if bad:
        sys.exit("check060: %d problems" % bad)
    print("check060: %d objects, nothing a 68060 traps (but the 68030's pq copy), no libgcc member, no MOVEP, nf_on starts 0"
          % len(objs))


if __name__ == "__main__":
    main()
