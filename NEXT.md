# EChat: where it stands, and what comes next (12 Dec 2026)

This page is where to pick the work up.

## Done: the design and phase 0

- **The design:** `docs/DESIGN.md`, with the decisions of 10 Dec 2026.
  - The name is EChat.
  - The window as designed; QR sign-in is in. Channels, left out of phase 1 at first, are in (decided 15 Dec
    2026), and so are older chats and older messages as you scroll.
  - The Gateway's `chat` service runs on port 8880 (decided 25 Dec 2026) with TDLib.
  - Direct comes first, then the Gateway.
  - **Telegram is one network among several, an adapter (decision 9, section 0).**
- **The measurements:** `docs/PHASE0.md`. They correct the design:
  - The DSP needed a change to its program.
  - AES needs the hand-written 68030 version.
  - pq factoring takes 9 s on a stock Falcon.
  - 2FA's PBKDF2 takes 24.6 min there.
- **The code:**
  - `src/net/net.h` (the networks' interface) and `src/net/telegram/`: the MTProto core, checked live on
    Telegram's test DCs up to sign-in, and the TL codec (layer 236).
  - The tests, all passing: `make test`.
  - TGBENCH: `tests/tgbench`.
  - The CI for TDLib: `ci/tdlib.yml`.

## Waiting on others

- **The owner:** the Telegram api_id is in the environment's settings (`TG_API_ID`, `TG_API_HASH`, never in
  a file); a session started since then sees it. Sign-in on the real test DCs waits for such a session;
  everything else goes on against the stand-in.

## Saturday: the first steps

1. **A TGBENCH release for the owner's Falcon:** done, EChat 0.1 (12 Dec). The workflows, `VERSION`,
   `make dist`; TGBENCH.TOS loads into TT RAM (PRGFLAGS 7). Only formal releases leave the build machine, so TGBENCH
   reaches the Falcon as a release.
   - Add the family's CI and Release workflows (`standards/repo-template/` in AERA-Atari) and a `VERSION`
     (0.1).
   - The release zip holds `TGBENCH.TOS`: TGB030.PRG, which prints on the screen and writes `TGBENCH.LOG`.
     Its notes say it measures only.
   - The owner runs it and sends `TGBENCH.LOG`. Its `dsp_modexp` and `dsp e=...` lines settle the DSP's
     real time: Hatari gives 1.5 or 3.1 s per 320-bit exponentiation.
2. **The repository the family's way:** README (G 1.4), CLAUDE.md and the help file's skeleton
   (`docs/GUIDE.md`) are in (12 Dec). `common/` is a subtree since 12 Dec. Left: the icon and the screenshot, once
   there is a window.
