# EChat

A chat app for the Atari TT and Falcon, written in C for GEM. Its networks are services you switch on in
Settings; Telegram and Discord are there, side by side. This is phase 1a: the Direct connection, on a TT or Falcon (or another
Atari with a 68020 or better). The Gateway, for the ST and STE, comes next.

![EChat on a Falcon030 in 256 colors: the chat list on the left, a conversation in pale gray speech bubbles with a photo on the right](docs/echat-window.png)

*EChat 0.6 on a Falcon030 in 256 colors (Hatari). The chats are made up for the picture.*

![EChat 0.8 on a Falcon030 in 256 colors with two services on: a rail of service squares at the left, Discord's channels in a folding tree of categories (one folded), and a channel open with its messages on the right](docs/echat-discord.png)

*EChat 0.8 with Telegram and Discord on (Falcon030, 256 colors, Hatari). The rail at the left switches between the services (Alt+1, Alt+2); Discord's channels are a tree of categories that fold with a click. The servers, people and messages are made up for the picture.*

**Highlights** *(the design: [docs/DESIGN.md](docs/DESIGN.md))*

- **Telegram, straight from the Atari:** MTProto on the Falcon or TT itself, with the DSP doing the
  key exchange; no server of your own needed.
- **Or through the Gateway** *(coming next)*: on an ST or STE, a Raspberry Pi does the protocol and the
  Atari shows the chats.
- **Chats and photos:** the chat list, a chat's history, replies, photos in a viewer; sign-in with a
  code, a QR code or a 2FA password.
- **Discord** *(new in 0.8, a bot account; Falcon or better)*: servers as a folding tree of categories and
  channels, direct messages the bot has, text, replies and photos in both directions. Make a bot in
  Discord's developer portal, switch on its Message Content intent and paste its token (the guide has the
  steps). Tried against a stand-in server only so far; a personal account is not supported.
- **Several services in one window:** each network is a service switched on and set up in Settings. With
  two on, a rail of service squares with unread counts appears on a color screen (Alt+1, Alt+2, Alt+Tab);
  on mono and small screens a Service menu does the same. With one on, the window is as it was.
- **Modern but Atari:** windows, menus and dialogs of the AERA family, right-click menus, help in
  EHypView or ST-Guide.
- **Hebrew**, in the Atari character set, with the family's fonts.

**Terms of service.** EChat is an unofficial program, not made or approved by Telegram, Discord or Signal. Using it is
subject to each service's own Terms of Service; read the current terms (telegram.org/tos, discord.com/terms,
signal.org/legal/#terms-of-service), and use a spare account first if unsure.

## Getting started

Download the latest `echat-x.y.zip` from **[Releases](../../releases/latest)** and unpack it. It contains:

