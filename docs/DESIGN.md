# A Telegram client for the AERA family: design (10 Dec 2026)

Design only: no code, no repository and no push. Written for the hub, which puts the **name**, the **UI** and the
**scope** to the owner. It follows ATARI-APP-GUIDELINES.md (cited as "G" plus the section), EWeb's docs/DESIGN.md,
EMail's README, ClaudeST's PROTOCOL.md (the nearest model for a chat program with a Gateway line protocol) and
AERA-Gateway's docs/SERVICES.md. Every figure says whether it was **measured** (by the family, with where) or
**estimated** (by me, with how). Nothing on the Atari was timed for this design. Phase 0 below times the estimates.

## Decisions (10 Dec 2026)

| # | Question | Decided |
|---|---|---|
| 1 | The name | **EChat**: two speech bubbles for the icon; About tagline "Telegram chats and photos, unofficial" (since decision 10: "Chats on your Atari", with each service's own line) |
| 2 | The UI | The window as in 5.1; the menus, viewer, sign-in, Settings and notices as designed |
| 3 | 2FA on a Direct connection | On the Atari in slices with the progress bar and Stop; where a Gateway is set, "On the Gateway (seconds)" is offered |
| 4 | The DH exponent | 320 bits (the hub's call: how it is made); full length one constant away |
| 5 | Channels | Out of phase 1; then in, with Telegram's sponsored messages (decided 15 Dec 2026): listed and read, written in where the account may post, a channel's sponsored message shown in a box marked "Sponsored" after its newest post, its view and clicks reported (terms 3.3, section 6). Reporting one (`can_report`, "Why this ad?") is open |
| 6 | The Gateway | Port 8880 and TDLib on the Pi approved; the Pi keeps the session as in 4.4 and 4.5; the hub writes G 7.3's MTProto exception for `chat` when the service is built |
| 7 | QR sign-in | Yes, beside phone and code |
| 8 | Order | **Direct first, then the Gateway.** The first release is Falcon/TT/CT6x only; the ST waits for the Gateway release |
| 9 | Networks | **EChat is a messaging program; Telegram is its first network, an adapter**, so that other networks can follow. Section 0 |
| 10 | Services (decided 12 Dec 2026) | **EChat is a general chat app, and its networks are services switched on and set in Settings**: a Services page lists them, each with its own page (Direct or Gateway, its options). The window names no network: the status words, the sign-in dialogs' titles and the About box's small print are each service's own. The About tagline becomes "Chats on your Atari"; Telegram's line ("an unofficial client that uses Telegram's API") shows while Telegram is on. ECHAT.INF has [SERVICES] and a section per service |

| 11 | The api_id (decided 13 Dec 2026) | **Each user brings their own api_id and api_hash**, from my.telegram.org, typed into Settings' Telegram page and kept encrypted on the Atari with its keys. A release carries none. Section 4.6 |
| 12 | Other machines (decided 16 Dec 2026) | **Planned, built only on the owner's order, by the family's rules (ATARI-APP-GUIDELINES 7.4, 6.5; TEST-MATRIX)**: the 68060 first (ECHAT.PRG free of 64-bit mulu.l/divu.l and MOVEP, checked by `make check060` (common's mkfirebee.py has no --68060 now); a V4SA's 68080 told by cpu_is_080() and given the 68030 files), then the FireBee as a native ColdFire package of its own (echat-x.y-firebee.zip: mkfirebee.py's rules, tlsfb.ovl, no PIC.OVL: it is never loaded where `_CF_` is set). **The 68040** (Milan040, Afterburner040) is unverified and not a supported row: it runs the 68030 build (`tls_ovl.c` picks `tls060.ovl` only on `_CPU` 60 or more, kept so by the hub), and a tester with a real 040 decides. ARAnyM's 68040 gave this much, and no more: both TLS files load and compute the right answers, `tls060.ovl` is about 4 times slower there (six 2048-bit exponentiations in 1.5 to 1.9 s against 0.39 to 0.46 s), and ARAnyM's 040 executes the 64-bit `mulu.l` natively without a trap, so it can't show a real 040's support package. No speed pairs on these machines: they are only faster than the stock ones. NEXT.md, "Planned: other machines" |
| 13 | Signal as the next service (decided 18 Dec 2026) | **Planned; evaluate before deciding the path.** First measure whether EChat can speak Signal itself on the Atari: on a Falcon with its DSP and on the accelerated machines (68060, FireBee, V4SA). Only then decide: Direct, Gateway only (signal-cli on the Pi), or both. Linked as a device by QR code, not registered as a number. Reviewed when work starts again; nothing is built. NEXT.md, "Planned: Signal" **Superseded on the path by decision 16 (decided 24 Dec 2026): the Gateway first.** |
| 14 | More color (decided 16 Dec 2026) | **The family's blue and a few colors of EChat's own, from the theme's roles**: blue pane headings, unread counts on blue badges, green read check marks, a blue Send button and quote bar, a round letter avatar before each chat; with 256 colors also a pale blue-gray chat, theirs white and yours pale green, and day headings on pills. Mono unchanged. Section 5.1 |
| 15 | Discord before Signal; several services at once (decided 19 Dec 2026) | **The window is built (20 Dec 2026, branch `discord-ui`; the adapter's steps 3 and 4 are on `discord-adapter`); real Discord and TLS to it are untried.** EChat becomes a multi-service client: Telegram and Discord connected together, one window. **Layout A**: a 46-pixel rail of service squares with unread badges (Alt+1, Alt+2), the list and chat panes belong to the active service, the status bar shows every link. Telegram's list stays flat; Discord gets a server picker and a folding tree of direct messages and channels. On mono and small screens there is no rail: a Service menu does the same. **The rail and the Service menu exist only while two or more services are on** (decided 20 Dec 2026: with one, the window is 0.7's, pixel for pixel); the rail is for color screens of 640 pixels or more, Alt+1, Alt+2 and Alt+Tab work wherever two are on. **Layout A is the owner's choice (19 Dec 2026)**; option B (a View setting for one all-services list) is not planned, and is only kept as an idea. Discord is native on the Falcon and up (TLS), not on the ST. Order: a service interface, Telegram moved behind it with no visible change, Discord read-only, then sending. **A bot account first, the owner's own account considered later (decided 19 Dec 2026): a bot is the route Discord allows, a user login may breach its Terms; stand-in first.** **The own account is prepared too (decided 23 Dec 2026; built against the stand-in only, not released, bot first remains the default):** Settings' Discord page chooses Bot or My account (`[DISCORD] ACCOUNT=`); the own account signs in with its token (typed into EChat's dialog, kept encrypted apart from the bot's), reads the direct messages and servers from the user READY, and is slow and quiet (REST 1 s apart, nothing sent unasked, no typing sign, no acknowledgement); choosing it asks to confirm, in an alert that says EChat is unofficial and subject to Discord's own terms, which it points to (discord.com/terms) without summarizing them, and that a spare account is wiser if unsure. What is said of Discord's side is from memory and marked [K]. Signal waits until Discord is in place (decision 13). NEXT.md, "Planned: Discord" |
| 16 | Signal via the Gateway first (decided 24 Dec 2026) | **Signal comes through the Gateway, as a linked device of the user's phone** (no number of its own); Direct is not built and there is no SIGBENCH, so decision 13's measurements are not needed. signal-cli runs behind the Gateway's `chat` service on a Pi or Linux box; EChat speaks the plain-TCP line protocol of `docs/GATEWAY-SIGNAL.md` (a pairing secret proved both ways, a QR link flow, flat chat rows, photos as baseline JPEGs). The adapter is `src/net/gateway/` (the Gateway's wire code, one engine for every network it serves; `gw_signal.c` is Signal's profile and table; third service, letter S); the window needs nothing Signal-specific beyond words: the rail and Service menu are generic (decision 15), a Settings > Signal page holds the Gateway's address (no Connect, no DSP), the pairing secret is asked in the token dialog, and the link is drawn in Telegram's QR dialog. **The words are proposed, the owner's to confirm** (NEXT.md, "Signal through the Gateway"); **Signal's Terms line is the owner's to settle** and is not in the guide yet. **Decided 25 Dec 2026:** port 8880; Signal runs on the Pi; a spare Signal account first, the main account only after it has been seen to work; a plain store of the last 10,000 messages; the exception to guideline 7.3 (plain TCP on the `chat` port) approved; the Pi's packages approved (JRE 25, signal-cli 0.14.11, an own libsignal arm64 build). Built against the stand-in only; a real Signal is untried. NEXT.md, "Signal through the Gateway" |
| 17 | Pictures for chats and servers (decided 27 Dec 2026) | **Small real pictures where there is room, letters everywhere else.** Telegram's profile photos, Discord's avatars and server icons and, once the Gateway forwards them, Signal's, replace a chat row's letter avatar (24 x 24 in the 26-pixel disc) and show a Discord server's icon (16 x 16) in the list's title bar; **lazy** (after the list is drawn, one at a time, the rows in view first, throttled, never while the user types or a photo is in work) and **cached** (a RAM table of 32, a disk cache `ICONS\` beside ECHAT.INF keyed by service, id and the picture's version; Settings > Pictures: a check box and "Clear icon cache..."). Falcon, TT and up in 8x16 color modes; ST, STE and mono keep the letters. The cache is plain files of the contacts' pictures (said in the guide); Signal's stay in RAM until the hub rules on 7.3. `docs/DESIGN-ICONS.md`; the Gateway's part is `docs/PROPOSAL-GATEWAY-ICONS.md` |

The project's own api_id (for the rigs and the live checks only) comes from the build machine's environment and is
never written in a message, a document or git.

---|---|---|
| 1 | The name | **EChat** (alternatives: EGram, ETalk), section 1 |
| 2 | The UI | The mock-ups in section 5 |
| 3 | Two-step verification (2FA) on a Direct connection: about 7 min on an accelerated Falcon and about 23 min on a stock Falcon (estimate) | Do it in slices with a progress bar, since sign-in happens once. Where a Gateway is set, offer to have the Gateway work out the password's hash. Section 3.4 |
| 4 | The key exchange's secret exponent: 2048 bits, as the specification says, or 320 bits | **320 bits**: 8 s instead of 52 s on the DSP for each data center. Section 3.1 |
| 5 | Channels in phase 1 | Telegram's terms 3.3 require sponsored messages wherever channels are shown. Either show channels with sponsored messages (+3 days), or **leave channels out of phase 1 (recommended)**. Section 6 |
| 6 | The Gateway service: a new port (**8880**, decided 25 Dec 2026), TDLib (a new binary package on the Pi), an exception to 7.3's "TLS onwards" rule (Telegram uses MTProto, not TLS), and the Pi keeping a signed-in session | Section 4 |
| 7 | Sign-in with a QR code, scanned by the phone, as well as the code (the code stays) | Yes: no code to type. About 10 KB of QR encoder. Section 5.4 |
| 8 | The phases and their order: the Gateway first (every Atari, the ST included), then Direct | Section 7 |

---

## 0. Networks as adapters (decided 10 Dec 2026)

EChat is a messaging program, and Telegram is its first network, not the program itself. Everything
Telegram-specific lives in one adapter. EChat's core works only through `src/net/net.h`, so another
network is a new adapter, not a change to the program.

| | EChat's core (`src/`, `ui/`) | A network's adapter (`src/net/NAME/`) |
|---|---|---|
| What it knows | Accounts, chats, messages, photos; opaque ids (text) and UTF-8 | The network's protocol, its ids, its sign-in, its limits |
| The window, the list, the chat, Settings, the cache, the help | Yes, once for every network | No |
| Sign-in | The dialogs, driven by the steps an adapter asks for: phone, code, password, QR, user name, server | Which steps, in which order |
| What is shown | Only what the network can do (`caps`): groups, photos, replies, read receipts, online status | Declares its `caps` |
| Its terms | Shows the adapter's own line (Telegram's terms 2.2) where a network asks for one | `about` |
| Cryptography, the transport | The network, the clock and the files are lent (`ECN_HOST`) | Its own (Telegram: MTProto with TLS.OVL's crypto) |
| Direct or the Gateway | The choice, per account | Its Direct adapter (on the Atari), or a backend in the Gateway's `chat` service |

- **The interface** (`src/net/net.h`) is asynchronous for GEM. `start`, then `step` on every event turn
  (a slice of work), then `poll` for events: status, sign-in steps, chat rows, messages, deletions, read
  receipts, photos, waits and errors.
  - Then the calls: `sign_in`, `sign_out`, `list`, `open`, `mark_read`, `send_text`, `get_photo`,
    `send_photo` and `stop`.
  - `src/net/nets.c` lists the networks a build knows.
  - The window runs every listed network at once, one slot each (`svc[i]`, `echat_hosts[i]`): a slot's
    settings, key pair and account are its own, and an adapter names its files with its own prefix.
  - `tests/net` checks that every adapter fills every call and never blocks.
- **The tree:**
  - Telegram's code is `src/net/telegram/`: `tg_net.c` (the adapter), the MTProto core, TL, and the pinned
    schema in `schema/`.
  - Its tools and tests are in `tools/telegram/`, `tests/telegram/` and `host/telegram/`.
- **The Gateway:** the `chat` service (port 8880) is network-neutral too.
  - `HELLO` names the network (`net=telegram`), and the service hosts a backend per network (TDLib for
    Telegram).
  - The line protocol of 4.3 is the same for every network. Its ids are text and its text is the Atari's.
  - On the Atari, one Gateway adapter (`src/net/gateway`, phase 1b) serves any network the Gateway has.
- **Settings:** each account is one `[ACCOUNT n]` section in `ECHAT.INF`, with `NET=telegram` and its way
  (Direct or the Gateway). Phase 1 shows one account; the file and the core already allow several.
- **The name:** EChat says nothing about Telegram, which fits. Telegram's own words (its terms 2.2 to 2.4)
  stay with the Telegram adapter and its sign-in, not with the program's name or icon.
- **What a new network needs:**
  1. an adapter in `src/net/NAME/`;
  2. its line in `nets.c`;
  3. if the Gateway serves it, a backend in `chatgate`;
  4. its terms checked, as section 6 does for Telegram.

  WhatsApp and iMessage stay ruled out (their policies; 10 Dec 2026). Which networks come next is the
  owner's to decide.

---

## 1. The program and the name

**What it is.** A GEM program, `NAME.PRG`, for every Atari: ST, STE, TT, Falcon, FireBee and CT60/CT63. One window
holds the chat list at the left, the open chat at the right and the reply line at the bottom, as ClaudeST's window
does. One binary serves both ways of connecting (G 7.4):

- **Direct connection** on a 68020 or better (Falcon, TT, CT60/63). Our own MTProto 2.0 client runs on the Atari.
  It uses TLS.OVL's AES and SHA-256, the DSP for the 2048-bit key exchange, and common's pic.c, with PIC.OVL on the
  Falcon, for photos.
- **Through the Gateway** for an ST, or for anyone who unchecks it. A new Gateway service runs TDLib on the Pi and
  talks a small, plain line protocol to the Atari. The Gateway sends photos as the screen's pens (G 7.3, webgate's
  `X-Gateway-Picture`), so an ST decodes no JPEG.

Phase 1 is a program only, with no accessory. A small "new messages" accessory, as EMail check is beside EMail, is a
phase 2 proposal (section 7).

**Names.** These are in the family's style ("E" plus what it is, one word, G 1.1). Telegram's terms (2.3) forbid
"Telegram" in an app's title, unless the title says "Unofficial" right before it. None of these names uses the word.

| Name | Files | For it | Against it |
|---|---|---|---|
| **EChat** (recommended) | `ECHAT.PRG`, `.INF`, `.KEY`, `.HYP` | Plain words like EMail, EWeb and EPlay. It still fits if the family ever adds another network | It doesn't say Telegram. The README and the About tagline say it (terms 2.2) |
| **EGram** | `EGRAM.PRG` ... | Telegram users recognize it at once. Third-party clients already use "-gram" names | Less plain. It borrows from a trademark's sound |
| **ETalk** | `ETALK.PRG` ... | Friendly and plain | Sounds like voice calls, which it doesn't do |

**The About tagline** (44 characters at most, G 1.3) would be "Telegram chats and photos, unofficial". The status
lines follow G 1.3. Line 2, the app's own line, would read like "Signed in · 214 chats · 3 unread". The tagline and
the README's first sentence say "an unofficial client using the Telegram API". The terms require this (2.2).

**The icon** is our own: two speech bubbles in the family's colors. It has **no paper plane and no blue circle**,
since terms 2.4 forbid Telegram's logo. The icon goes to the owner with the name.

---

## 2. What runs where

```
 Falcon / TT / CT6x (Direct)                     ST / STE / anyone (Gateway)
 ┌───────────────────────────┐                   ┌───────────────────────────┐
 │ ECHAT.PRG                 │                   │ ECHAT.PRG (same file)     │
 │  GEM UI (common/ui)       │                   │  GEM UI (common/ui)       │
 │  MTProto core + TL codec  │                   │  chatgate line client     │
 │  pic.c / PIC.OVL          │                   │  pens shown as they come  │
 │  TLS.OVL: AES, SHA, DSP   │                   └─────────────┬─────────────┘
 └─────────────┬─────────────┘                     plain TCP, home network
   MTProto 2.0 │ over TCP 443                    ┌─────────────┴─────────────┐
               │ (no TLS: MTProto's              │ Gateway: chatgate.py      │
               │  own encryption)                │  ctypes → libtdjson.so    │
               ▼                                 │  (TDLib, built on CI)     │
        Telegram data centers ◄──────────────────┤  aerapens for photos      │
        DC1..DC5, CDN DCs        MTProto (TDLib) └───────────────────────────┘
```

Settings decides the way, under the family's words: **Options > Direct connection**, and Settings' Connection page
with the Gateway's address and port (G 7.3, 7.4). On a 68000 the Direct check box is grayed out, with the family's
tls_ovl_load error.

---

## 3. The MTProto subset for phase 1 (Direct)

This is MTProto 2.0 over TCP with the **intermediate** transport (`0xeeeeeeee`, then length-prefixed packets), to a
data center's address on port 443. The first addresses are built in. After sign-in they come from `help.getConfig`
and are kept in the INF.

### 3.1 Creating the auth key (once per data center, kept)

1. `req_pq_multi(nonce)` is answered by `resPQ` (server_nonce, `pq`, the server's key fingerprints).
2. **Factor `pq`**, a product of two 32-bit primes, with Brent's Pollard rho over 64-bit Montgomery arithmetic.
   This is an estimate of about 60,000 steps: some 2 s on a 16 MHz 68030 and about 45 s on an 8 MHz 68000.
3. Build `p_q_inner_data_dc` with new_nonce (256 bits) and pad it with MTProto 2.0's RSA_PAD (SHA-256 and
   AES-256-IGE with a temporary key). Encrypt it with the server's **pinned** RSA-2048 key (e = 65537, 17
   multiplications: the DSP's `dsp_rsa_public` as it stands, about 0.15 s). Send `req_DH_params`.
4. `server_DH_params_ok` arrives encrypted. Decrypt it with AES-IGE (the temporary key comes from SHA-1 of the
   nonces) and get `server_DH_inner_data`: g, dh_prime, g_a and server_time. **Checks:** dh_prime must be Telegram's
   known 2048-bit safe prime, compared byte for byte. The expensive primality test is skipped, which the
   specification allows for a known prime. g must be 2 to 7 with the condition for that g. Both g_a and our g_b
   must lie in [2^1984, dh_prime − 2^1984]. The clock difference comes from server_time (an ST has no clock, and
   a Falcon's may be wrong): msg_id must be within 300 s of the server's time.
5. Pick a random b. Compute **g_b = g^b mod p** and **auth_key = g_a^b mod p**. These are two independent
   modular exponentiations, so the DSP does one while the 68030 does the other. Send `set_client_DH_params` and
   wait for `dh_gen_ok`. auth_key_id is the low 64 bits of SHA-1(auth_key). The salt is new_nonce[0..7] XOR
   server_nonce[0..7].

**The DSP for the exponentiations.** *Corrected by phase 0 (docs/PHASE0.md):* common's `dsp/rsa.a56` keeps the
exponent in one 24-bit word, so `dsp_rsa_public` takes exponents of up to 23 bits. A DH exponent needs
`rsa.a56` and `dsprsa.c` to stream the exponent a word at a time (proposed to the hub). One 2048-bit
multiplication on the DSP measured 3.19 ms in Hatari (Falcon-4). On a 68030 without the DSP, `rsa030.c` does
it: 11.7 s for both exponentiations on a stock Falcon, measured.

**Decision 4, the exponent.** The specification says "a random number b (2048 bits)". The security of a 2048-bit
DH is about 112 bits, and an exponent of 2 × 112 = 224 bits or more is the usual practice (NIST SP 800-56A). I
propose **320 bits**. The server can't tell the difference, and the result is the same strength as the prime.
Full-length exponents stay one constant away.

### 3.2 Sign-in

All calls are wrapped once per connection in `invokeWithLayer(LAYER, initConnection(api_id, device_model "Atari
Falcon030", system_version "TOS 4.04", app_version "x.y", lang "en", ...))`.

- `auth.sendCode(phone, api_id, api_hash, codeSettings)` is answered by `auth.sentCode`. The code may come as an
  in-app message (`sentCodeTypeApp`: "Telegram sent the code to your phone's Telegram app"), an SMS, a call or a
  flash call. We offer **"Send it by SMS"** when `next_type` allows it (`auth.resendCode`).
- `PHONE_MIGRATE_X` means the account lives in DC X: create a key there (3.1) and call sendCode again.
- `auth.signIn(phone, phone_code_hash, code)` gives `auth.authorization`. `auth.authorizationSignUpRequired` gets
  the alert "There is no Telegram account for this number. Make one on your phone first." Signing up is not in
  phase 1.
- `SESSION_PASSWORD_NEEDED` means two-step verification: `account.getPassword`, then `auth.checkPassword` with
  `inputCheckPasswordSRP` (3.4).
- **QR sign-in** (decision 7): `auth.exportLoginToken`. The Atari draws the token as a QR code, the phone scans it
  in Settings > Devices, and `updateLoginToken` (or `auth.importLoginToken` after a `LOGIN_TOKEN_MIGRATE`) completes
  it. A 2FA password is still asked afterwards if the account has one.
- `auth.logOut` on **Account > Sign out**. It wipes the keys and the cache.

### 3.3 Chats, history, sending, updates

| Need | Calls |
|---|---|
| Chat list | `messages.getDialogs` in pages of 50 (offset_date, offset_id, offset_peer), with `messages.getPinnedDialogs`. `users`/`chats` vectors fill a small cache: name, access_hash, photo id |
| History | `messages.getHistory(peer, offset_id, limit 40)`, older pages on scrolling up |
| Read | `messages.readHistory` (`channels.readHistory` for supergroups) when a chat is shown with the window on top. Read receipts are honest (terms 1.4) |
| Send | `messages.sendMessage(peer, text, random_id, reply_to)`. A reply is `inputReplyToMessage`. Text up to 4096 characters, with no entities in phase 1. Our own message shows at once as *sending*, then ✓ |
| Groups | Basic groups and supergroups: a sender's name over each message, joins and leaves as gray service lines. Channels (decision 5): posts with no sender, "channel" in the header, the reply line grayed where the account can't post |
| Online status | `account.updateStatus(offline=false)` while the window is on top, and `true` on leaving or quitting (terms 1.4) |
| Updates | Pushed on the open connection: `updates`, `updatesCombined`, `updateShort`, `updateShortMessage`, `updateShortChatMessage`, `updateShortSentMessage`, `updatesTooLong`. Kept state: **pts, qts, date, seq** (`updates.getState` the first time), plus a **pts for each supergroup** |
| Gaps | A pts or seq that skips, `updatesTooLong`, or a start after a pause leads to `updates.getDifference(pts, date, qts)` until `difference`/`differenceEmpty`, with `differenceSlice` in a loop. For supergroups, `updates.getChannelDifference`, for the open chat only. The rest is fetched when the list shows it |
| Keeping alive | `ping_delay_disconnect(id, 75)` every 60 s. No answer in 20 s gives "Connection lost: reconnecting…" (ClaudeST's words) |
| The service layer | `msgs_ack` (batched), `msg_container`, `gzip_packed` (common's `inflate.c`), `rpc_result`/`rpc_error`, `new_session_created` (getDifference), `bad_server_salt` (resend with the new salt), `bad_msg_notification` 16/17 (fix the clock offset and resend), `msgs_state_req`/`msg_resend_req` (answered minimally) |

**What isn't shown yet.** Stickers, voice notes, videos, files, polls, locations and the like each get one gray line:
"[Sticker 😀]" becomes "[Sticker]", and "[Voice message 0:12]", "[File: report.pdf 340 KB]". The parser still reads
every constructor (3.7), so nothing breaks the stream.

**Text.** Text is UTF-8. It is shown in the family's charset (common's `charset.c`). Hebrew reads right to left
(`bidi.c`) and is typed on F10, as everywhere in the family. Emoji have no glyphs in GEM's fonts. They are shown as
a short name in brackets ("[smile]") or as a single ◊. This is a UX choice the owner may want to make; I recommend
the names.

### 3.4 Two-step verification: the cost (decision 3)

`passwordKdfAlgoSHA256SHA256PBKDF2HMACSHA512iter100000SHA256ModPow` means **PBKDF2-HMAC-SHA512 with 100,000
iterations**: 200,000 SHA-512 blocks. This is followed by SRP's three exponentiations (with a short a, about 3 s on
the DSP).

Estimated: SHA-512's block compiled with the family's compiler (`m68k-linux-gnu-gcc -O2 -m68030`) is **24,400
instructions** (counted from the compiled loops: the message schedule 64 × 127 and the rounds 80 × 203), about
110,000 cycles at roughly 4.5 a 68030 instruction.

| Machine | One SHA-512 block | 100,000 iterations | In 68030 assembly (as `gcm030.S` did for AES: about ×0.5) |
|---|---|---|---|
| Falcon-4, 68030 16 MHz | 6.9 ms | **~23 min** | ~12 min |
| TT, 68030 32 MHz | 3.4 ms | ~11.5 min | ~6 min |
| Accelerated Falcon, 50 MHz | 2.2 ms | **~7.3 min** | ~4 min |
| ST, 68000 8 MHz (64-bit on 16-bit buses, ~14 cycles an instruction) | 43 ms | ~2.4 h | n/a (an ST goes through the Gateway) |

The DSP doesn't help much: 64-bit words take three of its 24-bit words, and PBKDF2 is strictly sequential.

**Proposal:**
- It runs as a job in slices (G "Speed": `bgwork.c`) with the family's progress bar: "Checking your password… 3
  min left". Esc stops it.
- The result (the SRP `x`, not the password) is used once and never kept.
- It happens **once**, at sign-in.
- **When a Gateway is set**, the dialog offers "Work it out on the Gateway (seconds)". The password then crosses
  the home network to the Pi, as EMail's IMAP password does to emailgate (G 7.3's accepted cost), and the Pi
  answers with the 64-byte PBKDF2 result only.
- The owner decides whether the slow path alone is acceptable.

### 3.5 Photos

- **Download.** `upload.getFile(inputPhotoFileLocation(id, access_hash, file_reference, thumb_size), offset,
  limit)` in parts of **64 KB** (multiples of 4 KB inside the 1 MB window the rules require).
  - The list and the chat use the **`m` size** (320 px, typically 15–30 KB), and the photo viewer uses **`x`**
    (800 px, 60–120 KB). The `stripped` thumbnail inside the message (a few hundred bytes of JPEG body) shows at
    once, blurred, while the real one comes.
  - Decoding is common's `pic_decode` at the size shown (TJpgDec at 1/2, 1/4 or 1/8, a row at a time), then
    dithered or given pens by PIC.OVL on the Falcon, with `picpens` in 256 colors (G 5.2).
- **Other data centers.** A photo's `dc_id`, or `FILE_MIGRATE_X`, means: open a connection to that DC, create its
  auth key if it has none (3.1, once and kept), then `auth.exportAuthorization(dc)` on the home DC and
  `auth.importAuthorization` there. One file connection at a time, closed after 60 s idle.
  `FILE_REFERENCE_EXPIRED` means fetch the message again (`messages.getMessages`) and retry once.
- **CDN.** A big public group's photo may answer `upload.fileCdnRedirect`. Then: `upload.getCdnFile` on the CDN DC
  (its RSA keys from `help.getCdnConfig`), decrypt with **AES-256-CTR** (TLS.OVL already has a fast 68030 CTR:
  `gcm030.S`), and check each 128 KB part against `upload.getCdnFileHashes` (SHA-256). `CDN_FILE_REUPLOAD_NEEDED`
  is answered with `upload.reuploadCdnFile`.
- **Upload.** **File > Send photo…** opens the family's file dialog (G 5.12) on `*.JPG` and `*.PNG`. Photos over
  10 MB are refused. `upload.saveFilePart(file_id, part, bytes)` sends parts of 32 KB, read from disk a part at a
  time (G 6.5). Then `messages.sendMedia(inputMediaUploadedPhoto(inputFile(id, parts, name, "")), caption,
  random_id)`. Telegram makes the sizes itself.
  A `.JPG`, `.JPEG` or `.PNG` handed over by VA_START or dropped on the window (`AP_DRAGDROP`'s `ARGS`, G 4.1, 4.2,
  as ClaudeST's) is sent the same way to the open chat; another file gets a stop alert saying what EChat sends.
- **Saving.** **File > Save photo as…** (^S) saves the original JPEG through `filepick_save`.

### 3.6 FLOOD_WAIT and the other limits

- `FLOOD_WAIT_X` (420), and `FLOOD_PREMIUM_WAIT_X` and `SLOWMODE_WAIT_X`: nothing of that kind is sent again before
  X seconds. The status line says "Telegram asks for a pause: 42 s". An X over 300 gives an alert, and a send waits
  in the queue with a clock icon.
- Never more than **one RPC in flight per kind** (history, dialogs) and **two photo parts** at a time. The list
  pages only as it scrolls. There is no polling at all: updates are pushed.
- `AUTH_KEY_UNREGISTERED`/`SESSION_REVOKED` (signed out from the phone) means the keys are wiped and Sign in opens.
  `USER_DEACTIVATED` gets an alert.
- Each 5xx `rpc_error`, or a lost connection, is retried with backoff (1, 2, 4 … 60 s). Every network wait can be
  stopped with Esc or Undo (G 7.1).

### 3.7 Keeping the TL schema current

- **One schema for both paths.** `tools/tlgen.py` reads **`telegram_api.tl` from the TDLib commit the Gateway
  pins** (TDLib 1.8.72 as of today), so Direct and the Gateway speak the same layer.
- It generates C **only for the types reachable from a list** (`tools/tl-subset.txt`: the calls above and their
  answers). For each constructor of those types it generates a full reader, or a *skipper* where the UI ignores the
  constructor. An unknown media type can't break the stream; the layer we announce is all the server ever sends.
  It also emits the CRC32 constructor ids and checks them against the schema's own (`crc32.c`).
- Every input length and vector count is range-checked (G 7.1). The reader gets host unit tests under ASan and a
  `make fuzz` target with saved answers.
- **Staying current:** CI looks weekly at TDLib's master `telegram_api.tl`. When the layer has moved on, it opens an
  issue. The app moves the pin, regenerates, and releases with the Gateway's TDLib update. Telegram keeps old layers
  working for a long time but drops them eventually. The aim is never to be more than about six months behind.

### 3.8 What common/ needs (the hub's)

TLS.OVL's table only grows at the end (`TLSOVL_HAS`). Proposed entries for a TLS.OVL 1.x:

- `aes256_ige(key, iv, data, n, enc)`: the T-tables of `gcm030.S`, plus the four inverse tables for decryption
  (4 KB)
- `sha1`, `sha256`, `sha512` (incremental), `pbkdf2_sha512(…, step budget)` sliced for a GEM turn, and `aes256_ctr`
  (the existing gcm030 CTR)
- `modexp(x, e, n)`: the DSP's `rsa.a56` when it is free, else `rsa030.c`. It is asynchronous, so the 68030 can work
  meanwhile

All of these exist inside TLS.OVL today, except IGE, SHA-512, PBKDF2 and the asynchronous form. Nothing new goes in
`common/dsp`.

---

## 3½. Costs on each machine

**Key to the figures:** M = measured by the family (source given). E = my estimate (method given).

### The 2048-bit DH, once per data center (two exponentiations: g^b and g_a^b)

One Montgomery multiplication, 2048 bits:
- **DSP56001 at 32 MHz, about 8.5 ms (E).** `rsa.a56`'s `rowop` is 6 instructions a 23-bit digit and `mont` does
  2 × 90 rows of 90 digits. At about 8 DSP instruction cycles a digit, with external X/Y RAM, that is 16,200 × 0.5
  µs. It agrees with the **measured** 0.1–0.5 s for an RSA-2048 signature (17 multiplications plus setup:
  `common/src/conn.c`, an EUPDATE.LOG of 1 Nov 2026).
- **68030 at 16 MHz, about 40 ms (E):** 2 × 64² limb steps of `mulu.l` (~44 cycles) plus 4–5 other instructions.
- **68000 at 8 MHz, about 0.5 s (E):** 2 × 128² steps of `mulu.w` (~70 cycles) plus about 50 more.

| Machine | 320-bit exponent (proposed), both exponentiations | 2048-bit exponent (the specification) |
|---|---|---|
| Falcon, DSP for both | **~8 s** (2 × 480 multiplications) | ~52 s (2 × 3,070) |
| Falcon, DSP and 68030 in parallel (16 MHz) | ~15 s, bounded by the 68030's half; a 50 MHz 68030 ~6 s | ~100 s |
| Falcon-4 without the DSP (68030, 16 MHz, 4-bit windows) | ~31 s | ~3.3 min |
| TT, 68030 32 MHz | ~16 s | ~1.7 min |
| Accelerated Falcon, DSP | ~8 s (the DSP doesn't speed up with the CPU) | ~52 s |
| ST, 68000 8 MHz | ~6.5 min | ~40 min |

The home DC's key is made at sign-in, and a key for each other DC the first time a photo comes from it. Telegram
has five DCs, so at most four more, each once in the program's life. Each is a background job with "Connecting to
Telegram's DC 4…" in the status line. **The ST never does this: it goes through the Gateway, as the owner decided.**

### AES-256-IGE and SHA-256 per message

- **AES-256-IGE (M + E):** AES-CTR is **measured** at **213 cycles a byte** on Falcon-4 (TLSBENCH, `gcm030.S`).
  IGE adds two XORs a block and the decryption tables (E: ~225 cycles a byte).
- **SHA-256 (E):** **5,070 instructions** a 64-byte block, compiled for the 68030 and counted as above, so about
  400 cycles a byte. A hand-written loop as in `gcm030.S` might give ~250. Phase 0 measures it.
- **Per message:** AES over the message, plus SHA-256 over the message and 32 bytes of the key for msg_key (and for
  checking on receipt), plus two one-block SHA-256 for the key and IV.

| Machine | A 200-byte message | 1 KB | A 25 KB photo `m` | A 100 KB photo `x` |
|---|---|---|---|---|
| Falcon-4, 16 MHz | ~14 ms | ~45 ms | ~1.0 s | ~3.9 s |
| TT, 32 MHz | ~7 ms | ~23 ms | ~0.5 s | ~2 s |
| Accelerated Falcon, 50 MHz | ~5 ms | ~15 ms | ~0.3 s | ~1.3 s |
| ST, 68000 8 MHz (E: AES ~900, SHA ~1,000 cycles a byte) | ~0.06 s | ~0.25 s | ~6 s | ~24 s |

On a Falcon the crypto runs below STinG's measured 40–75 KB/s (G 7.1, a NetUSBee), so the network stays the limit.
A photo part is decrypted in pieces with a GEM turn between them, as `gcmfast.c` does (`GCM_PIECE`).

### Memory

**A stock 4 MB Falcon, Direct, under NVDI, no accessories** (about 3 MB is left to a program; G "The machines"). All
figures are estimates:

| Part | KB |
|---|---|
| ECHAT.PRG text + data + bss (common's GEM parts ~150, MTProto + generated TL ~70, pic.c with TJpgDec/PNG ~50, QR ~10) | ~280 |
| TLS.OVL (loaded for its crypto) | ~145 |
| PIC.OVL (optional: the DSP's dither and pens) | ~40 |
| Connections: the main one and one file DC, each with a 64 KB + 1 KB receive buffer and a 32 KB send buffer, decrypted in place | ~200 |
| Chat list 200 × ~160 B, users and chats cache 400 × ~100 B | ~75 |
| Open chat: 120 messages × ~300 B, plus laid-out lines | ~60 |
| Photos in view: ~8 at 240 × 180, 256 colors (43 KB each), with a cache of 8 more | ~690 |
| The photo viewer: 640 × 420 × 1 byte, decoded a row at a time from a 100 KB JPEG | ~370 |
| **Peak** | **~1.9 MB** |

That leaves about 1 MB of a stock Falcon's free memory. In 16 colors the photo figures halve, to a peak of about
1.4 MB. On an accelerated Falcon all of it goes in TT RAM except the screen bitmaps (G "The machines": `st_ram()`).

**A 1 MB ST, through the Gateway** (TOS 1.04 leaves about 920 KB; no accessories, G 2.1):

| Part | KB |
|---|---|
| ECHAT.PRG, 68000 code: there is no MTProto, no TLS.OVL and no JPEG decoder on this path (the program never links them in; the Direct code is an overlay or unreachable on a 68000, settled in phase 0) | ~190 |
| Line client buffers (16 KB in, 8 KB out) | ~24 |
| Chat list and caches | ~75 |
| Open chat | ~60 |
| Photos as pens from the Gateway: ST high 1 bit, 240 × 180 = 5.4 KB each; ST medium 2 bits, 10.8 KB; 16 in memory | ~90–175 |
| **Peak** | **~440–525 KB** |

About 400 KB is left, so it fits. The README says what G 2.1 says for the family: a 1 MB ST runs one big program at
a time.

---

## 4. The Gateway service

### 4.1 What it is

- **The service:** `chat`, installed with `sudo aera-gateway install chat --allow ATARI_IP`, on **port 8880**
  (decided 25 Dec 2026: the next free "x80"; 8180–8780 and 8980 are taken, and 8888/8889 are the dashboard's).
- **Its parts:** `gateway/chatgate.py`, standard Python 3.9+, using **ctypes** (standard library) to call
  **libtdjson.so**'s four functions (`td_create_client_id`, `td_send`, `td_receive`, `td_execute`). TDLib's README
  recommends its JSON interface for any language. Photos go through **aerapens** and Pillow, as webgate does
  (`install chat` builds aerapens from `pens/` if `web` hasn't).
- **Process:** the Gateway session owns it as one unit (G 7.3). I write the service and its protocol and hand them
  over as a `git format-patch` with tests. I don't push to AERA-Gateway.

### 4.2 TDLib built on GitHub CI

- **The 3.5 GB figure, checked.** TDLib's build page (tdlib.github.io/td/build.html) has a checkbox: "I have less
  than **4** GB of RAM" with GCC, or less than **2** GB with clang. With it, `php SplitSource.php` splits the
  sources, and the build then needs "only **1.5** GB" (GCC) or "**0.8** GB" (clang). The README measures under
  500 MB a file with clang and under 1 GB with GCC.
  - "About 3.5 GB" is therefore about right for a plain GCC build, and the real threshold is 4 GB.
  - On a 1–2 GB Pi it could build with clang and SplitSource, but for hours. **Building on the Pi is not an option
    for the installer.**
- **CI** (AERA-Gateway's `release.yml`, the Gateway session's to add):
  - Build with clang, `-DCMAKE_BUILD_TYPE=Release`, at a **pinned TDLib commit**, target `tdjson` only, stripped.
  - **arm64:** natively, on GitHub's `ubuntu-24.04-arm` runner (free for public repositories).
  - **armhf** (32-bit Raspberry Pi OS: Pi 2, Pi 3 and Zero 2 setups): cross-compiled. TDLib's CMake has a
    `prepare_cross_compiling` target that generates the sources on the host first. The fallback is an armhf
    container under QEMU, which is slow but works.
  - **amd64:** for the Docker image on a NAS or PC.
  - **OpenSSL and zlib linked statically.** One `libtdjson.so` per architecture then runs on both bullseye (libssl
    1.1) and bookworm/trixie (libssl 3).
- **Shipping:** the three `.so` files go in the Gateway's release with a `SHA256SUMS`. `install chat` downloads the
  one for its architecture, checks the sum (as `install video` does for yt-dlp) and puts it in
  `/opt/aera-gateway/chat/lib/`. An update replaces it only once the new one answers `getOption version` (G 7.3:
  "a new gateway replaces the old one only once it answers").
- **Size (E):** about 25–40 MB stripped per architecture. Phase 0 gives the real figure.
- **License:** TDLib is under the Boost Software License 1.0. It permits redistributing binaries without notice
  requirements, though we ship `LICENSE_1_0.txt` beside it anyway, and OpenSSL's and zlib's notices with them. The
  library is a separate file, loaded at run time by a GPL-2-or-later Python service.
- **Keeping it current:** Telegram stops serving old TDLib versions in time. The pin moves at least every few
  months, together with the Direct path's schema (3.7), in one Gateway release.

### 4.3 The Atari protocol

This is ClaudeST's style: **plain lines, fields separated by TAB, ended by LF**, text in the Atari's charset (the
service converts to and from UTF-8). Binary blocks are announced by their length and follow raw, with no hex as
ClaudeST's attachments had. A photo can be 30–100 KB, which an ST's serial line can't afford to double. The first
token of each line is the command.

**From the Atari:**

| Line | Meaning |
|---|---|
| `HELLO` `1` `<version>` `<w>x<h>` `<pens>` `<lang>` | At start and on reconnect. The service answers `A` (the sign-in state), `S`, then the list |
| `PHONE` `<number>` / `CODE` `<code>` / `SMS` / `PASS` `<password>` / `QR` | The sign-in steps (TDLib's `setAuthenticationPhoneNumber`, `checkAuthenticationCode`, `resendAuthenticationCode`, `checkAuthenticationPassword`, `requestQrCodeAuthentication`) |
| `SIGNOUT` | `logOut`. The service wipes its database |
| `LIST` `<offset>` `<n>` | Chats `offset`..`offset+n` of the main list |
| `OPEN` `<chat>` [`<before msg>` `<n>`] | Show a chat, or older messages. Opening also does `openChat` and `viewMessages` (honest read receipts) |
| `CLOSE` `<chat>` | `closeChat` |
| `SEND` `<chat>` `<reply to or 0>` `<text>` | Send a message (`\n` in the text as the two characters `\` `n`, `\\` for a backslash) |
| `PUT` `<chat>` `<name>` `<bytes>` [`<caption>`] | A photo follows: `<bytes>` raw bytes. Then `sendMessage` with `inputMessagePhoto` |
| `PAL` `<n>` `<hex RRGGBB…>` | The screen's pens, once (as webgate's `/palette`). Answer: `K` `<crc>` |
| `PIC` `<chat>` `<msg>` `m`\|`x` `fit=W;size=WxH;pens=N;pal=CRC` | A photo as pens. Answer: `P` and a block |
| `SAVE` `<chat>` `<msg>` | The original JPEG. Answer: `F` and a block |
| `STOP` | Drop pending `PIC`/`SAVE`/`PUT` work (Esc or Undo) |
| `PING` / `BYE` | As ClaudeST's |

**From the Gateway:**

| Line | Meaning |
|---|---|
| `A` `PHONE`\|`CODE <how> <length> <next>`\|`PASS <hint>`\|`QR <link>`\|`READY <name>`\|`OUT` | The sign-in state. For `QR` the Atari draws the link as a QR code |
| `S` `<text>` | The connection's words: "Online", "Connecting to Telegram…", "Telegram asks for a pause: 42 s" |
| `L` `<total>` `<unread chats>`, then `I` `<chat>` `<kind>` `<flags>` `<time>` `<unread>` `<title>`, then `<preview>`, then `E` | The list. kind is `U` user, `G` group, `C` channel. Flags: `P` pinned, `M` muted, `O` online, `D` draft |
| `M` `<chat>` `<msg>` `<date>` `<flags>` `<sender>` `<reply to>` `<kind>` `<text>` | A message. Flags: `o` outgoing, `r` read by them, `e` edited, `s` service line. kind is `T` text, `P` photo (`<w>x<h>` and a stripped thumbnail's pens follow on the same line as hex, about 200 bytes), or `X <what>` for an unsupported kind ("Sticker") |
| `D` `<chat>` `<msg>` | Deleted |
| `R` `<chat>` `<msg>` | Read up to here (their side) |
| `U` `<chat>` `<unread>` `<time>` `<preview>` | A list row changed: the row moves to the top |
| `N` `<chat>` `<sender>` `<text>` | A new message to notify (not for the open chat, nor for a muted one) |
| `P` `<chat>` `<msg>` `<w>x<h>` `<bytes>` + block | A photo as pens. On a missing palette the answer is `K need`, as webgate's 409 |
| `F` `<chat>` `<msg>` `<name>` `<bytes>` + block | The original file |
| `W` `<phase>` `<bytes>` | Work phases for G 7.3's three-phase status: Sending, Working, Receiving |
| `X` `<code>` `<text>` | An error for an alert ("PHONE_NUMBER_INVALID" becomes "That number isn't right"). The service writes the words |
| `p` | The answer to `PING` |

There are no TDLib JSON objects on the wire, and no Unicode for the ST to handle. The service keeps an id map, so
chat and message ids are TDLib's 53-bit integers in decimal. They fit in an Atari `long long`.

#### 4.3.1 Where protocol 1.0 departs from this table (recorded 25 Dec 2026)

`docs/GATEWAY-PROTOCOL.md` (protocol 1.0, written for the Gateway session; its section 13 lists every change and
refers here) replaces this table for the `chat` service. Two departures change principles stated above, and are
recorded here; the Signal adapter (`src/net/gateway/`) is built to them:

1. **The wire is UTF-8, not the Atari's charset (decided 24 Dec 2026).** "Text in the Atari's charset (the service
   converts to and from UTF-8)" is replaced by: the service never converts; the adapter does. `ECN_NET` gives and takes
   UTF-8 (`net.h`), the core converts with common's `charset.c` as it does for Telegram's Direct connection (a letter the
   Atari's set lacks is `?` on the screen and kept as it is in the cache, so nothing is lost on the wire or in a reply;
   Hebrew in the family's own encoding, 5.8). The reasons: one rule for every network and every machine, a Gateway
   with no table of Atari sets, and emoji and scripts the Atari cannot show crossing intact. The cost is on the Atari
   (the conversion, in the adapter's and the core's existing paths), not on the Pi.
2. **`HELLO` names the network and opens a proof (decided 24 Dec 2026).** `HELLO 1 <version> <w>x<h> <pens> <lang>`
   (with the api_id and api_hash, 4.6) becomes `HELLO 1 <network> <appver> <cnonce> <caps>`: the network
   (`signal`; later `telegram`) selects the Gateway's backend; `cnonce` starts the pairing-secret exchange (`C`, `AUTH`,
   protocol 3.2: HMAC-SHA-256 proofs both ways, **with the network's name inside both**, so one network's exchange
   cannot serve the other); `caps` says what this machine wants (`machine`, `picture=pens|jpeg`, `colors`,
   `maxpic`, `lang`, `charset=utf8`), replacing `<w>x<h> <pens> <lang>`. The api_id and api_hash leave `HELLO` (it comes
   before `AUTH`, so it must carry nothing secret) and travel after `AUTH` where a network needs them (Telegram, a later
   version; not Signal). The adapter's side: `gw_net.c` (`make_caps`, `gw_proof`), checked against the protocol's fixed
   vectors (`tests/signal/test_sg.c`, `tests/standin/test_signal_standin.py`).

Also changed there, not principles: `OPEN` marks nothing read (`READ` does); `SEND` and `PUT` carry a tag and are
answered by the message or an error; photos as pens use `PIC ... pens=N;pal=CRC` and `EWPN` blocks (net.h's palette
call and `ECN_PHOTO_PENS`: `docs/DESIGN-NOTE-GATEWAY-PALETTE.md`); no `N`, `U` or thumbnail lines; `SAVE` is Direct
only in phase 1b.

### 4.4 What the Pi keeps

| What | Where | Why |
|---|---|---|
| TDLib's database: the session, the chat list, message history and the users | `/var/lib/aera-gateway/chat/td/`, the service user's, mode 0700 | So an ST starts at once and works through a reconnect |
| The database key (TDLib's `database_encryption_key`, 32 random bytes made at install) | `/var/lib/aera-gateway/chat/key`, 0600 | So the database at rest (an SD card pulled out) isn't readable without the key file. On the same card it protects little; I say so plainly in the README |
| Files: photos downloaded and sent | TDLib's `files/`, capped at **200 MB** by `optimizeStorage` daily (files over 7 days old go first) | Photos for the Atari are made from them |
| The api_id and api_hash | **Not on the Pi.** The Atari sends the user's own in `HELLO` (4.6) | One place: the user's Atari |

Memory and disk on the Pi (E): TDLib takes about 50–150 MB resident for an ordinary account, and 50–500 MB of disk.
A Pi 3, a Pi 4 or a Zero 2 W is fine. Phase 0 measures it on the owner's kind of Pi.

### 4.5 Security under G 7.3

- **Listening:** the home network only, or `--allow ATARI_IP`, from `aeragate.py`. **One Telegram account per
  Gateway** in phase 1. Anyone the Gateway accepts sees that account, so `--allow` is strongly recommended. The
  installer prints that, and so does the guide.
- **Onwards: the one exception to propose (decision 6).** G 7.3 says "TLS 1.2 or newer, certificate and name
  checked". TDLib talks **MTProto** to Telegram's data centers, with Telegram's pinned RSA keys and AES-IGE, not
  TLS. The same is true of the Atari's own Direct path. The rule's wording needs "or MTProto 2.0 with Telegram's
  pinned keys, for `chat`".
- **Never back into the home network.** Python can't see TDLib's connections, so the unit enforces it: systemd's
  `IPAddressDeny=` for 10/8, 172.16/12, 192.168/16, 169.254/16, fc00::/7 and fe80::/10, with
  `IPAddressAllow=localhost ATARI_IP` (an allow overrides a deny), plus TDLib's proxy settings left empty. The
  Atari can reach the service, and the service can reach only the internet. This is stricter than the other
  services and needs no Python.
- **The unit:** its own user, `NoNewPrivileges`, `ProtectSystem=strict`, `ProtectHome`, `PrivateTmp`, and
  `ReadWritePaths=` for its own folder only.
- **The log** names who connected and how much passed: never a phone number, a name, a chat, a message, a code or
  a password. TDLib's own log is set to verbosity 1 and written to the journal through the service, which filters
  it.
- **No test switches:** TDLib's test DCs (`use_test_dc`) are reachable only from `test_chatgate.py`'s stand-in,
  never through an installed option.
- **What the user must know, in the guide:**
  1. The Gateway holds a signed-in Telegram session. Whoever controls the Pi can read your chats.
  2. Messages cross the home network to the Atari unencrypted, as mail does with emailgate.
  3. Telegram's *Settings > Devices* on the phone shows the session as "EChat (AERA Gateway)". Ending it there
     signs the Gateway out.

### 4.6 The api_id

Terms 2.1 require "your own api_id". The owner gets it once at my.telegram.org > API development tools, with their
own phone number. **One api_id per number.** Developer notices go to that number, and the account answers for the
app (terms 4.1–4.2).

**Each user brings their own** (decided 13 Dec 2026, decision 11). A release of EChat carries no api_id: the user
gets one at my.telegram.org > API development tools and types the api_id and api_hash into Settings > Telegram.
They are kept encrypted on the Atari (secret.c, with ECHAT.KEY, as the auth keys are), never in ECHAT.INF and never
shown again in full. Until both are set, the service connects and says that sign-in needs them, with where to get
them. The project's own api_id is used only by the rigs and the live checks, from the build machine's environment
(`TG_API_ID`, `TG_API_HASH`), and never committed or written in a document.

---

## 5. The UI

The family's look throughout (G 3, 5): one GEM window with the family's 3D dialogs, the menu bar from `mbar_build`,
the family's keys, the file dialog, BGEM.NG notifications and the bell. The figures are in characters at the
Falcon's 640 × 480. ST high is the same, and ST medium is half-height rows.

### 5.1 The window

```
 EChat  File  Edit  View  Chat  Options  Help
┌─┬──────────────────────────────── EChat ───────────────────────────────┬─┐
│▫│                                                                        │▣│
├─┴────────────────────┬─────────────────────────────────────────────────┴─┤
│ Search chats         │ Atari Club                          12 members  ⋮ │
├──────────────────────┼───────────────────────────────────────────────────┤
│▌Ann Levi       10:42 │                     Today                        ▲│
│▌ See you at 8     (2)│ Tom                                              ░│
│ ★ Atari Club   09:58 │ Has anyone got a DSP56001 manual?          09:51 ░│
│  Tom: Has anyone…    │ Dana                                             ░│
│  Mom            Tue  │ ↳ Tom: Has anyone got a DSP…                     █│
│  [Photo]             │ I scanned mine, here:                      09:53 █│
│  Eli            Mon  │ ┌───────────────────────┐                        █│
│  You: thanks!     ✓✓ │ │                       │                        ░│
│  Falcon Users   Sun  │ │      (photo           │                        ░│
│  Joined: Avi       🔇│ │       240 × 180)      │                        ░│
│  …                   │ └───────────────────────┘                  09:53 ░│
│                      │                        I'll print it tonight.     ░│
│                      │                                      09:58 ✓✓     ▼│
├──────────────────────┼───────────────────────────────────────────────────┤
│● Online · Direct     │ Reply to Dana ✕                                   │
│                      │ Thanks, that's the one|                   [Send] │
└──────────────────────┴───────────────────────────────────────────────────┘
```

- **The chat list (left).** It has its own scroll bar and the divider can be dragged, as in ClaudeST. Each row is
  two lines: the bold name and the time, then the preview and the unread count in brackets. ★ marks pinned chats;
  muted chats show the muted mark in gray. An unread chat has a bar at its left edge: the mark in the row's first
  column, blue where there is color, never a bold name (the guidelines' rule for a row's state). The selected row is
  inverted on the press (G 5.8). In mono, the marks are glyphs. In color (decision 14, decided 16 Dec 2026) the
  unread bar is the family's blue (theme.c's P_SEL), the count white on a small blue badge with round ends (gray,
  P_DIM, for a muted chat), and each row has a round avatar before it: the chat's first letter in white on one of six
  colors chosen by its id (the chosen row's white with a blue letter); the list is that much wider. The list's
  heading "Chats" and the chat's name over the chat are white on the family's blue. The window's title bar is the
  AES's own (G 5.1: never drawn by hand) and the status bar common's statbar.c, so both stay as the family draws
  them; it draws blue with white words in 16 and 256 colors (common's statbar_colours, accepted 20 Dec 2026) and plain on mono.
- **The chat (right).** Their messages are on the left and mine on the right, each in a rounded speech bubble
  (decided 15 Dec 2026), at most about 78% of the pane wide, with 4 px of padding at the top and bottom and 8 px at
  the sides. In color both sides are filled in a pale gray with no edge line (decided 16 Dec 2026): with 16 colors
  both light gray (VDI 8, the palest pen there is); with 256 the two palest grays the palette holds short of white,
  mine the lighter (the stock palette's pens 18 and 17, #DDDDDD and #EEEEEE; under NVDI its pens 8 and 250), read
  from the palette as it is, never set. The text is black. In mono (TT high, ST high) theirs have a 1 px black edge
  on white, and mine a 1 px black edge and a 2 px black shadow at the right and the bottom; no text is ever drawn
  over a dither. A run of one sender's messages are 2 px apart; a new speaker starts 6 px lower. The time is inside
  the bubble at its bottom right, on the last line where it fits, else on a line of its own; ✓ means sent and ✓✓
  read, after it. With 256 colors the time and check marks are in the lightest gray that has 4.5:1 contrast or more on
  the darker bubble (the stock palette's pen 26, #555555; NVDI's 254), else black; with 16 colors they are black
  (dark gray can't be read on light gray). In a group, the sender's name is the first line of their run's first
  bubble, bold, in one of 6 dark colors (in mono bold and underlined, with the 1 px black edge). A reply's quoted
  line stays in the bubble above the text after ↳, in the time's color, with a 2 px bar at its left; the ↳ and the
  bar are dark gray (black in mono). **In color (decision 14, decided 16 Dec 2026):** the quote's bar is the
  family's blue, and yours read (✓✓) have the check marks green; with 256 colors the chat's ground is a pale blue-gray
  (#DCE6F2), theirs white and yours pale green (#C8E6C9) in place of the grays above, the time, check marks and quoted
  words #555555, and a day's heading white on a small gray-blue pill (#66778F). 16 colors keep the pale gray
  bubbles on white: they have no pale tints, and neither has a screen past 8 planes (true color: the theme's pens
  are not set there). The roles are theme.c's: P_HEAD, P_SEL, P_PANEL, P_DIM, P_TEXT and P_LINE, and EChat's ten after
  P_BASE (the read check marks, four more avatar colors, the 256-color pane, theirs, yours, the day pill and the times'
  ink). With 16 colors each is the screen's pen nearest its color (a TT's 9 to 14 are light, a Falcon's dark), and a
  role that would carry white letters or be read on white but whose pen is too light takes black; the avatar's letter
  and the check marks' two marks still tell them apart. Photos keep their one-pixel frame, at most 240 px wide (ST medium 240 × 90 cells), blurred from
  the stripped thumbnail until the real one comes, in the bubble with the same padding, the caption and time under
  them; a click opens the viewer. Until a picture is in it the box says "Loading the photo..." centered (a narrower
  one "Loading...", one narrower still nothing), dark gray on its light gray, black in mono on a white piece of the
  dots; one that failed or was stopped says "Photo not loaded" (decided 16 Dec 2026). Day headings are centered, and
  service lines ("Avi joined") gray and centered, with no bubble; a channel's sponsored message has its own framed
  gray box, its Hebrew lines right to left as a message's (bidi), right-aligned in the box; "Sponsored" and the
  button's brackets as the window's words go (decided 16 Dec 2026).
  A message's web addresses (http, https), t.me links and @names are links (decided 19 Dec 2026): underlined, blue where
  there is color, found in the text a message's paragraph holds so that one wrapped over lines is one link. A click
  follows it: the service takes a link to a chat (contacts.resolveUsername for a name, messages.checkChatInvite for an
  invite) and the chat opens; a link to a message ends the chat's first page at that message, which is put at the top
  (its newer messages asked for at once); an invite shows an alert with the group's name, members and description,
  [Join] (messages.importChatInvite) or [Cancel]; a group or channel not in the list, reached by a name, a link or the find dialog, asks [Join]
  (channels.joinChannel; the default) or [Look] (opened to read) before it is opened; a chat that isn't in the list is added to its end. A link the service
  doesn't take (a web address) shows where it leads, with Copy link, as the sponsored message's does.
- **The reply line** sits at the bottom, with the family's long text field (G 5.4). It grows to 4 lines and Return
  sends. Shift+Return makes a new line, which is a setting. In color, Send is the family's blue with the word white
  while there is something to send, the framed gray button while there isn't (decided 16 Dec 2026). "Reply to Dana ✕" shows over it while replying; a click
  on ✕ or Esc on an empty field drops the reply.
- **The status bar** runs across the window's foot, under both panes: the family's, common's `statbar.c` (decided
  14 Dec 2026), one line of the connection's words, cut with "…" when too long (an error's whole words go to the log),
  and the progress bar along its foot where the words give a fraction (G 5.9: "Sending the photo: 12 KB of 30 KB",
  "Checking your password… 40%"). While working it shows G 7.3's three phases ("Sending to the Gateway… 12 KB",
  "Receiving… 30 KB") or Direct's own ("Connecting to Telegram's DC 4…", "Checking your password… 3 min left").
  ClaudeST's connection dot is not in it (decided 14 Dec 2026: the family's bar, words only).
- **The ⋮ button** in the chat header opens the chat's context menu: Mark as read, Mute (checked while muted), Save photo…,
  Copy text.
- **Notices** appear in gray at the right of the title bar for a few seconds ("Photo sent"), as in ClaudeST.

### 5.2 Menus and keys (G 3.1, 3.2)

```
 EChat         File                 Edit               View
 About EChat…  Send photo…     ^T   Cut           ^X   Chat list       ⇧^S
               Save photo as…  ^S   Copy          ^C   Photos in chats   ✓
               ─────────────        Paste         ^V   Older messages   ^Up
               Close window    ^U   Select all    ^A
               Next window     ^W   Find in chat… ^F
               Quit            ^Q
                                                        Options
 Chat                               Help                Account…
 Reply                     ^R       EChat help  Help    Settings…         ^,
 Mark as read              ^M       Keys…               Font…
 Mute                                                   ─────────────
 Next unread chat          ^J                           Work offline
 Find people and groups… ⇧^F                           Direct connection ✓
 ─────────────                                          Write a log
 Chat info…                ^I
```

- **Keys:**
  - In the list: Up and Down move, Return opens, and Insert opens the row's context menu (G 3.3).
  - Tab moves between the list and the reply line.
  - In the chat: Shift+Up/Down pages, and Clr/Home and Shift+Clr/Home go to the top and the bottom.
  - Esc stops what runs and never empties the reply line (D46, WINDOWS 2.2, as ClaudeST's esc_key); on an empty
    line it drops the reply. Shift+Delete empties the line. Undo stops a download or upload.
  - ^S is Save photo as... and nothing else (G 3.2); ⇧^S hides or shows the chat list (D45).
  - ^U closes the window in front: the photo viewer, else the chat's window, which quits; ^W goes round EChat's
    windows (common's winset.c, G 3.2), File > Close window and Next window as in EMail.
- **The right-click menu on a message:** Reply, Copy text, Save photo as…, and Open photo for a photo (the
  double-click action is first, G 3.3).
- **The right-click menu on a chat:** Open, Mark as read, Mute, Pin to top (phase 2: pinning is a write; listed but
  grayed in phase 1), then Delete chat... (decided 19 Dec 2026). Delete chat... always asks first, Cancel the
  default: a one-to-one chat in the family's box with a check box "Also delete for <name>" (the other side's copy too:
  messages.deleteHistory with revoke); a basic group in an alert, since deleting it leaves it first
  (messages.deleteChatUser for oneself, then deleteHistory); a supergroup or channel is "Leave and delete..." in
  an alert (channels.leaveChannel). The row goes from the list and an open chat closes. The Chat menu has the same
  item for the open chat, grayed while the service can't.
- **Find people and groups...** (Chat menu, Shift+^F; decided 19 Dec 2026) is a dialog with a field and a list, built as
  the country list is (common's dialog and pane bar). The own chats whose names hold what is typed are listed at once as
  it is typed; after about 0.5 s with no typing, and from 3 characters, the service is asked (contacts.search) and what
  it finds is added below, each row marked person, group or channel, those already in the list left out. Return, a
  double click or [Open] opens the chat (one that isn't in the list is put at its end, as a link's is); Esc empties
  the field, then cancels. Only the last search asked is taken.
- **Leave...** (right after it, in the same menus; decided 19 Dec 2026) is for a group or a channel: "Leave group..." or
  "Leave channel..." in the right-click menu, always asked first in an alert with Cancel the default (messages.deleteChatUser
  for oneself in a basic group, channels.leaveChannel in a supergroup or channel). The chat's row goes from the list
  and an open chat closes, as for a delete. Grayed for a one-to-one chat and while the service can't.

### 5.3 The photo viewer

```
┌─┬───────────────────────── Dana · 09:53 ─────────────────────────────┬─┐
│▫│                                                                    │▣│
├─┴──────────────────────────────────────────────────────────────────┴─┤
│                                                                        │
│          ┌────────────────────────────────────────────────┐            │
│          │                                                │            │
│          │                (800 × 600 shown at 560 × 420,  │            │
│          │                 the screen's own colors)      │            │
│          │                                                │            │
│          └────────────────────────────────────────────────┘            │
│                 "DSP56001 User's Manual, page 1"                       │
├────────────────────────────────────────────────────────────────────────┤
│ Receiving 64 of 96 KB  ████████████░░░░░░             [Save…]  [Close] │
└────────────────────────────────────────────────────────────────────────┘
```

A second window (`winset`, ^W). It opens at once with the `m` size enlarged, then the `x` size replaces it as it
comes. Left and Right go to the previous and next photo in the chat. ^S or Save… opens the family's file dialog
(G 5.12), offering `DANA0953.JPG`. ^U closes it.

### 5.4 Sign-in

Options > Account… opens this when signed out, and it also opens at the first start. Each step is the family's 3D
dialog (G 5.6) with the title band.

```
┌──────────────────────────────────────────────────┐   ┌──────────────────────────────────────────────────┐
│ Sign in to Telegram                              │   │ Sign in to Telegram                              │
│                                                  │   │                                                  │
│  EChat is an unofficial program that uses        │   │  Telegram sent a code to the Telegram app on     │
│  Telegram's API. Your phone number:              │   │  your phone (+972 54 ••• ••12).                  │
│                                                  │   │                                                  │
│  Country  [ Israel +972     ▾]                   │   │  Code     [_____]                                │
│  Number   [54 123 4512_____________]             │   │                                                  │
│                                                  │   │  No code? [ Send it by SMS ]  (in 0:42)          │
│  Or  [ Sign in with a QR code ]                  │   │                                                  │
│                                                  │   │                                                  │
│                         [ Cancel ]  [ Next ]     │   │                [ Back ]  [ Cancel ]  [ Sign in ] │
└──────────────────────────────────────────────────┘   └──────────────────────────────────────────────────┘

┌──────────────────────────────────────────────────┐   ┌──────────────────────────────────────────────────┐
│ Sign in to Telegram                              │   │ Sign in with a QR code                           │
│                                                  │   │                                                  │
│  Your account has a password (two-step           │   │   ██▀▀▀▀▀██ ▄▀▄ ██▀▀▀▀▀██   On your phone open   │
│  verification).        Hint: "the cat"           │   │   ██ ███ ██ ▀█▄ ██ ███ ██   Telegram > Settings  │
│                                                  │   │   ██▄▄▄▄▄██ █▀█ ██▄▄▄▄▄██   > Devices >          │
│  Password [••••••••________]                     │   │   ▄▄ ▀▄▀▄▄▄▀ ▄▀▄▄▀ ▄ ▀▄▄   Link Desktop Device, │
│                                                  │   │   ██▀▀▀▀▀██ ▄█▀ ▀▄█▀▄▀ ██   and scan this.       │
│  ( ) On this Atari (about 7 minutes here)        │   │   ██ ███ ██ █▄▀▄██ ▀▄█▀▄                         │
│  (•) On the Gateway (seconds)                    │   │   ██▄▄▄▄▄██ ▄▀█▄▀▄█▄▀▄██   A new code in 0:24    │
│                                                  │   │                                                  │
│                [ Back ]  [ Cancel ]  [ Sign in ] │   │                [ Use the number ]  [ Cancel ]    │
└──────────────────────────────────────────────────┘   └──────────────────────────────────────────────────┘
```

- With "On this Atari" a progress dialog follows, the family's bar (G 5.9): "Checking your password… 2 min 40 s
  left", with [ Stop ].
- Through the Gateway, the password dialog has no choice: the Gateway's TDLib does it.
- The minutes shown are worked out from the machine: `_CPU`, the clock and a 1-second trial.
- Errors are family alerts (G 6.2): "[1][That code isn't right.|Try again, or ask for a new one.][ OK ]".

### 5.5 Settings (G 6.1: the family's sidebar dialog, copied from EMail's `settings_sidebar()`)

```
┌──────────────────────────────────────────────────────────────┐
│ Settings                                                     │
│             │                                                │
│▓ General   ▓│  [✓] Send with Return (Shift+Return: new line) │
│             │  [✓] Show photos in chats                      │
│  Connection │  [ ] Load photos only when clicked (slow lines)│
│             │  Emoji shown as   [ names: [smile] ▾]          │
│  Notices    │  [ ] Use the system file selector              │
│             │                                                │
│  Account    │                                                │
│             │                             [ Cancel ]  [ OK ] │
└──────────────────────────────────────────────────────────────┘

 Connection:  ( ) Direct connection (TT, Falcon, CT60/63)
                  [✓] Use the DSP for the key exchange
              (•) Through the Gateway
                  Address  [192.168.1.20____]   Port [8880]
                  [ Test ]   Gateway: online · TDLib 1.8.72

 Notices:     [✓] Ring a bell for a new message
              [✓] Show a notification (BGEM.NG, where it runs)
              [ ] Also for muted chats

 Account:     Signed in as Ann Levi, +972 54 ••• ••12
              via Direct · DC 4
              [ Sign out… ]     (asks first; wipes this Atari's keys and cache)
```

### 5.6 Notifications

- **Where BGEM.NG runs** (G 4.5), the sender is `EChat`, the title "New message", the text "Ann Levi: See you at 8"
  (or "3 new messages in Atari Club"), and the buttons [Open] [Later]. Open brings the window forward with that chat.
  - One notice per chat until it is read. Never for the open chat while the window is on top, nor for a muted chat
    (unless checked).
- **Elsewhere:**
  - The family's bell through `bell.c` (G 5.13: the YM chime on a Falcon, never another program's sound).
  - The window's title gets the count: "EChat (3)".
  - The row goes to the top of the list in bold.
  - The bell is a setting, on by default, `BELL=1`.

### 5.7 Files

- `ECHAT.INF` holds the settings, the window, the panes and the font (G 6.1).
- `ECHAT.KEY` holds the XTEA key. **The auth keys** (256 bytes per DC) and the 2FA-free session are kept encrypted
  with `secret.c` (G 7.2), in `ECHAT.SES`. Without them every start would need a new code. Telegram also watches
  repeated sign-ins, so keeping them matters.
  - G 7.1's "session secrets never touch the disk" is about TLS sessions. I propose treating an MTProto auth key
    like a password (G 7.2), and the hub may want to name it.
- `CACHE\` holds the chat list and the last 40 messages of the 10 most recent chats, so the window shows at once at
  start (G 6.5's disk rules). Photos are not cached in phase 1 beyond memory.
- `ECHAT.LOG` follows G 7.2: never a code, a password, a key, a message text or a phone number.

### 5.8 Hebrew and fonts: the family's (decided 10 Dec 2026)

EChat does Hebrew and fonts as every AERA app does (guidelines 5.3), with the family's shared code and none
of its own. The mockups show no Hebrew characters; the program shows Hebrew as the family's apps do.

- **Hebrew:**
  - Every line of text goes through common's bidi code: the chat list, messages, previews, the reply
    line, sign-in, Settings and alerts. A Hebrew message reads right to left, mixed with English and
    numbers as EMail and EWeb lay it out.
  - Typing Hebrew uses the family's keyboard (`hebkey.c`, SI-1452): F10 switches it in the window and
    in every dialog. While it is on, the family's badge shows at the right end of the dialog's title band,
    and of the window's info line (here the chat header).
  - There is no menu item, no setting and no INF key for it (5.3).
  - Telegram's UTF-8 Hebrew becomes the family's Hebrew encoding (`charset.c`), and back for sending.
- **Fonts:**
  - **Options > Font...** opens the family's Font dialog (`fontsel.c`, the one every program calls). It
    sets the content font: the chat list, the chat and the reply line.
  - The dialog has Family, Style and Size, and lists only the fonts EChat can use: the system font and
    the GDOS fonts through NVDI. Its Type line says where a font's Hebrew comes from (a font without
    Hebrew falls back to the system font for it).
  - Dialogs, alerts, menus and context menus keep the system font. The choice goes in the INF as `FONT=`
    and follows `FONT_CHANGED`.
- **The other dialogs are the family's:** Settings (`settings_sidebar()`, 5.5 here), the 3D dialogs and
  alerts, the file dialog (`filepick.c`), the progress bar and the About box. Every dialog takes F10's
  Hebrew in its fields, as `dlg_do` does for the family.

---

## 6. Telegram's API terms (core.telegram.org/api/terms, read 10 Dec 2026)

| Term | What it asks | How we meet it |
|---|---|---|
| 1.1 | Guard users' privacy "with utmost care". The Security Guidelines | Every check in 3.1. The auth keys encrypted (5.7). Nothing private logged. The security tests in Telegram's guidelines (msg_key checked, msg_id and seqno checked, salt and session checked) |
| 1.3 | Basic features work for users of other clients | Unsupported content is shown as a labeled line, never dropped silently. We send only plain text and photos, which every client shows |
| 1.4 | No acting without the user's consent, and no tampering with read receipts, online status, typing status or self-destructing media | Read receipts are sent when a chat is shown. Online and offline status is honest. Self-destructing photos aren't shown in phase 1 ("[Photo that disappears: open it on your phone]") and never kept. No automation of any kind |
| 1.5 | No use of Telegram data to train AI models | None |
| 2.1 | Your own api_id | 4.6 |
| 2.2 | Say prominently that the app uses the Telegram API | The README's first lines, the About tagline, the sign-in dialog's first line (5.4) |
| 2.3 | No "Telegram" in the app's title (unless "Unofficial" goes right before it) | EChat (section 1) |
| 2.4 | No official Telegram logo | Our own icon (section 1) |
| 3.1–3.2 | Any monetization stated | None, which the README says |
| 3.3 | An app that shows **channel** content must show the official **sponsored messages** | **Decision 5** (decided 15 Dec 2026): channels are shown with them. `messages.getSponsoredMessages` once a broadcast channel is opened; the first one in a framed box marked "Sponsored" after the newest post (its title, words, button and the sponsor's small print; its photo or media left out); `viewSponsoredMessage` once the box has been drawn on the screen; `clickSponsoredMessage` on a click, its link then shown in an alert with Copy link (no browser on the Atari). None in groups, supergroups or one-to-one chats. Open: reporting one (`reportSponsoredMessage`, `can_report`) |
| 4.1–4.2 | Violations go to the developer's account, with 10 days to fix before access is cut | The owner's number receives notices. The hub learns of any at once |
| The api_id page | Libraries are "strictly monitored". Flooding and spam get "banned forever". Accounts on unofficial clients are "automatically put under observation" | 3.6's discipline: no polling, one call of a kind at a time, FLOOD_WAIT honored. Risk R1 |

The terms don't require open source (the api_id page asks GPL code to be published, which we do anyway), a beta
label, or a minimum layer. Keeping current is our own discipline (3.7).

---

## 7. Phases, estimates and risks

Estimates are in a session's working days, including rigs, docs and release, per the family's ways (G 1.2, the
regression gate).

| Phase | What | Days |
|---|---|---|
| **0: measure and set up** | `TGBENCH` in Hatari (Falcon-4, TT, ST) and on the owner's accelerated Falcon: the DH on the DSP and the 68030, AES-IGE, SHA-256 and PBKDF2-SHA512, against this paper's estimates. `tlgen.py` and the generated codec, tested on the build machine. The MTProto core in portable C, signed in **from Linux** against Telegram's **test DCs** (the same code the Atari runs). TDLib's CI build in a scratch workflow (size, time, Pi memory). The TLS.OVL entries proposed to the hub. The report to the hub: the figures, then the go to phase 1a | 5–7 |
| **1a: Direct** (Falcon, TT, CT6x) | The program: the window, list, chat, reply, groups, photos (pic.c, PIC.OVL), sending photos, sign-in (phone, code, 2FA in slices, QR), Settings, notices, help. The MTProto core on the Atari: auth keys (DSP and 68030), SRP, dialogs, history, send, updates and getDifference, photos up and down, other DCs and CDN, FLOOD_WAIT. TLS.OVL 1.x (the hub's). Rigs on TT, Falcon and Falcon-4, and on hardware. **The first release** | 25–32 |
| **1b: the Gateway** (every Atari) | `chatgate.py` with its tests and a TDLib stand-in. The protocol (4.3). The patch to the Gateway session, with TDLib's CI and `install chat`. The program's Gateway client: the line protocol, photos as pens, 2FA on the Gateway, the 68000 build without the Direct code. Rigs on ST-1, ST and Falcon-4. **The second release: the ST and every Atari through the Gateway** | 8–11 |
| **2 (proposals for later)** | An accessory "E-Chat check" for new messages through the Gateway, as EMail check. Channels with sponsored messages. Starting a chat (contacts, @username). Stickers as pictures. Voice messages through EPlay's code. Editing and deleting one's own. Formatting (bold, links). A FireBee and 68060 build. **Secret chats** (Direct only: through TDLib their keys would live on the Pi, which defeats end-to-end) | to plan |

**Risks** (★ = to the owner):

| # | Risk | Weight | What we do |
|---|---|---|---|
| R1 ★ | **Accounts on unofficial clients are "put under observation"**. A new client's mistakes could get the owner's account limited | High impact, low likelihood | Phase 0 works on Telegram's **test DCs** with a test number first. No bulk actions. FLOOD_WAIT honored. The first real sign-in uses a spare account if the owner has one |
| R2 ★ | **2FA on Direct takes 7–23 minutes** (E) | Certain where 2FA is on | 3.4: slices, a progress bar, once only, the Gateway's help. Assembly halves it |
| R3 ★ | **The Pi holds a full Telegram session**, and messages cross the LAN unencrypted | Inherent in the Gateway path | 4.5: systemd IP filtering, an encrypted database, `--allow`, plain words in the guide |
| R4 | **TDLib's upkeep**: Telegram retires old versions. An armhf cross-build may be fiddly. A 25–40 MB binary per architecture | Medium | A pinned commit, CI builds of three architectures, the QEMU fallback, updates with the Gateway's auto-update |
| R5 | **Layer churn** breaks the Direct parser | Medium | 3.7: generated skippers, a weekly CI check, one pin for both paths |
| R6 | **The estimates are wrong**: the DSP's 8.5 ms, SHA-256's 400 cycles a byte | Medium | Phase 0 measures before 1b starts. A 2× error leaves the DH under 20 s on the DSP |
| R7 | **The 320-bit exponent** is a choice, not the specification's letter | Low | Decision 4. Full-length is one constant |
| R8 | **CDN redirects** for big groups' photos: more code than the rest of the photo path | Medium | In 1b's estimate. Until it's there, a "[Photo: not available yet]" line |
| R9 | **Memory on a 4 MB Falcon** at about 1.9 MB peak (E) | Low | 16 colors, or fewer photos kept, halve it. EContact's and EWeb's measures apply |
| R10 | **Emoji and other scripts** (Cyrillic, Arabic, CJK) have no glyphs in GEM's fonts | Certain, cosmetic | Names for emoji. Scripts outside the family's fonts become `?` with a note in the help. GDOS fonts under NVDI cover more |
| R11 | **Ports and packages** on the Gateway are the owner's | Process | Decision 6 before 1a starts |
| R12 | **The QR code's size**: the login token makes a version 5–6 QR (37–41 modules). On ST medium it needs 2 × 1-pixel modules | Low | Drawn at 4 px a module on the Falcon and ST high, and 4 × 2 in ST medium. Tested with a phone in phase 1a |

---

## Sources read

- AERA-Atari: standards/ATARI-APP-GUIDELINES.md (G 1–8), and common's `tlsovl.h`, `dsprsa.c`/`dsprsa.h`,
  `dsp/rsa.a56`, `rsa030.h`, `gcmfast.c`/`gcm030.S` (TLSBENCH figures), `conn.c` (the DSP's RSA-2048 figure),
  `pic.h` and `picovl/README.md`
- EWeb docs/DESIGN.md (Gateway mode, Direct connection, pens), EMail README, ClaudeST PROTOCOL.md and GUIDE.md (the
  window)
- AERA-Gateway README, CLAUDE.md and docs/SERVICES.md (the ports, the rules, webgate's pictures)
- TDLib's README, CMakeLists.txt (1.8.72) and the build page's low-memory text
- core.telegram.org/api/terms and /api/obtaining_api_id
- The SHA-256 and SHA-512 instruction counts are from compiling a straightforward C implementation with
  `m68k-linux-gnu-gcc -O2 -m68030` (and `-m68000`) and counting the loop bodies in the disassembly, in a scratch
  folder of this session. Nothing was committed.
