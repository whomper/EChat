# EChat and the Gateway: the Signal service (protocol 1)

Written 24 Dec 2026 for the Gateway session to implement and the EChat adapter (`src/net/gateway/`) to speak.
Decided 24 Dec 2026: Signal comes through the Gateway first; signal-cli runs behind the existing `chat` service on a
Pi or Linux box; there is no Direct Signal and no SIGBENCH. This page is the contract between the two. The stand-in
`tests/standin/signal_standin.py` implements it with fake data, and EChat's tests run against that.

**Decided 25 Dec 2026:** port 8880; Signal runs on the Pi; a spare Signal account first, the main account only after it
has been seen to work; a plain store of the last 10,000 messages; the exception to guideline 7.3 (plain TCP) approved;
the packages approved (JRE 25, signal-cli 0.14.11, an own libsignal arm64 build). **Terms (decided 25 Dec 2026):** no summary of any provider's terms; the guide and README refer to each provider's own current terms.
No account, number, token or traffic to Signal is used anywhere in EChat's tests.

Marks: **[K]** is what I know of signal-cli from memory, unverified: the Gateway side checks each one against the
signal-cli release it ships (section 12 lists them all). **[E]** is my estimate. Everything unmarked is this protocol's
own rule.

## 1. Transport

**Plain TCP on the `chat` service's port (8880, decided 25 Dec 2026; DESIGN 4.1), lines and blocks as DESIGN 4.3.** Why:

- It is the connection the Gateway already has for the Atari (the same listener, `--allow ATARI_IP`, the same
  home-network exposure as DESIGN 4.5 describes), so the Gateway session adds a backend, not a listener.
- A 68000 ST can speak it: no TLS, no WebSocket framing, no JSON parser, no Unicode tables. A line is split at TABs.
  (The adapter does use UTF-8 on this wire; see 2.)
- It is the simplest thing that works over the household LAN. Messages cross the LAN unencrypted, as DESIGN 4.5
  already says for Telegram and as mail does with emailgate. The pairing secret does not (section 3).
- TLS is left for a later protocol version: it would need TLS.OVL (not on an ST), and the secret check below already
  keeps strangers out of the account; it does not hide the traffic from someone who can sniff the LAN.

