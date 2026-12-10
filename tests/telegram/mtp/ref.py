#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""ref.py - test vectors for test_mtp from a second implementation: Python's
cryptography (AES in ECB, IGE built here by the definition), hashlib, pow.
usage: ref.py SEED > vectors"""
import hashlib
import random
import sys
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

rnd = random.Random(int(sys.argv[1]) if len(sys.argv) > 1 and sys.argv[1].isdigit() else 1)


def rb(n):
    return bytes(rnd.getrandbits(8) for _ in range(n))


def ige_encrypt(key, iv, data):
    e = Cipher(algorithms.AES(key), modes.ECB()).encryptor()
    x, y, out = iv[:16], iv[16:], b''
    for i in range(0, len(data), 16):
        p = data[i:i + 16]
        c = bytes(a ^ b for a, b in zip(e.update(bytes(a ^ b for a, b in zip(p, x))), y))
        out += c
        x, y = c, p
    return out


def is_prime(n):
    if n < 2:
        return False
    for p in (2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37):
        if n % p == 0:
            return n == p
    d, s = n - 1, 0
    while d % 2 == 0:
        d //= 2
        s += 1
    for a in (2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37):
        x = pow(a, d, n)
        if x in (1, n - 1):
            continue
        for _ in range(s - 1):
            x = x * x % n
            if x == n - 1:
                break
        else:
            return False
    return True


def prime(bits):
    while True:
        p = rnd.getrandbits(bits) | (1 << (bits - 1)) | 1
        if is_prime(p):
            return p


def main():
    for _ in range(40):			# pq as Telegram sends it: two primes under 2^32, product under 2^63
        p, q = prime(31), prime(32)
        if p * q < 2 ** 63:
            print('factor %d %d %d' % (p * q, min(p, q), max(p, q)))
    for n in (16, 32, 224, 1024):
        for _ in range(5):
            k, iv, d = rb(32), rb(32), rb(n)
            print('ige %s %s %s %s' % (k.hex(), iv.hex(), d.hex(), ige_encrypt(k, iv, d).hex()))
    for x in (0, 8):
        for _ in range(5):
            ak, mk = rb(256), rb(16)
            a = hashlib.sha256(mk + ak[x:x + 36]).digest()
            b = hashlib.sha256(ak[40 + x:76 + x] + mk).digest()
            key = a[:8] + b[8:24] + a[24:32]
            iv = b[:8] + a[8:24] + b[24:32]
            print('kdf %s %s %d %s %s' % (ak.hex(), mk.hex(), x, key.hex(), iv.hex()))
    pr = bytes.fromhex(open(sys.argv[2]).read().strip()) if len(sys.argv) > 2 else None
    for bits in (320, 2048):
        for _ in range(3):
            m = int.from_bytes(pr, 'big') if pr else (prime(512) * prime(512))
            ml = (m.bit_length() + 7) // 8
            x = rnd.getrandbits(ml * 8 - 9) + 2
            e = rnd.getrandbits(bits) | (1 << (bits - 1))
            el = (bits + 7) // 8
            print('pow %s %s %s %s' % (x.to_bytes(ml, 'big').hex(), e.to_bytes(el, 'big').hex(),
                                       m.to_bytes(ml, 'big').hex(), pow(x, e, m).to_bytes(ml, 'big').hex()))
    for pl, sl, it in ((8, 32, 1), (20, 32, 2), (64, 32, 1000), (200, 16, 37)):
        pw, salt = rb(pl), rb(sl)
        print('pbkdf2 %s %s %d %s' % (pw.hex(), salt.hex(), it, hashlib.pbkdf2_hmac('sha512', pw, salt, it).hex()))
    for n in (0, 55, 56, 64, 1000):
        d = rb(n)
        print('sha256 %s %s' % (d.hex() if n else '', hashlib.sha256(d).hexdigest()))


if __name__ == '__main__':
    main()
