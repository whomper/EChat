# Proposal for the Gateway: chat pictures in the Signal protocol (27 Dec 2026)

**For the hub, to apply to the Gateway's protocol document** (`gateway-protocol`'s copy of docs/GATEWAY-SIGNAL.md) **and to
the Gateway's code. EChat's branch `icons` does not edit that branch.** EChat's side is built against the stand-in
`tests/standin/signal_standin.py`, which implements exactly this text with fake pictures. The design is
`docs/DESIGN-ICONS.md`.

It stays inside protocol 1: GATEWAY-SIGNAL.md section 2 says verbs and trailing fields the receiver does not know are
ignored, so an old EChat ignores all of this, and an EChat with this feature talking to a Gateway without it sees no version
on any row and shows letters.

## 1. In `OK`: a new last field

```
Gateway OK     1.0  4096  2000  1048576  196608  60  24576  net=signal;caps=...;gw=...
```

The field after the number of seconds (the Gateway integrated it so, 28 Dec 2026; the `net=...;caps=...;gw=...` words move to the ninth field, and the Atari also takes a number in the eighth place) is **the largest picture the Gateway will send for `ICON`**, in bytes; **0 or absent: the Gateway has no
pictures** and the Atari never sends `ICON`. (The Atari asks for at most 24576 bytes whatever is announced.)

## 2. In `I`: a new last field, the picture's version

```
Gateway I     c12  U  P   1796900000  1  Ann  Dinner at 8?  k3f9a1
Gateway I     c40  U  N   0           0  Note to Self    -
```

`I <chat> <kind> <flags> <time> <unread> <title> <preview> <icon>`: `icon` is the **version token** of the chat's picture: the
contact's profile picture or the group's avatar as the Gateway now has it, `-` or empty for none. A token is 1 to 16
bytes of `[A-Za-z0-9_.-]` that **changes whenever the picture changes and never otherwise**; suggested: the first 12 characters
of the lower-case hex SHA-256 of the picture's bytes, or signal-cli's own avatar id. It carries no name, number or UUID of
Signal's. The Atari compares it with the version of the picture it holds and asks for the picture only when they differ.

## 3. `ICON`, and its answer `N`

```
Atari   ICON  c12  64x64  24576          ICON <chat> <max WxH> <max bytes>
Gateway N     c12  k3f9a1  48x48  -  2310   N <chat> <version> <WxH> <why> <bytes>, then 2310 bytes and LF
Atari   ICON  c3   64x64  24576
Gateway N     c3   -  0x0  No picture  0     (no block)
```

- **Down:** like `PIC` (section 6.4), the Gateway makes **a baseline JPEG** (no progressive scan, 4:2:0 or 4:4:4) that **fits
  the given width and height** (the Atari asks for 64 x 64: it shows 24 pixels, and decodes at a quarter or an eighth) and **at
  most the given number of bytes**, and sends it as a block after `N`. `version` in the answer is the token the picture has
  **now** (the Atari keeps the picture under it, which is how a picture that changed between the row and the request is stored
  under its right version).
- **No picture** (the chat has none, the file is gone, signal-cli cannot give it): `N <chat> - 0x0 <why> 0`, no block. `why` is at most
  60 bytes of English, never shown as an error (the Atari keeps the letter and does not ask again for 10 minutes).
- **One request at a time:** the Atari sends the next `ICON` only after the answer to the one before, and never more than one
  every 600 ms. A Gateway that is busy answers `X 429 ICON ...` and `Z <seconds>`; the Atari stops asking for that long.
  Answers to `ICON` may come between `P` and `M` lines; their order with other answers is the Gateway's.
- **Only `U` and `G` chats** of the list are asked for, by the chat id the Gateway itself gave. An id it does not know: `X 404 ICON`.
- `STOP` (Esc, Undo) does **not** cancel an `ICON` (a picture is a few KB: the Gateway finishes it).

## 4. What the Gateway keeps and logs

- Pictures: signal-cli keeps contacts' and groups' avatars in its own data folder [K, unverified here]; the Gateway **may
  use that folder** for them, or cache the JPEGs it made (its 200 MB cap, 30 days, as GATEWAY-SIGNAL.md 8 says for
  attachments). It keeps nothing in addition for this feature.
- **The log names no picture, chat, name, number or version**: counts only ("icons: 12 sent, 3 none").
- **A privacy line for the Gateway's guide:** the pictures of the user's contacts leave signal-cli's store for the Atari, over the
  same plain LAN connection as messages and photos (GATEWAY-SIGNAL.md 1). On the Atari they are kept in the picture cache
  on disk as plain files, like Telegram's and Discord's (the owner decided 28 Dec 2026; DESIGN-ICONS.md 7 and 11).

## 5. [K] items the Gateway side must check

1. Whether signal-cli (the release the Gateway ships) gives a **contact's profile avatar** and a **group's avatar** at all
   (`listContacts`/`listGroups` details, a `getAvatar` call, or the files in `avatars/` of its data folder), and in which form
   (the profile avatar is end-to-end encrypted by the contact's profile key: signal-cli decrypts it, if it has the key).
2. That a **version token** can be had without fetching the picture each time (a file's modification time + size hash).
3. Rate: that fetching many avatars after a link does not trip Signal's limits (the avatars are on Signal's CDN); the
   Gateway should fetch them lazily itself, when first asked for by `ICON`, not for the whole list at the link.

## 6. The stand-in's behaviour (what the tests expect)

`tests/standin/signal_standin.py` announces 24576 in `OK`, gives Ann and the "Family group (fake)" a version token and a small
fake JPEG each (generated in the stand-in, a flat color with a square: no real face), gives "Ben Sample" none (`-`), answers `ICON` for
Cleo with `N ... 0x0 No picture 0`, and, with `--icon-change`, gives Ann a new token and picture after the first `ICON`
(the refresh test). Options: `--no-icons` (no last field: an old Gateway), `--slow-icons MS`.