One TCP connection per EChat. The Gateway may serve several at once (the account is the same; unread counts are the
account's) and may cap them (3 suggested, the next one gets `X 503`). A connection that sends nothing valid within 10 s
of opening is closed.

## 2. Framing

- A **line** is fields joined by TAB and ended by LF. The first field is the verb (case sensitive). At most **4096
  bytes** with its LF, in both directions. A longer line is an error: the receiver drops the rest of that line up to the
  next LF, answers `X 400` (the Gateway) or logs a count (the Atari), and goes on.
- **UTF-8 text.** This differs from DESIGN 4.3's "the Atari's charset": EChat's adapters give the core UTF-8 and the core
  converts (`charset.c`), so the Gateway never converts and Hebrew and emoji pass as they are.
- **Escapes inside any field:** `\\` backslash, `\t` TAB, `\n` LF, `\r` CR. Nothing else is escaped. A field may be empty
  (two TABs in a row).
- A **block** follows a line whose last field is `<bytes>` greater than 0: exactly that many raw bytes right after the
  line's LF, then one LF. Blocks occur only after `P` (Gateway to Atari) and `PUT` (Atari to Gateway).
- Ids are text: chat ids and message ids are the Gateway's own tokens, up to 40 bytes of `[A-Za-z0-9_.-]`. **Message ids
  are decimal digits (the Gateway's own store's row numbers), increasing in the order a chat shows its messages, and a
  message's id never changes.** Chat ids are opaque; they never contain a number, a name or a UUID of Signal's.
- Times are Unix seconds. Signal's milliseconds are cut by the Gateway.
- Verbs the receiver does not know, and fields after the last one it knows, are ignored. That is how the protocol grows
  without a new major version (section 11).

## 3. Opening a connection, and the pairing secret

**The pairing secret** is made by the Gateway when the Signal service is installed (16 characters of Crockford base32,
80 bits, shown once as `XXXX-XXXX-XXXX-XXXX`). The user types it into EChat once (the adapter asks for it as
`ECN_ASK_TOKEN`: a masked field, never logged); the host keeps it encrypted under the name `SGSECRET`. It never goes
over the wire, never into a file the user can read, a log or a message. On the Gateway it is stored hashed or in the
service's own 0600 file; **the Gateway needs it as a key**, so it keeps the secret itself in that file (not a hash).
`sudo aera-gateway chat --new-secret` makes a new one and ends every paired connection.

The adapter upper-cases what was typed and drops spaces and dashes before it uses it. HMAC is HMAC-SHA256; hex is
lower case.

```
Atari   HELLO  1  signal  <appver>  <cnonce>  <caps>  cnonce: 16 random bytes as 32 hex characters; caps: GATEWAY-PROTOCOL 3.3
Gateway C      1.0  <gwver>  <gnonce>  <gproof>       gproof = HMAC(secret, "gw1:signal:" + cnonce + ":" + gnonce), 64 hex
        (the Atari checks gproof; a mismatch: it closes without sending AUTH and asks for the secret again)
Atari   AUTH   <proof>                                proof  = HMAC(secret, "at1:signal:" + gnonce + ":" + cnonce)
Gateway OK     1.0  4096  2000  1048576  196608  60   (minor version, max line, max text bytes, max PUT bytes, max
                                                      photo bytes down, QR life in seconds; section 11)
Gateway A      <state> ...                            the sign-in state (section 4)
Gateway S      <text>                                 optional: the connection's words
```

- `C` proves the Gateway knows the secret before the Atari sends anything, so a stranger's service cannot collect chats.
  `AUTH` proves the Atari does. A wrong `AUTH`: `X 401 AUTH`, and the Gateway closes. Five wrong `AUTH`s from one address
  in 60 s: `X 423 AUTH <seconds>` and no answer to that address for the seconds given. The Gateway answers nothing but
  `C`, `OK`, `X` before `AUTH` has passed: no `A`, no `I`, no `M`.
- **The network's name is in both proofs (protocol 1.0, decided 24 Dec 2026)**, as `HELLO` sent it, and the fixed test
  vectors are in `docs/GATEWAY-PROTOCOL.md` 3.2 (EChat's `tests/signal/test_sg.c` and `tests/standin/test_signal_standin.py`
  copy them). `HELLO` also carries `caps` (machine, picture, colors, maxpic, lang, charset); a network not served is
  `X 421 HELLO signal`.
- `cnonce` and `gnonce` are exactly 32 hex characters (16 random bytes); anything else ends the connection.
- The Gateway's log names the address of a connection and counts: never the secret, a proof, a nonce, a name or a text.
- `HELLO`'s `appver` is "0.9" style text, kept for the Gateway's counts. A major version the Gateway does not speak:
  `X 426 HELLO <highest it speaks>` and close.

`PING` (Atari) is answered `p`. The Atari sends `PING` after 20 s without a line to send; the Gateway closes after 90 s of
silence; the Atari counts the link dead after 45 s without any line from the Gateway and reconnects (back-off 1, 2, 4,
8, 16, 30 s, then 30 s). `BYE` closes politely.

## 4. Sign-in: linking a device

EChat is a **linked device** of the user's phone: it never registers a number (DESIGN 13). The Gateway tells the Atari
the state and the Atari draws the QR code (`ECN_ASK_QR`, `common/src/qr.c`).

```
Gateway A  UNLINKED                         nobody is linked: the Atari may ask for a link
Atari   LINK                                 start (the device is named "EChat" in the phone's list)
Gateway A  QR  60  sgnl://linkdevice?uuid=EXAMPLE-FAKE&pub_key=EXAMPLE-FAKE
        ... the Atari draws the text as a QR code and shows the steps; 60 is how many seconds it lasts
Gateway A  QR  60  sgnl://linkdevice?...    a fresh one when the last expired, as often as needed (see below)
Gateway A  WAIT  Linking...                  the phone scanned it: signal-cli is finishing
Gateway A  READY                             linked; the account's data is being fetched
Gateway S  Loading contacts...               (then I rows are available to LIST)
```

- **`A QR <seconds> <text>`:** text is the whole `sgnl://linkdevice?...` URI, at most 150 bytes (longer: the Gateway sends
  `A LINKFAIL toolong` and the QR cannot be drawn). `seconds` is how long it lasts as the Gateway knows it. The Gateway
  sends a new `A QR` before the old one runs out (about 10 s before) and each time signal-cli's link attempt times out and
  is started again. The Atari simply draws each as it comes. The Gateway stops after **10 QR codes (about 10 minutes) with
  no scan**: `A LINKFAIL timeout`, back to `A UNLINKED`.
- **`A LINKFAIL <reason>`:** `timeout`, `refused` (the phone said no), `limit` (the phone's linked-device limit, five
  [K]), `toolong`, `error`. The Atari shows an alert with the words and waits for the user to ask again.
- **`A UNLINKED` on connecting** is also what a fresh Gateway says. **`A READY`** is what a linked and running one says.
  **`A WAIT <text>`** says signal-cli is starting or finishing something (text for the status line, at most 60 bytes); it
  may come at any time, also between `READY` states.
- **`SIGNOUT`** (Atari) makes the Gateway forget the account: it removes the linked device's local data and its message
  store, then `A OUT signout`. The entry in the phone's "Linked devices" stays until the user removes it on the phone
  (the Gateway's `S` after `SIGNOUT` says so). [K] signal-cli has `removeDevice`, which removes *another* device and a
  linked device cannot remove itself from the phone's list; the Gateway just deletes its local data.
- **`A OUT <reason>`** is sent when the link is gone: `unlinked` (removed on the phone: signal-cli's receive loop fails
  with an authorization error [K]), `expired` (the phone was not online for 30 days and Signal dropped the device [K]),
  `signout`. The Atari then shows "Signed out" and waits for the user to ask for a link; `LINK` in any unlinked state starts the
  flow again (the Gateway sends `A UNLINKED` after an `OUT` that is not `signout`, so the Atari knows it may ask).

### 4.1 The phone offline

A linked device only works while the phone's Signal stays in contact with Signal's servers; the device is dropped after
30 days without it [K, NEXT.md]. The Gateway cannot see the phone, only the evidence of it, so it warns.

```
Gateway H  offline  25  Phone not seen for 25 days: open Signal on it, or this device is dropped at 30
Gateway H  offline  0   Phone seen again
Gateway H  degraded 0   Signal is not reachable from the Gateway
Gateway H  ok       0   Signal is reachable again
```

`H <kind> <value> <text>`: `offline` with `value` the days (0: it is over), `degraded`, `ok`. The Gateway sends
`offline` at 7, 14, 21, 25, 28 and 29 days and `value 0` when it is over, and sends the latest one again after each
`A READY`. How it knows the days is the Gateway's choice. [K] suggested: the newest time an envelope from the phone's own
device (`sourceDevice` 1) or a `syncMessage` reached it; at 5 days of silence it sends `sendSyncRequest` and counts a
`syncMessage` answer as the phone being present. The Atari shows `text` in the status line and nothing else changes.

## 5. Chats: the list

```
Atari   LIST  0  50
Gateway L     137  3                     L <total rows> <chats with unread messages>
Gateway I     c12  U  P   1796900000  0  Ann  Dinner at 8?
Gateway I     c3   G  M   1796890000  2  Family group  Ben: photo
Gateway I     c40  U  N   0           0  Note to Self  
Gateway E     0  3                       E <offset> <rows sent>
```

- `I <chat> <kind> <flags> <time> <unread> <title> <preview>`: kind `U` one-to-one (a person) or `G` group (a Signal
  group v2). Flags, any of: `P` pinned (Signal's pin [K: not in signal-cli's data, the Gateway may leave it out]),
  `M` muted [K: `listContacts`/`listGroups` give `isMuted`? — Gateway's store is the fallback], `R` the account may not
  write (an announcement-only group where it is not an admin, a group it has left), `N` Note to Self. `time` is the last
  message's time, 0 for none. `unread` is a count (0 to 999). `title` at most 63 bytes, `preview` at most 63, cut at a
  character boundary; the preview of a group's row starts with the sender's first name and a colon.
- **A flat list** (as Telegram's): every group the account is in and every contact that is not blocked, newest activity
  first, those without messages last by name. The window shows rows as it gets them. At most **200 rows** are ever
  listed (the Atari's memory): the rest are not shown (`L`'s total says how many there are).
- `LIST <offset> <n>`: `n` at most 50. The Gateway answers `L`, the `I` rows, and `E`. Asked again it gives the rows as
  they are now. At most one `LIST` every 2 s.
- **A row changed** is sent by the Gateway at any time as another `I` (a new message moved it to the top, a read on the
  phone lowered `unread`, a group was renamed, a contact appeared). The Atari treats every `I` as a new or changed row.
- A chat that went away (the account left a group; a contact deleted): `Q <chat>` (the row goes).

**signal-cli [K]:** `listContacts` gives name, number, uuid, profile name, `isBlocked`; `listGroups -d` gives id, name,
members, `isMember`, `isBlocked`, permissions (`permissionSendMessage`: `EVERY_MEMBER` or `ONLY_ADMINS`) and the admins.
The Gateway keeps its own **store** (section 8) for everything else.

## 6. A chat: history, reading, sending

### 6.1 Open and history

```
Atari   OPEN   c12  0  30                OPEN <chat> <before message id, or 0 for the newest> <n at most 30>
Gateway M      c12  8841  1796899000  or  -  -  T  -  -  Hello Ann        (oldest first)
Gateway M      c12  8842  1796899100  -   Ann  8841  T  -  -  Hi!\nHow are you?
Gateway M      c12  8845  1796899300  -   -    -  P  640x480  -  Look at this
Gateway G      c12  N  30  3              the page ends: direction (N newest, O older), asked, sent
Atari   NEXT   c12  8845  30              NEXT <chat> <after message id> <n>: messages after it
Gateway G      c12  W  30  0
```

- `M <chat> <id> <time> <flags> <sender> <reply> <kind> <extra> <tag> <text>`: ten fields after the verb, text last. `tag`
  is `-`, except on the answer to a `SEND` or `PUT` (6.3).
  - `flags`, letters run together (`or`) or `-` for none: `o` outgoing, `r` read by the other side (a group: by anyone), `e`
    edited, `s` a service line (a member joined, the timer changed, a missed call), `d` delivered (the other side's
    device has it: the adapter ignores it; EChat shows only the two check marks of a read one).
  - `sender`: the name to show for a message in a **group**; `-` or empty for one's own and in one-to-one chats. At most 40
    bytes.
  - `reply`: the id of the message this answers, `-` or empty if none or if the Gateway does not have it.
  - `kind`: `T` text; `P` a picture (`extra` is `WxH`, the text is the caption, empty for none); `X` anything the window
    cannot show (`extra` says what in at most 40 bytes: "Sticker", "Voice message 0:12", "Video 0:31", "File: notes.txt
    (12 KB)", "Contact", "Location", "Message was deleted"); text is then empty or the caption.
  - **One `M` per attachment.** A Signal message with three pictures and a caption is three `M` rows with consecutive ids,
    the caption on the first.
  - Text at most **2000 bytes**; longer ends in `...` cut at a character boundary. [K] Signal turns a long message into a
    text attachment above some 2000 characters; the Gateway gives the first 2000 bytes of it.
- `OPEN` also tells the Gateway **which chat is open on this connection**: pushed `M` lines (6.2) go only for that chat,
  and for the sender's own `SEND`s. (`I` rows go for every chat.) An `OPEN` of another chat ends the first. `CLOSE <chat>`
  ends it with none open.
- `G <chat> <dir> <asked> <sent>` ends a page. `dir`: `N` newest, `O` older (for `OPEN` with a `before`), `W` newer (for
  `NEXT`). `sent` less than `asked`: the start of the chat's history or its newest message. Messages the Gateway does
  not have (before the link, see 8) simply are not there.

### 6.2 Events

```
Gateway M  c12  8850  1796900050  -  Ann  -  T  -  -  Dinner at 8?      a new message in the open chat
Gateway M  c12  8850  1796900050  e  Ann  -  T  -  -  Dinner at 9?      the same id: edited
Gateway D  c12  8850                                                    deleted (the sender deleted it, or it expired)
Gateway R  c12  8845                                                    the other side read up to here (our messages)
Gateway I  c12  U  P  1796900050  1  Ann  Dinner at 9?                  the row
Gateway Q  c3                                                           a chat is gone
```

- `R <chat> <id>`: every outgoing message of that chat with an id up to `id` is read. [K] A `receiptMessage` with
  `isRead` and `timestamps` in signal-cli's receive notification; the Gateway maps the timestamps to its rows. In a group,
  Signal gives a receipt per member; the Gateway sends `R` for the first.
- `D <chat> <id>`: [K] a `remoteDelete` data message, or a disappearing message's expiry (`expiresInSeconds`: the Gateway
  deletes at the time and tells the connection).

### 6.3 Send, reply, read marks

```
Atari   SEND  c12  8842  t1  Hi back!\nSee you there        SEND <chat> <reply-to id or 0> <tag> <text>
Gateway M     c12  8851  1796900060  o  -  8842  T  -  t1  Hi back!\nSee you there
Atari   READ  c12  8850                                      READ <chat> <up to message id>
```

- `tag` is up to 8 characters of `[A-Za-z0-9]`, the Atari's own, unique among its sends in flight.
- **The answer to `SEND` is exactly one of** an `M` whose `tag` is the tag (flags `o`; the message exists, signal-cli
  accepted it [K: `send` returns a timestamp]) or `X <code> SEND:<tag> <text>`. Nothing is shown as sent before the `M`.
  The Gateway answers within 30 s (`X 504 SEND:<tag> ...` if signal-cli does not; the message may or may not have gone,
  and the text says so).
- A reply: `reply-to` is the id of the message answered; the Gateway makes it a quote [K: `send`'s `quoteTimestamp`,
  `quoteAuthor`, `quoteMessage`]. `0` is none.
- **Text sent**: at most the `OK`'s max text (2000 bytes) and not empty; else `X 413` or `X 400`. A group the account may
  not write in: `X 403`. A contact signal-cli cannot send to (not on Signal): `X 422`.
- **Read marks:** `READ <chat> <id>` says the user has read the chat up to that message. The Gateway sends Signal's read
  receipt for the incoming messages up to it **[K: `sendReceipt` with `type read` to each sender, for one-to-one chats; a
  group message's receipt goes to its sender]** and tells the phone [K: a `syncMessage` of read messages is sent by
  signal-cli's `sendReadReceipt`; verify that the phone's badge clears], and sends the row again (`I`, unread lowered).
  No answer line is needed. EChat calls it when the user reads, never when a chat is only listed, so receipts are honest.
- Typing indicators and delivery receipts are not in protocol 1 (the Gateway sends no typing line and ignores one).

### 6.4 Pictures and attachments

```
Atari   PIC  c12  8845  0  320x240  32768          PIC <chat> <id> <big 0|1> <max WxH> <max bytes>
Gateway P    c12  8845  320x240  -  21480           P <chat> <id> <WxH> <why> <bytes>, then 21480 bytes and LF
Atari   PIC  c12  8846  1  640x400  196608
Gateway P    c12  8846  0x0  The picture is no longer on the Gateway  0      (no block)
Atari   PUT  c12  0  t2  photo.jpg  Look!  48210    PUT <chat> <reply-to or 0> <tag> <file name> <caption> <bytes>, then the bytes and LF
Gateway M    c12  8852  1796900100  o  -  -  P  640x480  t2  Look!
Atari   STOP                                         drop queued PIC work (Esc, Undo)
```

- **Down:** the Gateway reads the attachment signal-cli saved [K: received attachments are stored in its data folder
  under `attachments/<id>`; `getAttachment` fetches one over JSON-RPC in 0.13 and later, base64], makes **a baseline
  JPEG** (no progressive scan, 4:2:0 or 4:4:4) that **fits the given width and height** and **at most the given number of
  bytes** (lowering quality, then size), and sends it. The Atari's limit is `OK`'s max photo bytes and its own: 32 KB for
  the small one in a chat, 192 KB for the big one. A picture it cannot make (a video, a deleted file): `P` with `0x0`, a
  `why` (at most 60 bytes, shown to the user as the photo's failure text) and `bytes 0`, no block. Only `P` rows (kind P)
  are asked for. Answers come in the order the requests came; at most two requests wait at the Gateway.
- **Up:** `PUT` sends one picture as it is (JPEG or PNG, up to the `OK` max, 1 MB; the Gateway checks the first bytes,
  `X 415 PUT:<tag>` for anything else, `X 413` for too big) with an optional caption. The Atari streams it from the file
  and holds no more than 4 KB of it. **A `PUT` cannot be stopped half way** except by closing the connection (the Gateway
  drops a half block); the adapter does that on Esc and reconnects. Answer as for `SEND`: `M` with the tag, or `X`.
- `W <phase> <bytes>` (DESIGN 4.3) is how the Gateway reports work: phase `S` the Gateway is sending to Signal, `W`
  working (making the JPEG, waiting for signal-cli), `R` receiving from Signal; bytes the size of the thing (0 if
  unknown). It is for the status line; the Atari shows "Sending..." / "Working..." / "Receiving...". Optional.
- Other attachments (voice, video, files) are `X` rows and cannot be fetched in protocol 1. The Gateway does not send
  them to the Atari.

## 7. Other lines

| Line | Direction | Meaning |
|---|---|---|
| `S <text>` | G to A | the connection's words ("Loading contacts...", "Signal is not reachable"), at most 100 bytes |
| `Z <seconds> <text>` | G to A | the Gateway asks the Atari to send nothing but `PING` for that many seconds (Signal's or the Gateway's rate limit). The adapter turns it into `ECN_EV_WAIT` |
| `X <code> <ctx> <text>` | G to A | an error, section 9. `ctx` is the verb it answers, or `SEND:<tag>` / `PUT:<tag>`, or `-` |
| `p` | G to A | the answer to `PING` |
| `STOP`, `CLOSE`, `PING`, `BYE` | A to G | as above |

## 8. What the Gateway keeps

**signal-cli has no history for a linked device [K]**: it delivers what arrives after the link (and a sync of contacts and
groups); the phone's old messages do not come across, and its own store holds keys, not messages. So the Gateway
keeps a **message store of its own** (SQLite, in the service's own folder, 0700, as DESIGN 4.4's TDLib database) from the
moment of the link: every incoming and outgoing message, and the row numbers that are the message ids. It keeps the last
10000 messages (the oldest go first) and attachments' files for 30 days at most (200 MB cap, as DESIGN 4.4). The history
a user sees in EChat therefore starts at the link. This must be said in the Gateway's guide.

Like DESIGN 4.4, the unit's own user, `NoNewPrivileges`, `ProtectSystem=strict`, `PrivateTmp`, and no way into the home
network (`IPAddressDeny=` for the private ranges except `ATARI_IP`). signal-cli's own data folder (the account's keys) is
the most valuable thing on the Pi: 0700, the service user only, never in a backup the user shares, never in a log.
**The Gateway's log names no message, name, number, UUID, code, key, path or secret**: counts, codes and states only.

## 9. Error codes

`X <code> <ctx> <text>`: the code is for the program, the text (at most 100 bytes, English, no names or numbers) for an
alert.

| Code | Meaning | Where it comes from |
|---|---|---|
| 400 | malformed line, a field out of range, a line over 4096 bytes | any |
| 401 | the proof was wrong (closes) | `AUTH` |
| 403 | not allowed: a group the account may not write in, a blocked contact | `SEND`, `PUT` |
| 404 | no such chat, message or picture | `OPEN`, `PIC`, `SEND` |
| 405 | an unknown verb (told once per connection) | any |
| 408 | the Atari's request did not finish (a half-sent `PUT` for 30 s) | `PUT` |
| 409 | the state does not allow it (not linked, a `LINK` while one runs) | any |
| 413 | too large (text over 2000 bytes, a file over the limit) | `SEND`, `PUT` |
| 415 | not a JPEG or PNG | `PUT` |
| 422 | signal-cli cannot send to that contact (not registered on Signal [K]) | `SEND`, `PUT` |
| 423 | locked out of `AUTH` for the seconds in the text | `AUTH` |
| 426 | protocol version not supported | `HELLO` |
| 429 | too many requests; a `Z` follows | any |
| 500 | the Gateway failed | any |
| 502 | signal-cli is not running or its socket refused | any |
| 503 | Signal's service is not reachable, or too many connections | any |
| 504 | signal-cli did not answer in time (a `SEND` may or may not have gone) | `SEND`, `PUT`, `LIST` |

Signal's own rate limit: [K] signal-cli reports `RateLimitException` and may ask for a captcha challenge. The Gateway maps
it to `X 429 SEND:<tag> Signal asks for a pause` and `Z <seconds>` (its `retryAfter` [K], else 300). It does not solve
challenges; it says so in a `S` line once.

## 10. Rate limits and sizes for a 4 MB machine

| What | Limit |
|---|---|
| A line | 4096 bytes with its LF, both ways |
| A message's text | 2000 bytes (up and down) |
| A title, a preview | 63 bytes; a sender 40 bytes; `extra` 40 bytes; a QR text 150 bytes |
| Rows listed | 200 in all; 50 a `LIST` |
| A history page | 30 messages (at most 30 x 4 KB, read a line at a time and never held) |
| A picture down | small 32 KB (320x240), big 192 KB (640x400), baseline JPEG |
| A picture up | 1 MB, streamed in 4 KB pieces |
| Requests | the Atari: one `SEND` or `PUT` in flight; one `LIST` per 2 s; two `PIC` waiting. The Gateway: 30 lines per 10 s per connection, then `X 429` and `Z` |
| Pause | whatever `Z` says; the adapter sends only `PING` meanwhile |
| Quiet | `PING` after 20 s; dead after 45 s without a line from the Gateway; the Gateway closes after 90 s of silence |

The adapter itself holds an input line (4 KB), an output buffer (2 KB), six events with their texts, and a photo only
while one is on its way out to the core (up to 192 KB, handed over without a copy as `take_data`). No history is kept.

## 11. Versions

`HELLO 1 ...` carries the **major** version; `C` and `OK` carry `major.minor`. The Gateway speaks every major it was
built for and answers with the Atari's, or `X 426` naming its highest. A **minor** change only adds: new verbs, new
trailing fields, new `A` states, new flag letters, new error codes, new `H` kinds. A receiver ignores what it does not
know (2). A change of meaning of what exists is a new major, and the Gateway keeps the old one for one EChat release.

## 12. Assumptions about signal-cli [K], for the Gateway to check

Every item is from memory of signal-cli's documentation and source, not verified here. The Gateway session checks each one
against the release it ships and tells the hub what differs.

1. **A daemon.** `signal-cli daemon` offers JSON-RPC 2.0 over a Unix socket (`--socket`), a local TCP port (`--tcp`) or HTTP
   (`--http`), one JSON object a line on the sockets; and `signal-cli jsonRpc` over stdin and stdout. The D-Bus interface
   (`--dbus`) is the older one. This spec assumes the **JSON-RPC daemon on a Unix socket** and that incoming messages
   arrive as notifications `{"method":"receive","params":{"envelope":{...}}}`.
2. **Linking:** JSON-RPC `startLink` returns `deviceLinkUri` (`sgnl://linkdevice?uuid=...&pub_key=...`), and `finishLink`
   (with the URI and a device name) blocks until the phone has scanned it and then gives the account; both exist in
   0.13.x and later [K: check the release]. If they do not, the CLI's `signal-cli link -n EChat` prints the URI on its
   first line and ends when linked: the Gateway runs it as a child process, reads its first line and its exit status. The
   URI's life, and whether a second `startLink` replaces the first, are to be measured (the spec's 60 s is [E]).
3. **`listContacts`, `listGroups`** (with `-d` for details) give the fields named in 5. Whether a contact's *muted* and
   *pinned* state or its nickname is exposed is unknown; the spec makes both optional.
4. **`send`** takes `recipient` (a number or uuid) or `groupId`, `message`, `attachment` (a list of file paths, or data
   URIs), and the quote fields `quoteTimestamp`, `quoteAuthor`, `quoteMessage`; it returns a timestamp (ms) that
   identifies the message, and per-recipient results with a type such as `SUCCESS`, `UNREGISTERED_FAILURE`,
   `NETWORK_FAILURE`, `IDENTITY_FAILURE`, `RATE_LIMIT_FAILURE`.
5. **Incoming messages** are an `envelope` with `sourceUuid`, `sourceName`, `sourceDevice`, `timestamp` and one of
   `dataMessage` (`message`, `timestamp`, `expiresInSeconds`, `groupInfo.groupId`, `quote`, `attachments[]` with
   `contentType`, `filename`, `id`, `size`, `width`, `height`, `remoteDelete`, edits as `editMessage`),
   `syncMessage` (`sentMessage` for what the phone sent, `readMessages[]`, contacts and groups sync), `receiptMessage`
   (`isDelivery`, `isRead`, `timestamps[]`), `typingMessage`. Messages from other devices of the account arrive as
   `syncMessage.sentMessage`: the Gateway stores them as outgoing.
6. **Attachments** are saved by signal-cli when received (`--ignore-attachments` off) under its data folder; a message
   names one by `id`. `getAttachment` exists over JSON-RPC in recent versions.
7. **Read marks:** `sendReceipt` (recipient, `targetTimestamp`, `type`: `read` or `viewed`) and `sendReadReceipt`. Whether
   either also clears the badge on the phone (a read sync) is unverified.
8. **A message's identity** in Signal is the pair (author, timestamp in ms). The Gateway's row ids map to it.
9. **A linked device gets no history**, only contacts and groups (`sendSyncRequest` asks the phone for them), and is
   dropped after 30 days without the phone being online. Five linked devices at most.
10. **Unlinked on the phone** shows as an authorization error (HTTP 403 from Signal's server) from the receive loop: the
    Gateway turns it into `A OUT unlinked`.
11. **Runtime:** signal-cli needs a Java runtime and the native libsignal for the Pi's architecture (decided 25 Dec 2026: the Pi;
    JRE 25, signal-cli 0.14.11, an own libsignal arm64 build). The Gateway session decides how signal-cli is started and supervised (its own unit).
12. **Licenses:** signal-cli is GPLv3 and libsignal AGPLv3; the Gateway runs them as separate programs, EChat's zip carries
    no part of them (to be settled with the hub, NEXT.md "Planned: Signal").
13. **Terms.** No summary of Signal's terms (decided 25 Dec 2026): the guide refers to Signal's own current terms. Nothing in EChat's tests touches Signal.

## 13. EChat's side: what the adapter does with it (`src/net/gateway/`, for the window's session)

`ecn_signal` ("signal", "Signal", caps GATEWAY, GROUPS, PHOTOS, SEND_PHOTOS, REPLY, READ_RECEIPTS) is the third entry in
`src/net/nets.c`. Its sign-in steps, in the order it asks: `ECN_ASK_SERVER` (the Gateway's address, only when the setting
`server` in `[SIGNAL]` and the kept `SGSERVER` are both missing), `ECN_ASK_TOKEN` (the pairing secret, kept as `SGSECRET`;
asked again with a hint when it is malformed or the Gateway's proof does not match), then `ECN_ASK_QR` events (text: the
`sgnl://` link, hint: the steps on the phone, seconds: its life) until `ECN_ASK_NONE`. The first `A UNLINKED` of a session
asks the Gateway for a link by itself; after an `A OUT` or `A LINKFAIL` (an `ECN_EV_ERROR` alert) the core calls
`sign_in(ECN_ASK_QR, "")` when the user asks to link again.
`sign_in(ECN_ASK_TOKEN, secret)` is also taken while linked (Settings > Signal's "Pairing secret..."): a good one is kept
and the link made again with it (a Gateway that does not know it is met by the usual question again); a bad one is
asked for again with its hint and the link left as it was.
The failures of a link and of the connection are told apart by the `ECN_EV_ERROR` code, never by the words (`net.h`,
`ECN_ERR_...`): 401 unlinked on the phone, 423 locked out, 901 expired (30 days), 902 the code not scanned in time,
903 the phone refused, 904 the phone's device limit, 905 any other reason, 906 the Gateway does not answer. Rows are `ECN_CHAT` with no guild or category (a flat list),
groups `ECN_CHAT_GROUP`, read-only groups `ECN_CHAT_READONLY`. Events: `A READY` is `ECN_ASK_NONE` after `Online`;
`L`/`I` are chat rows; `M` a message; `G` an `ECN_EV_PAGE`; `D`, `R`, `Q` are `ECN_EV_DELETED`, `ECN_EV_READ`, `ECN_EV_GONE`;
`Z` `ECN_EV_WAIT`; `X` an `ECN_EV_ERROR` (or a photo's failure for `PIC`); `H` and `S` status lines. Settings read through
`ECN_HOST.setting`: `server` ("host" or "host:port", port 8880 by default); the machine's own, which the program sets and
`HELLO`'s `caps` carry (protocol 3.3, 8): `machine` (`st`, `ste`, `tt`, `falcon`, `ct60`, `other`), `picture` (`pens` on a 68000,
else `jpeg`; an INF line `PICTURE=` in `[SIGNAL]` wins), `colors` (the pens' count), `maxpic` (`WxH`, the screen's) and `lang`;
and, for the rigs only, `ping_ms`, `dead_ms`, `backoff_ms`, `send_ms`. With `picture=pens` the adapter asks the host for the
screen's pens (`ECN_HOST.palette`, `docs/DESIGN-NOTE-GATEWAY-PALETTE.md`), sends them once a connection (`PAL`), names their
CRC in each `PIC` and hands the `EWPN` block on marked `ECN_PHOTO_PENS`; a Gateway that has no `aerapens` answers `P ... 0x0`
with a text containing "for this screen are not available": EChat shows its own words ("Pictures for this screen are not
available") and logs the Gateway's. Uploads go up to what `OK` announces, at most 8 MB (Signal: 1 MB). The adapter holds about
33.5 KB on the heap (33518 bytes) (an input line, an output buffer, seven event slots)
and a photo only while it is on its way to the core; its code is about 18 KB on a 68000 (18240 bytes of the engine, the profile, the wire helpers and SHA; 15.5 KB before the pens, the caps and the profile). The one connection is opened with
the host's `open`, which on the Atari waits for the connect (as Telegram's does); nothing else waits.
