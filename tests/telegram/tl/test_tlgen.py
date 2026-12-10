#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
"""test_tlgen.py - every id in the pinned schema is the CRC32 of its own
definition, except the ten Telegram wrote otherwise (they were so at layer
236). A new exception means the schema or tlgen.infer changed: look first."""
import sys
sys.path.insert(0, __file__.rsplit('/', 4)[0] + '/tools/telegram')
import tlgen  # noqa: E402

KNOWN = {'gzip_packed', 'ipPortSecret', 'accessPointRule', 'help.configSimple',
         'inputPeerPhotoFileLocationLegacy', 'inputStickerSetThumbLegacy',
         'invokeWithBusinessConnectionPrefix', 'invokeWithGooglePlayIntegrityPrefix',
         'invokeWithApnsSecretPrefix', 'invokeWithReCaptchaPrefix'}
root = __file__.rsplit('/', 4)[0]
ctors = tlgen.parse(root + '/src/net/telegram/schema/mtproto_api.tl') + tlgen.parse(root + '/src/net/telegram/schema/telegram_api.tl')
bad = {c.name for c in ctors if c.explicit and tlgen.infer(c.line) != c.id}
checked = sum(1 for c in ctors if c.explicit)
if bad != KNOWN:
    print('test_tlgen: FAIL, ids not their CRC32: new %s, gone %s' % (sorted(bad - KNOWN), sorted(KNOWN - bad)))
    sys.exit(1)
print('test_tlgen: %d ids checked, %d known exceptions' % (checked, len(KNOWN)))
