# EChat and the Gateway: the `chat` service's protocol (protocol 1)

Written 24 Dec 2026 for the Gateway session to implement and for EChat's adapters to speak. It replaces the line table
of DESIGN 4.3 and is the one handshake, framing and verb set of the Gateway's `chat` service for **every network** it
serves: Telegram (TDLib, DESIGN 4) and Signal (signal-cli, `docs/GATEWAY-SIGNAL.md`). Both adapters implement `ECN_NET`
(`src/net/net.h`), so the protocol is shaped by it: what `ECN_NET` has a call for, the protocol has a verb for; what it
has no call for, protocol 1 has none (section 7).

Decided 24 Dec 2026: the `chat` service has one protocol; the wire is UTF-8 (the adapter, not the Gateway, converts to
and from the Atari's charset); pictures are chosen per machine class (section 8); the port stays 8880 as a constant on a
branch with no release until it is decided (section 15). Decided 18 and 24 Dec 2026: Signal comes through the Gateway
only, linked as a device by QR (DESIGN 13).

Decided 24 Dec 2026 (the hub's rulings on section 16): **Signal first; Telegram comes through the Gateway later** and is
**not offered in 1.0**: sign-in to Telegram through the Gateway waits for a protocol version with TLS or an equivalent
(section 1; sections 5.3 and 12.1 stay as the design for that version). The network's name is in both proofs (3.2). Save
photo as through the Gateway is Direct only in phase 1b (8.3). Points 2, 5, 6, 7, 8 and 10 of section 16 are the
owner's to decide on 1 Jan, with the default this document states; nothing is built ahead of them.

Marks: **[K]** known from the TDLib or signal-cli documentation by memory, unverified: the Gateway session checks each
against what it ships. **[E]** my estimate. Unmarked text is this protocol's own rule. `A` is the Atari (the client),
`G` the Gateway.

## 1. Transport and framing

**Plain TCP on the `chat` service's port (8880)**, lines and blocks as ClaudeST's protocol and DESIGN 4.3. Why: it is the
connection the Gateway already offers (one listener, `--allow ATARI_IP`, the home-network exposure of DESIGN 4.5); a 68000
can speak it (no TLS, no WebSocket, no JSON, no Unicode tables); TLS is left to a later version (it needs TLS.OVL, which
an ST cannot load). **Messages cross the home network unencrypted** (as mail does with emailgate, DESIGN 4.5), and so do
the sign-in answers. The pairing secret does not (section 3).

**Telegram sign-in is not offered through the Gateway in 1.0 (decided 24 Dec 2026).** Guideline 7.3 keeps the LAN trust
model for chats and for Signal's QR link, which carries no secret the LAN could use. A Telegram phone number, login code and
two-step password in plain text on the LAN go beyond what Signal's QR link needs, so Telegram sign-in and sign-up through
the Gateway wait for a protocol version with TLS or an equivalent. Until then the Gateway serves Signal only, `HELLO telegram`
gets `X 421 HELLO signal`, and the `ASK PHONE`, `ASK CODE`, `ASK PASSWORD` and `ASK NAME` frames do not exist in 1.0
(section 5). Telegram stays available Direct.

One TCP connection per EChat account. The Gateway serves several at once, may cap them (3 a network suggested; the next
gets `X 503`), and closes one that sends nothing valid within 10 s of opening.

- A **line** is fields joined by TAB and ended by LF; the first field is the verb (case sensitive). At most **4096 bytes**
  with its LF, both ways. A longer line is an error: the receiver drops the rest of it up to the next LF, answers `X 400`
  (the Gateway) or counts it (the Atari), and goes on.
- **UTF-8 text** in every field (section 2.3).
- **Escapes** inside any field: `\\` backslash, `\t` TAB, `\n` LF, `\r` CR; nothing else. A field may be empty (two TABs
  in a row). `-` is written for "none" only where a table says so.
- A **block** follows a line whose last field is `<bytes>` greater than 0: exactly that many raw bytes right after the
  line's LF, then one LF. Blocks occur after `P`, `F` (G to A) and `PUT` (A to G) only.
- Verbs the receiver does not know, and fields after the last one it knows, are ignored (an unknown verb gets one `X 405`
  per connection). That is how the protocol grows without a new major version (section 10).

## 2. Ids, times, text

### 2.1 Ids are opaque strings

Every id on the wire (chat, message) is text of up to **40 bytes of `[A-Za-z0-9_.-]`**, the Gateway's token. EChat's
`ECN_ID` is 48. The Atari **never parses an id**; it compares them for equality and, for messages, treats them as
ordered only as section 2.2 says. Ids are per network: an account is one network, so two networks' ids never meet.

**Message ids** are decimal digits (no sign, no leading zero), **increasing in the order a chat shows its messages**, and
never change for a message.

- **Signal:** `c<n>` for a chat, `n` a row of the Gateway's own store; message ids the store's row numbers. They contain
  nothing of Signal's (no number, name or UUID).
- **Telegram:** a chat is `c` followed by TDLib's `chat_id` in decimal, with its `-` kept: `c1234567` (a person),
  `c-1001234567890` (a supergroup or channel). A message is TDLib's `message_id` in decimal, which is 53 bits (a server
  id is the server's number shifted by 20 bits) and increases with time; the Gateway sends only **server ids**: it waits
  for `updateMessageSendSucceeded` before it tells the Atari a sent message exists (6.3), so the temporary id TDLib
  gives a message being sent never reaches the wire. 16 digits, so a client keeps ids as text, as `ECN_ID` does.
  TDLib's integers appear only in the Telegram backend; the id map is a string conversion with no table.

### 2.2 Order

`NEXT <chat> <after id>` and `OPEN <chat> <before id>` mean "after" and "before" in the Gateway's order, which is the
order of the ids as numbers. A client may compare two ids of one chat as numbers by length then text (equal length:
bytewise) to place a pushed message; it never does arithmetic on them.

### 2.3 Charset: UTF-8 on the wire (decided 24 Dec 2026)

The Gateway sends and expects UTF-8 and never converts to the Atari's set. The rule for the ST is the adapter's side of
`ECN_NET` and is not a wire matter: `ECN_NET` gives and takes UTF-8 (net.h), the core converts with `common/src/charset.c`
(`atari_to_utf8` for what the user types, `cs_to_atari` / `uni_to_atari` for what arrives; the family's Hebrew
encoding for Hebrew, DESIGN 5.8). A character the Atari set has no letter for becomes `?` there (`uni_to_atari`), and
the original is kept in the cache's UTF-8, so nothing is lost on the wire or in a reply. DESIGN 4.3's "the Atari's
charset (the service converts)" is therefore **replaced**: the service never converts; this is the one change of
principle from DESIGN 4.3 (section 13). Emoji and scripts the Atari cannot show cross as they are.

A line that is not valid UTF-8 from the Atari: `X 400`. The Gateway cuts text it must shorten (section 9) at a character
boundary.

### 2.4 Times

Unix seconds. Networks' milliseconds are cut by the Gateway.

## 3. Opening a connection: HELLO, the pairing secret, AUTH

### 3.1 The pairing secret

**The pairing secret is the `chat` service's**, one for both networks. It is made when `chat` is installed (16 characters
of Crockford base32, 80 bits, printed once as `XXXX-XXXX-XXXX-XXXX`); **`sudo aera-gateway install chat --new-secret`**
makes a new one (as every recipe's `--new-secret` does) and ends every paired connection. The Gateway keeps it in the
service's own 0600 file as the key HMAC needs (not a hash).

The user types it into EChat once per network (the adapter asks `ECN_ASK_TOKEN`: a masked field, never logged; the host
keeps it encrypted under the adapter's own name: `SGSECRET` for Signal, `TGSECRET` for Telegram, since `net.h` prefixes
each network's files). It **never goes over the wire**, nor into a log, a message or a file the user can read. The adapter
upper-cases what was typed and drops spaces and dashes before it uses it.

### 3.2 The exchange

```
A  HELLO  1  signal  0.9  <cnonce>  machine=st;picture=pens;colours=16;maxpic=640x400;lang=en;charset=utf8
G  C      1.0  <gwver>  <gnonce>  <gproof>      gproof = HMAC(secret, "gw1:" + network + ":" + cnonce + ":" + gnonce)
           (the Atari checks gproof; a mismatch: it closes without sending AUTH and asks for the secret again)
A  AUTH   <proof>                               proof  = HMAC(secret, "at1:" + network + ":" + gnonce + ":" + cnonce)
G  OK     1.0  4096  2000  1048576  196608  60  net=signal;caps=groups,photos,sendphotos,reply,receipts
G  A      <state> ...                           the sign-in state (section 5)
G  S      <text>                                optional
```

HMAC is HMAC-SHA256, key the normalised secret (16 ASCII characters), message the ASCII string shown; hex is lower case,
64 characters. `cnonce` and `gnonce` are exactly 32 hex characters (16 random bytes) from each side's own source,
fresh for every connection; anything else ends the connection. `network` is `HELLO`'s network name as sent (`signal`; later
`telegram`), lower case.

**Test vectors (fixed; computed with Python's `hmac` and `hashlib`, SHA-256).** Both sides' tests copy them. The secret is
the normalised 16 characters, as bytes; `cnonce` and `gnonce` are as written.

```
secret  = K7M2Q9XA4HBTR3WD
cnonce  = 000102030405060708090a0b0c0d0e0f
gnonce  = f0e1d2c3b4a5968778695a4b3c2d1e0f

network = signal
  gproof = HMAC(secret, "gw1:signal:000102030405060708090a0b0c0d0e0f:f0e1d2c3b4a5968778695a4b3c2d1e0f")
         = 3cdeea4e812a2f3e0ef3d26f7fb460c57c7db00b91b8071a32ae53f5a47c4244
  proof  = HMAC(secret, "at1:signal:f0e1d2c3b4a5968778695a4b3c2d1e0f:000102030405060708090a0b0c0d0e0f")
         = d59b3cd7a2860d058fd90268a4994f2229fd0dfc878378efdbcd775bd00efc13

network = telegram   (same secret and nonces: shows the two networks no longer share proofs)
  gproof = 231fe12badf15b4256bdb6f8e7947da12bad03beb439451fe13c7963c1b30291
  proof  = 84046a77eca92bef2f1307b65a66cc09dbea2e8e4c7ff0b572ebac8ae1babc82
```

```python
import hmac, hashlib
h = lambda s, m: hmac.new(s.encode(), m.encode(), hashlib.sha256).hexdigest()
h("K7M2Q9XA4HBTR3WD", "gw1:signal:" + cnonce + ":" + gnonce)
h("K7M2Q9XA4HBTR3WD", "at1:signal:" + gnonce + ":" + cnonce)
```

**What the proof proves, and what it does not.** `gproof` shows the Gateway knows the secret before the Atari sends
anything, so a stranger's service on the LAN cannot collect chats or sign-in answers. `AUTH` shows the Atari knows it, so a
stranger cannot reach the account. Each proof is a keyed one-way function of both sides' fresh nonces: **the secret is never
sent, and a recorded exchange cannot be replayed** (the nonces differ next time) **or turned back into the secret** (HMAC
is one way; guessing 80 bits offline from a captured exchange is not practical). The two proofs name different labels
(`gw1`, `at1`) and swap the nonces, so one cannot be reflected as the other. **It is not encryption**: after `AUTH` the
lines are plain and carry no MAC, so someone who can sniff or hijack the LAN connection can read it (said in the guide).

- A wrong `AUTH`: `X 401 AUTH`, and the Gateway closes. Five wrong `AUTH`s from one address in 60 s: `X 423 AUTH <seconds>`
  and no answer to that address for that long. The Gateway answers nothing but `C`, `OK`, `X` before `AUTH` has passed.
- A network the Gateway does not serve (not installed, or its backend is off): `X 421 HELLO <networks it serves, comma
  separated>` and close. A major version it does not speak: `X 426 HELLO <highest it speaks>` and close.
- The Gateway's log names the address of a connection and counts: never the secret, a proof, a nonce, a phone number, a
  code, a name, a chat or a text.
- The same secret serves both networks (one per service, section 16 point 2), but **the proofs name the network** (decided
  24 Dec 2026): a proof made for `signal` does not verify for `telegram`, so one network's exchange cannot be used for the
  other. `HELLO`'s network name selects the backend and goes into both proofs; the Gateway computes `gproof` with the name it
  received.

### 3.3 HELLO's fields

`HELLO <major> <network> <appver> <cnonce> [<caps>]`:

| Field | Meaning |
|---|---|
| `major` | the protocol major version, `1` |
| `network` | `telegram` or `signal`: `ECN_NET.name` |
| `appver` | the program's version, text, for the Gateway's counts |
| `cnonce` | 32 hex characters |
| `caps` | the client's capabilities: `key=value` pairs joined by `;`, keys lower case, unknown keys and values ignored. Absent (an older client): every key at its default |

Keys of `caps` (**defaults** in brackets):

| Key | Values | Meaning |
|---|---|---|
| `machine` (`other`) | `st`, `ste`, `tt`, `falcon`, `ct60`, `other` | the machine class, for the Gateway's counts and its rules of section 8; the rule keys on `picture`, not on this |
| `picture` (`jpeg`) | `pens` or `jpeg` | **the format of the pictures the client wants** (section 8): `pens` the screen's own pens, with the palette frame; `jpeg` a baseline JPEG |
| `colours` (none) | 2, 4, 16, 256 | with `picture=pens`: the number of pens it will send in `PAL` |
| `maxpic` (`640x400`) | `WxH` | the largest picture the client shows (the big viewer); the Gateway never makes a picture beyond it whatever `PIC` asks |
| `lang` (`en`) | two letters | the program's language, for the words the Gateway writes (alerts, status) where it has them; English otherwise |
| `charset` (`utf8`) | `utf8` | the wire's charset; any other value: `X 426 HELLO`. A key for a later version |
| `asks` (`qr`) | comma list of `phone`, `code`, `password`, `name`, `user`, `qr` | the sign-in steps this adapter can answer (section 5); the Gateway asks only for those, and `X 426 HELLO` when the network cannot sign in with them (Telegram needs `phone,code,password,user`, **not in 1.0**: Telegram is not served through the Gateway until a TLS or equivalent version, section 1) |

Telegram's `api_id` and `api_hash` are **not** in `HELLO` (DESIGN 4.3 and 4.6 had them there): `HELLO` comes before
`AUTH`, so it must carry nothing secret. They travel after `AUTH` as an answer (5.3).

### 3.4 `OK` and keeping alive

`OK <major.minor> <max line> <max text bytes> <max PUT bytes> <max photo bytes> <QR life seconds> [<extras>]`: the Gateway's
limits (sections 9, 10) and `extras`, a `key=value;...` field like the client's: `net=<network>`, `gw=<version>`, `caps=`
(a comma list of what the backend can do, section 12 below, named like `ECN_CAP_`: `groups`, `photos`, `sendphotos`,
`reply`, `receipts`, `online`, plus `save` and `note`), `td=<TDLib version>` for Telegram. The adapter reads the limits it
knows and ignores the rest; its own `caps` come from `ECN_NET`, so the program's menus do not wait for the Gateway.
The Signal backend always sends the 7th field, `net=signal;caps=groups,photos,sendphotos,reply,receipts,note;gw=<VER>` (as
built and tested in 1.0); the adapter may ignore it.

`PING` (A) is answered `p`. The Atari sends `PING` after 20 s without a line to send; the Gateway closes after 90 s of
silence; the Atari counts the link dead after 45 s without any line from the Gateway and reconnects (back-off 1, 2, 4,
8, 16, 30 s, then 30 s). `BYE` closes politely.

## 4. Lines at a glance

**From the Atari**

| Line | Meaning | Section |
|---|---|---|
| `HELLO`, `AUTH` | opening | 3 |
| `LINK [<method>]`, `ANS <step> <value>...`, `SIGNOUT` | sign in and out | 5 |
| `LIST <offset> <n>` | chat rows | 6.1 |
| `OPEN <chat> <before id or 0> <n>`, `NEXT <chat> <after id> <n>`, `CLOSE <chat>` | history, the open chat | 6.2 |
| `SEND <chat> <reply-to or 0> <tag> <text>`, `READ <chat> <up to id>` | sending, read marks | 6.4 |
| `PAL <n> <hex>`, `PIC <chat> <id> <big> <WxH> <max bytes> [<opts>]`, `SAVE <chat> <id>` | pictures down | 8 |
| `PUT <chat> <reply-to or 0> <tag> <file name> <caption> <bytes>` + block | a picture up | 8.4 |
| `STOP`, `PING`, `BYE` | housekeeping | 3.4, 6.5 |

**From the Gateway**

| Line | Meaning | Section |
|---|---|---|
| `C`, `OK` | opening | 3 |
| `A <state> ...`, `H <kind> <value> <text>` | sign-in state; health | 5, 6.6 |
| `L`, `I`, `E`, `Q` | chat rows | 6.1 |
| `M`, `G`, `D`, `R` | messages and their events | 6.2, 6.3 |
| `P`, `F` + block, `K` | pictures | 8 |
| `S`, `W`, `Z`, `X`, `p` | status, work phase, pause, error, PING's answer | 6.6 |

## 5. Signing in

EChat's core drives sign-in with `ECN_EV_SIGNIN` (`ECN_ASK_...`) and `sign_in(ask, text)`. The Gateway's `A` lines and the
Atari's `LINK` and `ANS` map onto them one to one, for any network.

### 5.1 States: `A`

| Line | Meaning | `ECN_` |
|---|---|---|
| `A UNLINKED [<methods>]` | nobody is signed in. `methods`: comma list of how, `qr` and/or `phone` (default `qr`) | the core may ask |
| `A ASK <step> <hint> [<more>...]` | **not in 1.0** (Telegram sign-in is not offered through the Gateway until a TLS or equivalent version, section 1; nothing in 1.0 sends it, Signal links by QR); the Gateway needs an answer; `step` is `PHONE`, `CODE`, `PASSWORD`, `NAME` or `USER` | `ECN_EV_SIGNIN` with `ECN_ASK_PHONE` / `CODE` / `PASSWORD` / `NAME` / `USER`; `hint` is the event's hint |
| `A QR <seconds> <text>` | draw `text` (at most 150 bytes) as a QR code; it lasts `seconds`; a fresh one follows before it ends | `ECN_ASK_QR` |
| `A WAIT <text>` | something is being finished (status line, at most 60 bytes); any time | status |
| `A READY [<name>]` | signed in; `name` is the account's, for the status line | `ECN_ASK_NONE` after "Online" |
| `A LINKFAIL <reason>` | a QR link failed: `timeout`, `refused`, `limit`, `toolong`, `error` | `ECN_EV_ERROR`, then the core may ask again |
| `A OUT <reason>` | the account is signed out: `signout`, `unlinked`, `expired`, `revoked`, `deactivated` | the core shows "Signed out" |

After an `A OUT` other than `signout` the Gateway sends `A UNLINKED` so the core knows it may ask. `A UNLINKED` is also
what a fresh backend says on connecting. A backend that needs the user's own key first (Telegram, 5.3) sends `A ASK USER`
before `A UNLINKED`.

### 5.2 Answers: `LINK`, `ANS`

- `LINK [qr|phone]`: start. No argument or `qr`: the QR way (Signal's only one; Telegram's `requestQrCodeAuthentication`);
  `phone`: not in 1.0 (`X 426 LINK`); in the later version the Gateway answers `A ASK PHONE`. In any other state: `X 409 LINK`. It answers `ECN_ASK_QR`'s
  `sign_in(QR, "")`. The Signal adapter sends `LINK` bare.
- `ANS <step> <value> [<value2>]`: the answer to an `A ASK` (the same `step` word), the value escaped as any field. `ANS
  CODE` with an empty value asks for the code to be sent again or another way (`ECN_ASK_CODE`, text ""). **No `ANS` is ever
  logged by either side**, nor is anything an `A ASK` shows but its step.
- A refused answer: `X <code> ANS:<step> <words>` (422 for a value the network refuses) and the same `A ASK` again with
  the hint set to the reason. `ANS` for a step not asked: `X 409 ANS:<step>`.
- **`SIGNOUT`** ends the account on the Gateway (Telegram `logOut`, the database wiped; Signal: the linked device's local
  data and store removed), then `A OUT signout`. Signal's entry in the phone's device list stays until the user removes it
  there (said in an `S`). Telegram's session ends on Telegram's side too.

### 5.3 Telegram's flow (`network=telegram`): NOT IN 1.0, the design for a later version

**Not in 1.0 (decided 24 Dec 2026).** A phone number, a code and a password in plain text on the LAN go beyond what
Signal's QR link needs (section 1), so this flow is not offered until a protocol version with TLS or an equivalent exists.
In 1.0 the Gateway does not serve `telegram`, and the frames `ASK PHONE`, `ASK CODE`, `ASK PASSWORD`, `ASK NAME` (and
`ASK USER`), `ANS` for them and `LINK phone` are **not in 1.0**: they are kept below as the design for that later version,
for it to be reviewed again with its transport, and nobody builds them now.

The Telegram backend needs the user's own `api_id` and `api_hash` (DESIGN 4.6) before TDLib can start. They stay on the
Atari (the key file of `ECN_NET.key_file`, encrypted), and the adapter sends them after `AUTH` each connection, answering
`A ASK USER` itself without bothering the user (it raises `ECN_ASK_USER` only when it has none). The Gateway keeps them
in memory for the connection (DESIGN 4.4: never on the Pi) and starts TDLib's `setTdlibParameters` with them.

```
G  A  ASK  USER  api_id and api_hash from my.telegram.org
A  ANS  USER  1234567  0123456789abcdef0123456789abcdef
G  A  UNLINKED  phone,qr                    (TDLib: authorizationStateWaitPhoneNumber)
A  LINK  phone                                 (or LINK qr)
G  A  ASK  PHONE  International number, like +972...
A  ANS  PHONE  +972500000000
G  A  ASK  CODE  app  5  sms  60               <how> <length> <next way> <seconds until it may be asked>
A  ANS  CODE  12345                            (ANS CODE with an empty value: the next way)
G  A  ASK  PASSWORD  your hint                 two-step verification; ANS PASSWORD <password>
A  ANS  PASSWORD  ****
G  A  WAIT  Checking your password...          the Gateway's TDLib works it out (seconds, not minutes)
G  A  READY  Dana
```

- `ASK CODE <hint> <length> <next> <timeout>`: `hint` is how it was sent (`app`, `sms`, `call`, `flash`: the core shows
  where), `length` the digits, `next` `sms`, `call` or `none`, `timeout` seconds. TDLib's `authenticationCodeInfo`.
- `ASK NAME` is a new account's name (`ANS NAME First Last`, split at the last space; TDLib `registerUser`): a
  sign-up through the Gateway would be allowed (not in 1.0; section 16 point 10), once the user has been shown Telegram's terms in the `A ASK NAME` hint.
- **QR way:** `LINK qr` gives `A QR 30 tg://login?token=...` (TDLib's `authorizationStateWaitOtherDeviceConfirmation`
  link, under 150 bytes), a fresh `A QR` each time TDLib sends a new token (about 30 s), and, if two-step verification is
  on, `A ASK PASSWORD` after the scan. 10 codes without a scan end with `A LINKFAIL timeout` and `A UNLINKED`.
- **Password:** in this design it crosses the LAN as plain text, like the code (section 1), which is why the flow is not in 1.0; on the Gateway TDLib's
  `checkAuthenticationPassword` does the 100000-round work (DESIGN 3.4), so there is nothing to choose.
- Errors: `PHONE_NUMBER_INVALID` is `X 422 ANS:PHONE That number is not right`; `PHONE_CODE_INVALID`/`EXPIRED` is
  `X 422 ANS:CODE ...`; `PASSWORD_HASH_INVALID` `X 422 ANS:PASSWORD ...`; `API_ID_INVALID` `X 422 ANS:USER Telegram does not
  accept that api_id`; `PHONE_NUMBER_FLOOD` and `FLOOD_WAIT_X` `X 429` and `Z X`. The Gateway writes the words; no Telegram
  error name reaches the Atari's alert. `SESSION_REVOKED` and `AUTH_KEY_UNREGISTERED` (ended on the phone) are
  `A OUT revoked`; `USER_DEACTIVATED` is `A OUT deactivated`.
- The session lives in TDLib's database on the Pi (DESIGN 4.4); a reconnect shows `A READY` at once.

### 5.4 Signal's flow (`network=signal`)

Linking only; section 4 of `GATEWAY-SIGNAL.md`. In this protocol's words: `A UNLINKED`, `LINK`, `A QR 60 sgnl://linkdevice?...`
(repeated), `A WAIT Linking...`, `A READY`; `A LINKFAIL` and `A OUT`; `SIGNOUT`. No `ANS`.

## 6. The verbs

### 6.1 Chats: `LIST`

```
A  LIST  0  50
G  L  137  3                          L <total rows> <chats with unread messages>
G  I  c12  U  P   1796900000  0  Ann  Dinner at 8?
G  I  c3   G  M   1796890000  2  Family group  Ben: photo
G  E  0  3                            E <offset> <rows sent>
```

- `I <chat> <kind> <flags> <time> <unread> <title> <preview>`. `kind`: `U` a person, `G` a group, `C` a channel (Telegram).
  `flags`, any of: `P` pinned, `M` muted, `R` the account may not write, `N` Note to Self (Signal), `O` the other person is
  online (Telegram), `D` a draft exists (Telegram; the adapter ignores it), `S` a group that is a channel in the network's
  terms (Telegram's supergroup: `ECN_CHAT_SUPER`). `-` for none. `time` 0 for none. `unread` 0 to 999. `title` at most 63
  bytes, `preview` at most 63, cut at a character boundary; a group's preview starts with the sender's first name and a
  colon. Unknown flag letters are ignored.
- **Flat list**, newest activity first, pinned first (Telegram's main list, order as TDLib gives it; archive not shown;
  Signal: contacts and groups, section 5 of `GATEWAY-SIGNAL.md`). At most **200 rows** are ever listed (the Atari's
  memory); `L`'s total says how many exist. `LIST <offset> <n>`, `n` at most 50, at most one `LIST` every 2 s (sooner: `X 429 LIST`).
- **A row changed** is sent at any time as another `I` (a new message moved it up, a read lowered `unread`, a rename).
  This is also the new-message notice for a chat that is not open: the core tells from `unread` and `preview` and
  from the `M` flag. DESIGN 4.3's `N` and `U` lines are gone (section 13).
- `Q <chat>`: the chat is gone (left, deleted); the row goes (`ECN_EV_GONE`).
- `ECN_CHAT.guild` and `category` are empty for both networks.

### 6.2 History: `OPEN`, `NEXT`, `CLOSE`

```
A  OPEN  c12  0  30                  OPEN <chat> <before message id, or 0 for the newest> <n at most 30>
G  M  c12  8841  1796899000  or  -  -  T  -  -  Hello Ann                (oldest first)
G  M  c12  8842  1796899100  -   Ann  8841  T  -  -  Hi!\nHow are you?
G  M  c12  8845  1796899300  -   -    -  P  640x480  -  Look at this
G  G  c12  N  30  3                  the page ends: direction (N newest, O older, W newer), asked, sent
A  NEXT  c12  8845  30               NEXT <chat> <after message id> <n>: messages after it
G  G  c12  W  30  0
```

- `M <chat> <id> <time> <flags> <sender> <reply> <kind> <extra> <tag> <text>`: ten fields after the verb, text last.
  - `flags`, letters run together or `-`: `o` outgoing, `r` read by the other side (a group: by anyone), `e` edited, `s` a
    service line (a member joined, a pinned message), `d` delivered (the adapter ignores it).
  - `sender`: the name shown in a **group** or a Telegram **channel's** author line; empty for one's own and in
    one-to-one chats and channel posts. At most 40 bytes.
  - `reply`: the id of the message this answers, `-` or empty for none or one the Gateway does not have.
  - `kind`: `T` text; `P` a picture (`extra` is `WxH`, the text the caption, empty for none); `X` anything the window
    cannot show (`extra` says what in at most 40 bytes: "Sticker", "Voice message 0:12", "Video 0:31", "File: notes.txt
    (12 KB)", "Poll", "Message was deleted"); the text is then empty or the caption.
  - One `M` per picture or attachment: a Telegram album, or a Signal message with three pictures, is that many rows with
    consecutive ids, the caption on the first.
  - `tag` is `-` except on the answer to `SEND` or `PUT` (6.4).
  - Text at most **2000 bytes**, a longer one ends in `...` at a character boundary.
- `OPEN` also tells the Gateway **which chat is open on this connection** (Telegram `openChat`): pushed `M` lines go only
  for that chat, and for this connection's own sends; `I` rows go for every chat. An `OPEN` of another chat ends the first;
  `CLOSE <chat>` ends it with none open (`closeChat`). **`OPEN` marks nothing read**; `READ` does (6.4); DESIGN 4.3's
  `OPEN` also did `viewMessages`, which had read receipts go out when a chat was merely opened.
- `G <chat> <dir> <asked> <sent>` ends a page (`ECN_EV_PAGE`): `N` newest (an `OPEN` with before 0), `O` older, `W` newer
  (`NEXT`); `sent` below `asked` is the start of the chat's history, or its newest message. Messages the Gateway does not
  have simply are not there. A page is read a line at a time and never held (30 messages, 4 KB each at most).
- The Telegram backend takes history from TDLib's `getChatHistory` (`from_message_id` the `before`, which it fetches until
  it has `n` or TDLib says there are no more; TDLib's habit of answering short on the first call is the Gateway's to
  absorb **[K]**). The Signal backend has its own store (`GATEWAY-SIGNAL.md` 8).

### 6.3 Events

```
G  M  c12  8850  1796900050  -  Ann  -  T  -  -  Dinner at 8?        a new message in the open chat
G  M  c12  8850  1796900050  e  Ann  -  T  -  -  Dinner at 9?        the same id: edited
G  D  c12  8850                                                      deleted
G  R  c12  8845                                                      the other side read our messages up to here
G  I  c12  U  P  1796900050  1  Ann  Dinner at 9?                    the row
G  Q  c3                                                             a chat is gone
```

`R <chat> <id>`: every outgoing message of that chat with an id up to `id` is read (Telegram:
`updateChatReadOutbox.last_read_outbox_message_id`; Signal: a read receipt, `GATEWAY-SIGNAL.md` 6). `D`: the message is
deleted (`updateDeleteMessages`, a remote delete, an expiry). Nothing else is pushed: no typing, no online-status line
(`O` in the row), no delivery.

### 6.4 Send and read marks

```
A  SEND  c12  8842  t1  Hi back!\nSee you there        SEND <chat> <reply-to id or 0> <tag> <text>
G  M     c12  8851  1796900060  o  -  8842  T  -  t1  Hi back!\nSee you there
A  READ  c12  8850                                    READ <chat> <up to message id>
```

- `tag`: up to 8 characters `[A-Za-z0-9]`, the Atari's own, unique among its sends in flight (one `SEND` or `PUT` at a
  time).
- **The answer to `SEND` is exactly one of** an `M` whose `tag` is the tag (flags `o`; the network accepted it) **or**
  `X <code> SEND:<tag> <words>`. Nothing is shown as sent before the `M`. It comes within 30 s, else
  `X 504 SEND:<tag> ...` (the message may or may not have gone, and the text says so). Telegram: the `M` follows
  `updateMessageSendSucceeded` and carries the **final** id; `updateMessageSendFailed` is the `X`.
- Text at most `OK`'s max text and not empty (`X 413`, `X 400`); a chat the account may not write in `X 403`. A message sent
  from the phone arrives as an outgoing `M` (flag `o`) without the `r` flag.
- `READ <chat> <id>`: the user has read the chat up to that message. Telegram: `viewMessages` with `force_read` for the
  ids; Signal: read receipts to the senders (`GATEWAY-SIGNAL.md` 6.4). The Gateway answers with the changed `I` row (unread
  lowered). EChat calls it when the user reads, never when a chat is only listed, so receipts are honest.

### 6.5 `STOP`, `PING`, `SIGNOUT`, `BYE`

`STOP` drops queued picture work (`PIC`, `SAVE`, not a `PUT` already streaming: only closing the connection stops one; the
adapter does that on Esc and reconnects, 8.4). `PING` is answered `p`. `SIGNOUT` and `BYE` as above.

### 6.6 The other Gateway lines

| Line | Meaning |
|---|---|
| `S <text>` | the connection's words, at most 100 bytes ("Online", "Connecting to Telegram...", "Loading contacts...") |
| `H <kind> <value> <text>` | health: `degraded` (the network is not reachable from the Gateway), `ok` (it is again), and Signal's `offline` (`GATEWAY-SIGNAL.md` 4.1). The adapter shows `text` in the status line; unknown kinds ignored |
| `W <phase> <bytes>` | work done for a request: `S` sending to the network, `W` working (making a picture, waiting for the backend), `R` receiving from the network; bytes the size or 0. For the status line ("Sending...", "Working...", "Receiving...", DESIGN 5.1); optional |
| `Z <seconds> <text>` | **the rate-limit frame**: the network or the Gateway asks for a pause of that many seconds. The adapter sends nothing but `PING` meanwhile, queues what the user does (a send waits with its clock icon) and turns it into `ECN_EV_WAIT`; it does not disconnect |
| `X <code> <ctx> <text>` | an error (section 11); `ctx` is the verb it answers, or `SEND:<tag>`, `PUT:<tag>`, `ANS:<step>`, `PIC`, or `-` |
| `p` | the answer to `PING` |

**Rate limits.** Telegram's `FLOOD_WAIT_X`, `FLOOD_PREMIUM_WAIT_X` and `SLOWMODE_WAIT_X` (DESIGN 3.6) are `X 429 SEND:<tag>
Telegram asks for a pause: 42 s` followed by `Z 42 Telegram asks for a pause: 42 s`; an `X` over 300 s is shown as an alert by
the core, as DESIGN 3.6 says. Signal's `RateLimitException` is `X 429` and `Z <retryAfter>` (else 300) [K]. The Gateway's own
limit: **30 lines per 10 s per connection**, then `X 429 -` and `Z 10`. The Atari's own: one `SEND`/`PUT` in flight, one
`LIST` per 2 s, two `PIC` waiting.

## 7. What `ECN_NET` has and protocol 1 does not (yet)

`set_chat` (mute, pin), `leave`, `delete_chat`, `resolve`, `join`, `search` and `ad` have no verb in protocol 1: the
Gateway adapter's table has them `NULL` (the menu items grey, as with a network that has none) and an unknown verb gets
`X 405`. They are planned for minor versions (`SET <chat> mute|pin <0|1>`, `LEAVE`, `DELCHAT <chat> <revoke>`, `RESOLVE`,
`JOIN`, `FIND`; sponsored messages, Telegram's terms 3.3, are only Direct's, since an ad must be shown as the terms ask);
section 16 point 5. `open_newer` is `NEXT`.

## 8. Pictures

### 8.1 The rule (decided 24 Dec 2026): per machine class, the client says which

| Class | Gets | Why |
|---|---|---|
| **ST, STE** (68000, TOS 1.x/2.x; mono, 4 or 16 pens) | **pens** (`picture=pens`) | an ST has no JPEG decoder worth the name (TJpgDec at 8 MHz is minutes a picture), and DESIGN 4.1 already has the Gateway make pens |
| **Falcon, TT, CT60** (a 68030 or better, `pic.c` with its decoder, the Falcon's DSP) | **baseline JPEG** (`picture=jpeg`) | `common/src/pic.c` decodes it; the Atari scales and dithers to its screen itself |

The client says which in `HELLO` (`picture=pens|jpeg`, with `colours=` for pens and `maxpic=` for both); **the Gateway
makes what `picture` says and never what `machine` suggests** (a Falcon build may ask for pens, an ST user for JPEG). A
`PIC` always asks for one picture in the format `HELLO` chose; the format of a connection does not change (a new
`HELLO` after a reconnect may).

### 8.2 JPEG down (`picture=jpeg`)

```
A  PIC  c12  8845  0  320x240  32768          PIC <chat> <id> <big 0|1> <max WxH> <max bytes>
G  P    c12  8845  320x240  -  21480           P <chat> <id> <WxH> <why> <bytes>, then 21480 bytes and LF
A  PIC  c12  8846  1  640x400  196608
G  P    c12  8846  0x0  The picture is no longer on the Gateway  0      (no block)
```

The Gateway makes **a baseline JPEG** (no progressive scan, 4:2:0 or 4:4:4, no arithmetic coding: what TJpgDec takes and
the DSP path decodes) that fits `max WxH` (never beyond `maxpic`) and at most `max bytes` (lowering quality, then size),
and sends it. A source that already is such a JPEG and fits is passed through unchanged; anything else is re-made
(Pillow `progressive=False`). Limits are `OK`'s max photo bytes and the request's: 32 KB for the small one in a chat
(320x240), 192 KB for the big one (640x400). A picture it cannot make (a video, a deleted file, a format it cannot read):
`P` with `0x0` (a `PIC` for a picture with no stored attachment is answered so, with the text "The picture is no longer on the Gateway"), a `why` (at most 60 bytes, the failure text the user sees) and bytes 0, no block. Answers come in the
order asked; at most two `PIC` wait at the Gateway. Only `P` rows (kind `P`) are asked for.

### 8.3 Pens down (`picture=pens`)

```
A  PAL  16  000000ffffff...                    PAL <n> <hex RRGGBB * n>: the screen's pens, once per connection
G  K    9f3a21c4                               K <crc>: CRC-32 (zlib's) of the n colours' R G B bytes, 8 hex digits
A  PIC  c12  8845  0  240x180  16384  pens=16;pal=9f3a21c4
G  P    c12  8845  240x180  -  10860           then 10860 bytes: aerapens' answer, EWeb's "EWPN" pens
A  PIC  c12  8845  0  240x180  16384  pens=16;pal=00000000
G  K    need  c12  8845                        the palette is not the one named: send PAL again, then ask again
```

- **`PAL`** (after `OK`, and again whenever the screen's pens change: a resolution switch, a palette the user sets) is
  the webgate `/palette` frame; the answer is `K <crc>`. A `PIC` names the palette it is for with `pal=<crc>`; if the
  Gateway does not hold that palette for this connection it answers `K need <chat> <id>` (webgate's 409) and the adapter
  sends `PAL` and asks again. `n` is 2, 4, 16 or 256 (`colours=`), at most 800 bytes of hex.
- **`PIC` in pens** has a sixth field `opts`: `pens=N;pal=CRC`. `max WxH` is the size to show (the Gateway scales by
  averaging, `pic.c`'s way, and Floyd-Steinberg dithers to the palette) and `max bytes` bounds the pens (240x180 at 4 bits
  is 21.6 KB, at 2 bits 10.8 KB: DESIGN 3½'s figures). The Gateway runs `aerapens` (`common/tools/pens`, built from `pens/`
  by `install chat` if `web` has not) with the **TJpgDec edition** (`'t'`: EWEBST.PRG's decoder, the pens the ST would
  make byte for byte) and Pillow in front of it for a source aerapens takes badly (a WebP). A source `aerapens` refuses
  (exit 2) is the `P ... 0x0` answer with its reason. **Where `aerapens` is not installed** (the Gateway has it only where its
  `web` package is installed; open point 13) an ST or STE gets text only, and every `PIC` is answered `P ... 0x0` with a
  `why` that says pictures for this screen are not available on the Gateway.
- **`P`'s block is the `EWPN` pens file as `aerapens` writes it** (a 20-byte header: form, bits a pen, flags, `N-1`, width,
  height, the picture's own width and height, the colours' CRC, then rows of whole bytes, high bits first). The
  program's picture code takes it as it takes EWeb's; the adapter hands it to the core with the event marked as pens
  (changes, section 14).
- **`SAVE <chat> <id>`** (optional, `caps=save`) is the original picture whatever the client's format: `F <chat> <id> <name>
  <bytes>` and the block (DESIGN 4.3, "File > Save photo as"). An ST user can keep a Telegram or Signal photo as a JPEG
  file though it cannot show one. **Phase 1b: Save photo as is Direct only** (decided 24 Dec 2026): the window's menu item
  is grey for the Gateway, `ECN_NET` gets no `save_photo` call, the Gateway does not announce `save` in `caps` and an
  unasked `SAVE` gets `X 405`. The verb stays specified for a later phase.

### 8.4 Up: `PUT`

```
A  PUT  c12  0  t2  photo.jpg  Look!  48210    PUT <chat> <reply-to or 0> <tag> <file name> <caption> <bytes>, then the bytes and LF
G  M    c12  8852  1796900100  o  -  -  P  640x480  t2  Look!
```

**The rule (decided 24 Dec 2026): an upload is the user's file, sent as it is, in every machine class.** EChat never
sends pens or any picture of its own making: the program has no encoder, and pens are a lossy, palette-bound copy that
would be a bad picture for the other side. What an ST can send is what is on its disk: a **JPEG or PNG file** the user
brought (File > Send photo, GUIDE: JPEG and PNG up to 8 MB); an ST cannot take a picture, and no ST format (DEGAS, NEO,
IMG) is accepted in protocol 1. `PUT` streams the file from disk in 4 KB pieces (`ECN_HOST.file_read`; the adapter never
holds more than that). The Gateway checks the first bytes (`X 415 PUT:<tag>` for anything but JPEG or PNG), the size
(`X 413`, `OK`'s max PUT bytes: **8 MB** for Telegram, **1 MB** for Signal until signal-cli's limits are measured, open
point 6) and gives it to the network: Telegram `sendMessage` with `inputMessagePhoto` (Telegram makes the sizes; the
Gateway shrinks a picture over TDLib's width plus height of 10000); Signal `send` with the file as an attachment. The
answer is as for `SEND`: an `M` with the tag, or `X`. A half-sent `PUT` for 30 s is `X 408` and the Gateway drops the
half block; a `PUT` cannot be stopped except by closing the connection.

**Errors of a `PUT`, as the Gateway builds them (1.0).** A `PUT` over `OK`'s max PUT bytes, under 1, or malformed is answered
`X 413` or `X 400 PUT:<tag>`, and the Gateway then **closes the connection**: it will not read a block it cannot size. The
adapter reconnects as it does after `Esc`. A `PUT` that is not JPEG or PNG gets `X 415 PUT:<tag>`: the block is read to its
end and the connection stays.

## 9. Limits (for a 4 MB machine)

| What | Limit |
|---|---|
| A line | 4096 bytes with its LF, both ways |
| A message's text | 2000 bytes, up and down (Telegram's own limit is 4096 characters; protocol 1 keeps the 4096-byte line) |
| A title, a preview | 63 bytes; a sender 40; `extra` 40; `ASK` hint 60; a QR text 150 |
| Rows listed | 200 in all; 50 a `LIST` |
| A history page | 30 messages |
| A picture down | JPEG: small 32 KB (320x240), big 192 KB (640x400). Pens: by size and depth, at most `OK`'s max photo bytes |
| A picture up | `OK`'s max PUT bytes (8 MB Telegram, 1 MB Signal), streamed in 4 KB pieces |
| Requests | the Atari: one `SEND` or `PUT` in flight, one `LIST` per 2 s, two `PIC` waiting. The Gateway: 30 lines per 10 s per connection |
| Quiet | `PING` after 20 s; dead after 45 s without a line from the Gateway; the Gateway closes after 90 s of silence |
| Connections | 3 per network (suggested) |

The adapter holds an input line (4 KB), an output buffer (2 KB), a few event slots with their texts, and a picture only
while it is on its way out to the core (up to 192 KB, handed over as `take_data`). No history is kept.

## 10. Versions

`HELLO 1 ...` carries the **major** version; `C` and `OK` carry `major.minor`. The Gateway speaks every major it was
built for and answers with the Atari's, or `X 426` naming its highest. A **minor** change only adds: new verbs, new
trailing fields, new `A` states, new flag letters, new `caps` keys, new error codes, new `H` kinds. A receiver ignores what it
does not know (1). A change of meaning of what exists is a new major, and the Gateway keeps the old one for one EChat
release. **This document is `1.0`**: the Gateway does not exist yet and no adapter has shipped, so everything here,
including the additions to the Signal spec, is 1.0, not 1.1.

## 11. Errors

`X <code> <ctx> <text>`: the code is for the program, the text (at most 100 bytes, English, no names or numbers) for an
alert.

| Code | Meaning | Where |
|---|---|---|
| 400 | malformed line, a field out of range, not UTF-8, a line over 4096 bytes | any |
| 401 | the proof was wrong (closes) | `AUTH` |
| 403 | not allowed: a chat the account may not write in, a blocked contact | `SEND`, `PUT` |
| 404 | no such chat, message or picture | `OPEN`, `PIC`, `SEND` |
| 405 | an unknown verb (told once per connection) | any |
| 408 | the Atari's request did not finish (a half-sent `PUT`, 30 s) | `PUT` |
| 409 | the state does not allow it (not signed in, a `LINK` while one runs, an `ANS` not asked for) | any |
| 413 | too large (text over 2000 bytes, a file over the limit) | `SEND`, `PUT` |
| 415 | not a JPEG or PNG | `PUT` |
| 421 | the network is not served here (the text lists those that are) | `HELLO` |
| 422 | the network refused the value (a number, a code, a password; Signal: a contact it cannot send to) | `ANS`, `SEND`, `PUT` |
| 423 | locked out of `AUTH` for the seconds in the text | `AUTH` |
| 426 | protocol version or capability not supported | `HELLO` |
| 429 | too many requests; a `Z` follows | any |
| 500 | the Gateway failed | any |
| 502 | the backend is not running (TDLib, signal-cli) | any |
| 503 | the network is not reachable, or too many connections | any |
| 504 | the backend did not answer in time (a `SEND` may or may not have gone) | `SEND`, `PUT`, `LIST` |

## 12. Network sections

### 12.1 Telegram (`telegram`)

**Not in 1.0: the whole of 12.1 is the design for the later version** (Telegram is not served through the Gateway until
a TLS or equivalent version; section 1, 5.3).

- **Backend:** TDLib 1.8.x through `libtdjson.so` (ctypes), as DESIGN 4.1 and 4.2; one account per Gateway; the database
  and its key as DESIGN 4.4; the unit's rules as DESIGN 4.5.
- **Sign in:** 5.3. **`caps` in `OK`:** `groups,photos,sendphotos,reply,receipts,online,save`. The adapter's table is
  `ecn_telegram_gw`: `ECN_CAP_GATEWAY | GROUPS | PHOTOS | SEND_PHOTOS | REPLY | READ_RECEIPTS | ONLINE`, no Direct bit.
- **Ids:** 2.1. **Rows:** kinds `U G C`, flags `P M R O D S`. **Messages:** kinds `T P X`; photos from `messagePhoto` (the
  largest size under the limit via `downloadFile`, converted as section 8), everything else `X` with its words
  ("Sticker", "Voice message 0:12", "Video 0:31", "File: name (size)", "Poll", "Location", "Contact"). A channel post has
  an empty sender. A forwarded message shows as its text. No Markdown or entities (DESIGN 7: formatting is phase 2).
- **TDLib mapping [K]:** `LIST` is `loadChats`/`getChats` on `chatListMain`, rows from `updateChatLastMessage`,
  `updateChatReadInbox`, `updateChatPosition`; `OPEN` is `openChat` then `getChatHistory`; `READ` `viewMessages`;
  `SEND` `sendMessage` with `inputMessageText` and `reply_to`; `PUT` `inputMessagePhoto` from a local path in the
  service's upload folder (deleted after); `D` `updateDeleteMessages` (`from_cache` false only); `R`
  `updateChatReadOutbox`; `S` and `H` `updateConnectionState` ("Connecting to Telegram...", `degraded` while `Connecting`
  lasts over 30 s); `Z` TDLib's 420 and `retry_after`; `A OUT` `authorizationStateClosed` after a revoked session.
- **Limits specific:** DESIGN 3.6 and 4.4 (200 MB of files, `optimizeStorage` daily); secret chats are never shown.
- **Example, history and send:** as 6.2 and 6.4, with `c-1001234567890` ids.

### 12.2 Signal (`signal`)

Everything Signal-specific is in `GATEWAY-SIGNAL.md`: linking by QR (a linked device, no registration), the
phone-offline warnings (`H offline`), Signal's rows and flags, one `M` per attachment, the Gateway's own message store
(signal-cli has no history), read receipts, pictures from signal-cli, signal-cli's assumptions [K]. **`caps` in `OK`:**
`groups,photos,sendphotos,reply,receipts,note`. The adapter's table is `ecn_signal`: `ECN_CAP_GATEWAY | GROUPS | PHOTOS |
SEND_PHOTOS | REPLY | READ_RECEIPTS`.

## 13. What changes against DESIGN 4.3, for the hub to apply to DESIGN.md

(DESIGN.md is another session's and is not touched here.) 4.3's table is replaced by sections 3 to 8.

| DESIGN 4.3 | Protocol 1 |
|---|---|
| "text in the Atari's charset (the service converts)" | UTF-8 on the wire, the adapter converts (2.3) |
| `HELLO 1 <version> <w>x<h> <pens> <lang>` with api_id/api_hash (4.6) | `HELLO 1 <network> <appver> <cnonce> <caps>`, the key sent after `AUTH` as `ANS USER` (3.3, 5.3) |
| no authentication | the pairing secret and the HMAC proofs (3) |
| `PHONE`, `CODE`, `SMS`, `PASS`, `QR` | `LINK`, `ANS <step>` (5.2) |
| `A PHONE\|CODE\|PASS\|QR\|READY\|OUT` | `A UNLINKED\|ASK\|QR\|WAIT\|READY\|LINKFAIL\|OUT` (5.1) |
| `OPEN` also does `viewMessages` | `OPEN` marks nothing; `READ` does (6.2) |
| `SEND <chat> <reply> <text>` | with a `<tag>`, answered by the `M` (6.4) |
| `PUT <chat> <name> <bytes> [<caption>]` | `PUT <chat> <reply> <tag> <name> <caption> <bytes>` (8.4) |
| `L`/`I` with `<preview>` on its own line, `U`, `N` | `I` has the preview; no `U`, no `N` (6.1) |
| photo `M` with hex pens thumbnail | no thumbnail in 1.0 (a trailing field later; section 16 point 7) |
| `PIC ... m\|x fit=...;size=...;pens=N;pal=CRC` | `PIC <chat> <id> <big> <WxH> <bytes> [pens=N;pal=CRC]` (8) |
| ids "TDLib's 53-bit integers in decimal" | opaque strings; Telegram's chat id is `c` + the integer (2.1) |
| `F` for `SAVE` | as before (8.3) |

## 14. Changes the adapter and the stand-in need (not made: the next task)

**`src/net/signal/` (adapter), behaviour otherwise as it is.** The wire between the adapter and the Gateway for the
Signal network is unchanged except for:

1. **`HELLO` gets its sixth field, `caps`** (`machine`, `picture`, `colours`, `maxpic`, `lang`, `charset=utf8`,
   `asks=qr`): `connect_now` in `sg_net.c`. New host settings (`ECN_HOST.setting`): `machine`, `picture`, `colours`,
   `maxpic`; the program sets them from its machine class (ST, STE: `pens`; the rest `jpeg`). Absent, the Gateway's
   defaults apply, so the unchanged adapter still works against a Gateway.
2. **Pens:** with `picture=pens` the adapter sends `PAL` after `OK` and when the core says the screen's pens changed,
   reads `K <crc>` and `K need`, adds `opts` to `PIC` (`pic_run`), and takes `P`'s block as EWPN pens. Needs **`net.h`:**
   a host call for the screen's pens (`int (*palette)(unsigned char *rgb, int max)`, returns the count and fills R G B) and
   a marker on `ECN_EV_PHOTO` that its data is pens, not a JPEG (suggested: `code & 2`; `code` bit 1 is "big" now), which the
   **core/window session** must honour in its photo path (`pic.c`'s pens reader, or the EWPN reader EWeb has).
3. **`PIC`'s sizes** (`pic_run`: the fixed `640x400`, `320x240`, 32 KB and 192 KB) come from `maxpic` and the settings, so a
   Falcon on a bigger screen can ask for more; no change of default.
4. **`PUT_MAX`** (1 MB in `sg_net.c`) rises to 8 MB (the cap is still `OK`'s value), because Telegram announces 8 MB.
5. **`OK`'s extras** (7th field) are read for `caps` and ignored when unknown (the adapter already ignores trailing
   fields; nothing breaks if it is not done).
6. **`SAVE` and `F`**: not built (decided 24 Dec 2026): File > Save photo as is Direct only in phase 1b; `ECN_NET` gets no
   `save_photo` call now.
7. **One adapter, two networks:** `sg_net.c`'s wire code is not Signal's; it should move to `src/net/gateway/` and be
   built with a network name and a table (`ecn_signal` now; `ecn_telegram_gw` only with the later TLS version), as `net.h`
   already foresaw. What is Telegram-only (**not in 1.0**, nobody builds it now): `A ASK`/`ANS` handling for `PHONE`, `CODE`, `PASSWORD`, `NAME`, `USER` (mapped onto `ECN_ASK_*`), `A
   READY <name>`, `A QR` for `tg://`, `LINK phone`, flags `O D S`, kind `C`, the 8 MB PUT. The secret and server file
   names stay the network's own (`SGSECRET`, `SGSERVER`, `TGSECRET`, `TGSERVER`). `ECN_ASK_USER` carries `api_id` and
   `api_hash` as its two fields.
8. **The proofs** gain the network name (3.2: `"gw1:" + network + ":" + ...`, `"at1:" + network + ":" + ...`) in `sg_net.c`
   and the stand-in, with the vectors of 3.2. **Nothing else:** the `gw1`/`at1` labels, the `A` states Signal uses, `I`, `M`, `G`, `D`, `R`, `Q`, `H`, `Z`, `X`, `SEND`,
   `READ`, `OPEN`, `NEXT`, `PUT`, `PING` stay byte for byte.

**`tests/standin/signal_standin.py` (stand-in) and its test:**

1. `HELLO`: accept the sixth field and read `picture`, `colours`; unknown `network` is `X 421 HELLO signal` (today
   `X 426`); `charset` other than `utf8` is `X 426`.
2. `OK` gets the 7th field (`net=signal;caps=groups,photos,sendphotos,reply,receipts,note;gw=standin-1`).
3. `PAL`/`K`: store the palette, answer `K <crc>` (CRC-32 of the colours); `PIC` with `opts` answers `P` with a canned
   `EWPN` block (made once with `aerapens` from the stand-in's picture and committed as a fixture) when `pal` matches,
   `K need` when not; `PIC` without `opts` as now (the canned baseline JPEG).
4. `PUT` accepted up to 8 MB (the stand-in's `MAX_PUT` becomes an option).
5. `SAVE`/`F`: not built (Direct only in 1b).
6. **Later, with the TLS version (not in 1.0):** a Telegram stand-in speaking section 5.3's flow and 12.1's rows (tests/standin/
   `telegram_gw_standin.py`, next to this one: fake TDLib, no Telegram traffic) so the Gateway adapter's Telegram table is
   tested without TDLib. Sharing `standin.py` helpers (`mkline`, `proof`) with the Signal one.
7. `test_signal_standin.py`: cases for items 1 to 4 above, plus the fixed vectors of 3.2 (secret, network, nonces, expected
   hex), which the Gateway session's tests copy, so both sides agree on `gw1:`/`at1:` with the network name and no ambiguity.

## 15. What the Gateway session builds

- **`chatgate.py`**, the `chat` service: a standard-library Python 3.9+ service with the listener, framing, handshake
  and AUTH of sections 1 and 3, the per-connection state, the rate limits (6.6) and the picture work (8) through
  `aerapens` and Pillow; one backend object per network, behind one interface (`list`, `open`, `send`, `read`, `put`,
  `picture`, `sign-in step`, and events pushed to the connection).
- **Port 8880 as a constant in the code, on a branch with no release until it is decided**; no `release.yml` entry,
  no port list entry, `install chat` creates the pairing secret and `--new-secret` makes another. `--allow ATARI_IP`
  as every recipe.
- **Backends: the Signal backend first, and in 1.0 only** (decided 24 Dec 2026): signal-cli's JSON-RPC daemon on a Unix
  socket, `GATEWAY-SIGNAL.md` 12, with the Gateway's own SQLite message store, 8. **No Telegram backend in 1.0**: TDLib
  through ctypes and the CI build of `libtdjson.so` (DESIGN 4.1 and 4.2) wait for the TLS or equivalent version through which
  Telegram comes later (section 1). The backend has a fake (a signal-cli stand-in) so `test_chatgate.py` needs no
  signal-cli; the test vectors of 3.2 are its first tests. The code keeps one interface per backend, so the Telegram one
  can be added without changes to the handshake and the verbs.
- **Not built ahead:** `HELLO telegram` is answered `X 421 HELLO signal`; no `ASK` frames, no `SAVE`; the open points of
  section 16 that the owner decides on 1 Jan are built to their stated default only.
- **Its tests** run against the EChat stand-ins above and the adapter's own rigs; no Signal account, number or traffic is
  used by any test.

## 16. Open points for the hub

Decided 24 Dec 2026 by the hub: points 1, 3, 4 and 9 (security, see 10 and 11). Points 2, 5, 6, 7, 8, 10 and 13 are **owner
decides, 1 Jan**; each states the default this document uses, and nothing is built ahead of the decision.

1. **Which backend first: decided 24 Dec 2026. Signal first;** Telegram comes through the Gateway later, with a TLS or
   equivalent version (section 1). No Telegram backend in 1.0 (section 15).
2. **The pairing secret per network. Owner decides, 1 Jan.** Default: one secret for the service, typed once per network
   (two kept files, `SGSECRET` and `TGSECRET`). A shared `GWSECRET` and `GWSERVER` (asked once) would need `net.h` to let two
   adapters share a key file name. With only Signal in 1.0 the question does not arise before Telegram.
3. **Network name in the proofs: decided 24 Dec 2026.** Done before anything ships: both proofs carry it (3.2), with fixed
   test vectors; every example frame and the stand-in follow.
4. **Save photo as for the Gateway: decided 24 Dec 2026.** Direct only in phase 1b (8.3, 14.6).
5. **Mute, pin, leave, search, links, ads through the Gateway** are not in 1.0 (7). **Owner decides, 1 Jan.** Default: 1b
   ships without them.
6. **Upload size for Signal. Owner decides, 1 Jan.** Default: 1 MB until signal-cli's limits are measured (Signal's own limit
   for pictures is larger).
7. **Telegram's stripped thumbnail** (DESIGN 4.3's pens thumbnail in the photo `M`). **Owner decides, 1 Jan.** Default: not in
   1.0; it can be added as a trailing field of `M` in 1.1 if the first photo's wait is too long on an ST (and concerns
   Telegram, which is not in 1.0 anyway).
8. **Pictures from ST formats** (DEGAS, NEO, IMG) on upload. **Owner decides, 1 Jan.** Default: not accepted (JPEG and PNG
   only). The Gateway has Pillow and could take GIF, BMP, WebP and convert.
9. **The Gateway's own picture cache.** Pens are cheap to make again; a JPEG re-made per request is not. A small cache of
   made pictures (by id, size, palette CRC) is suggested; its size is the Gateway's choice (no decision needed).
10. **Telegram sign-up through the Gateway** (`ASK NAME`). **Owner decides, 1 Jan**, for the later version only: Telegram
    sign-in and sign-up through the Gateway are not offered in 1.0 at all (section 1), and `ASK NAME` is not in 1.0. Default
    for that later version: sign-in to an existing account only, sign-up not offered.
11. **Plain text on the LAN: decided 24 Dec 2026.** Guideline 7.3 keeps the LAN trust model; but a Telegram phone number,
    code and password in plain text go beyond what Signal's QR link needs, so Telegram sign-in is not offered in 1.0 until a
    TLS or equivalent version exists (a later `STARTTLS` verb on a Falcon with TLS.OVL is one way; nothing in protocol 1
    prevents it).
12. **Licence of signal-cli and libsignal** (GPLv3, AGPLv3: a separate program on the Gateway); and Signal's Terms: not
    decided, as `GATEWAY-SIGNAL.md` says.
13. **`aerapens` on the Gateway** (ST pictures). **Owner decides, 1 Jan.** An ST or STE needs `aerapens`, which the Gateway has
    only where its `web` package is installed; whether the standalone packages are installed on the Gateway box is the
    owner's decision. Default: not built ahead; without `aerapens` an ST gets text only and the `PIC` answer says so (8.3).
    A Falcon or TT (`picture=jpeg`) is not affected.
