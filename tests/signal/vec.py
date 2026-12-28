#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""vec.py - the protocol's proofs (docs/GATEWAY-PROTOCOL.md section 3.2) made by Python's hmac, as lines
"secret kind network a b proof" for test_sg to compare with gw_proof. Fake secret and nonces only."""
import hashlib
import hmac

for secret, a, b in (("ABCDEFGHJKMNPQRS", "00112233445566778899aabbccddeeff", "ffeeddccbbaa99887766554433221100"),
                     ("0123456789ABCDEF", "0" * 32, "f" * 32)):
    for net in ("signal", "telegram"):
        for kind in ("gw1", "at1"):
            print(secret, kind, net, a, b, hmac.new(secret.encode(), ("%s:%s:%s:%s" % (kind, net, a, b)).encode(), hashlib.sha256).hexdigest())
