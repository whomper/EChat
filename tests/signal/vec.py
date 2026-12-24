#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""vec.py - the protocol's proofs (docs/GATEWAY-SIGNAL.md section 3) made by Python's hmac, as lines
"secret kind a b proof" for test_sg to compare with sg_proof. Fake secret and nonces only."""
import hashlib
import hmac

for secret, a, b in (("ABCDEFGHJKMNPQRS", "00112233445566778899aabbccddeeff", "ffeeddccbbaa99887766554433221100"),
                     ("0123456789ABCDEF", "0" * 32, "f" * 32)):
    for kind in ("gw1", "at1"):
        print(secret, kind, a, b, hmac.new(secret.encode(), ("%s:%s:%s" % (kind, a, b)).encode(), hashlib.sha256).hexdigest())
