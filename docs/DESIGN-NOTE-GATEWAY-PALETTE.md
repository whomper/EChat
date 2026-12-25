# Design note: the palette host call and the pens marker (net.h)

25 Dec 2026. For the hub's family check of shared code. Two additions to `src/net/net.h`, both for
`docs/GATEWAY-PROTOCOL.md` 1.0 section 8.3 and 14.2 (pictures as the screen's own pens for an ST or STE).
Nothing else in `net.h` changes.

## What

1. **`ECN_HOST.palette`**, one new member at the end of the host table:

   ```c
   /* the screen's pens, as the program shows pictures: n colours (R G B, 0-255, by hardware
      register: common's scrpens.c order) into rgb, at most max of them; returns n, or 0 when
      there is none. NULL: the host has none (a network that wants pens then has none to ask for) */
   int (*palette)(unsigned char *rgb, int max);
   ```

2. **A marker on `ECN_EV_PHOTO`'s `code`**: bit 0 is "the big one" as before (`ECN_PHOTO_BIG`, 1), bit 1 new
   (`ECN_PHOTO_PENS`, 2): `data` is not a JPEG but EWeb's `EWPN` pens file (a 20-byte header, then the
   pens), made for the palette the host gave. Both bits may be set.

## Why

An ST or STE cannot decode a JPEG in any useful time, so the Gateway makes the picture as pens for the
screen (protocol 8.3). The Gateway has to be told the screen's colours (`PAL`), and the program must be told
that what came is pens, so the core's photo path does not hand it to the JPEG decoder. `net.h` is the
only thing the core and an adapter share, so both need a name in it. A host call (not an `ECN_NET` call) because
the screen's pens are the program's, not the network's: the same reason `file_read` is in the host.

## Who calls it

- **The Gateway adapter** (`src/net/gateway/gw_net.c`), only when its host setting `picture` is `pens`:
  after `OK`, again when the Gateway answers `K need`, and when a picture is asked for (to see that the screen's pens are still the ones it
  sent: a palette the user set; a different count is a new connection). Never in a hot loop: a call a connection and one for each
  request for a picture, four to sixteen `vq_color` calls on an ST.
- **The program** (`atari/echat_host.c`) implements it by asking `ui/echat.c`, which owns the screen
  (`scr_pens` of common, the table the dither already uses). The program also reads `ev->code` and
  `ECN_PHOTO_PENS` in its photo path (`ph_take`, `ph_job`): a pens picture skips the decoder and the dither and
  goes to `ph_make` as it stands.
- **Nobody else.** Telegram's and Discord's adapters never call it and never set the marker.

## Memory and speed

- 4 bytes a host table (4 tables: 16 bytes of data), no code in `net.h`.
- The adapter keeps the palette's CRC (8 characters) and two flags: about 16 bytes of its account. The palette
  itself is asked of the host when it is sent and not kept (at most 768 bytes on the stack of one call, with 256
  colours; 48 with 16).
- The core's pens path allocates what the JPEG path did (the pens, one byte a pixel, then the form) and skips the
  decode: less work, not more. With `picture=jpeg` (a Falcon, a TT, every machine that decodes) nothing runs.

## Back-compatibility

- `ECN_HOST` is initialised positionally in the program and the hosts of the tests; a member added at the end is
  zero in an initialiser that does not name it, so **Telegram's and Discord's adapters, and the hosts of their
  tests, behave unchanged**. (`-Wextra` still warns about a short positional initialiser, so each of the six hosts
  in `atari/echat_host.c`, `tests/net`, `host/*/` got a trailing `0`: no other change to them.) An adapter that
  never reads `palette` never sees it.
- A host with `palette == NULL`, or an adapter asked for `picture=pens` on such a host, asks for JPEGs: the adapter
  falls back to `picture=jpeg` and says so in its log (no message, no key).
- The old core test `if (ev->code)` for "the big one" changes to `ev->code & ECN_PHOTO_BIG`; every adapter's
  codes so far are 0 and 1, so nothing changes for them.
- A Gateway that does not know `picture` (an older one) ignores it and sends JPEGs: the adapter treats a `P`
  block that does not start with `EWPN` as a JPEG, and never the other way round.
