#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""ECHAT.PRG for the FireBee (ColdFire V4e, -mcpu=5475), from the very rules of the 68000 build.

common's tools/mkfirebee.py does this for a program whose Makefile is flat at the repository's root;
EChat's compile rules are in atari/Makefile, with paths relative to atari/. This takes
`make -n -B -C atari ../build/atari/echat.elf` (so `make -C atari` first: the generated version.c
and bell_snd.c) and runs each cross-compiler command again as common's mkfirebee.py does, using its
functions (cpu flags -> -mcpu=5475, the EMAC and Line-A check of each source's own assembly,
cpucheck.c -> cpucheck_cf.S), into build/cf/. The one difference: ll64.c is already one of the
program's objects (the 68000 build links it too), so it isn't added again, and libgcc, which is
68020 code, is left out.

    tools/mkcf.py [OUT.PRG]          (default build/cf/ECHAT.PRG)"""
import importlib.util
import os
import shlex
import subprocess
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
spec = importlib.util.spec_from_file_location("mkfirebee", os.path.join(ROOT, "common", "tools", "mkfirebee.py"))
mk = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mk)

ELF = "../build/atari/echat.elf"
OUTD = "../build/cf/"


def conv(words):
    """a command's words with the objects under build/cf/ (cpu() takes `build/`, ours are `../build/`)"""
    return [w.replace("../build/atari/", OUTD + "atari/") if "../build/atari/" in w and not w.endswith((".c", ".S")) else w
            for w in words]


def main():
    out = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "build", "cf", "ECHAT.PRG"))
    os.chdir(os.path.join(ROOT, "atari"))
    lines = mk.run("make -n -B " + ELF).replace("\\\n", " ").splitlines()
    compiles, link = [], None
    for line in lines:
        if not line.startswith(mk.CC + " "):
            continue
        w = shlex.split(line)
        if "-c" in w:
            compiles.append(w)
        elif "-o" in w and w[w.index("-o") + 1] == ELF:
            link = w
    if link is None:
        sys.exit("mkcf: no link of " + ELF)
    os.makedirs(OUTD + "atari", exist_ok=True)
    bad, n = [], 0
    for words in compiles:
        words = conv(words)
        if "../common/atari/cpucheck.c" in words:
            words = [mk.CC, mk.MCPU, "-c", "../common/atari/cpucheck_cf.S", "-o", words[words.index("-o") + 1]]
        words = mk.cpu(words, "")
        mk.run(" ".join(shlex.quote(w) for w in words))
        bad += mk.emac_in_source(words)
        n += 1
    words = mk.cpu([w for w in conv(link) if w != "-lgcc"], "")
    elf = words[words.index("-o") + 1]
    mk.run(" ".join(shlex.quote(w) for w in words))
    if bad:
        sys.exit("mkcf: %d EMAC instructions or Line-A words:\n%s" % (len(bad), "\n".join(bad[:8])))
    os.makedirs(os.path.dirname(out), exist_ok=True)
    subprocess.run(["python3", "../common/tools/elf2tos.py", elf, out], env=dict(os.environ, PRGFLAGS="7"), check=True)
    print("mkcf: %s, %d objects, %d bytes" % (out, n, os.path.getsize(out)))


if __name__ == "__main__":
    main()
