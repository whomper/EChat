#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
#
# Until common/ is a subtree here (NEXT.md, step 2): AERA-Atari at the commit
# in tools/common.pin, with patches/*.patch on top (TLS.OVL 1.26's crypto and
# the DSP's modexp, under review for common), into build/aera.
# The Makefiles read common from build/aera/common (COMMON= overrides it).
set -e
cd "$(dirname "$0")/.."
PIN=$(cat tools/common.pin)
DIR=build/aera
if [ -f "$DIR/.echat-pin" ] && [ "$(cat "$DIR/.echat-pin")" = "$PIN $(cat patches/*.patch | sha256sum)" ]; then
	exit 0
fi
if [ -e "$DIR" ]; then
	echo "fetch-common: $DIR is there but not at $PIN with patches/: move it away first" >&2
	exit 1
fi
mkdir -p "$DIR"
git -C "$DIR" init -q
git -C "$DIR" fetch -q --depth 1 https://github.com/whomper/AERA-Atari "$PIN"
git -C "$DIR" checkout -q FETCH_HEAD
git -C "$DIR" -c user.name=fetch-common -c user.email=fetch-common@localhost -c commit.gpgsign=false am -q "$PWD"/patches/*.patch
echo "$PIN $(cat patches/*.patch | sha256sum)" > "$DIR/.echat-pin"
