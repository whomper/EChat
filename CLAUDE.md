# Notes for working on EChat

EChat is one of the AERA Atari apps (ECal, EContact, EMail, EFTP, EHypView, ClaudeST). They are meant to
look and behave as one family.

## For every AERA app

These come from AERA-Atari's repo template and are the same in every app's CLAUDE.md.

- **Follow the AERA Atari app guidelines** ([ATARI-APP-GUIDELINES.md](https://github.com/whomper/AERA-Atari/blob/main/standards/ATARI-APP-GUIDELINES.md)). Pay most
  attention to:
  - About box
  - family shortcuts
  - PRG/ACC rules
  - context menus
  - VA_START, help, alerts
  - INF location

  When a change touches one of these, do it the guideline's way, even if the old code here did it
  differently.
- **Never build a window, dialog or menu from the guidelines' words alone** (decided 9 Nov 2026): open the
  family's real one in Hatari and copy its code (guidelines 5.6). A mock-up for the owner is a Hatari shot of the
  real thing changed, never a drawing.
- **Speed is set by the stock machines** (decided 26 Oct 2026; the guidelines' "Speed"): an 8 MHz ST
  and a stock Falcon (`ST`, `ST-1`, `Falcon-4`), not an accelerated one. Design and code for them: draw only
  what changed, keep the 68000's slow operations out of inner loops, do work once. A change to
  drawing, a loop over the data or the start gives its `AESGAP` stretches on `ST` and `Falcon-4`,
  before and after, in its commit message. A GEM release passes the speed rig within the
  guidelines' times.
- **A new capability goes to the hub first** (decided 5 Nov 2026; guidelines 1.2): before building anything the family might share (a keyboard, a dialog, a format, a protocol, a helper, a setting), ask the hub whether `common/` has it or should get it. Never write your own copy.
- **Shared code lives in [AERA-Atari](https://github.com/whomper/AERA-Atari).** Files under `common/` come from it. Change them
  there, not here, and pull them in with `tools/sync-common.sh`. A fix made only in this repo will drift
  again.
- **Build and test before every push:** `make` with no warnings and `make test`, plus this repo's
  own checks (below): `make itest` when network code changed, the Hatari rigs in `tests/hatari/` when
  the GEM side changed.
- **Versions and releases:** `VERSION` changes only in a release commit. A release: `tools/bump.py`,
  commit, push, then run the Release workflow on `main` with the notes (or push a tag `vX.Y` made with
  `git tag -a`); it tests, builds, tags vX.Y and publishes each file and the zip as a GitHub Release.
  A build must leave every tracked file unchanged and shows the version in `VERSION` as it is (there is
  no `-dev` label). Don't
  commit built programs, help files or certificates (`binary/`, `dist/`). Never reuse a number.
- **Version numbers** (decided 2 Jan 2027; guidelines 1.9): two numbers, X.Y, the second running 0 to 99; no
  third number. 0.8.1 was released with three and stands (never reuse or delete a number), but it is the
  last: the next release is 0.9, then 0.10 ... 0.99, then 1.0. A fix release takes the next number and
  says in one line what it fixes.
- **Only formal releases leave the build machine.** The owner gets vX.Y releases made by the Release workflow from
  `main`, nothing else: no test builds, no CI artifacts, no builds from a branch.
  Work lands on `main`; to try a fix on real hardware, release it. If a release doesn't work, fix
  forward: a new release with the next number, before any other work; never a rollback (decided 7 Nov 2026).
- **Fewer releases, each carrying more** (decided 26 Nov 2026; guidelines 1.2): no release for every single
  fix or feature. Changes gather on `main` and go out together when a body of work is complete, as one
  candidate through the gate and the hub's family check. Only a data-loss, security or crash fault goes
  out on its own at once, with only that fix. Nothing known is left in a queue behind a release: a
  candidate takes every known fault and pending item this session can finish within a few days, and its
  message to the hub lists what was left out and why (the hub checks that list before its go).
- **Releases go out without asking the owner** (decided 23 Oct 2026; guidelines 1.2). Release when
  a body of work on `main` is ready:
  - this repo's checks pass;
  - the rigs this file asks for pass (on EmuTOS where the session has nothing else).

  Then give the owner the link in one line, with anything the owner has to do, and send the hub the link. The
  hub's checks (real TOS and NVDI, the configurations of AERA-Atari's standards/TEST-MATRIX.md) follow
  the release; a fault they find is fixed forward by a new release that comes before any other work.
  The owner's decisions still go to the owner first.
- **Messages to the owner** (decided 12 Dec 2026; the guidelines' "Messages to the owner"): only when a
  milestone is reached (a release out, a phase done, a body of work finished), an analysis has reached its
  conclusion, or the owner has a decision to make. No intermediate steps or progress logs; work between
  milestones goes to the hub. A turn woken by a background task, a rig's end, a monitor or another
  session's message that reaches no milestone, conclusion or decision ends with no text at all: no "still
  running" or "waiting for X" line, never the same status line twice, no summary of what was checked.
- **Who decides what** (decided 31 Oct 2026; the guidelines' "Who decides what"). The owner's part, put
  to the owner before the work as a decision with a short context:
  - new programs and ideas, their core capabilities, and how they work with the other programs;
  - the user experience: the look, the layout, the way through a task, the words, the icons, the
    defaults;
  - phases: work stays inside the approved phase; at its end, one phase report (what it set out
    to do, what was done with the release links, what is left, the next phase as a proposal), and
    the next phase starts when the owner says so;
  - priorities and conflicts between programs or sessions (through the hub, with its options and
    recommendation);
  - packages on the Pi and ports.

  How it is made is the team's, without asking: code, structure, shared code, tests, measurements,
  fixes, docs and releases inside an approved phase.
- **Only the hub tests interdependency and the family** (decided 8 Nov 2026). An app's own tests run the
  app alone: no other AERA program or accessory loaded, started or fetched for it (`getrelease.py`,
  `machines.py accs()` and `acc_all.py` stop outside AERA-Atari). What it does with another program is
  tested against a stand-in this repo owns; the real programs together are the hub's family checks.
  The app does test its own gateway code, from its `gateway/` copy (guidelines 1.2).
- **Every new source file starts with the SPDX line and copyright** (see any `.c` file); a generator
  writes them into the files it makes.
- **The name** reads "AERA | Erez Yaary" wherever it is given: copyright lines
  (`Copyright (C) 2026 AERA | Erez Yaary`), the About box, the help file's `@author`, the docs, and as
  the author of every commit: `git commit --author="AERA | Erez Yaary <yaary@me.com>"`, with Claude as
  the signing committer, so GitHub shows the commits as Verified (AERA-Atari,
  `standards/GITHUB-IDENTITY.md`).
- **The owner is not named as the one who asked or decided** anywhere on GitHub: release notes,
  commit messages, comments, docs, code comments, this file. Write "decided 22 Nov 2026" or what the
  program does and why, never "the owner asked" or "the owner, <date>" (AERA-Atari, `standards/GITHUB-IDENTITY.md`).
  The author and copyright lines keep "AERA | Erez Yaary". Old text is cleaned when next touched.
- **Never commit:**
  - real addresses from the owner's network: use `192.168.1.x`, `PI_IP`, `ATARI_IP`
  - passwords, session keys, `.KEY` / `.INF` files from a test run
  - photos that still carry EXIF/GPS data
  - anything the owner provides: the owner's files, logs, screenshots, share links or file IDs, measurements
    of the owner's machines, and no quote of the owner's words (`standards/GITHUB-IDENTITY.md`, Commits: a reported fault
    becomes a case made from scratch; a decision is written as "decided <date>" and what it is)
- **README:** keep the section order from the template (Highlights, Getting started, How it reaches the
  servers, Building, Source, Tests, License, family footer). Use US English (AERA-Atari guidelines 1.8).

## EChat

- **Where it stands:** [NEXT.md](NEXT.md) says what is done and what comes next; [docs/DESIGN.md](docs/DESIGN.md)
  is the design with its decisions (decided 10 Dec 2026), [docs/PHASE0.md](docs/PHASE0.md) phase 0's
  measurements. Phase 1a (Direct, on the TT and Falcon) comes before 1b (the Gateway).
- **Networks are adapters** (DESIGN decision 9, section 0). EChat's core knows only `src/net/net.h`;
  Telegram lives in `src/net/telegram/` and nothing outside it includes its headers. A second network is
  a second folder and a line in `src/net/nets.c`.
- **EChat is a general chat app; networks are services set in Settings** (DESIGN decision 10, decided
  12 Dec 2026). The window and its words name no network: it runs every service ECHAT.INF's [SERVICES]
  switches on, a row or chat is (service, id), and a network's own words (its status, its `about` line,
  "Sign in to Telegram") come from its ECN_NET.
- **The Telegram api_id and api_hash:** each user brings their own, typed into Settings > Telegram and
  kept encrypted on the Atari; a release carries none (DESIGN decision 11, decided 13 Dec 2026). The
  project's own, for the rigs and live checks, is read only from the environment (`TG_API_ID`,
  `TG_API_HASH`), never written to a file, a log, a commit or a message, and never asked for in a
  message. Tests that need them skip when they are missing.
- **The TL schema is pinned:** `src/net/telegram/schema/PIN` names TDLib's commit and layer.
  `tl_gen.c` and `tl_gen.h` are written by `tools/telegram/tlgen.py` (committed, and a build
  writes them again byte for byte); the calls EChat uses are in `tools/telegram/tl-subset.txt`.
- **TLS.OVL 1.28 or newer** has the crypto MTProto uses (`tlscrypto`: hashes, IGE, modexp on the DSP,
  PBKDF2, and random bytes from its HMAC-DRBG, `tlsc_random`). Ask `tlsc_have()` once and keep the answer: while TLS.OVL is missing, every call searches
  the disk for it again.
- **Tests:** `make test` (no cross compiler); `make` for the Atari build; `make check060` (nothing a 68060 traps in
  ECHAT.PRG: no 64-bit `mulu.l`/`divu.l`, no libgcc member, no MOVEP; `tools/check060.py`, in CI); TGBENCH on Hatari with
  `tests/tgbench/run.py WORK Falcon-4 TT`; the adapter on the Atari, without a window, with
  `tests/hatari/tgnet/run.py WORK Falcon-4` (FAKESTNG to Telegram's test DC over HTTP: the key made, then
  kept). Hatari's Falcon is not the real one for this code: the DSP's
  timing and the 68030's `mulu.l` differ from the hardware, so a speed figure from Hatari is checked on
  a real machine through a release before the design leans on it.
- **The live check** (`build/mtplive`, `make build/mtplive`) drives the adapter through `net.h` against
  Telegram's test DCs over MTProto's HTTP transport, the only way out of the cloud containers (port 80).
- **Nothing blocks:** the adapter works in slices from `step()` (the transport in `tg_link.c`, the key
  exchange as `mtp_key_step`, pq's factoring by a budget of steps). An exponentiation is one slice (about
  1.5 s on Hatari's DSP); everything else stays within the slice's time.
- **The Gateway's TDLib** is built in `debian:bullseye` (`ci/tdlib.yml`, tried with `ci/try.py`): a
  library built on a newer Ubuntu doesn't load on Pi OS.
