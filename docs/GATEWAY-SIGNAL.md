# EChat and the Gateway: the Signal network (protocol 1)

Written 24 Dec 2026 for the Gateway session to implement and the EChat adapter (`src/net/signal/`) to speak.
Decided 24 Dec 2026: Signal comes through the Gateway first; signal-cli runs behind the existing `chat` service on a Pi
or Linux box; there is no Direct Signal and no SIGBENCH. **This page is only what is Signal's.** The framing, the
handshake and the pairing secret, HELLO and its capabilities, ids, UTF-8, the verbs (`LIST`, `OPEN`, `NEXT`, `CLOSE`, `SEND`,
`READ`, `PIC`, `PUT`, `STOP`, `PING`, `SIGNOUT`), the events, the picture rules per machine class, the errors, the limits and
the versions are in **`docs/GATEWAY-PROTOCOL.md`**, shared with Telegram. The stand-in `tests/standin/signal_standin.py`
implements this network with fake data, and EChat's tests run against that.

**Not decided, and nothing here depends on it:** Signal's Terms and the spare test account, which machine runs
signal-cli, the Pi's packages (a JRE, the native libsignal). No account, number, token or traffic to Signal is used
anywhere in EChat's tests.

Marks: **[K]** is what I know of signal-cli from memory, unverified: the Gateway side checks each one against the
signal-cli release it ships (section 12 lists them all). **[E]** is my estimate. Everything unmarked is this protocol's
own rule.

## 1. What Signal is in protocol 1

`HELLO 1 signal <appver> <cnonce> <caps>` selects this backend (**Signal is the first backend and the only one in 1.0**,
decided 24 Dec 2026; Telegram comes through the Gateway later, PROTOCOL 1); the pairing secret is the `chat` service's
(`sudo aera-gateway install chat --new-secret` makes a new one and ends every paired connection; the adapter keeps its
copy as `SGSECRET`). **The network name `signal` is in both proofs** (decided 24 Dec 2026):
`gproof = HMAC-SHA256(secret, "gw1:signal:" + cnonce + ":" + gnonce)` and
`proof = HMAC-SHA256(secret, "at1:signal:" + gnonce + ":" + cnonce)`; the fixed test vectors are in PROTOCOL 3.2. `OK` carries `net=signal;caps=groups,photos,sendphotos,reply,receipts,note`. Ids are opaque
(`c<n>` chats, decimal message ids from the Gateway's own store): **nothing of Signal's, no number, name or UUID, is
ever an id.** Pictures follow the client's `picture=pens|jpeg` (PROTOCOL 8): **the Gateway makes pens for an ST or STE
and a baseline JPEG for a Falcon or TT**, from what signal-cli saved. An upload (`PUT`) is the user's JPEG or PNG as it
is; the Signal limit announced in `OK` is 1 MB until signal-cli's own is measured (PROTOCOL 16, point 6: owner decides, 1 Jan; default 1 MB).

## 4. Sign-in: linking a device

EChat is a **linked device** of the user's phone: it never registers a number (DESIGN 13). The Gateway tells the Atari
the state and the Atari draws the QR code (`ECN_ASK_QR`, `common/src/qr.c`). Signal uses the `A` states of PROTOCOL 5.1
and no `ANS`.

```
Gateway A  UNLINKED                         nobody is linked: the Atari may ask for a link
Atari   LINK                                 start (the device is named "EChat" in the phone's list)
Gateway A  QR  60  sgnl://linkdevice?uuid=EXAMPLE-FAKE&pub_key=EXAMPLE-FAKE
        ... the Atari draws the text as a QR code and shows the steps; 60 is how many seconds it lasts
Gateway A  QR  60  sgnl://linkdevice?...    a fresh one when the last expired, as often as needed (see below)
Gateway A  WAIT  Linking...                  the phone scanned it: signal-cli is finishing
Gateway A  READY                             linked; the account's data is being fetched
Gateway S  Loading contacts...               (then rows are available to LIST)
```

- **`A QR <seconds> <text>`:** text is the whole `sgnl://linkdevice?...` URI, at most 150 bytes (longer: the Gateway sends
  `A LINKFAIL toolong` and the QR cannot be drawn). `seconds` is how long it lasts as the Gateway knows it. The Gateway
  sends a new `A QR` before the old one runs out (about 10 s before) and each time signal-cli's link attempt times out and
  is started again. The Gateway stops after **10 QR codes (about 10 minutes) with no scan**: `A LINKFAIL timeout`, back to
  `A UNLINKED`.
- **`A LINKFAIL <reason>`:** `timeout`, `refused` (the phone said no), `limit` (the phone's linked-device limit, five
  [K]), `toolong`, `error`. The Atari shows an alert with the words and waits for the user to ask again.
- **`A UNLINKED` on connecting** is also what a fresh Gateway says. **`A READY`** is what a linked and running one says (no
  name). **`A WAIT <text>`** says signal-cli is starting or finishing something (at most 60 bytes); it may come at any time.
- **`SIGNOUT`** (Atari) makes the Gateway forget the account: it removes the linked device's local data and its message
  store, then `A OUT signout`. The entry in the phone's "Linked devices" stays until the user removes it on the phone (the
  Gateway's `S` after `SIGNOUT` says so). [K] signal-cli has `removeDevice`, which removes *another* device; a linked device
  cannot remove itself from the phone's list, so the Gateway just deletes its local data. It does so with `deleteLocalAccountData` over JSON-RPC [unverified until a real account].
- **`A OUT <reason>`:** `unlinked` (removed on the phone: signal-cli's receive loop fails with an authorization error
  [K]), `expired` (the phone was not online for 30 days and Signal dropped the device [K]), `signout`. The Atari then
  shows "Signed out"; the Gateway sends `A UNLINKED` after an `OUT` that is not `signout`, so the Atari knows it may ask
  again.

### 4.1 The phone offline

A linked device only works while the phone's Signal stays in contact with Signal's servers; the device is dropped after
30 days without it [K]. The Gateway cannot see the phone, only the evidence of it, so it warns.

```
Gateway H  offline  25  Phone not seen for 25 days: open Signal on it, or this device is dropped at 30
Gateway H  offline  0   Phone seen again
Gateway H  degraded 0   Signal is not reachable from the Gateway
Gateway H  ok       0   Signal is reachable again
```

`H <kind> <value> <text>`: `offline` with `value` the days (0: it is over), `degraded`, `ok`. The Gateway sends `offline` at
7, 14, 21, 25, 28 and 29 days and `value 0` when it is over, and sends the latest one again after each `A READY`. How it
knows the days is the Gateway's choice. [K] suggested: the newest time an envelope from the phone's own device
(`sourceDevice` 1) or a `syncMessage` reached it; at 5 days of silence it sends `sendSyncRequest` and counts a
`syncMessage` answer as the phone being present. The Atari shows `text` in the status line and nothing else changes.

## 5. Chats: Signal's rows

The list is PROTOCOL 6.1's. What is Signal's:

- Kinds `U` (a contact) and `G` (a Signal group v2); no `C`. Flags: `P` pinned (Signal's pin [K: not in signal-cli's data,
  the Gateway may leave it out]), `M` muted [K: whether `listContacts`/`listGroups` give it is unknown: the Gateway's
  store is the fallback], `R` the account may not write (an announcement-only group where it is not an admin, a group it
  has left), `N` Note to Self.
