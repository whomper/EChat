#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""Writes the version the About box shows, from VERSION, as a C file:
    mkversion.py ../VERSION ../build/atari/version.c
"""
import sys

version = open(sys.argv[1]).read().strip()
with open(sys.argv[2], "w") as f:
    f.write("/* SPDX-License-Identifier: GPL-2.0-or-later\n"
            " * Copyright (C) 2026 AERA | Erez Yaary */\n"
            "/* written by atari/mkversion.py from VERSION: don't edit */\n"
            "const char app_version[] = \"%s\";\n" % version)
