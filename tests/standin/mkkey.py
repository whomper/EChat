#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""mkkey.py - standin_key.h: the stand-in's RSA public key (standin_key.pem)
for a rig build of EChat (-DTG_STANDIN, src/net/telegram/mtp_keys.c), its
fingerprint as Telegram makes one. A released EChat never has it.
usage: mkkey.py > standin_key.h"""
import hashlib
import os
import struct
from cryptography.hazmat.primitives import serialization

HERE = os.path.dirname(os.path.abspath(__file__))
k = serialization.load_pem_private_key(open(os.path.join(HERE, "standin_key.pem"), "rb").read(), None)
n, e = k.public_key().public_numbers().n, k.public_key().public_numbers().e


def tlbytes(b):
    out = bytes([len(b)]) + b if len(b) < 254 else b"\xfe" + struct.pack("<I", len(b))[:3] + b
    return out + b"\0" * ((-len(out)) % 4)


nb, eb = n.to_bytes(256, "big"), e.to_bytes((e.bit_length() + 7) // 8, "big")
fp = struct.unpack("<Q", hashlib.sha1(tlbytes(nb) + tlbytes(eb)).digest()[12:20])[0]


def arr(name, b):
    lines = ["static const unsigned char %s[%d] = {" % (name, len(b))]
    for i in range(0, len(b), 12):
        lines.append("\t" + ", ".join("0x%02x" % x for x in b[i:i + 12]) + ",")
    return "\n".join(lines) + "\n};\n"


print("/* SPDX-License-Identifier: GPL-2.0-or-later\n * Copyright (C) 2026 AERA | Erez Yaary */")
print("/* standin_key.h - written by tests/standin/mkkey.py: the stand-in's RSA key, for rig builds only */")
print(arr("standin_n", nb) + arr("standin_e", eb))
print("const MTP_RSAKEY mtp_rsa_standin = { 0x%016xULL, standin_n, %d, standin_e, %d };" % (fp, len(nb), len(eb)))