- **A flat list:** every group the account is in and every contact that is not blocked, newest activity first, those without
  messages last by name.
- **signal-cli [K]:** `listContacts` gives name, number, uuid, profile name, `isBlocked`; `listGroups -d` gives id, name,
  members, `isMember`, `isBlocked`, permissions (`permissionSendMessage`: `EVERY_MEMBER` or `ONLY_ADMINS`) and the admins.
  The Gateway keeps its own **store** (section 8) for everything else.

## 6. Messages

PROTOCOL 6.2 to 6.4 give `OPEN`, `NEXT`, `M`, `G`, `SEND`, `READ`. Signal's own rules:

- **One `M` per attachment.** A Signal message with three pictures and a caption is three `M` rows with consecutive ids, the
  caption on the first. Kinds: `T`, `P` (a picture attachment), `X` for anything else ("Sticker", "Voice message 0:12", "Video
  0:31", "File: notes.txt (12 KB)", "Contact", "Location", "Message was deleted"). [K] Signal turns a long message into a
  text attachment above some 2000 characters; the Gateway gives the first 2000 bytes of it, cut with `...`.
- **Events [K]:** `D` is a `remoteDelete` data message, or a disappearing message's expiry (`expiresInSeconds`: the Gateway
  deletes at the time and tells the connection). `R <chat> <id>` is a `receiptMessage` with `isRead` and `timestamps` in
  signal-cli's receive notification; the Gateway maps the timestamps to its rows. In a group Signal gives a receipt per
  member; the Gateway sends `R` for the first. Edits are `editMessage` (the same id, flag `e`).
