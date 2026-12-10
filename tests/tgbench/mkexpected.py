#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""expected.h for TGBENCH: the DH prime, x, a 320-bit exponent and x^e mod p
(Python's pow), and pq products as Telegram sends them, with their factors."""
import random
import os
import re
import sys
sys.path.insert(0, '../telegram/mtp')
from ref import is_prime  # noqa: E402

rnd = random.Random(2026)
s = open('../../src/net/telegram/mtp_keys.c').read().split('mtp_dh_prime')[1]
p = bytes(int(x, 16) for x in re.findall(r'0x([0-9a-f]{2})', s))
P = int.from_bytes(p, 'big')
x = rnd.getrandbits(2040) | 1
e = rnd.getrandbits(320) | (1 << 319)


def c(b):
    return ', '.join('0x%02x' % v for v in b)


def prime(bits):
    while True:
        v = rnd.getrandbits(bits) | (1 << (bits - 1)) | 1
        if is_prime(v):
            return v


print('/* expected.h - made by mkexpected.py; do not edit */')
print('static const unsigned char tgb_prime[256] = { %s };' % c(p))
print('static const unsigned char tgb_x[256] = { %s };' % c(x.to_bytes(256, 'big')))
print('static const unsigned char tgb_e[40] = { %s };' % c(e.to_bytes(40, 'big')))
print('static const unsigned char tgb_want[256] = { %s };' % c(pow(x, e, P).to_bytes(256, 'big')))
print('static const unsigned char tgb_want_7fffff[256] = { %s };' % c(pow(x, 0x7fffff, P).to_bytes(256, 'big')))
pqs = []
while len(pqs) < 8:
    a, b = prime(31), prime(32)
    if a * b < 2 ** 63:
        pqs.append((a * b, min(a, b), max(a, b)))
print('#define TGB_NPQ %d' % len(pqs))
print('static const struct { unsigned long long pq; unsigned long p, q; } tgb_pq[] = {')
for t in pqs:
    print('\t{ %dULL, %dUL, %dUL },' % t)
print('};')
