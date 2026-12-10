#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""mkobjects.py - random but valid TL objects of EChat's types, for test_tl.

Written from the schema by a separate encoder (not the C tables), so a
mistake in tlgen.py's tables or in tl.c's walk shows as a disagreement.
Writes OUT: records of [u32 type index][u32 length][bytes].
usage: mkobjects.py src/net/telegram/schema src/net/telegram/tl_gen.h COUNT SEED OUT
"""
import random
import re
import struct
import sys

sys.path.insert(0, __file__.rsplit('/', 4)[0] + '/tools/telegram')
import tlgen  # noqa: E402


def main():
    scheme, header, count, seed, out = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), sys.argv[5]
    rnd = random.Random(seed)
    ctors = tlgen.parse(scheme + '/mtproto_api.tl') + tlgen.parse(scheme + '/telegram_api.tl')
    by_type, by_name = {}, {}
    for c in ctors:
        by_name[c.name] = c
        if not c.func:
            by_type.setdefault(c.type, []).append(c)
    tidx = {}
    for m in re.finditer(r'#define TLT_(\w+) (\d+)', open(header).read()):
        tidx[m.group(1)] = int(m.group(2))
    names = {}
    for t in by_type:
        k = re.sub(r'\W', '_', t)
        if k in tidx:
            names[tidx[k]] = t

    def tlbytes(b):
        n = len(b)
        head = bytes([n]) if n < 254 else bytes([254]) + struct.pack('<I', n)[:3]
        d = head + b
        return d + b'\0' * (-len(d) % 4)

    def value(t, depth):
        if t == 'int' or t == '#':
            return struct.pack('<I', rnd.getrandbits(32))
        if t in ('long', 'double'):
            return struct.pack('<Q', rnd.getrandbits(64))
        if t == 'int128':
            return bytes(rnd.getrandbits(8) for _ in range(16))
        if t == 'int256':
            return bytes(rnd.getrandbits(8) for _ in range(32))
        if t in ('string', 'bytes'):
            n = rnd.choice([0, 1, 3, 4, 7, 40, 253, 254, 300])
            return tlbytes(bytes(rnd.getrandbits(8) for _ in range(n)))
        if t == 'Bool':
            return struct.pack('<I', rnd.choice([0x997275b5, 0xbc799737]))
        m = re.match(r'^([Vv])ector<(.+)>$', t)
        if m:
            n = 0 if depth > 4 else rnd.choice([0, 1, 2, 3])
            body = b''.join(value(m.group(2), depth + 1) for _ in range(n))
            head = (struct.pack('<I', 0x1cb5c415) if m.group(1) == 'V' else b'') + struct.pack('<I', n)
            return head + body
        if tlgen.bare(t):
            return fields(by_name[t], depth + 1)
        return obj(t, depth + 1)

    def fields(c, depth):
        out, flags = b'', {}
        # decide the flags first, then write them in place
        for pn, pt in c.params:
            if pt == '#':
                flags[pn] = 0
        present, bits = {}, {}
        for pn, pt in c.params:
            fl, bit, inner = tlgen.field_type(pt)
            if fl:		# fields that share a bit are there together
                if (fl, bit) not in bits:
                    bits[(fl, bit)] = depth < 6 and rnd.random() < 0.5
                on = bits[(fl, bit)]
                present[pn] = on
                if on:
                    flags[fl] |= 1 << bit
        for pn, pt in c.params:
            fl, bit, inner = tlgen.field_type(pt)
            if pt == '#':
                out += struct.pack('<I', flags[pn])
                continue
            if fl and not present[pn]:
                continue
            if inner == 'true':
                continue
            out += value(inner, depth)
        return out

    def obj(t, depth):
        cs = by_type[t]
        if depth > 7:		# keep it finite: prefer constructors without objects inside
            plain = [c for c in cs if all(tlgen.field_type(pt)[2] in tlgen.BASIC or
                                          tlgen.field_type(pt)[0] for _, pt in c.params)]
            cs = plain or cs
        c = rnd.choice(cs)
        return struct.pack('<I', c.id) + fields(c, depth)

    keys = sorted(names)
    with open(out, 'wb') as f:
        for _ in range(count):
            ti = rnd.choice(keys)
            data = obj(names[ti], 0)
            f.write(struct.pack('<II', ti, len(data)) + data)


if __name__ == '__main__':
    main()