- **A reply** is a quote [K: `send`'s `quoteTimestamp`, `quoteAuthor`, `quoteMessage`]. A contact signal-cli cannot send to
  (not on Signal): `X 422 SEND:<tag>`. signal-cli's `send` returns a timestamp (ms): the message exists then.
- **Read marks:** `READ <chat> <id>` makes the Gateway send Signal's read receipt for the incoming messages up to it **[K:
  `sendReceipt` with `type read` to each sender, for one-to-one chats; a group message's receipt goes to its sender]** and
  tell the phone that they were read, so its badge clears [K: signal-cli has `sendReceipt` (type `read` or `viewed`); whether
  it also syncs the read state to the phone's other devices is unverified: the Gateway checks that the phone's badge
  clears]. The Gateway then sends the row again (`I`, unread lowered). EChat calls `READ` when the user reads, never when a
  chat is only listed, so receipts are honest.
- Typing indicators and delivery receipts are not in protocol 1.

### 6.1 Pictures and attachments

- **Down:** the Gateway reads the attachment signal-cli saved [K: received attachments are stored in its data folder under
  `attachments/<id>`; `getAttachment` fetches one over JSON-RPC in 0.13 and later, base64], and makes the format the client
  asked for in `HELLO` (PROTOCOL 8): **pens through `aerapens` with the palette frame for `picture=pens`** (an ST or STE,
  which cannot decode JPEG), **a baseline JPEG** that fits the size and bytes of the `PIC` for `picture=jpeg` (a Falcon or
  TT, which decode it in `pic.c`). A picture it cannot make (a video, a deleted file, a file Pillow cannot read) is `P` with
  `0x0` and a reason. Only `P` rows are asked for. `SAVE` (the original attachment) is optional.
- **Up:** `PUT` sends the user's JPEG or PNG as it is (PROTOCOL 8.4), up to `OK`'s max (1 MB for now), with an optional
  caption; it becomes a signal-cli attachment [K: `send`'s `attachment`, a file path or data URI]. Answer as for `SEND`.
- Other attachments (voice, video, files) are `X` rows and cannot be fetched in protocol 1; the Gateway does not send them
  to the Atari.

## 8. What the Gateway keeps

**signal-cli has no history for a linked device [K]**: it delivers what arrives after the link (and a sync of contacts and
groups); the phone's old messages do not come across, and its own store holds keys, not messages. So the Gateway keeps a
**message store of its own** (SQLite, in the service's own folder, 0700, as DESIGN 4.4's TDLib database) from the moment of
the link: every incoming and outgoing message, and the row numbers that are the message ids. It keeps the last 10000
messages (the oldest go first) and attachments' files for 30 days at most (200 MB cap, as DESIGN 4.4). The history a user
sees in EChat therefore starts at the link. This must be said in the Gateway's guide.

Like DESIGN 4.4, the unit's own user, `NoNewPrivileges`, `ProtectSystem=strict`, `PrivateTmp`, and no way into the home
network (`IPAddressDeny=` for the private ranges except `ATARI_IP`). signal-cli's own data folder (the account's keys) is
the most valuable thing on the Pi: 0700, the service user only, never in a backup the user shares, never in a log. **The
Gateway's log names no message, name, number, UUID, code, key, path or secret**: counts, codes and states only.

## 9. Errors and rate limits that are Signal's

The table is PROTOCOL 11. Signal's uses: 403 a group the account may not write in or a blocked contact; 422 a contact
signal-cli cannot send to (not registered on Signal [K]); 502 signal-cli is not running or its socket refused; 503
Signal's service is not reachable; 504 signal-cli did not answer in time (a `SEND` may or may not have gone). Signal's own
rate limit: [K] signal-cli reports `RateLimitException` and may ask for a captcha challenge. The Gateway maps it to `X 429
SEND:<tag> Signal asks for a pause` and `Z <seconds>` (its `retryAfter` [K], else 300), the rate-limit frame of PROTOCOL
6.6. It does not solve challenges; it says so in a `S` line once.

## 12. Assumptions about signal-cli [K], for the Gateway to check

Every item is from memory of signal-cli's documentation and source, not verified here. **Unverified until a real account** (the
Gateway's tests passed against a stand-in, not against signal-cli) are six behaviours: `finishLink`'s number (item 2),
`listGroups` detailed (3), `deleteLocalAccountData` over JSON-RPC (sign-out, section 5), the `receive` shape (1, 5), data-URI
attachments in `send` (4) and `sendReceipt`'s list recipient (7). The Gateway session checks each one
against the release it ships and tells the hub what differs.

1. **A daemon.** `signal-cli daemon` offers JSON-RPC 2.0 over a Unix socket (`--socket`), a local TCP port (`--tcp`) or HTTP
   (`--http`), one JSON object a line on the sockets; and `signal-cli jsonRpc` over stdin and stdout. The D-Bus interface
   (`--dbus`) is the older one. This spec assumes the **JSON-RPC daemon on a Unix socket** and that incoming messages
   arrive as notifications `{"method":"receive","params":{"envelope":{...}}}` [the shape: unverified until a real account].
2. **Linking:** JSON-RPC `startLink` returns `deviceLinkUri` (`sgnl://linkdevice?uuid=...&pub_key=...`), and `finishLink`
   (with the URI and a device name) blocks until the phone has scanned it and then gives the account [unverified until a real account: its number]; both exist in
   0.13.x and later [K: check the release]. If they do not, the CLI's `signal-cli link -n EChat` prints the URI on its
   first line and ends when linked: the Gateway runs it as a child process, reads its first line and its exit status. The
   URI's life, and whether a second `startLink` replaces the first, are to be measured (the spec's 60 s is [E]).
