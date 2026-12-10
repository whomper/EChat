#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""tlgen.py - EChat's TL codec tables from Telegram's schema.

Reads telegram_api.tl and mtproto_api.tl (TDLib's, at the commit the Gateway
pins, so Direct and the Gateway speak one layer) and the calls EChat makes
(tools/telegram/tl-subset.txt). Writes src/tl_gen.h and src/tl_gen.c:

  - every constructor of every type reachable from those calls' answers (and
    from Updates), with its fields, as constant tables that src/tl.c walks:
    an object of a known type is checked and skipped whatever constructor it
    is, so a kind of media EChat doesn't show can't break the stream;
  - TL_name ids for the constructors and calls the code names;
  - TLF_ctor_field indexes, for reading a field of an object.

Each id is checked against the CRC32 of its own definition, as Telegram makes
them. usage: tlgen.py src/net/telegram/schema tools/telegram/tl-subset.txt src/net/telegram
(schema/PIN: the layer and TDLib commit)
"""
import re
import sys
import zlib

BASIC = {'int': 'I', 'long': 'L', 'double': 'D', 'int128': 'Q', 'int256': 'R',
         'string': 'S', 'bytes': 'S', 'true': 'T', 'Bool': 'B', '#': 'F'}


class Ctor:
    def __init__(self, name, cid, params, rtype, func, line, explicit):
        self.name, self.id, self.params, self.type = name, cid, params, rtype
        self.func, self.line, self.explicit = func, line, explicit


def parse(path):
    out, func = [], False
    for raw in open(path, encoding='utf-8'):
        line = raw.split('//')[0].strip()
        if not line:
            continue
        if line == '---functions---':
            func = True
            continue
        if line == '---types---':
            func = False
            continue
        m = re.match(r'^([\w.]+)(?:#([0-9a-f]+))?\s*(.*?)\s*=\s*([^;]+);$', line)
        if not m or m.group(1) in ('int', 'long', 'double', 'string', 'bytes',
                                   'int128', 'int256', 'vector'):
            continue
        name, cid, rest, rtype = m.groups()
        params = []
        for tok in rest.split():
            if tok.startswith('{'):
                continue		# {X:Type}: a generic, the query's
            if tok.startswith('['):
                raise SystemExit('tlgen: unsupported %s in %s' % (tok, name))
            pn, pt = tok.split(':', 1)
            params.append((pn, pt))
        explicit = cid is not None
        out.append(Ctor(name, int(cid, 16) if cid else infer(line), params,
                        rtype.strip(), func, line, explicit))
    return out


def infer(line):
    """The id Telegram gives a definition: CRC32 of it written plainly."""
    s = re.sub(r'#[0-9a-f]+', '', line).rstrip(';').strip()
    s = s.replace(':bytes ', ':string ').replace('?bytes ', '?string ')
    s = s.replace('<', ' ').replace('>', '').replace('{', '').replace('}', '')
    s = re.sub(r' \w+:flags\d*\.\d+\?true', '', s)
    return zlib.crc32(s.encode('ascii')) & 0xffffffff


def bare(t):
    """a constructor's name (bare), not a type's: 'messages.dialogs', not 'messages.Dialogs'"""
    return t.split('.')[-1][0].islower()


def field_type(t):
    """(flag field, bit, the type itself) for 'flags.3?Vector<int>'."""
    m = re.match(r'^(\w+)\.(\d+)\?(.+)$', t)
    if m:
        return m.group(1), int(m.group(2)), m.group(3)
    return None, 0, t


def main():
    scheme, subset_path, outdir = sys.argv[1:4]
    ctors = parse(scheme + '/mtproto_api.tl') + parse(scheme + '/telegram_api.tl')
    layer = int(re.search(r'LAYER=(\d+)', open(scheme + '/PIN').read()).group(1))

    bad = [c for c in ctors if c.explicit and infer(c.line) != c.id]
    by_type, by_name = {}, {}
    for c in ctors:
        by_name[c.name] = c
        if not c.func:
            by_type.setdefault(c.type, []).append(c)

    calls, extra_types = [], []
    for raw in open(subset_path):
        w = raw.split('#')[0].strip()
        if not w:
            continue
        if w.startswith('type '):
            extra_types.append(w[5:].strip())
        else:
            calls.append(w)
    for f in calls:
        if f not in by_name:
            raise SystemExit('tlgen: no call %s in the schema' % f)

    # the types an answer can hold, and every type inside them
    types, todo = [], []

    def want(t):
        t = t.strip()
        m = re.match(r'^[Vv]ector<(.+)>$', t)
        if m:
            return want(m.group(1))
        if t in BASIC or t == 'X' or t.startswith('!'):
            return
        if bare(t):		# a bare constructor (%T or vector's element)
            c = by_name.get(t)
            if c:
                want(c.type)
            return
        if t not in types:
            if t not in by_type:
                raise SystemExit('tlgen: no constructor gives type %s' % t)
            types.append(t)
            todo.append(t)

    for f in calls:
        want(by_name[f].type)
        for _, pt in by_name[f].params:
            want(field_type(pt)[2])		# what we send is checked by the same walk
    for t in extra_types:
        want(t)
    while todo:
        t = todo.pop()
        for c in by_type[t]:
            for _, pt in c.params:
                want(field_type(pt)[2])

    tidx = {t: i for i, t in enumerate(types)}
    kept = [c for t in types for c in by_type[t]]
    cidx = {c.name: i for i, c in enumerate(kept)}

    def enc(t):
        """A field's type as (kind, ref): I L D Q R S T B F, O type, C ctor, V..."""
        m = re.match(r'^([Vv])ector<(.+)>$', t)
        if m:
            k, r = enc(m.group(2))
            return ('V' if m.group(1) == 'V' else 'v') + k, r
        if t in BASIC:
            return BASIC[t], 0
        if t == 'X' or t.startswith('!'):
            return 'X', 0		# a query inside a call: only in what we send
        if bare(t):
            return 'C', cidx[t]
        return 'O', tidx[t]

    KIND = {'I': 1, 'L': 2, 'D': 3, 'Q': 4, 'R': 5, 'S': 6, 'T': 7, 'B': 8, 'F': 9,
            'O': 10, 'C': 11, 'X': 12}
    fields, frows = [], []
    for c in kept + [by_name[f] for f in calls]:
        start = len(fields)
        fnames = [pn for pn, _ in c.params]
        for pn, pt in c.params:
            fl, bit, inner = field_type(pt)
            k, ref = enc(inner)
            vec = 0
            while k[0] in 'Vv':
                vec += 1 if k[0] == 'V' else 0x10	# boxed vector / bare vector
                k = k[1:]
            if vec not in (0, 1, 0x10):
                raise SystemExit('tlgen: nested vectors in %s' % c.name)
            fi = fnames.index(fl) if fl else 0xff
            fields.append((KIND[k], vec, fi, bit, ref, c.name, pn))
        frows.append((c, start, len(fields) - start))

    h, cc = [], []
    h.append('/* tl_gen.h - generated by tools/tlgen.py from telegram_api.tl; do not edit */')
    h.append('#ifndef TL_GEN_H\n#define TL_GEN_H\n#include <stdint.h>\n')
    h.append('#define TL_LAYER %d\n' % layer)
    h.append('#define TL_NTYPES %d\n#define TL_NCTORS %d\n#define TL_NCALLS %d\n'
             % (len(types), len(kept), len(calls)))
    h.append('typedef struct { uint32_t id; uint16_t type, first; uint8_t n; } TLCTOR;')
    h.append('typedef struct { uint8_t kind, vec, flag, bit; uint16_t ref; } TLFIELD;')
    h.append('typedef struct { uint16_t first, n; } TLTYPE;')
    h.append('extern const TLCTOR tl_ctors[];	/* the kept constructors, then the calls */')
    h.append('extern const TLFIELD tl_fields[];')
    h.append('extern const TLTYPE tl_types[];	/* each type\'s constructors in tl_ctors */')
    h.append('extern const uint16_t tl_by_id[];	/* tl_ctors sorted by id, for the search */')
    h.append('#ifdef TL_NAMES\nextern const char *const tl_names[];	/* the constructors\' names, for the log */\n#endif\n')
    for i, t in enumerate(types):
        h.append('#define TLT_%s %d' % (re.sub(r'\W', '_', t), i))
    h.append('')
    for i, (c, _, _) in enumerate(frows):
        n = re.sub(r'\W', '_', c.name)
        h.append('#define TL_%s 0x%08xUL' % (n, c.id))
        h.append('#define TLC_%s %d' % (n, i))
    h.append('')
    for k, (c, start, n) in enumerate(frows):
        cn = re.sub(r'\W', '_', c.name)
        for j in range(n):
            h.append('#define TLF_%s_%s %d' % (cn, fields[start + j][6], j))
    h.append('\n#endif')

    cc.append('/* tl_gen.c - generated by tools/tlgen.py; do not edit */')
    cc.append('#include "tl_gen.h"\n')
    cc.append('const TLCTOR tl_ctors[] = {')
    for c, start, n in frows:
        ty = tidx.get(c.type, 0xffff) if not c.func else 0xffff
        cc.append('\t{0x%08xUL, %d, %d, %d},' % (c.id, ty, start, n))
    cc.append('};\nconst TLFIELD tl_fields[] = {')
    for f in fields:
        cc.append('\t{%d, %d, %d, %d, %d},' % f[:5])
    cc.append('};\nconst TLTYPE tl_types[] = {')
    pos = 0
    for t in types:
        cc.append('\t{%d, %d},' % (pos, len(by_type[t])))
        pos += len(by_type[t])
    cc.append('};\nconst uint16_t tl_by_id[] = {')
    order = sorted(range(len(frows)), key=lambda i: frows[i][0].id)
    cc.append('\t' + ', '.join(str(i) for i in order))
    cc.append('};\n#ifdef TL_NAMES	/* the names, for a build that logs them (26 KB) */\nconst char *const tl_names[] = {')
    for c, _, _ in frows:
        cc.append('\t"%s",' % c.name)
    cc.append('};\n#endif')

    open(outdir + '/tl_gen.h', 'w').write('\n'.join(h) + '\n')
    open(outdir + '/tl_gen.c', 'w').write('\n'.join(cc) + '\n')
    size = len(frows) * 9 + len(fields) * 6 + len(types) * 4 + len(frows) * 2
    names = sum(len(c.name) + 1 for c, _, _ in frows) + 4 * len(frows)
    print('tlgen: layer %d, %d calls, %d types, %d constructors, %d fields; '
          'tables %d bytes, names %d bytes; %d ids that are not their CRC32: %s'
          % (layer, len(calls), len(types), len(kept), len(fields), size, names,
             len(bad), ' '.join(c.name for c in bad[:8])))


if __name__ == '__main__':
    main()
