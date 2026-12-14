#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""ECHAT.LOG holds no content (the guidelines 6.5 and 7.2; the hub, 14 Dec
2026): never a message, a name, a phone number, a code, a password, the
api pair or a path. The words to look for are the stand-in's own (its
people, chats, messages and password) and what the window rig types.

    check_log.py LOG...     (make test: tests/log/ECHAT.LOG, a rig's log)
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "standin"))
import standin  # noqa: E402

API_HASH = "0123456789abcdef0123456789abcdef"     # the stand-in's made-up pair (standin_rig.py)


def forbidden():
    words = [("the password", standin.PASSWORD), ("the password's hint", standin.PASSWORD_HINT),
             ("the api hash", API_HASH), ("a phone number", "99966"), ("a code", "11111"),
             ("a code", "22222"), ("a path", ":\\")]
    for _, first, last in standin.PEOPLE:
        words += [("a name", first + " " + last), ("a name", last)]
    words += [("a chat's name", standin.GROUP[1]), ("a chat's name", standin.CHANNEL[1])]
    for msgs in standin.HISTORY.values():
        for m in msgs:
            if len(m[4]) >= 8:
                words.append(("a message", m[4].split("\n")[0]))
    return words


def check(path):
    text = open(path, "rb").read().decode("latin-1")
    bad = [(what, w) for what, w in forbidden() if w in text]
    for what, w in bad:
        print("%s: %s in it (%r)" % (path, what, w))
    lines = text.count("\n")
    print("%s: %d lines, %s" % (path, lines, "no content" if not bad else "CONTENT FOUND"))
    return not bad and lines > 0


def selftest():
    """the check itself: a log with a name and a message in it is caught"""
    import tempfile
    with tempfile.NamedTemporaryFile("w", suffix=".LOG", delete=False) as f:
        f.write("net -- a file connection to DC 1\r\nEChat -- Ann Levi: See you at 8\r\n")
    caught = not check(f.name)
    os.unlink(f.name)
    print("check_log's own check: %s" % ("PASS" if caught else "FAIL: content not caught"))
    return caught


if __name__ == "__main__":
    if sys.argv[1:] == ["--selftest"]:
        sys.exit(0 if selftest() else 1)
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    sys.exit(0 if all([check(p) for p in sys.argv[1:]]) else 1)