3. **`listContacts`, `listGroups`** (with `-d` for details; [unverified until a real account: detailed]) give the fields named in 5. Whether a contact's *muted* and
   *pinned* state or its nickname is exposed is unknown; the spec makes both optional.
4. **`send`** takes `recipient` (a number or uuid) or `groupId`, `message`, `attachment` (a list of file paths, or data
   URIs [data URIs: unverified until a real account]), and the quote fields `quoteTimestamp`, `quoteAuthor`, `quoteMessage`; it returns a timestamp (ms) that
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
7. **Read marks:** `sendReceipt` (recipient [a list: unverified until a real account], `targetTimestamp`, `type`: `read` or `viewed`); there is no `sendReadReceipt`.
   Whether `sendReceipt` also clears the badge on the phone (a read sync) is unverified.
8. **A message's identity** in Signal is the pair (author, timestamp in ms). The Gateway's row ids map to it.
9. **A linked device gets no history**, only contacts and groups (`sendSyncRequest` asks the phone for them), and is
   dropped after 30 days without the phone being online. Five linked devices at most.
10. **Unlinked on the phone** shows as an authorization error (HTTP 403 from Signal's server) from the receive loop: the
    Gateway turns it into `A OUT unlinked`.
11. **Runtime:** signal-cli needs a Java runtime and the native libsignal for the Pi's architecture (**not decided**:
    which box, which packages). The Gateway session decides how signal-cli is started and supervised (its own unit).
12. **Licences:** signal-cli is GPLv3 and libsignal AGPLv3; the Gateway runs them as separate programs, EChat's zip carries
    no part of them (to be settled with the hub, NEXT.md "Planned: Signal").
13. **Terms.** Signal's Terms on unofficial clients are not read (not decided). Nothing in EChat's tests touches Signal.

## 13. EChat's side: what the adapter does with it (`src/net/signal/`, for the window's session)

`ecn_signal` ("signal", "Signal", caps GATEWAY, GROUPS, PHOTOS, SEND_PHOTOS, REPLY, READ_RECEIPTS) is the third entry in
`src/net/nets.c`. Its sign-in steps, in the order it asks: `ECN_ASK_SERVER` (the Gateway's address, only when the setting
`server` in `[SIGNAL]` and the kept `SGSERVER` are both missing), `ECN_ASK_TOKEN` (the pairing secret, kept as `SGSECRET`;
asked again with a hint when it is malformed or the Gateway's proof does not match; the proofs carry the network name `signal`), then `ECN_ASK_QR` events (text: the
`sgnl://` link, hint: the steps on the phone, seconds: its life) until `ECN_ASK_NONE`. The first `A UNLINKED` of a session
asks the Gateway for a link by itself; after an `A OUT` or `A LINKFAIL` (an `ECN_EV_ERROR` alert) the core calls
`sign_in(ECN_ASK_QR, "")` when the user asks to link again. Rows are `ECN_CHAT` with no guild or category (a flat list),
groups `ECN_CHAT_GROUP`, read-only groups `ECN_CHAT_READONLY`. Events: `A READY` is `ECN_ASK_NONE` after `Online`;
`L`/`I` are chat rows; `M` a message; `G` an `ECN_EV_PAGE`; `D`, `R`, `Q` are `ECN_EV_DELETED`, `ECN_EV_READ`, `ECN_EV_GONE`;
`Z` `ECN_EV_WAIT`; `X` an `ECN_EV_ERROR` (or a photo's failure for `PIC`); `H` and `S` status lines. Settings read through
`ECN_HOST.setting`: `server` ("host" or "host:port", port 8880 by default) and, for the rigs only, `ping_ms`, `dead_ms`,
`backoff_ms`, `send_ms`. The adapter holds about 33 KB on the heap (an input line, an output buffer, seven event slots)
and a photo only while it is on its way to the core; its code is about 15 KB on a 68000. The one connection is opened with
the host's `open`, which on the Atari waits for the connect (as Telegram's does); nothing else waits.

**What the unified protocol changes in it** (not made yet; PROTOCOL 14 lists them with the stand-in's): `HELLO`'s `caps`
field, `PAL` and the pens form of `PIC` for an ST or STE, an 8 MB `PUT` cap, and the move of the wire code to
`src/net/gateway/` (shared with Telegram's adapter later, not in 1.0), and the network name in both proofs. Save photo
as through the Gateway is Direct only in phase 1b, so the adapter has no `SAVE`. The wire for everything else is as written here and in PROTOCOL.