3. **Phase 1a, in this order:**
   1. The Atari build: ECHAT.PRG, the 68030 program with TLS.OVL 1.26 and PIC.OVL. Telegram's adapter
      sizes `MTP_MAXPACKET` to 64 KB parts.
   2. The key exchange as a job in slices: **done 12 Dec.** The DH goes on the DSP (`tlsc_modexp`), pq is
      stepped, the key is kept encrypted (`TGKEY.DAT`). TGNET.TOS (`tests/hatari/tgnet`) runs the
      adapter on Hatari's Falcon-4 through FAKESTNG to the test DC: the key in 33 s, then online in
      0.9 s with the kept key. Random bytes from TLS.OVL 1.28's `tlsc_random` (common since 12 Dec).
   3. A stand-in Telegram server on the build machine (MTProto over TCP and HTTP), for the rigs without an
      api_id: **begun 12 Dec**, `tests/standin/standin.py` (the key exchange with its own RSA key, which only
      a `-DTG_STANDIN` rig build knows; the encrypted layer; the service calls). `make itest` runs the
      adapter against it on both transports. The API calls (sign-in, dialogs, history, sending) come with
      step 6.
   4. **The window: in (12 Dec), `ui/echat.c` from ClaudeST's `st/claudest.c`, brought to DESIGN 5.1-5.8 and
      decision 10 (services set in Settings).** Two rigs pass on Falcon-4: `tests/hatari/window/run.py` (the
      test DC: Online, then the no-api_id alert) and `standin_rig.py` (ECHATT.PRG against the stand-in,
      driven from the keyboard: sign-in with a wrong code and a new account's name, the chat list, Ann's
      chat with its replies, a message sent and her answer pushed, a second start signed in). Since then
      (12 Dec): the country picker, QR sign-in (the drawn code read back by `zbarimg` in the rig) and the
      code's "Send again in 0:59", all with common's code. Under way: photos in the chat (common's picture
      decoding). Left: "On the Gateway" for 2FA; mono and ST drawing; the speed rig (AESGAP); EChat's own
      icon (the owner's decision); the help file.
      The window: the chat list, the chat, the reply line, sign-in's dialogs and Settings (section 5),
      against the stand-in server, with the rigs on TT, Falcon and Falcon-4. Hebrew and the Font dialog are
      the family's (DESIGN 5.8): bidi everywhere, F10 and its badge, `fontsel.c`, `FONT=`.
   5. IGE on `gcm030.S`'s T-tables (a third patch for common).
   6. Sign-in against the test DCs once `TG_API_ID` is set, then dialogs, history, sending, updates and
      photos. **The adapter's side is begun (12 Dec), checked against the stand-in by `make itest` on both
      transports:** sign-in (the code, a wrong one refused, a new account's name), kept across starts; the
      chat list; a chat's history with replies; sending, confirmed; new messages pushed by the server.
      Since then (12 Dec), all checked by `make itest`: another DC's number (`PHONE_MIGRATE`); QR
      sign-in; two-step verification (SRP and PBKDF2 in slices); `updates.getDifference` after a gap;
      marking read; photos, both sizes, in 64 KB parts, and those kept at another DC through a second
      connection (its key, then the account's authorization exported and imported, once and kept); on
      HTTP, the long poll on a link of its own, so a call goes at once (a fresh sign-in on HTTP: 3.5 s
      to 0.45 s against the stand-in).
      The real test DCs, with the api_id (12 Dec): the key, Online, `auth.sendCode` and `auth.signIn`
      all answer, in about 250 ms on HTTP (they took 76 s: a POST of acknowledgments alone is held by
      Telegram as a long poll, so acknowledgments now go in a container with the next message), and
      FLOOD_WAIT stops sign-in calls for its seconds. But a made-up test number (99966 X yyyy) is no longer
      given an account: Telegram sends an "SMS" code and refuses X five times and six times
      (PHONE_CODE_INVALID), as others have reported since 2025. Signing in for real needs an account that
      exists: one made on the test DCs from a Telegram app in test mode, or a real account on the main
      DCs (the owner's decision).
      Left: signing in on Telegram's DCs with a real account (above); `FILE_REFERENCE_EXPIRED`
      (the message fetched again); the CDN (`upload.fileCdnRedirect`); sending photos.

## The view kept between starts (branch `keep-view`)

- **Done:** the window keeps the service on show and, for a service with servers (Discord), the channel
  open (its server is the channel's own), as `LAST_SERVICE` and `LAST_CHANNEL` in ECHAT.INF's [OPTIONS]
  (a service's code and an id only, never a name or a message). The next start shows that service when
  it is on and opens the channel when its row comes and is still there; else the default, silently.
  Written in an idle turn after a switch or an opened chat, and at the quit. `ui/keepview.c` (no GEM)
  with `make test-keep`; the rig is `standin_rig.py --discord` (`run_discord_keep`).
- **Left:** the net layer gives a guild only by name (net.h), so the server is found through the
  channel; a deleted channel in a server that is still there opens the default server, not that server.
  An id for the guild in net.h would close it (a decision for the hub: net.h is shared).

## Phase 1a: what is left (13 Dec)

- **Adapter, done 12-13 Dec** (all in `make itest`): retries after a lost line, FLOOD_WAIT, named media,
  list paging, the blurred thumbnail, sending photos, mute and pin, sign-out, an expired file reference
  fetched again, the user's own api_id (decision 11). Left: photos from Telegram's CDN
  (`upload.fileCdnRedirect`; TLS.OVL has no AES-CTR yet) until the survey shows real chats meet them;
  progressive JPEGs shown blurred until the survey counts them (common's decision on a progressive reader).
- **Window, under way (batch 2):** key_file, Send photo, the photo viewer and Save photo, the thumbnail,
  the reply line's 4 lines and Send, Tab between list and line, the pinned mark, Mute and Pin, notices
  and the title's count, Sign out, the password's progress dialog with Stop, mono.
- **Then:** EChat's speed rig (`tests/hatari/speed.py` on common's `tests/speed/speed.py`, the guidelines'
  times on `Falcon-4:16`, `Falcon-4:256` and mono); the icon (the owner's decision); the read-only survey of a
  real account (when the owner can scan); the release and the phase report.

## What is in 0.7 (release candidate branch `rc07`, 19 Dec 2026; nothing released, `VERSION` stays 0.6)

Three branches from the same base, merged:

- **Features (`f07`):**
  - a photo's empty box says "Loading the photo..." and, if it failed, "Photo not loaded";
  - Hebrew in a sponsored message is drawn right to left, as a message's;
  - Delete chat (with "Also delete for <name>") and Leave group or channel, each asked first;
  - links in messages (t.me, `@name`, invite links, web addresses) drawn underlined and followed by a click;
  - Chat > Find people and groups... (Shift+^F): own chats at once, the service after a pause;
  - Join a public channel or group found by a link or a search, or just look.
  The stand-in takes joining and leaving; a real account never does (checked by `make itest` and the window rig).
- **Color (`colour`, DESIGN decision 14):** the family's blue headings, unread counts on blue badges, round
  avatars, green read check marks, and with 256 colors a tinted chat. Mono is unchanged and 16 colors keep 0.6's grays.
- **Other machines (`mach`, DESIGN decision 12):** ECHAT.PRG without the 68030's 64-bit instructions (a 68060 runs
  it, with `tls060.ovl` beside `tls.ovl`), `make check060`, the FireBee package (`make firebee`, ColdFire code, tested
  under QEMU with `make test-cf`), `make dist` making two zips (the standard one last), TLSBENCH under ARAnyM's 68040.
  The 68040 is not a supported row; the real CT60, CT63 and FireBee are a tester's.
- **Rigs:** the window rig runs links, find, join, delete and leave, and takes `XDISPLAY` (or `RIG_DISPLAY`);
  the speed rig has two rows more, "find dialog opened" and "link clicked: chat opened".

Speed (`tests/hatari/speed.py`, interleaved pairs, two of each, AESGAP longest stretch in ms; the commits that
carry the figures say the rest):
- the f07 features over their base (no color): every old row within a tick, except the chat with a photo's turns
  55 -> 60 (the loading label) and a context menu 40-45 -> 50-55 under NVDI (the new items);
- the merged result over 0.6: the color work's rows (Backlog, "Faster bubbles") and, new, the context menu
  45 -> 50 and About box closed 140 -> 160 under NVDI;
- the new rows are over their limits: **the find dialog opened** 260-265 on Falcon-4:16 and 170 under NVDI (limit
  150; TT mono 110), the same without the color work. Not yet profiled; a lever is drawing the list's rows
  only when the first search answer comes.

## 0.8.1 candidate (branch `release-0.8.1`, 22 Dec 2026; nothing released, `VERSION` stays 0.8)

- **The log** says a service's start, a missing TCP/IP stack or TLS.OVL, and the kind of question a service asks
  (words and a number only).
- **A service that can't start says so in an alert**, once a session for each cause, besides the status line:
  - no TCP/IP stack: the alert below (`svc_start`); the stack is asked again on every start, so starting STinG
    or MiNTnet and switching the service on again works without quitting EChat;
  - TLS.OVL missing or too old: the alert that was already there (`crypto_ready`), unchanged.
- **Words for the owner to confirm:**
  - No stack (`%s` is the service's name):
    "No network software (STinG|or MiNTnet) is running, so|%s can't connect.|Start it, then switch the|service on again."
    (The wording is decided, 1 Jan 2027.)
  - TLS.OVL (as before): "EChat needs TLS.OVL 1.28 or later|beside ECHAT.PRG: copy it from|EChat's release."
- **The check:** `tests/hatari/window/standin_rig.py WORK --nostack Falcon-4`: a machine with no stack (no
  FAKESTNG) and one with no tls.ovl, Telegram and Discord both on; each alert is shown once, not again for the
  second service or after a service is switched off and on in Settings; the log names the cause.

## Planned: other machines (decided 16 Dec 2026, built only on the owner's order)

By the family's rules (ATARI-APP-GUIDELINES 7.4 and the end of 6.5, TEST-MATRIX); DESIGN decision 12. In this order:

1. **68060** (CT60/CT63, Milan, Hades): no third package, no second program. **Done on the build machine and in
   Hatari's 19 Dec 2026; the real CT60/CT63 is a tester's.**
   - ECHAT.PRG must not use the 64-bit `mulu.l`/`divu.l` or MOVEP: a 68060 traps them, an exception where no
     support package is installed. **Found** (read from the disassembly, then Hatari's CT63 stand-in with no support
     package stopped on it, "Exception number 61" in `__muldi3` at the start): (a) the cross compiler's libgcc
     is 68020 code, and ECHAT.PRG linked its `__muldi3`, `__divdi3`, `__udivdi3`, `__umoddi3` (also an illegal
     instruction on an ST's 68000): common's `ll64.c` now goes ahead of `-lgcc`, no libgcc member is linked;
     (b) `mtp_pq.c`, built `-m68030` for speed, has eight 64-bit `mulu.l`: it is built twice, the second copy
     (`-m68060`, `mtp_pq_nw.o`) for `_CPU` 40 or more except a 68080, chosen when a key exchange begins
     (`mc_pq_nowide`). EChat has no assembly of its own and no MOVEP; PIC.OVL has no 64-bit form. `make check060`
     (`tools/check060.py`, in CI) is the check: common's `vdecovl/no060.py` on each object of the link, no libgcc
     member, no MOVEP in the sources, `nf_on` 0 in the image. (`mkfirebee.py --68060` no longer exists in common.)
   - 60 files are a speed option in the standard zip (`tls060.ovl` already; a `pic060.ovl` only if a measurement
     shows a gain), picked at the start on `_CPU` 60 without `_CF_`, when the file is beside the program. EChat
     has no `_CPU` test of its own: `tls_ovl.c` picks `tls060.ovl` (checked: `_CPU` >= 60, not `_CF_`, not
     `cpu_is_080()`; the CT63 rig's log says "loaded from tls060.ovl"). **No `pic060.ovl`**: PIC.OVL 1.7 has no
     64-bit form, so there is nothing to avoid, and no measurement of a gain was made (open: the hub or a tester
     with a CT63 could time a photo with and without a 060 build; DSP photos need a Falcon's DSP anyway).
   - Rig: `standin_rig.py WORK CT63` (Hatari's 68060 stand-in, common's `machines.py`) passes: signing in, the
     list, chats, photo, the viewer, QR and password, as on `Falcon-4` (which still passes, its shots the same as
     the commit before but for the clock). It now copies `tls060.ovl` beside `tls.ovl`; without it the CT63
     stops at the key exchange in tls.ovl (`NO_TLS060=1`). Common's `xaaes --machine ct60` (a 68040 saying
     `_CPU` 60, MiNT 1.17.0 with XaAES, no network stack there): ECHAT.PRG starts, draws and quits cleanly
     ("Offline: no TCP/IP stack", `QUITSTEP out of the AES`); the Direct connection under MiNT has no rig yet
     (EChat's needs STinG or MiNTnet and FAKESTNG-like plumbing: a task of its own). True-color cards (Radeon,
     SuperVidel) are the gate's row 5 (ARAnyM, fVDI at 32, 24 and 16 bits): not tried.
   - Open for the hub (common): `tls_ovl.c` picks `tls060.ovl` only on `_CPU` >= 60; a 68040 (Milan040, an
     Afterburner040) traps the same 64-bit forms, so `>= 40` would suit it (EChat's pq choice already uses 40).
2. **Vampire V4SA (68080):** no build of its own and no AMMX; not a 68060. **Read through; the unit table runs on
   the build machine; every run is a tester's V4SA and log.**
   - `cpu_is_080()` tells it (its `_CPU` reads 80, 40 or 60); it takes the 68030 files, never the 60 ones
     (decided 15 Dec 2026; `tls_ovl.c` does). EChat's own code never looks at `_CPU`: the places are common's
     (`tls_ovl.c`: checked, asks `cpu_is_080()` first; `pic_ovl.c`: `_CPU` < 20 or `_CF_` only, one PIC.OVL for
     all; `ovl.c`'s cache flush: `_CPU` 40 `cpusha`, 60 and up also a `movec cacr` write, unverified on a 080;
     thresholds of 20 in `text.c`, `clip.c`, `bgwork.c`). The pq copy's rule is `mtp_pq_nowide_for(cpu, is080)`,
     tested over a table with the V4SA on each of its four `_CPU` readings (`make test`).
   - NatFeats are probed only where the INF says `NATFEATS=1` (`nf_on`, 0 in the shipping image: `make check060`
     checks it; `nf.S` gates `nf_probe` and `nf_find` on it and takes the vector from VBR). A first start with no INF
     probes nothing. Nothing to fix.
   - SAGA screens: chunky 8-bit modes are an ordinary 256-color screen through the VDI; 16 and 32 bits are the
     true-color path EChat already has (photos through `scrfmt`/`tcpix`, `planes > 8` in `ui/echat.c`; the
     theme's pens 16-31 aren't set past 8 planes). Run in Hatari's Falcon at 16 bits (`standin_rig.py WORK
     Falcon-4:65536`): no crash, the whole sign-in, lists, chats, photos in color, settings and the password work;
     two differences from 256 colors: the viewer opened a photo at 429x321 where 256 colors gave 572x429 (3/4: the decode's memory on a 4 MB Falcon at 16 bits, `ph_viewer_decode`'s retry: designed), and the
     QR sign-in's dialog was half drawn at the rig's screenshot (one second after its line; its code wasn't read
     back; the sign-in completed). Not looked into: for a hub or tester's SAGA log, and not true-color support to
     build now.
   - No rig: real hardware and a tester's log (the log names the TLS file: "loaded from tls.ovl").
   - Direct on a V4SA, audited 28 Dec 2026 (branch `direct-fb-v4sa`): no gate in EChat's code stops it (the TLS file by
     `tls_ovl.c`, `crypto_ready`, `tcp_ok`, Settings' Direct choice all take a `_CPU` of 20 or more; the pq copy
     by the unit table, ten machines). Open, for a tester: the stack and its Ethernet driver, and the `_SND` the
     V4SA's TOS says (EChat offers the DSP where bit 3 is set). Hatari's Falcon (the 68030 files a V4SA takes), `standin_rig.py WORK --discord Falcon-4:16`: PASS, Direct to the
     stand-ins, key 11.1 s on its DSP. ECHAT.LOG now has a `machine` line
     (`_MCH`, `_CPU`, `_CF_`, 68080, `_SND`, the screen). The checklist: docs/HARDWARE-TEST-FIREBEE-V4SA.md;
     the three `common/` guesses: docs/PROPOSAL-COMMON-FB-V4SA.md.

3. **FireBee (ColdFire V4e):** native, in a package of its own (decided 22 Nov 2026). **Built and tested under
   QEMU on 19 Dec 2026; everything on the machine is a tester's FireBee and log.**
   - Two zips a release, nothing loose: `echat-x.y.zip` and `echat-x.y-firebee.zip`, the same file names, every
     file ColdFire code. `make dist` makes both (the FireBee's: `echat.prg`, `tls.ovl` = common's `tlsfb.ovl`,
     `echat.hyp`, `echat.ref`, the icons); `release.yml` publishes the FireBee zip first, then the standard one,
     and fails unless the API lists the standard zip last (EUpdate up to 2.14). The workflow change is untried
     until a release.
   - Build: `make firebee`, common's `mkfirebee.py --chdir atari`: its rules (`-mcpu=5475`; `cpucheck_cf.S`; no
     libgcc, `ll64.c` is in the program's objects since the 68060 work; each source's own assembly checked for
     EMAC and Line-A words: none) over `atari/Makefile`, the Makefile being in `atari/`. 86 objects,
     503 KB; no `(bad)` in the disassembly. (`tools/mkcf.py` is gone: `--chdir` made the same ECHAT.PRG, byte for byte.)
   - TLS: `tlsfb.ovl` as `tls.ovl` (C for GCM and IGE); no `tls060.ovl` in that zip.
   - PIC.OVL: none. `pic_ovl.c` never loads it where `_CF_` is set, and the program links `pic.c` with the DSP
     part guarded at run time (no DSP on a FireBee), so photos use the CPU's own path. Nothing to ask the hub.
   - Screen: 16/32-bit through `tcpix`; past 8 planes theme.c's pens 16-31 aren't set, colors come from the
     pen-nearest of 0-15 and the RGB roles; some FireBees run 8-bit. In Hatari's 16-bit Falcon: no crash and
     the whole sign-in and the chats work; two differences from 256 colors. (1) The viewer opens a photo at
     429x321, not 572x429: `ph_viewer_decode` retries at 3/4 size when the decode's memory isn't there ("ECHAT photo
     ... at 429x321: memory" in the log), on a 4 MB Falcon at 16 bits: designed, not a fault; a FireBee has
     64 MB or more. (2) The QR sign-in dialog was half drawn at the rig's screenshot: its frame and first lines
     down to y=125 of a 272-high dialog, no code, no buttons, one second after the `ECHAT qr dialog` line, which
     is printed after `qr_paint`; the sign-in then completed. Looked for by reading `qr_dialog`, `qr_paint`
     and `qr_draw` (the dialog is common's, the box and the code drawn by `fill` at pens 0 and 1): no cause found,
     it needs a Hatari run with shots at 0.2, 1 and 3 s (Hatari was not free); other dialogs (country, settings,
     password) draw whole at 16 bits. Not true-color support; the owner decides whether it matters.
   - Alerts: each build names the other package on the wrong machine (`cpu_alert` / `cpu_cf_alert`, in
     `ui/echat.c` already). Run only through common's `test_cpucheck`; EChat's own on the FireBee stand-in
     (`FireBee:16`), a Falcon and an ST wait for Hatari.
   - Tests: `make test-cf` (QEMU `cfv4e`, in CI): pq's two copies and `tg_chat_id` as ColdFire code, answers and
     output the host's. Not run: the window or the Direct connection on the FireBee stand-in (Hatari); GEM, the
     screen, STinG and the real speed only from a tester's FireBee and its log.
   - Direct on a FireBee, audited 28 Dec 2026: no blocker in EChat's code. The ColdFire build has no DSP part
     (`tlsfb.ovl`, none in the zip) and `_CPU` 60 passes every gate; `make firebee` (102 objects, 638 KB),
     `make test-cf` and common's ColdFire `test_tlsfb` (TLS 1.2 connections as ColdFire code) pass. The FireBee
     stand-in cannot run Direct: the standard ECHAT.PRG shows the FireBee-package alert there (seen, 28 Dec,
     `standin_rig.py WORK FireBee:16`), and Hatari has no ColdFire CPU for the FireBee build. Only a real
     FireBee shows Direct, the stack (MiNTnet, a real Ethernet driver) and the speed.
   - 68040 (Milan040, Afterburner040): **unverified, and not a supported row** (decided by the hub 19 Dec 2026): it
     runs the 68030 build, `tls_ovl.c` keeps `_CPU` >= 60 for `tls060.ovl`, and a tester with a real 040 decides
     (the patch for `>= 40` stays unapplied). Run in ARAnyM's 68040 (EmuTOS 1.4, FreeMiNT, XaAES,
     fVDI; `tests/aranym/run.py`, `make -C atari tlsbench`): TLSBENCH.TOS loads each file as TLS.OVL and
     computes a key exchange's 2048-bit modular exponentiation (answer checked against Python's), SHA-256,
     AES-IGE and pq. Both files load and give the right answers. **Not faster, slower: six exponentiations took
     386 to 460 ms with tls.ovl and 1543 to 1950 ms with tls060.ovl.** ARAnyM does the 64-bit `mulu.l` itself
     and never traps it, so it can't show a real 040's support package; there the 030 file crashes without
     one, and with one pays a trap a multiply. Only a real 040 settles which is faster there.
   - Direct in ARAnyM's 68040 (28 Dec 2026, common at 3e1230cb; `common/tests/aranym/run.py --inet`, MiNTnet, ECHATT.PRG against
     the Telegram stand-in; sign-in to the chat list: passed in all three runs). With patch 3 applied in a scratch copy only
     (`>= 40`; not in this tree) and tls060.ovl beside the program: ECHAT.LOG "TLS.OVL 1.32 loaded from tls060.ovl", `_CPU 40`,
     DC 2's key 11885 ms. Without tls060.ovl (same build): "loaded from tls.ovl", 10461 ms. This tree unpatched, with
     tls060.ovl present: "loaded from tls.ovl", 10464 ms (the file is not taken below `_CPU` 60). ARAnyM does the 64-bit
     `mulu.l` itself, so it shows the file loads and runs a real sign-in, not a real 040's speed. Discord's stand-in not run there.

No speed pairs on these machines: the stock ones (Falcon-4:16, the reference configuration) set the speed.

## Discord, before Signal (decided 19 Dec 2026; steps 3, 4 and 5 built on branch `discord-adapter`, 20 Dec, the non-UI part; starts after 0.7)

EChat becomes a multi-service client: Telegram and Discord connected at the same time (DESIGN decision 15).

- The look: **layout A, the owner's choice** (a service rail on color screens, a Service menu with Alt+1, Alt+2, Alt+Tab everywhere and as
  the only way on mono and small screens). Option B (View, All services: one list, newest first, TG/DC tags) is not planned.
- Order of work (bot account): 1. a service interface in EChat (chats, history, send, events); 2. Telegram moved behind it with no
  visible change (the window rig and the speed rows must not move); 3. Discord read-only; 4. sending; 5. photos and
  attachments. Each driver can be an overlay so that a small machine loads only the service it uses.
- **Steps 1 and 2 (audited 20 Dec 2026): the interface and Telegram behind it were already there.** `src/net/net.h`'s `ECN_NET`
  (list, open, send_text, get_photo, events through `step`/`poll`) is the service interface; `ui/echat.c` keeps one `svc[]`
  entry per `ecn_nets[]` line and calls Telegram only through it. The one gap was the host: `atari/echat_host.c` kept a single
  table of settings and a single api_id/api_hash for every service. Now each service slot has its own `ECN_HOST`
  (`echat_hosts[i]`), settings and key pair (`echat_set(slot, ...)`, `echat_api_*(slot, ...)`); no visible change.
  `tests/net` checks that the registry fits the slots and its names are unique.
- **Step 3, read-only bot adapter: built (20 Dec), against the stand-in only.** `src/net/discord/` (prefix `dc_`): the Gateway
  over common's `ws.c` (HELLO, heartbeat with jitter and an ACK check, IDENTIFY with GUILDS, GUILD_MESSAGES, DIRECT_MESSAGES and
  MESSAGE_CONTENT, READY, GUILD_CREATE read into one fixed 128 KB buffer with bigger events skipped and counted, MESSAGE_CREATE
  into the open chat or an unread count, RESUME with a back-off and the 5 s IDENTIFY spacing), REST over `http.c` (Bot
  authorization, the User-Agent, 429 `retry_after`, an empty bucket waits a second), chat rows (guild and category in `ECN_CHAT`,
  DMs from their first message), history by `before=` oldest first, text only (reply quote, `[file]`, `[embed: title]`,
  `[sticker]` and reaction chips as lines). The token is `ECN_ASK_TOKEN` (a masked dialog in the window, kept encrypted by the
  host as DCTOKEN), the service is in Settings and off by default, and `SERVER=host:port` in `[DISCORD]` points it at a plain
  stand-in. Every row is marked read-only until sending lands. Checked by `make test` (`test-dc`: 37 checks), `make itest`
  (`tests/discord/run.py`, nine scenarios on 127.0.0.1: sign-in, rows, history and older pages, push and unread, lost link and
  RESUME, refused token, kept token, a 200 KB GUILD_CREATE skipped and a 100 KB one taken, 429, no ACK), `make -C atari`,
  `make check060` and `make firebee`. **Not run: the Hatari rigs** (the window rig, the token dialog and a Discord row in
  the list are untried), real Discord, TLS to discord.com (never tried: needs the probe, risk 1 of the feasibility study).
  Patches for the hub: `patches/0001` (ws.c) and `patches/0002` (json.c: `keep_nl`, `js_num_ms`, `js_put8`).
  Left: mention names (`<@id>` stays raw), thread and forum channels, the channel order Discord intends (rows come as the
  Gateway lists them), an unread count from Discord's own read state (a bot has none: ours alone), a non-blocking connect
  and REST (they wait as `conn.c` and `http.c` do, through `pf_idle`), a session kept across EChat's starts, and the speed
  rows with Discord on. (The tree in the list is built: see "The window" below. Photos, `zlib-stream`, replies and
  permissions are done: see "The rest of the non-UI work".)
- **Step 4, sending (bot account): built (20 Dec), against the stand-in only.** `send_text` checks and queues one message, `step`
  POSTs it to `/channels/{id}/messages` (JSON through `js_put8`, so UTF-8 and Hebrew go as typed; `allowed_mentions` parse
  none, so a typed `@everyone` pings nobody). One send at a time (a second returns `ECN_E_NOTYET`, the text stays in the field).
  Over 2000 characters (counted as characters, not bytes) nothing is sent or cut: `ECN_E_NOTSUP`, the text stays, and the
  status line says "Too long for Discord: N characters, 2000 at most". A reply (the reply line's id) goes as `message_reference`
  (`fail_if_not_exists` false). The sent message is shown from the POST's answer and its id remembered, so the gateway's
  MESSAGE_CREATE echo is dropped: one line, also when the echo never comes. A 429 on a POST keeps the message, gives
  `ECN_EV_WAIT` and asks again after `retry_after` (five times, then a status line). A 403 turns that channel's row read only
  (`ECN_CHAT_READONLY`, from then) with one status line, never an alert; other refusals are a status line; no answer at all is
  the one alert. Rows start writable until the permission maths below says otherwise; the 403 is how the bot learns what the maths can't know.
  User-Agent now the form Discord requires, `DiscordBot (https://github.com/whomper/EChat, 0.7)`, 50 characters: **it needs
  `patches/0003` (common's `http_user_agent` 48 to 64 bytes) in the hub, and the adapter does not build without it** (a
  compile-time check says so). Checked: `tests/standin` (`--post403`, `--post429 N`, replies, the 2000 limit), `make itest`
  (`send`, `hebrew`, `toolong`, `send403`, `send429`: 14 scenarios), `make test`. Not run: the Hatari rigs, real Discord, TLS.
- **The window for several services (DESIGN 15, layout A): built (20 Dec), against the stand-ins only** (branch `discord-ui`,
  `ui/echat.c`). `items[]` still holds every service's rows; `order_items` puts the rows that show first (the active service's,
  in its guild's tree) with their headings among them (`nvis` rows are the list, `nitems` the whole), so the Telegram-only list is
  the same code path as 0.7's. A row is filed by `ECN_CHAT`'s `guild` and `category` (a service that gives one is a tree:
  `svc_tree`): direct messages first (newest first), then the picked guild's channels by category, in the order the service
  gave them; a category's heading folds on a click (Left and Right in the list's keys), a folded one's unread count is on its
  heading; the heading of the list opens the server picker (the latest used first), and a service without servers opens the
  service choice there. **The rail and the Service menu exist only while two or more services are on** (so Telegram alone is
  0.7's window, pixel for pixel: checked on Falcon-4, TT mono and the speed rows); the rail (46 pixels, a square for each
  service, its letter, the active one framed heavily, the unread count on a red box) only on a color screen of 640 pixels or
  more; Alt+1, Alt+2 and Alt+Tab wherever two are on; on mono and small screens the Service menu (between Chat and Options)
  is the way and the list's heading shows "D 5" (letter and unread count). Each service keeps its list position and the chat it
  had open; the status bar gives every link's words ("Telegram: Signed in  Discord: Online"; a job's fraction alone while one
  runs); the window's title names the service on show. The rigs: `tests/hatari/window/standin_rig.py WORK --discord MACHINE`
  (both stand-ins, `discord_standin.py --world`: a second server, a second category and a direct message): the rail or its
  lack, Alt+1/2/Tab, the tree, a category folded and opened, a chat opened and a message sent, the picker, and Discord
  switched on and off in Settings with the window going back to Telegram alone.
  **Discord over TLS, the root certificates (1 Jan 2027):** `standin_rig.py WORK --discord-tls Falcon-4` (`make test-rig-tls`):
  a throwaway test CA (`tests/standin/mkcerts.py`, valid 2020-2040, fake name `fake-discord.test`, found through a small DNS of
  the rig's own) as CACERT.PEM beside ECHATT.PRG, `discord_standin.py --tls-cert --tls-key` serving https and wss, the INF's
  `SERVER_TLS=1`; the service must come online and ROOTS.DAT be made. `--discord-tls-unfixed` with `ECHATT_PRG` a build
  without the fix (`make test-rig-tls-unfixed`) must show "no root certificates" and no chat. `make test-zip` (in `make test`,
  `tests/zipcheck.py`): both release zips hold cacert.pem, the FireBee's tls.ovl is tlsfb.ovl renamed, and the code opens
  cacert.pem and roots.dat.
  **Rig race on the wrong-code alert (1 Jan 2027):** on Falcon-4:256 with NVDI the rig's Return could arrive before the alert was
  drawn and be lost, so the alert stayed up until the rig's 60 s wait ran out (3 of 6 runs before, 0 of 3 after a 1.5 s wait
  before the Return; the alert path is identical in 0.8 and now, so it was the rig, not the program). Seen once, and unrelated:
  a 0.8 run failed 13 checks in the links and find-dialog scenes (149 ok), and passed in the other two runs.
  Left: a "+" square (Settings does it), the rail's link ring (the status bar has it), voice channels (not listed), the guild
  and the folds kept between starts, the service on show kept between starts, a heading's own keys (Left and Right are on
  the cursor's row), the list's unread bar on a heading.
  Left: editing and deleting our messages (below), typing indicator, sending to a DM the bot has not been messaged in.
- **The rest of the non-UI work (20 Dec 2026, against the stand-in only; `make test`, `make itest`: 36 Discord scenarios, `make -C atari`,
  `make check060`; the Hatari rigs not run).** `src/net/net.h` is unchanged (the service now says `ECN_CAP_PHOTOS`,
  `SEND_PHOTOS` and `REPLY`, and gives `take_data`/`free_data`). **No new common/ file and no new patch**: the one thing common
  lacks is a resumable inflate (below).
  - *`zlib-stream`* (`dc_zlib.c`, 2 KB of code): the connection asks for `compress=zlib-stream` unless `[DISCORD]` `COMPRESS=0`.
    common's `inflate.c` can't do it (its reader takes the end of its input as damage, and the stream goes on in the next message
    with the window of the last), so `dc_zlib.c` is a small decoder of its own: a whole message in (it ends in `00 00 ff ff`,
    ws.c's messages joined until it does), its blocks decoded, the 32 KB window kept, an event too big for the 128 KB buffer still
    decoded (the window stays right) and counted as skipped. A packed message over its 32 KB buffer, or damage, makes the adapter
    connect again without compression. If the hub gets a resumable inflate (a mode of `inflate_open` that leaves its state at a
    block boundary), `dc_zlib.c` can go. Speed on a real 68030 not measured (the decoder reads a bit at a time, as zlib's `puff`
    does): the gain is the TLS work, which is paid on the packed bytes (a 128 KB GUILD_CREATE packs to 10 to 30 KB).
  - *Resume and reconnect*: INVALID_SESSION false forgets the session (and the sequence number) and IDENTIFYs after 1 to 5 s and
    never within 5 s of the last IDENTIFY; true resumes again, twice at most, then IDENTIFY; close codes 1000, 1001, 4002, 4003,
    4005 start a session anew, 4007 and 4009 as before, 4008 backs off five seconds, 4004 asks for the token, 4010 to 4014 are one
    alert, the rest resume. After a new session while a chat is open, its newest page is asked for again (the window takes a
    message it has as a change), so what came while the link was down is not lost. A RECONNECT used the connection it had just
    closed (use after free, found by the sanitizers): fixed.
  - *Permission-aware rows* (`dc_perm.c`): VIEW_CHANNEL and SEND_MESSAGES from `@everyone`'s role, the bot's roles, the channel's
    overwrites (`@everyone`, then the roles together, then the bot's own) and the owner and ADMINISTRATOR bypass; permissions kept
    as their low 32 bits (no 64-bit numbers), roles by the low 32 bits of their ids. GUILD_CREATE gives the bot's own member
    (`members`); when it doesn't, or a role of the bot's or `@everyone`'s changes (GUILD_ROLE_UPDATE and DELETE) or its roles do
    (GUILD_MEMBER_UPDATE), the guild's member, roles and channels are fetched again, one call a turn. CHANNEL_UPDATE recomputes a
    row. A read only channel is `ECN_CHAT_READONLY` from its first row and a send to it is refused with the status line and no
    POST; a 403 learned before is forgotten once the maths say yes. Not done: a timed-out bot (`communication_disabled_until`),
    threads' own permissions, a 403 that the maths didn't foresee still turns the row read only as before.
  - *Replies*: a reply's `message_reference` id is `ECN_MSG.reply_to`, which the window already turns into its quote line when it
    has that message. The inline "[re Name: ...]" line stays only where the adapter has not given that message to the window in
    this chat (a ring of the last 96 ids): an older page, a deleted message. Edge: a quoted message that is loaded later (scrolling
    back) then shows both the line and the window's quote.
  - *Photos and attachments*: the first image attachment (JPEG, PNG, GIF, WebP, with a size) is the message's photo
    (`ECN_KIND_PHOTO`, its size, the caption as text); other files stay `[name]` lines. `get_photo` fetches the message again
    (Discord's attachment urls expire), then the media proxy's `?format=jpeg&width=&height=` (640x480, the big one 1600x1200), else
    the original when it is a picture of at most 2 MB; only from Discord's own hosts, and never with the token. `send_photo` is a
    multipart upload (the file read a chunk a turn into one buffer: 8 MB at most, a caption of up to 2000 characters, refused at
    once for a read only channel). **Not verified against Discord:** that the media proxy takes `format=jpeg` for attachments (the
    fallback to the original is for that), and whether its JPEG is progressive (pic.c's tjpgd path reads baseline only; the DSP
    and libjpeg builds read more): both want the first look at real Discord. Memory with the service on is now about 280 KB (the
    128 KB event buffer, 32 KB for the packed one, 34 KB of inflate window, some 85 KB of tables for 256 channels and six
    events) and a photo or an upload holds its bytes whole (a fetched JPEG is some 100 to 300 KB, an upload up to 8 MB): to be
    measured on a 4 MB Falcon (a smaller `GWBUF` and a smaller channel table are the levers); the code is some 34 KB.
  - *Editing and deleting our own messages*: **not done, and `ECN_NET` has no hook for it** (it has `ECN_EV_DELETED` and
    `ECN_MSG_EDITED` for what comes in, and no `edit_text` or `delete_message` call). Needs a decision on the interface (a call
    each in `ECN_NET` and a menu item in the window, which is the UI's); Discord's side is `PATCH` and `DELETE`
    `/channels/{id}/messages/{id}`, own messages only. Incoming edits and deletes are already shown.
  - Stand-in additions: `--pad-random`, `--break-zlib`, `--close-after`, `--op7-after`, `--resume-invalid(-true)`, `--perms`,
    `--no-member`, `--channel-update-after`, `--role-update-after`, `--no-proxy`; its attachments' urls name it, and it serves the
    CDN and the proxy, one message, and multipart uploads. The user guide has a Discord section (making the bot, the Message
    Content intent, the invite, the token); its Settings wording follows NEXT.md's description of the window and wants a check
    against the UI agent's build.
- Native on the Falcon and up (TLS 1.2 or newer). To check first: whether tls.ovl takes Discord's certificate chain, a
  WebSocket upgrade, zlib inflate, and JSON in the memory left beside Telegram.
- **The person's own account: prepared (decided 23 Dec 2026), against the stand-in only, NOT released, never run against Discord; it waits for a
  first live check.** Branch `discord-user`. Everything about Discord's side of a user account below is from memory, not fetched or verified,
  and marked **[K]**; the code ignores unknown fields and defaults missing ones. Bot stays the default.
  - *Choice*: `ECN_CAP_ACCOUNTS` (net.h), Settings > Discord > Account: **Bot** or **My account** (`[DISCORD] ACCOUNT=bot|user`, default bot,
    handed to the adapter as the setting `account`). Choosing My account and OK shows the family's question alert once (EChat is unofficial, not made or approved by Discord; subject to Discord's own Terms, read discord.com/terms; use a spare account if unsure: five lines
    of at most 30 letters, no summary of the terms; Use it / Cancel, Cancel the default); changing the kind stops the
    service and starts it again. The token is kept as `DCUTOKEN` (the bot's `DCTOKEN` stays), encrypted by the host, typed into the
    window's dialog ("Sign in to Discord", "Your account token:"), never in a file, the log or a message.
  - *Adapter* (`src/net/discord/dc_net.c`): REST `Authorization` is the bare token and the User-Agent says what EChat is
    (`EChat/0.8 (...)`, not `DiscordBot`); IDENTIFY: `capabilities` 16365 [K] (the usual client's 16381 without DEDUPE_USER_OBJECTS,
    so a DM's recipients stay inline), `properties` os/browser/device, `presence` invisible [K], no intents; `compress=zlib-stream` kept.
    READY [K]: `user`, `session_id`, `resume_gateway_url`, `private_channels` (type 1 DM, type 3 group chat with `recipients`; an unnamed
    group chat is titled with its members' names; `recipient_ids` without `recipients` would give "Direct message": untried), `guilds`
    (each with its `channels`; the name at `name` or `properties.name`), `read_state` (`{entries: [...]}` or an array; an entry's
    `last_message_id` against the channel's newest, and `mention_count`: unread is 1, or the mentions, no true count exists). No
    permission maths and no permission REST calls: rows start writable and a 403 on a send turns one read only (the same
    mechanism as before). `CHANNEL_UNREAD_UPDATE` [K] makes a server channel's row newer and one more unread; MESSAGE_CREATE is as in bot mode.
  - *The tables*: 256 rows stay. An own account takes up to 64 direct chats (the newest by `last_message_id`), then the servers with
    the newest messages (their newest channel message; up to 24 servers, up to 40 rows of one server, 512 servers looked at), and one
    status line says what did not fit ("Online: N servers and M chats don't fit and are left out"; the counts go to the log, nothing else
    of it). Not done: choosing channels inside a server by recency, a way to pick which servers show.
  - *A READY too big for the buffer* (an own account's buffers are 256 KB and 64 KB for the packed message, a bot's 128 KB and 32 KB):
    the first message after the IDENTIFY that is skipped is taken for the READY; the account's id (`GET /users/@me`) and its direct
    chats (`GET /users/@me/channels`) come by REST, one call a turn, no session to resume, the servers are not shown, status "Online: too
    much data for servers: direct messages only". A packed READY over 64 KB breaks the zlib stream, so the adapter connects again
    without compression first (two IDENTIFYs, 5 s apart): the levers are `U_ZIN` and `U_GWBUF`.
  - *Slow and quiet*: REST calls at least 1 s apart and at most 30 a minute (a bot: 100 ms), 429's `retry_after` honoured as before, the
    IDENTIFY spacing of 5 s as before; a history page only for a chat that is opened; no typing sign, no acknowledgement of reading
    (opening a chat clears the mark in EChat only), no subscription (op 14), no presence but invisible. **The first run is read-only until
    the person sends something**: a session makes the gateway handshake and GETs only; the one POST is a send the person made.
  - *Refusals*: a token the gateway (4004) or REST (401) does not take is asked for again (hint "Discord did not accept that token", the
    file cleared); an e-mail address typed in place of the token, a token under 12 characters or with spaces, are refused with a hint;
    INVALID_SESSION without a READY three times in a row [K: what an account that needs a check gets] stops the session with one alert
    ("Discord wants a check (code, captcha or unusual login) EChat can't do. Do it on discord.com, then sign in again."); a REST
    refusal (400 or 403) that says `captcha`, `40002` or `verify` [K] gives that alert once a session, then a status line; close codes
    4010 to 4014 give "Discord refused EChat's connection for this account. Its client protocol may have changed."
  - *Checked*: `make test` (`test-dc` 81 checks; the stand-in's own test with `--user`), `make itest` (eight scenarios more: `user`, `userpush`,
    `userbad`, `userinvalid`, `usercheck`, `usercaptcha`, `userbig`, `userlimit`; they check the stand-in's log for the bare
    Authorization, one IDENTIFY of a client's form, no REST call but the ones a window makes, no gap under 0.9 s), `make -C atari`,
    `make check060`, and the window rig (`standin_rig.py WORK --discord Falcon-4`: `run_discord_user` signs in with the stand-in's `--user`
    account, reads the tree, opens a DM, sends, and shows Settings' Discord page).
  - *Stand-in*: `discord_standin.py --user` (fake token `fake-user-token`; READY with `private_channels`, `guilds`, `read_state`; DMs with a
    history; the bare Authorization; spacing watched), `--invalid-always`, `--post-check`, `--post-captcha`, `--extra-guilds N`.
  - *Memory*: the adapter's code grew by some 7 KB (to about 41 KB); with the service on, a bot's adapter is about 285 KB (the account
    struct 90 KB, 128 + 32 KB buffers, 35 KB of inflate state) and an own account's about 445 KB (256 + 64 KB buffers), plus a 4 KB scan
    while its READY is read and the transient bodies (a history page up to 160 KB, a photo).
  - *To look at first on a live test (a spare account, read only)*: (1) whether the gateway accepts the IDENTIFY at all, and what close
    code or INVALID_SESSION it gives otherwise; (2) the READY's real shape: its size (skipped? the log says "ready too big"), where the
    guilds' names and channels are, whether `private_channels` has `recipients` or only `recipient_ids`, the read state's form, and
    whether guilds come in READY or as GUILD_CREATE after it (the code takes both); (3) the direct messages in the tree and their names,
    the unread marks against what Discord's app shows; (4) whether a server channel's new message arrives live; (5) the REST answers with
    the bare token, a history page of a DM, and one send as the account to a chat of one's own (the first POST); (6) the log's counts
    (rows left out, servers and chats). Watch the account for a warning from Discord.
  - *Risks*: Discord may end the account (the terms, read 19 Dec; its Developer Policy is unread); the capability bits and the READY
    shape are guesses and a wrong one can mean an empty list or a big READY; a heavy account's READY is likely over the buffers, so the
    fallback (direct messages only) may be the normal case, and then the answer is a streaming READY reader or bigger buffers; server
    channels' live messages are unlikely without op 14, which EChat does not send on purpose; the User-Agent and properties are honest
    (not a browser's), which Discord may treat differently; nothing here has been run over TLS.
- **The account: a bot account first; the owner's own account is considered later (decided 19 Dec 2026, changed from "own account first"; the own account is prepared 23 Dec 2026, see above, and bot stays the default).** A bot is the route Discord allows: it sees only the servers it was added to, and no personal DMs. What follows applies if a personal account is taken up later: all servers and DMs, so EChat would log in as a user. Discord's
  Terms (read 19 Dec; effective 15 Dec 2026) do not name this, but forbid "using any unauthorized software designed to
  modify the services" and scraping, and let Discord end an account that breaches them; its help article on
  automated user accounts and its Developer Policy could not be fetched (403), so they are unread. A bot needs none of this; for a personal
  account the risk is the owner's. Guardrails: the stand-in Discord server first, as with Telegram; the first live checks on
  a throwaway account, never the owner's; the owner's account only by his terms (read only, nothing sent, counts and
  timings reported, he types the login himself, nothing kept in the repo); no bulk or fast requests; the token read
  only from the owner's input, never in a file, a log or a message.
- Signal waits until Discord is in place (Signal is now being built: see "Signal through the Gateway" below).

## Signal through the Gateway (decided 24 Dec 2026: Gateway first; no Direct work, no SIGBENCH; the adapter and its stand-in built, branch `signal-gw`, 24 Dec)

Signal comes through the Gateway: signal-cli runs behind the existing `chat` service on a Pi or Linux box, and EChat speaks
a plain-TCP line protocol to it. **Built (24 Dec), against a stand-in only:** `docs/GATEWAY-SIGNAL.md` (the protocol the
Gateway session implements: framing as DESIGN 4.3, a pairing-secret challenge in both directions, the QR link flow, list,
history, send, reply, read marks, photos, errors, limits for a 4 MB machine, and every assumption about signal-cli marked
[K]); `tests/standin/signal_standin.py` and its self-test (`make test-signal-standin`); the adapter `src/net/signal/`
(`sg_net.c`, `sg_wire.c`, `sg_sha.c`: the third service, "signal", letter S), `host/signal/sglive.c` and `tests/signal/`
(`make test-sg`; 25 scenarios in `make itest`). **Decided 25 Dec 2026:** port 8880; Signal runs on the Pi; a spare Signal account first, the main account only after it
has been seen to work; a plain store of the last 10,000 messages; the exception to guideline 7.3 approved; the packages approved (JRE 25,
signal-cli 0.14.11, an own libsignal arm64 build). **Terms (decided 25 Dec 2026):** no summary of any provider's terms; the guide and README refer to each provider's own current terms. **The window's part is built (24 Dec 2026, branch `signal-gw`, `ui/echat.c`, against the stand-in only):** the rail's letter
S and the Service menu with Telegram + Signal and with all three (generic: a service's first letter, its color from its
place); a Settings > Signal page (the Gateway's address, `host` or `host:port`, 8880 by default, kept as `SERVER=` in
`[SIGNAL]`; no Connect and no DSP, as Signal has no Direct; a service switched on with no address gets the alert that opens
the page); the pairing secret in the Discord token dialog ("Sign in to Signal", "The Gateway's pairing secret (shown once
when the Gateway was installed):", a Secret field); the link dialog as Telegram's QR dialog (the same code, drawn again in
place on each fresh code, the countdown, a Cancel button and no phone-number button); the alerts below; Signal's rows are the
generic flat list (unread badges, reply, send, photo send and view are the generic code: no Signal drawing). Options >
Account... asks for a new code of a signed-out Signal and signs it out with its own alert. The rig:
`tests/hatari/window/standin_rig.py WORK --signal MACHINE` (three scenarios: the link with the QR read back and
refreshed, then the list; Telegram + Discord + Signal with a chat, a photo viewed and sent, a pushed message, the
phone-silence alert and the unlink alert; Signal alone with a failed link). **Proposed words, the owner to confirm**
(none of these are decided; `[ ]` are buttons, `|` a line break):
- Link dialog: title `Link EChat to Signal`; `On your phone open Signal, then Settings > Linked devices,` / `choose Link new device and scan this code.`; `A new code in 0:42`; `[ Cancel ]`.
- Pairing secret dialog: title `Sign in to Signal`; `The Gateway's pairing secret (shown once` / `when the Gateway was installed):`; `Secret`; `[ Cancel ] [ Sign in ]`; asked again with the adapter's `The Gateway does not accept that secret` or `That is not a pairing secret: 16 letters and digits`.
- No address: `Signal needs your Gateway's|address: its host, or|host:port (8880 if no port).` `[Settings...| Cancel ]`; a wrong address in Settings: `The Gateway's address is a|host name or number, with|:port if it is not 8880.`; the status `No Gateway address`.
- Unlinked: `EChat was unlinked from Signal|(on the phone or by the|Gateway). Link again?` `[ Link | Not now ]`; after 30 days of the phone's silence: `The phone was not opened for|30 days, so Signal unlinked|EChat. Link again?` `[ Link | Not now ]`.
- Link failed: `The code ran out before it was|scanned.|Get a new code?`; `The phone refused to link|EChat. Get a new code?`; `The phone has too many linked|devices: remove one in Signal,|Settings > Linked devices.|Then get a new code?`; `Linking to Signal failed.|Get a new code?`; each `[New code| Cancel ]`.
- The phone's silence (Gateway `H offline N`): status bar `The phone was not opened for N days` (back to `Signed in` on `Phone seen again`); from 25 days an alert `The phone has not been opened|for N days. Signal will|unlink EChat soon. Open|Signal on the phone.` `[ OK ]`.
- Gateway: `The Gateway does not answer.|Is it running, and is its|address right?` `[Settings...| OK ]`; `The Gateway has locked this|address out for a while.|Try again in a few minutes.`; the adapter's own other words (`This Gateway speaks another version...`, `The link to the Gateway was lost...`, send failures) in the generic alert.
- Sign out: `Sign out of Signal?|The Gateway forgets this|account and its messages.|Remove EChat in Signal,|Linked devices, on the phone.` `[Sign out|Cancel]`.
- Settings > Signal, the new pairing secret (25 Dec): the button `Pairing secret...` (it opens the "Sign in to Signal" secret dialog above, no new words in it); with Signal switched off, the alert `Signal is switched off.|Check it under Services,|press OK, then try again.` `[ OK ]`.

The window tells the link's failures apart by the adapter's `ECN_EV_ERROR` code alone (25 Dec 2026: `ECN_ERR_...` in `net.h`: 401 unlinked,
423 locked out, 901 expired, 902 not scanned in time, 903 refused, 904 the phone's device limit, 905 any other link failure, 906 the
Gateway does not answer; `make itest` checks each). The new pairing secret: `sign_in(ECN_ASK_TOKEN, secret)` is taken while linked too, kept, and the link made
again with it (a Gateway that does not know it gets the usual question again); Cancel leaves the link as it was. The user guide has a Signal section
(its Terms paragraph now refers to Signal's own terms: decided 25 Dec 2026). **Results (24 and 25 Dec 2026, stand-ins only):** `standin_rig.py WORK --signal MACHINE`
(73 checks, with the secret button's) passes on Falcon-4, Falcon-4:256, TT:mono and TT:ttmed; the Telegram-only window and the Telegram + Discord window
(`--discord`) matched 0.8's screens pixel for pixel except the clock times in the list and bubbles, the Settings page (a third check box and a Signal tab) and two
timing-dependent shots (24 Dec). **Speed** (25 Dec, `speed.py` on Falcon-4:256, three runs of 0.8 and of this branch interleaved, AESGAP in ms): "the list scrolled a
line" 45, 45, 55 (0.8) against 45, 55, 40 (here), and, in two runs before, 45 (0.8) against 40 and 45 (here): the same spread in both, one 55 in each, so the 55 of 24 Dec was
the rig's noise (5 ms steps), not a lasting loss; every other row is within 10 ms of 0.8's (Settings 95 against 100, the button is on a page the rig does not open).
The symbols of the two builds differ by 52 bytes from the first function on and by more later (modulo 256, nearly every one differs), with no effect that can be measured; nothing was padded. **The Telegram-only
rig's sign-in typing** (`run()`'s wrong code): the same failure comes in 0.8 itself, at about the same rate (the sign-in part alone, eight runs of each interleaved: 0.8 passed 7, this
branch 7; the whole first scenario, 0.8 passed 6 of 7 and this branch 4 of 6), after a wrong code the alert's OK or the right code's keys are lost or late (a lost break, as the rig's `key()` says) and the rig waits its
60 s out: a rig fault, not Signal's. **Not done:** the Gateway's own side, a real Signal, the owner's confirmation of the words.

**Protocol 1.0 (25 Dec 2026, branch `signal-gw`; against the stand-in only, the Gateway's `chatgate.py` not seen):** EChat's side of
`docs/GATEWAY-PROTOCOL.md` (on branch `gateway-protocol`), in these steps:
- **Shared code first:** `docs/DESIGN-NOTE-GATEWAY-PALETTE.md` (what, why, signature, callers, memory, back-compat) and then `net.h` in a commit
  of its own: `ECN_HOST.palette` (the screen's pens by register; last member, 0 in every host that has none) and `ECN_PHOTO_PENS` (bit 1 of
  `ECN_EV_PHOTO`'s code; bit 0 is `ECN_PHOTO_BIG`). Telegram's and Discord's adapters did not change; the six positional host initializers got a
  trailing `0` (`-Wextra`).
- **The wire code moved to `src/net/gateway/`** (`gw_net.c` the engine, `gw_signal.c` Signal's `GW_PROFILE` and `ecn_signal`, `gw_wire.c`,
  `gw_sha.c`, `gw.h`, `gw_net.h`); `sg_` is `gw_`. What a network owns (its name in `HELLO` and the proofs, `SGSECRET`/`SGSERVER`, `sgnl://`, the
  title in the words) is the profile; a second table (`ecn_telegram_gw`, with the TLS version) is one more file. Signal's behavior is the same:
  the 30 scenarios that were there pass unchanged.
- **The network's name is in both proofs** (`gw1:signal:...`, `at1:signal:...`): `gw_proof(secret, kind, net, a, b)`; the document's four fixed
  vectors are in `tests/signal/test_sg.c` (C) and `tests/standin/test_signal_standin.py` (Python), and `vec.py` checks both networks against Python.
- **`HELLO`'s caps** (`machine`, `picture`, `colors`, `maxpic`, `lang`, `charset=utf8`, `asks=qr`) from host settings the program sets in
  `svc_pictures_set` (`_MCH`, `_CPU`: pens on a 68000, jpeg from a 68020; `maxpic` the screen; the INF's `[SIGNAL] PICTURE=` wins).
- **Pens (ST, STE):** `PAL` once a connection, `K <crc>` kept and named in each `PIC` (`pens=N;pal=CRC`), `K need` answered by `PAL` and the
  asking again (twice at most), the `EWPN` block marked `ECN_PHOTO_PENS`; the core unpacks it (`ph_ewpn`: no decode, no dither) and gives it
  to `ph_make`. `P 0x0` "...for this screen are not available" (a Gateway without `aerapens`): EChat's words "Pictures for this screen are
  not available", the Gateway's text only in the log, no more asking on that connection. Save photo as on pens says it cannot. The stand-in
  answers with real `aerapens` output (`tests/standin/ewpn_fixtures.py`, made by `mkpens.py` from the stand-in's picture: 2, 4, 16 and 256 pens).
- **Uploads up to 8 MB** (`PUT_MAX`; `OK`'s own number still rules: Signal's 1 MB); the stand-in's `--max-put` and its X 413 + close.
- **The stand-in:** `HELLO` caps read, `X 421 HELLO signal` for another network, `X 426 HELLO 1` for another major or a charset it cannot
  speak, `OK`'s extras, `PAL`/`K`, `--no-aerapens`, `--forget-pal`, `--need-always`, `--hello-reject`, `--link-fail-seq`.
- **Rigs:** `standin_rig.py --signal` has, besides link, chats and fail, **alerts** (refused, limit, other: each alert in its words and "New code"
  asking again), **gateway** (X 423's lock-out alert; no Gateway at the address) and **pens** (an ST or STE: Ann's photo as pens, in the chat
  and the viewer; ST medium's tall pixels allowed for). `RIG_TIMES=1` stamps its lines with seconds.
- **Results (25 Dec 2026; stand-ins only; one rig at a time).** `make test`, `make itest` (Signal: 43 scenarios now, 13 new: pens at 2, 4, 16 and
  256 pens, K need, giving up, no aerapens, no palette call, a disagreeing colors setting, X 421, X 426, an upload of 5 MB under an 8 MB cap and
  refused under 1 MB), `make -C atari`, `make check060`, `make firebee` pass. The window rig `standin_rig.py --signal`, all five scenarios (88 checks) passes on
  **Falcon-4, Falcon-4:256, TT:mono and TT:ttmed**; the new `pens` scenario (8 checks) passes on **ST:med, ST:mono and STE:med** (ST medium and
  mono, EmuTOS and TOS 1.04 and 1.62): the photo comes as the stand-in's real `aerapens` pens (404 bytes with 2 pens, 788 with 4; a JPEG there is
  about 700) in the chat and in the viewer, drawn with no decode and no dither. (Two earlier `chats` runs on Falcon-4 stalled at the viewer, 55 s late,
  while the container was busy with other jobs and leftover serial bridges of killed rigs; the same build then passed twice with the machine idle, and the
  commit before the program's changes passed too. Treat that scenario as sensitive to a loaded machine: it times the stand-in's pushes at 100 s.)
  **Memory:** the adapter's code 15528 -> 18240 bytes (m68000, -Os: `gw_net.o` 15381, `gw_sha.o` 1650, `gw_wire.o` 930, `gw_signal.o` 279; +2.7 KB
  for the caps, pens, K handling and the profile), its heap (`sizeof(struct ECN)`) 33474 -> 33518 bytes (+44); ECHAT.PRG 616065 -> 619935 bytes
  with the core's `ph_ewpn` and settings. **Speed** (`speed.py`, interleaved pairs of 0.8 and this branch, AESGAP in ms, Falcon-4:256 two pairs, Falcon-4:16
  four, TT:mono two): no row is newly over its time except one that was already at the edge: Falcon-4:16 "a long chat scrolled a line", limit 50, 0.8 gave
  50, 45, 50, 50 and this branch 60, 45, 50, 55 (and, in two more runs against the commit before this work, 60 and 55 for that commit, 60 and 50
  here), so it came with the Signal branch before this work, not with it. Other rows within 10 ms of 0.8's but "a chat with a photo opened"
  (Falcon-4:256: 225, 225 against 245, 245; Falcon-4:16: 165 to 195 on both sides, the spread of the row) and "a channel opened" (Falcon-4:16: 195 to 205
  against 210 to 220; limit 300). **Not proven:** a real Gateway (the stand-in's `aerapens` pens are real, its answers are not a Gateway's);
  pens on a real ST or STE, a real TOS 1.x and a real STinG (Hatari's only); `_MCH` and `_CPU` on a CT60, a Hades or a Milan; pens at 16 colors on screen
  (EChat does not run in ST low) and at 256 (the stand-in has them, no screen of that depth runs on a 68000 here); a palette that changes while
  connected (`K need` covers a Gateway that lost it; a resolution switch connects again); the Signal words, "Pictures for this screen are not
  available" and the Save refusal included, are confirmed by the owner in this session: the link, secret, alert and notice words on 25 Dec 2026 (answers to the five groups shown with pictures), the Save refusal "Can't save: made for this screen" on 26 Dec 2026.
  - *The Save refusal's words* (25 Dec): the passing notice `Can't save: made for this screen` (32 letters; it was "This picture can't be saved: it was made for this
    screen", 57, which the chat's header never had room for beside the list on an ST in medium). A notice is drawn in the header's free part, right-aligned;
    one that does not fit beside the chat's name now takes the room from the name (the name stays in the list and its tooltip), down to nothing,
    and one over the header's width is not drawn. `Pictures for this screen are not available` (43) is shown that way on an ST in medium (the name is cut away).


**Follow-up on the speed rows and the rigs (25 Dec 2026, branch `signal-gw`; stand-ins only, one rig at a time on an idle machine).**
- **"A long chat scrolled a line" (Falcon-4:16, limit 50) is placement.** `profpad.py` links the timed build at the shipped build's places
  modulo 256; the speed rig links it at its own shipped build's. Linked at 0.8's places instead (a scratch copy of profpad that leaves out
  the objects whose gc'd functions differ, `dlgbuild.o` and `settings.o`, and pads after them: 1575 symbols at 0.8's places modulo 256, none
  out; nearly every object of the shipped branch build is out of place against 0.8's), the branch's row is 0.8's. Interleaved, `speed.py`
  on Falcon-4:16, the row in ms: 0.8 60 50 60 50 55 55 45 (mean 53.6, n 7); the branch 60 60 60 60 60 50 (58.3, n 6; a seventh run lost to
  the rig's sign-in, "Telegram doesn't answer"); the branch at 0.8's places 60 55 55 50 55 50 50 (53.6, n 7). 0.8 itself sits at the limit.
  The row's work is the same; where the hot code falls in the 68030's 256-byte cache moves it by one check mark. Nothing in the program was changed for it.
- **"A channel opened" and "a chat with a photo opened" beyond a tick: not seen, and not work.** Same pairs: Falcon-4:16, a channel 209 (0.8, n 7),
  205 (branch, n 6), 210 (branch at 0.8's places, n 7); a photo chat 174, 171, 176. Falcon-4:256 (n 5, 4, 5): a channel 268, 271, 267; a photo chat 226,
  236, 233 (the spread of one build is 215 to 245). `gemprof` (the whole first turn, from `open_item_msg`, Falcon-4:256, one run each): the program's
  own functions take 72.2, 72.2, 72.1 ms for the photo chat and 74.3, 72.6, 74.4 ms for the channel (0.8, branch, branch at 0.8's places); TOS 143.3,
  143.0, 142.8 and 175.4, 173.5, 175.2 ms. What differed (10.1, 11.9, 9.9 and 18.2, 37.6, 20.0 ms) is the profile's last bucket, code above the
  program's symbols (an overlay's, the network driver's: it depends on how much of the stand-in's traffic falls in the stretch), not EChat's.
- **A palette changed while linked was not seen** (found in the rig). `PAL` went once a connection and every `PIC` named that CRC, so with the same
  number of pens the Gateway went on making pictures for the old colors (protocol 8.3 says `PAL` goes again when the screen's pens change). The
  adapter now reads the host's pens when a picture is asked for and sends `PAL` first if their sum is not the one last sent; another number of pens is a
  new connection (the asked picture is not loaded, as on any lost link). `make itest`: `pensrepal`, `pensresize`. Window rig on ST:med (TOS 1.04 is the
  rig's ST): `PALCHG.ACC` (`make -C atari palchg`, `tests/hatari/window/palchg.c`) sets pens 1 to 3 through the VDI; `standin_rig.py WORK --signal ST:med --only
  palette` (the viewer's picture after a new `PAL` with another CRC) and `--only palette-lost` (the Gateway forgot the palette as well: `K need`, the same
  new pens again) pass. EChat itself never changes its number of pens (no `AP_RESCHG` handling, `planes` is read once), so the resolution switch is checked by
  `make itest` only.
- **The `chats` scenario's stall** was not reproduced (four Falcon-4 runs: the old rig idle and under eight busy loops, the new one idle and under four).
  The cause that fits: the stand-in pushed at 100 s, 145 s and 190 s by its own clock from the sign-in while the Atari's steps (the viewer at 46 s on an idle
  machine) ran as fast as the load allowed. The stand-in's `--trigger FILE` now counts those from a file the rig makes when the chat steps are done; `--pace` (15 s)
  is the seconds from there.


## Planned: Signal, evaluated first (decided 18 Dec 2026; superseded 24 Dec 2026 by the Gateway-first decision above)

Signal is EChat's next service after Telegram (DESIGN decision 13; the adapter interface of decision 9 fits).
The owner wants it **evaluated on the Atari itself before deciding whether it is Gateway-only**: on a Falcon with
its DSP, and on the accelerated machines (68060, FireBee, V4SA). The paths, after the evaluation:
Direct (everything on the Atari), Gateway only (signal-cli in JSON-RPC mode on the Pi, the Atari showing chats; the
only way for an ST or STE), or both.

**What to measure** (each on Falcon-4:16 first, then the DSP, then the accelerated machines; real hardware's logs for
the FireBee and V4SA, as the family's tests say):
- X25519 and Ed25519 (a scalar multiplication; the key agreement and the signatures), in C, in 68030 assembly and,
  if it pays, on the DSP (its 24-bit words; the DSP already does Telegram's modular exponentiation);
- one Double Ratchet step: the key derivation (HKDF with HMAC-SHA256), AES-256-CBC and the HMAC-SHA256 of a message;
- the post-quantum part: ML-KEM-1024 for the first message (PQXDH) and the sparse post-quantum ratchet (SPQR, in
  Signal's triple ratchet since Oct 2025); whether Signal now requires it is not confirmed;
- groups: zero-knowledge credentials (Ristretto255 and the zkgroup proofs): what one group message costs;
- the connection: a WebSocket and protobuf to Signal's servers over TLS (does TLS.OVL take their certificate chain,
  pinned to Signal's own root), and a photo's AES-CBC and HMAC.

**What to settle first (hub and owner)**
1. Signal's Terms on unofficial clients: none found in a first search, forum views differ; read the Terms.
2. The licenses: libsignal is AGPLv3 and signal-cli GPLv3 (both seen in a first search; check the current ones). A
   separate service on the Pi is one thing, code shipped in the zip another.
3. Signing in: link as a secondary device by QR code (EChat already draws QR codes for Telegram), not registering
   the number (a captcha in a browser; may log the phone's app out). Five linked devices at most; a linked device is
   dropped after 30 days without the phone online.
4. What a linked device gets of history, and what the Gateway's `chat` service (decision 6) already allows.

**Decision, after the evaluation:** Direct, Gateway only or both, put to the owner with the timings.

## Pictures for chats and servers (27 Dec 2026, branch `icons`)

Designed in `docs/DESIGN-ICONS.md` (DESIGN decision 17) and built; **not released, nothing merged**. A chat row's round
letter avatar is replaced by the real picture where the screen has room (color, 16 colors or more, the 8 x 16 font, a
68020 or better: Falcon, TT, CT60/63, FireBee); a Discord server's icon shows in the list's title bar. Lazy (one at a
time, rows in view first, never while typing or with a photo in work), cached in RAM (32) and on disk (`ICONS\` beside
ECHAT.INF: plain files, said in the guide).

- **Where:** `ui/icons.c` (table, queue, throttle, disk cache; host tests `make test-icons`), `ui/icons_gem.c` (decode with
  `pic_decode`, the screen's form, one `vro_cpyfm`), `net.h` (`ECN_EV_ICON`, `get_icon`, `ECN_CHAT.icon/gid/gicon`), the
  three adapters, the stand-ins, `ui/echat.c` (a few places: the row's avatar, the title bar, `pic_*` callbacks, Settings >
  Pictures, `PICTURES=` in the INF).
- **Telegram:** the profile photo's `photo_id` is the version; `upload.getFile(inputPeerPhotoFileLocation)` rides the photo
  download machine, behind any chat photo. **Discord:** the avatar and icon hashes; the public CDN with no token, 1.5 s apart,
  through `dc_rest_fetch`. **Signal:** client side only, against `signal_standin.py`; **needs the Gateway patch**
  (`docs/PROPOSAL-GATEWAY-ICONS.md`); its pictures go to disk like the others (the owner decided 28 Dec 2026; the hub is told, 7.3's reach).
- **Open:** sender avatars beside messages and the rail's service logos (not in this phase); Falcon-4:16 shows a picture
  in 16 pens (rough: a nearest pen, no dither); a real Discord/Telegram/Signal account has not been tried (stand-ins only).

## Backlog

- **Faster bubbles (accepted slower in 0.6, decided 16 Dec 2026).** 0.6's pale bubbles left these rows over
  0.5, measured in interleaved pairs (`tests/hatari/speed.py`):
  - photo chat opened, its turns: 55 ms on Falcon-4:16 and 60 ms on Falcon-4:256 NVDI (0.5: 40-45; limit 50);
  - a long chat scrolled a page: 115-120 ms on Falcon-4:16 (0.5: 65-75), 105-110 on NVDI (80-85), 140 on TT
    mono (110);
  - a channel opened under NVDI: 210 ms (0.5: 190), not yet profiled.
  - the window drawn on Falcon-4:16: 145 and 205-215 ms with the list hidden and shown (0.5: 125-130 and 190);
  - a sent photo's redraw: 80 ms on Falcon-4:16 (0.5: 65-70), 90 on NVDI (70-75).

  The cost is each bubble's gray fill by TOS (the blitter, one pass per plane) plus one OR blit per run of
  words. Levers, in order:
  1. OR each whole bubble's gray once after its text, then draw the ↳, the quote bar and the names over it.
  2. A cheaper CPU span fill: common's `scr_spans_pen` patch (kept in the scratchpad, dropped by the hub)
     cost about 350 µs a call in C and lost to the VDI. It needs to be 3-5 times cheaper (assembly, or one
     call per bubble) to win.

## Things to know

- **"Check", not "tick"** (decided 25 Dec 2026): a check box is checked and unchecked, the read receipt is a check mark; "select" where "check" would read as the verb of verifying. Identifiers and the rig's wire lines keep "tick" (`P_TICK`, `db_tick`, `ECHAT settings service X tick`). `common/` still says tick (the hub's): its `ui/langs.c` alert "Change the ticks or cancel." is the only user-visible string; the rest is comments, `README.md` rows and tests (`dlgbuild.h`'s "tick box", `langs.h`, `popup`, `settings`, `langs` tests).
- This container's network passes only HTTP on ports 80 and 443. The live tests use MTProto's HTTP
  transport (`host/telegram/mtplive.c`).
- `common/` is a subtree of AERA-Atari's `common` branch (ad123726 on 12 Dec, TLS.OVL 1.30: tlscrypto,
  the DSP's modexp, `tlsc_random`, IGE in 68030 assembly that wipes its blocks); `tools/sync-common.sh`
  brings it up to date.
- TDLib must be built in `debian:bullseye` (taken from archive.debian.org): a library built on Ubuntu
  24.04 won't load on Pi OS.