| File | What it is |
|---|---|
| `ECHAT.PRG` | EChat |
| `TLS.OVL`, `TLS060.OVL` | the family's cryptography, for Telegram's encryption (TLS060.OVL on a 68060) |
| `PIC.OVL` | the photo decoder, sharing the work with a Falcon's DSP |
| `ECHAT.HYP`, `ECHAT.REF` | the guide, for EHypView or ST-Guide |
| `ICONS\` | desktop icons (`ECHAT.RSC`, `ECHATNV.RSC` for NVDI, and `.ICN` files) |

1. Make a folder such as `C:\ECHAT\` and copy the files into it, side by side.
2. Start your network stack (STinG, or MiNTnet), then double-click `ECHAT.PRG`.
3. Get your own API ID and API hash at **my.telegram.org** > API development tools and type them in
   Settings > Telegram; then sign in with your phone number, a code or a QR code. The guide (Help) has
   every step.

**Needs:** a 68020 or better (TT or Falcon; a 68060 such as a CT63 runs the same program, tried in
Hatari's stand-in, a Vampire V4SA is read as a 68030, not yet tried, and the FireBee has its own package, built and tested under QEMU, not yet on a FireBee), a screen 640 pixels wide or more, a network stack, and a
Telegram account.

## The Gateway

EChat will connect directly on a Falcon or TT, and through
**[AERA-Gateway](https://github.com/whomper/AERA-Gateway)**, a small service on a Raspberry Pi or in
Docker, on any Atari. There the Gateway's `chat` service runs Telegram's own library (TDLib) and the
Atari shows the chats. The Gateway's README will have the setup.

## Building

```sh
sudo apt install gcc-m68k-linux-gnu python3 python3-cryptography zip   # Debian/Ubuntu
make            # build/atari/ECHAT.PRG, and binary/TGBENCH.TOS (phase 0's measuring program)
make test       # unit tests on this computer
make test-cf    # the network core as ColdFire code (the FireBee) under qemu-m68k -cpu cfv4e
make firebee    # build/cf/ECHAT.PRG, the FireBee's; make dist makes both zips
make check060   # ECHAT.PRG has no 64-bit mulu.l/divu.l or MOVEP, which a 68060 traps (tools/check060.py)
make dist HCP=/path/to/hcp   # dist/echat-x.y.zip, as on the Releases page (hcp: common/tools/build-hcp.sh)
```

`common/` is AERA-Atari's shared code, brought up to date with `tools/sync-common.sh`.
`binary/` and `dist/` are what make builds; they are never committed, and a build changes no tracked
file. A release: `tools/bump.py`, commit and push, then **Actions > Release > Run workflow** on `main`
with what is new. Builds in between are never handed out: to try a change, release it.

## Source

```
src/net/            the networks' interface (net.h) and their registry
src/net/telegram/   Telegram: MTProto, the TL codec and its pinned schema (layer 236)
host/telegram/      the build machine's side: crypto for the tests, the live check on the test DCs
tests/              host unit tests; tests/tgbench, the measuring program and its Hatari rig
tools/              the TL generator, the version bump, common's fetch
ci/                 the TDLib build for the Gateway (arm64, armhf, amd64)
common/             AERA-Atari's shared code (TLS.OVL, the Atari runtime, the DSP)
docs/               the design (DESIGN.md) and phase 0's report (PHASE0.md)
```

## Tests

`make test` runs the networks' interface checks, the TL codec on 20,000 random objects against the
schema, and MTProto's crypto and message layer against Python's reference vectors, through BearSSL
and through common's `tlscrypto.c`. `tests/tgbench/run.py WORK Falcon-4 TT` runs TGBENCH on the
family's Hatari machines with real TOS. `make test-discord-standin` and the Discord scenarios of
`make itest` check the Discord adapter against `tests/standin/discord_standin.py`, a stand-in for tests
only: no real Discord account or token is used.

## License

EChat is free software: you can redistribute it and/or modify it under
the terms of the GNU General Public License as published by the Free
Software Foundation, either version 2 of the License, or (at your option)
any later version. It is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See [COPYING](COPYING).

Copyright (C) 2026 AERA | Erez Yaary.

It includes, under their own licenses (compatible with the GPL):

- BearSSL by Thomas Pornin, from AERA-Atari's common: MIT license
- Telegram's TL schema (`src/net/telegram/schema/`), from TDLib: Boost Software License 1.0

---

Part of **AERA** for Atari: [ECal](https://github.com/whomper/ECal) · [EContact](https://github.com/whomper/EContact) · [EMail](https://github.com/whomper/EMail) · [EFTP](https://github.com/whomper/EFTP) · [EHypView](https://github.com/whomper/EHypView) · [ClaudeST](https://github.com/whomper/ClaudeST) · [EWeb](https://github.com/whomper/EWeb) · [EUpdate](https://github.com/whomper/EUpdate) · [EPDF](https://github.com/whomper/EPDF) · [EBackup](https://github.com/whomper/EBackup) · [EPlay](https://github.com/whomper/EPlay) · [EVideo](https://github.com/whomper/EVideo) · 8-bit: [EDOS](https://github.com/whomper/EDOS) · [EFTP_XL](https://github.com/whomper/EFTP_XL) · Gateway: [AERA-Gateway](https://github.com/whomper/AERA-Gateway)
