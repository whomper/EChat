# Hardware test: EChat's Direct connection on a FireBee and a Vampire V4SA

For a tester with a real FireBee or a real V4SA. Direct means no Gateway: EChat talks to Telegram (MTProto) or
Discord (TLS) from the Atari itself. Nothing here has run on either machine yet; every line you send back is
the first real reading. About 20 minutes, and a test Telegram or Discord account of your own if you can.

## 1. Install

| Machine | Zip | Files in it you need |
|---|---|---|
| FireBee | `echat-x.y-firebee.zip` | `echat.prg` (ColdFire code), `tls.ovl` (the ColdFire build), `echat.hyp`, `echat.ref`, `icons\` |
| Vampire V4SA | `echat-x.y.zip` (the standard one) | `echat.prg`, `tls.ovl`, `pic.ovl`, `echat.hyp`, `echat.ref`, `icons\` |

- Put the files in one folder, side by side (for example `C:\ECHAT\`). `tls060.ovl` may be there on the V4SA:
  EChat must not use it on a V4SA (the log below tells you which file it took).
- Do not mix the packages. The wrong one shows an alert and quits; that alert is the only thing the wrong
  package does, so tell us if you see it on the right machine.
- Do not edit `ECHAT.INF`. `NATFEATS` is `0` (or the line is not there) in what EChat writes, and stays so:
  it is for the test rigs in an emulator. If you see `NATFEATS=1` in your `ECHAT.INF`, set it to `0`.

## 2. Network stack

EChat needs a TCP/IP stack it can use as STinG (STiK too, through its TPL) or as MiNTnet sockets
(FreeMiNT, MagiC-Net). Which one you have on these machines is **to be confirmed by a tester**:

- FireBee: normally FreeMiNT with MiNTnet. That its real Ethernet has a driver MiNTnet uses is **to be
  confirmed by a tester**; so is whether STinG exists for it.
- V4SA: EmuTOS and AROS builds are said to ship; Ethernet support was in progress when last read. A TOS or MiNT
  Ethernet driver is **to be confirmed by a tester**. STinG has a source tree at `github.com/th-otto/STinG`;
  whether a driver for the V4SA's network exists is **to be confirmed by a tester**.

Tell us in your report which stack you ran, which Ethernet driver (name only), and whether you had to use a
Gateway-free route such as a serial or USB bridge. If no stack can be started, stop: the run's result is
"no stack" and EChat's status bar says "Offline: no TCP/IP stack".

## 3. What to do

1. Start the stack. Start EChat, check **Options > Write a log** (it writes `ECHAT.LOG` in EChat's own
   folder, next to `ECHAT.PRG`). Quit and start it again so the log starts at the beginning.
2. Open **Options > Settings...**. Under Services, check Telegram (and Discord if you have a bot). On the service's page,
   **Connect: Direct** is the choice that works (Gateway is grayed). Leave **Use the DSP for the key exchange**
   as it is: neither machine has a DSP, so it changes nothing.
3. Telegram: type your own API ID and API hash (my.telegram.org) in Settings > Telegram. Sign in. The first
   key exchange is long work (note how long: the log times it). Then open a chat and send one message.
   Discord: with Discord checked, EChat asks for your own bot token ("Sign in to Discord"); open a channel,
   send one message.
4. Open a photo if a chat has one. Quit EChat (the File menu's Quit) and check that the quit completes.
5. Note, on paper: did the window draw whole, were any colors wrong, what the screen mode was.

## 4. What to send back: counts and timings only

Send the lines of `ECHAT.LOG` that start with these words, and nothing else of the file:

- `start`, `EChat -- AES ...` and `EChat -- machine _MCH ..., _CPU ..., _CF_ ..., 68080 ..., _SND ..., screen ...`
  (the machine as EChat sees it: the numbers it reads, never a name)
- `TLS -- TLS.OVL ... loaded from <file>, N KB, N ms` (which TLS file ran: `tlsfb.ovl` on a FireBee build,
  `tls.ovl` on a V4SA)
- `net -- the connection to ...` (which stack it went through, how long, "a new key to make" or "with the kept key")
- `net -- key exchange 1/4` to `4/4`, `net -- DC n's key took N ms`, `net -- online: salts and pong came, N ms ...`
- `TLS -- ... signature ...` and `TLS -- ... DSP ...` lines (they should say 68030 or no DSP, never a DSP pass
  on these machines)
- any line with `!!`, `closed:`, `failed` or `rpc_error`, with its code (for example `rpc_error 400 ...`)

Before you send, cut out of what you copy: the address and port in `127.0.0.1:...`-style lines (replace by
`ADDR`), and `auth key made with DC n: id ...` (the key's id). The log holds no message, name, phone number,
code, key or path, but check anyway, and never send the `.KEY`, `.DAT` or `.INF` files.

Add by hand: the machine (FireBee or V4SA), its TOS and kernel names and versions (as the desktop's About shows
them), the stack and driver names, the screen mode and bits, and one of: "worked", "stopped at <the status
bar's words>", "crashed (the bombs, the address the alert shows)".

## 5. What each line tells us

- `_CF_ yes` with `TLS.OVL ... loaded from tlsfb.ovl` is the FireBee's right path; `_CPU` is expected to read 60 on a
  FireBee.
- `68080 yes` on a V4SA, `loaded from tls.ovl` (never `tls060.ovl`) and a key exchange time in the log is
  the V4SA's right path. A V4SA's `_CPU` may read 30, 40, 60 or 80 by its TOS or kernel; any is fine.
- `_SND` with bit 3 set (a value such as 8, 9, 0x..8) on either machine: tell us in the note, with the number.
  EChat only offers the DSP where that bit is set.
- `key exchange 1/4` with no `2/4` after it: the first step was not answered: stack or route.
