# EChat phase 0: measurements and foundations (10 Dec 2026)

Phase 0 was decided on 10 Dec 2026: TGBENCH, the TL codec, the MTProto core signed in from Linux on
Telegram's test DCs (up to the sign-in step, which needs the api_id), and the TDLib build trial. Everything
is local: no repository was created and nothing was pushed. The common/ change is a patch for the hub.

## 1. What changes in the design

| Design said (estimate) | Measured | What follows |
|---|---|---|
| The DSP's `rsa.a56` takes any exponent: no new DSP code | **Wrong.** `dsp_rsa_public` takes exponents of up to 23 bits (one DSP word) | A change to `common/dsp/rsa.a56` and `atari/dsprsa.c` is needed: the exponent streamed a word at a time (section 5). The hub's |
| One 2048-bit multiplication on the DSP: ~8.5 ms | **3.19 ms** (Hatari, Falcon-4); 6.45 ms in Hatari's DSP core's cycle count | The DH on the DSP takes 3.1 to 6.2 s (320-bit exponent; section 5). The owner's Falcon gives the real figure |
| The DH on a stock Falcon's 68030: ~31 s | **11.7 s** (rsa030.c, checked right) | Without the DSP it is still bearable, once per DC |
| pq factored: ~2 s | **9.0 s** on Falcon-4, 4.5 s at 32 MHz (64-bit Montgomery, 32x32 `mulu.l`; the first version took 23.7 s) | Creating a key takes ~13 s on a stock Falcon with the DSP: pq 9 s, DH 3 s, the rest about 1 s. That is once per DC, in a background job |
| AES-IGE ~225 cycles a byte (gcm030's T-tables) | BearSSL's `aes_big`: **1,166 cycles a byte** | The T-table assembly is needed for IGE, with inverse tables for decryption. A follow-up to the TLS.OVL patch |
| SHA-256 ~400 cycles a byte | **320** | As planned |
| PBKDF2 for 2FA: ~23 min (stock Falcon) | **24.6 min** (Falcon-4), **12.3 min** (32 MHz: TT, the Falcon stand-in) | As decided: slices, a progress bar, and the Gateway's offer |
| TDLib needs about 3.5 GB to build | clang `-j4`: **1.8 GB** peak (~440 MB a job); GCC `-j4`: **~5 GB** (~1.2 GB a job) | TDLib's own note says 4 GB with GCC and 2 GB with clang. CI is fine |
| libtdjson 25–40 MB | **41.3 MB** amd64, **42.5 MB** arm64, **26.6 MB** armhf (stripped, OpenSSL and zlib inside) | Installer downloads of that size |
| (not foreseen) | Libraries built on Ubuntu 24.04 need **GLIBC 2.38** and won't load on Pi OS bullseye (2.31) or bookworm (2.36) | CI builds in `debian:bullseye`: the libraries need GLIBC 2.29 |
| (not foreseen) | Bullseye's LTS has ended: deb.debian.org's security pool answers 404 for files it still lists | CI takes bullseye from archive.debian.org |
| (not foreseen) | MTProto also has an HTTP transport (POST /api), and it works | A fallback for networks that pass only HTTP. This container's does, and it is how the live tests ran |
| `mtp.c` kept two static 1 MB packet buffers | — | Sized to the 64 KB parts on the Atari (`MTP_MAXPACKET`); phase 1a sets it |

## 2. TGBENCH (tests/tgbench)

These run in Hatari through common's speed rig on real TOS. TGB030.PRG runs on the 68030 machines and
TGB000.PRG on the ST. Each figure covers a second or more of the 200 Hz clock, and every exponentiation and
factoring result is checked against Python's.

| | Falcon-4 (68030 16 MHz, TOS 4.04) | Falcon stand-in (32 MHz, DSP) | TT (32 MHz, TOS 3.06) | ST (68000 8 MHz, TOS 1.04) |
|---|---|---|---|---|
| SHA-256 | 320 cycles/byte | 318 | 320 | 866 |
| AES-256-IGE (BearSSL aes_big) | 1,040–1,166 cycles/byte | 1,160 | 1,160 | 2,227 |
| One SHA-512 block | 7.39 ms | 3.68 ms | 3.68 ms | 37.5 ms |
| PBKDF2-SHA512, 100,000 iterations | **24.6 min** | 12.3 min | 12.3 min | ~2 h 5 min |
| DH exponentiation, 320-bit, on the CPU | 5.8 s each, **11.7 s** both | 2.9 s, 5.8 s | 2.9 s, 5.8 s | **54 min** each (BearSSL i31 in C, checked right), ~1 h 48 min both |
| One 2048-bit multiplication on the DSP | 3.19 ms: **DH ~3.1 s** (2048-bit ~20 s) | 1.48 ms (Hatari's DSP clock) | no DSP | no DSP |
| pq factored | 9.0 s | 4.5 s | 4.4 s | not reached in the hour (minutes; not needed: an ST uses the Gateway) |
| `mtp_send` (EChat's real path), 200 B message | **29 ms** | — | — | 139 ms |
| 1 KB message | **98 ms** | — | — | 450 ms |
| 25 KB (a photo `m`) | **2.2 s** | — | — | 10.0 s |
| 100 KB (a photo `x`) | **8.7 s** | — | — | 39.6 s |

`mtp_send` is EChat's whole send path: padding, msg_key, the key derivation, AES-IGE, the transport's
framing. On Falcon-4 it matches the per-byte figures to within 5 %, and the T-table IGE would roughly
halve its time for photos. A 200-byte message on a stock Falcon costs 29 ms of crypto.

Hatari's "Falcon" is the accelerated machine's stand-in at 32 MHz, not the DFB1's 50 MHz. At 50 MHz the CPU
figures scale by about 0.64, and the DSP's don't change.

## 3. The TL codec (tools/tlgen.py, src/tl.c)

- **The schema:** TDLib 1.8.72's `telegram_api.tl` and `mtproto_api.tl`, layer **236**. `tl/PIN` names the
  commit, which is also the one the Gateway's TDLib is pinned to.
- **What is reachable:** 40 calls lead to 251 types and 1,006 constructors. The tables take **36 KB** on the
  68030 (`-Os`), and the walker 2.5 KB of code. The names (26 KB) go in only with `TL_NAMES`, for a log
  build.
- **The ids:** 2,726 of them are checked against their own CRC32. Ten are Telegram's exceptions, and the
  test pins them, so a new exception fails the build.
- **Tests:** an independent Python encoder makes 20,000 random valid objects. Each is taken whole, field by
  field, to its last byte. Every copy cut short is refused, and copies with changed bytes are never read past
  (AddressSanitizer and UBSan).

## 4. The MTProto core (src/mtp.c, mtp_pq.c) on Telegram's test DCs

- **Offline** (`make test`): checked against Python's `cryptography`, `hashlib` and `pow`.
  - pq factoring, AES-IGE both ways, the MTProto 2.0 key derivation, and modexp with 320- and 2048-bit
    exponents on Telegram's prime.
  - SHA-256, and PBKDF2-SHA512 with 1 to 1,000 iterations, stepped.
  - A message both ways through a stand-in server: 120 of 120 corrupted messages refused.
- **Live** (`host/mtplive`, test DCs 1, 2 and 3, four runs, all **PASS**):
  - The auth key is made in 1.3–1.9 s from here, with every check of section 3.1 of the design: the known
    prime, g's condition, g_a's and g_b's range, and the nonce hashes.
  - Then the encrypted channel: `get_future_salts` answered (walked whole by the generated tables),
    `ping_delay_disconnect` answered with its `pong`, `new_session_created` taken, and acks sent.
- **The transport:** this container's network passes only HTTP on ports 80 and 443, so the live test used
  MTProto's HTTP transport. `mtp.c` is unchanged: a shim POSTs its packets.
- **Not done:** `initConnection` and sign-in need the api_id (`TG_API_ID` and `TG_API_HASH` in the
  environment, when the owner sets them).

## 5. common/ (for the hub)

- **`patches/0001-common-TLS.OVL-s-cryptography-on-its-own-tlscrypto-f.patch`** (against AERA-Atari
  8bd99ce): `src/tlscrypto.c/.h` and nine TLS.OVL entries at the table's end.
  - The entries: `tlsc_sha1`, `tlsc_sha256`, `tlsc_sha512`, `tlsc_aes_ige`, `tlsc_modexp` (the DSP, then
    rsa030.c, then i31), `tlsc_modexp_by`, and `tlsc_pbkdf2_begin`/`step`/`end`.
  - All three TLS.OVL builds succeed: +1.6 KB.
  - EChat's tests run through it on the build machine (`host/crypto_tlsc.c`).
  - VERSION and the `.ovl` files are left for `make release` (1.26).
- **`patches/0002-common-the-DSP-s-x-e-mod-n-for-any-exponent-rsa.a56-.patch`** (on top of 0001; written
  10 Dec 2026 at the hub's request): `rsa.a56` takes the exponent in chunks of 23 bits.
  - The streamed mode is signalled by bit 23 of ecnt, which no host sets today. Without it, the program runs
    as before.
  - `src/dspmodexp.c` is portable and works through a port; `dsp_modexp()` is added at the end of
    `dsprsa.c`, and `falcon_dsp_trusted()` at the end of `ui/dsp.c`.
  - `tlsc_modexp` sends long exponents to the DSP where it is trusted.
  - `dsp_rsa_public` is unchanged line for line. `rsa_prog.h` is made again with Debian's `a56` 1.3, which
    reproduces the committed file byte for byte from the old source.
  - `tests/dspmodexp`, on Hatari's DSP core, ran **706 checks with 0 failures**:
    - for short exponents, the words are dsp_rsa_public's own: `dsprsa.c` itself is compiled on the build
      machine, so the comparison is with its real code;
    - short exponents give the same answers on the old and new programs, bit for bit, and BearSSL's;
    - exponents of 24 to 2048 bits, at every chunk boundary, agree with BearSSL.
  - **The DSP's time for one 320-bit exponentiation (2048-bit modulus):**

    | Measured by | One exponentiation | The DH (two) |
    |---|---|---|
    | Hatari's DSP core, its cycle count at 32 MHz | 3.09 s | 6.2 s (2048-bit exponent: 19.9 s each) |
    | The whole Falcon-4 in Hatari, `dsp_modexp` through the host port, checked right | 1.54 s | 3.1 s |

    Hatari's two timings differ by a factor of two. The owner's Falcon settles it.
  - The series applies to 8bd99ce and gives the same tree as here. All three TLS.OVL builds succeed.
- **Proposed next, not written:** IGE on `gcm030.S`'s T-tables, with four inverse tables (4 KB) for
  decryption. It rides phase 1a.

## 6. TDLib for the Gateway (ci/tdlib.yml)

| | amd64 | arm64 | armhf |
|---|---|---|---|
| On Ubuntu 24.04 (clang or GCC cross), stripped | 40.9 MB, 11.4 min | 42.5 MB, 16 min | 27.4 MB, 15 min |
| Needs (Ubuntu build) | — | GLIBC 2.38 | GLIBC 2.38 |
| **`ci/tdlib.yml` in `debian:bullseye`** | **41.3 MB, GLIBC 2.29, loads and answers** | builds natively on GitHub's ARM runner: untried here | **26.6 MB, GLIBC 2.29, loads and answers** (QEMU, bullseye's glibc) |

- **How it was tried:** `ci/try.py` runs the workflow file's own steps in Docker. The two adjustments it
  makes are this container's (the proxy's CA, apt's cache), and it says so.
- **"Loads and answers":** a small C program linked against the library calls `td_execute` with
  `getOption version`, gets `1.8.72`, and makes a client. That is the call path `chatgate.py` will use
  through ctypes.
