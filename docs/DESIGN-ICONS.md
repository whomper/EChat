# Pictures for chats and servers: design (27 Dec 2026)

DESIGN decision 16 (this page). The window's round letter avatar (DESIGN 5.1, decision 14) stays as the fallback
everywhere; on the machines that can do it, the avatar's place is taken by the chat's or person's real small picture
(Telegram's profile photo, Discord's avatar, Signal's profile picture), and the Discord server's icon is shown beside the
server's name over the list. The pictures are fetched **lazily**, one at a time, after the list is drawn, and **cached**.

Marks: **[M]** measured here (Hatari, the speed rig), **[E]** estimated. What the user sees and the defaults are the
owner's to confirm (CLAUDE.md, "Who decides what"): they are proposals until then, and each can be switched off
(Settings > Pictures).

## 1. Which machines

The rule is geometry first, then the CPU. An icon is drawn only where the list has a round avatar at all **and** the avatar
is big enough to carry a picture:

| Screen | Row | Avatar | Pictures |
|---|---|---|---|
| Colour, 8x16 font (640x480 Falcon and TT, 16 or 256 colours, true colour; also 320x480 TT low) | `lrow_h` 38 | 26 px disc | **yes**, 24 x 24 |
| Colour, 8x8 font (ST low and medium, STE, 640x200, 320x200) | 19 | 7 px | no: the letter (a picture in 7 pixels is a smudge) |
| Monochrome (ST high, TT high) | 38 | none (decision 14: mono unchanged) | no |

- **Falcon, TT, CT60/CT63, FireBee, V4SA, Milan, emulators:** pictures, with the 16 x 16 server icon in the title row.
- **ST, STE, 68000 in general:** letters, decided: (1) every ST colour mode has an 8-pixel font, so there is nowhere to put
  24 pixels; (2) ST medium has four colours, so a picture is four-colour mush; (3) the 68000's JPEG decode of a 160-pixel
  profile photo is 150-300 ms **[E]** for a result nobody can see. The code also checks `cpucheck` (a 68020 or better) so that a
  68000 with a graphics card in a 640x480 mode doesn't start the work: letters there too.
- **Cheap pens for the ST** (a fixed 16-colour palette of 8 skin/hair/sky tones, drawn from a 12 x 12 version): considered
  and not done. Four colours in ST medium cannot carry it, and ST low's rows are 19 pixels high.
- **A 4 MB Falcon, 16 colours:** pictures on, each pixel given its nearest of the 16 pens by common's `pic_pal_nearest` (no dither: at 24 pixels the
  error diffusion is noise); the memory budget below is for this machine.
- The lazy work never runs where the picture would not be drawn (the rule above is asked before anything is requested), so an
  ST pays nothing but one test per row.

## 2. Sizes

The window's rows give two sizes, kept as **size classes** of one source picture:

- **24 x 24** (`ICON_ROW`) in a chat row: the avatar's disc is `ad = lrow_h - 12 = 26` pixels, the picture sits inside it with a
  one-pixel ring of the disc's ground (white; the chosen row's white too), the corners cut to a circle (the pixels outside
  a radius-12 circle are made the ground's white when the picture is made, so one picture serves every row: no mask at
  draw time).
- **16 x 16** (`ICON_HEAD`) in the title bar over the list, before a Discord server's name (the title row is `ch + 8 = 24`
  high), square, no ring.

A picture is decoded **at the size shown** by `pic_decode` (TJpgDec unpacks at 1/2, 1/4 or 1/8, so a 160 x 160 profile photo
at 24 pixels is a 1/4 unpack and an average, as photos are). Never at full size.

## 3. The pipeline: decode and scale with the photo code

```
 bytes (JPEG/PNG, up to 24 KB) -> pic_decode(w = h = 24) -> 24 x 24 RGB 5-6-5 (1152 bytes) -> corners to the ground
   -> the screen's own form (ui/icons.c, as the photo's ph_make does it, but whole in one call: 24 rows)
        true colour (more than 8 planes): scrfmt_row per row, the form is the screen's pixels
        up to 8 planes: nearest register (scrpens' colours by hardware register, pic_pal_nearest), the planes
                        written 16 pixels a word, vr_trnfm once
   -> vro_cpyfm, S_ONLY, to the avatar's place
```

- The decode is the photo's: `pic_decode` (TJpgDec), and the DSP is **not** used (its start costs more than a 24-pixel
  picture saves; `pic_dsp` is cleared and put back around the job). **A profile photo of 160 pixels is decoded at an
  eighth** (a block a pixel: 20 x 20, TJpgDec's cheapest) and enlarged to 24 with a bilinear step of our own, not
  decoded at a quarter and averaged: the first version measured **350 ms for the decode and 80 ms for the form in one
  stretch** (Hatari's Falcon-4, a 68030 at 16 MHz), which no event loop can take. Sources of 32 to 100 pixels (Discord's
  `size=32`, Signal's 48) are decoded straight to the size shown.
- **The making is a job on a stack of its own** (common's `coro.h`, as the photos' decode is, 8 KB: 1.8 KB measured): decode,
  enlarge, round corners and form give the machine back every 10 ms (`pic_poll`, and between rows of our own loops), the
  event loop takes its turn, and the job resumes in the next idle turn. **Measured: no stretch over 20 ms**, the whole
  picture in 110 slices over about a second of wall time (the loop's 40 ms timer between slices). The job's arithmetic is
  in shorts (the 68000 multiplies those in one instruction; a 32-bit product is a library call: the enlarge loop alone was
  155 ms in one piece before). One job at a time, shared with the photos' own: a photo about to start puts an unfinished
  icon job aside (`icons_gem_abort`: it restarts from its bytes later), and no icon job starts while a photo is in work.
- Formats: JPEG and PNG (what `pic_decode` takes without PIC.OVL). The fetchers ask for JPEG (Discord's CDN gives `.jpg`,
  Telegram's profile photos are JPEG, the Signal Gateway sends a baseline JPEG): WebP and GIF are never asked for.
- Only the made **form** (the screen's own bytes) is kept in the table; the RGB 5-6-5 pixels are freed once the form is
  made. A row's redraw is then one `vro_cpyfm`: 24 rows of copying, **no per-pixel work during a redraw** (the speed
  rows scroll and redraw lists; this is why the form is made when the picture arrives and not when it is drawn).

## 4. The lazy queue

All in `ui/icons.c` (host-testable, no GEM); `ui/echat.c` only reports what it draws and gives the module its turn.

1. **Want.** Drawing a row (or the title bar) that has an icon version (`ECN_CHAT.icon` is not empty) asks the module
   `icon_get(svc, what, id, ver, size)`: it returns the form when it is in the RAM cache, else NULL **and** marks that picture
   as wanted, with the row's position in view as its priority and the time. Drawing never loads, decodes or reads a file.
2. **Order.** Wants are served top row first (the position in view), the title bar's server icon first of all. A want that
   was not asked again for 3 s (the user scrolled, switched chat or service, closed the list) is **dropped from the queue**
   (cancelled): scrolling a long list costs nothing but the icons that stay in view for 3 s.
3. **One in flight.** One picture at a time: from the first byte requested to the form made. A request already sent to the
   network is allowed to finish (Telegram's getFile cannot be recalled), its picture goes to the cache for later.
4. **Throttle.** At most **one request to the network every 600 ms** (Telegram, Signal) and **every 1500 ms** (Discord: the
   user's own bot rules, below), at most 60 requests an hour per service, never two on the same turn. A disk-cache hit costs
   no network: those are served one per turn (a 1-2 KB read and a decode), so a list of ten rows fills in at about ten turns.
   A failure ("no picture", an error, FLOOD_WAIT, 429) is remembered for 10 minutes (a picture that does not exist is asked for
   once, then a "none" entry stops the asking); a wait the network asks for (`ECN_EV_WAIT`) or a Discord 429 stops the queue
   for that service for the seconds given, and three failures in a row for 5 minutes.
5. **Quiet.** No icon work starts while the user is busy: not within **1.5 s of a key or a mouse press**, not while a dialog,
   the photo viewer or a menu is up, not while a photo is being decoded or fetched (`ph_busy`, a photo's download), not
   while the window is not on top, not while the service is not Online, not before the list has been drawn once, not while the
   speed rig times an action (the rig's actions are keystrokes, so the rule above covers it; section 9 says how it is checked).
6. **Turn.** `icons_turn()` runs once per event-loop turn, after `ph_work()`, and does **one** step: ask the network, or read a
   cached file, or resume the picture's making job (10 ms of it). Never two. A turn with nothing wanted and the folder
   known costs a loop over 32 table entries and no call into the window.
7. **Drawing the arrival.** When a picture is made, only its row is redrawn (`redraw_item_row`), as a notice does: no
   flicker, since the letter avatar was there and the picture is drawn over the same 26-pixel disc, in one `vro_cpyfm`
   (the disc first for the ring's white and the ground).

What the user sees while loading: the letter avatar, exactly as today. Then the picture replaces it in place. A picture that
never comes leaves the letter. There is no spinner and no placeholder shape.

## 5. Memory (the 4 MB Falcon)

A stock 4 MB Falcon has about 1.9 MB of peak in use (DESIGN 3's table, **[E]**), so the icons' share stays small and fixed:

| Part | Bytes |
|---|---|
| RAM cache, at most **32** pictures (`ICON_RAM`) | |
| - each: its entry (key hashes, versions, times, the id as text) | 88 |
| - its form: 4 planes 288, 8 planes 576, 16-bit colour 1152, 32-bit 2304 | up to 2304 |
| The one source being decoded and its 24 x 24 RGB (freed after the decode) | up to 24 KB + 1.2 KB |
| The disk cache's table (400 files x 8 bytes), built in the idle turns | 3.3 KB |
| The screen's palette table for the nearest pen (pic.c's, 32 KB, made on the first picture, 8 planes or fewer only) | 32 KB |
| **Peak, 32 pictures, 256 colours** | **about 55 KB** (+ the 32 KB table) |
| **Peak, 32 pictures, true colour** | **about 80 KB** |

The 16 x 16 title icons (a handful) are in the same table. When the table is full the entry used longest ago goes (its
form is freed); with the disk cache on, it can come back from the file without the network. The module `malloc`s
its pictures one at a time and **gives up quietly when memory is short** (an allocation that fails ends that picture
as "none" for ten minutes): the letters stay. No memory is held when icons are switched off.

## 6. The disk cache

- **Where:** a folder `ICONS` beside ECHAT.INF (`home_dir`, where the INF and the keys are), so a user who moves the program
  moves the cache, and one who deletes the folder loses only pictures.
- **A file per picture**, named by a hash: `XXXXXXXX.ICN` (8 hex digits, the 32-bit hash of service number, kind and id: an 8.3
  name, no names or ids on the disk's directory listing). Format, big-endian: `"EIC1"` (4), the **key check** (4: a second hash
  of the same key, so a name collision is a miss and is overwritten), the **version hash** (4: the hash of the service's icon
  version, below), the date it was fetched (2: days since 1 Jan 2026), the length (2), then the **source bytes as the
  service gave them** (JPEG or PNG, at most 24 KB: a bigger one is not kept, and is not shown). Written to `NAME.TMP`, then renamed
  over the old (a crash leaves the old or none). Nothing is encrypted: see 8.
- **Keyed by service + kind + stable id + the service's icon version:** the version is Telegram's `photo_id`, Discord's
  avatar or icon hash, Signal's version token (7). A chat row whose version differs from the cached file's is a miss: it is
  fetched again and the file overwritten. That is how a changed picture refreshes without the app ever asking "is it new".
- **Size cap, LRU:** at most **400 files and 2 MB** (`ICON_DISK_MAX`, `ICON_DISK_BYTES`). A file's date is its last use: a use
  of a file whose date is more than 7 days old **rewrites it** (the same bytes, a few hundred: this makes its date today with
  the calls `plat.h` has; no new call is needed). When a write would pass the caps the oldest-dated files are removed. The
  directory is read once per session by `pf_list` + `pf_info`, kept as a small table of at most 400 `(hash, date, size)`
  entries (4.8 KB) built in idle turns of 20 files each, never while drawing. **Max age:** a file whose date is more than
  **60 days** old is removed by the same pass.
- **Settings:** "Show pictures for chats" (check box, **on** by default where section 1 says pictures are possible; off: no
  request, no file read, no memory, the letters as today) and "Clear icon cache..." (a button on the same page; it asks first
  with the family's alert, then removes the folder's files and empties the RAM table; the next view fetches again). In ECHAT.INF
  `PICTURES=1` (0 off) in [OPTIONS]. Signing out of a service removes that service's pictures from RAM and disk (the table
  of hashes tells which: the key hash includes the service number, so the sign-out removes the files its pass finds
  for that service **by key check**; simpler and certain: Sign out clears the whole icon cache).

## 7. Per service: where a picture comes from

A chat row carries `ECN_CHAT.icon`, the **version tag** of its picture ("" none; at most 23 bytes of text: it is only
compared and hashed), and the server's id and icon version (`gid`, `gicon`). The core asks `get_icon(what, id)`; the answer is
`ECN_EV_ICON` (what, id, version, JPEG/PNG bytes), or the same with no data and a reason. **The adapter knows what it is
holding**: the core never passes a URL, a file reference or a hash back.

### Telegram (Direct and, later, through the Gateway)

- **Version:** the user's `userProfilePhoto.photo_id` or the group/channel's `chatPhoto.photo_id` (the User/Chat objects the
  list already reads, `tg_chats.c`: two more fields kept in the peer table, 9 bytes a peer), shown as decimal text. A user
  with `userProfilePhotoEmpty` has none: letter. (`personal` photos are the user's choice for you: fine.)
- **Download:** `upload.getFile(inputPeerPhotoFileLocation(big = false, peer, photo_id), offset 0, limit 64 KB)`: **the small
  (160 x 160) size**, normally 4-12 KB, so one part, and it rides the **existing photo download machine** (`photo_next`,
  `dl_*`: one transfer at a time, the file connection for another DC, `FILE_MIGRATE_X`, the part loop). The profile photo's own
  `dc_id` is used for the first try. An icon wish takes its turn **behind any photo the chat is showing** (photos are what the
  user is looking at: the icon queue's request is held while `dl_on` or a photo wish waits; an icon never delays a photo).
- **File references:** a profile photo location has **no file reference** (`inputPeerPhotoFileLocation` has none), so
  `FILE_REFERENCE_EXPIRED` does not occur; a `LOCATION_INVALID` or `PHOTO_ID_INVALID` (the photo was replaced between the list
  and the request) ends the request as "none", and the next list brings the new `photo_id`, which is a new version, which is
  fetched.
- **The access hash** of the peer comes from the peer table (a user's `access_hash`); a `min` user (seen only in a forward) has
  none and is not asked for.
- **Not in this phase:** the CDN redirect (a photo of a big public channel, `upload.fileCdnRedirect`) is answered as "none" with the
  same text the photos give; stickers; the stripped thumbnail of the profile photo (`stripped_thumb`, ~300 bytes, shown at
  once) is a possible later refinement: it would make the letter-to-picture step instant for every row with no request. Left
  out: it is a blurred 8-pixel-ish picture and the sizes differ from a real one, so it would flicker twice.

### Discord (a bot account, the stand-in first)

- **Version:** the avatar hash (a user's: for a direct message, the other side's `recipients[0].avatar`), the guild's `icon` hash;
  absent (null) means none: letter (Discord's default avatars are not fetched: they are a colour and a logo).
- **Source:** the public CDN, **no token**: `https://cdn.discordapp.com/avatars/<user id>/<hash>.jpg?size=32` and
  `https://cdn.discordapp.com/icons/<guild id>/<hash>.jpg?size=32` (the CDN serves JPEG on request, 32 px is the smallest
  size it offers that is at least our 24). Through the **existing path** (`dc_rest_fetch`: common's `http.c` over
  TLS.OVL, the path a photo uses, with the CDN's host check `url_ok`; the token is never sent to a CDN).
- **The user's own bot rules** (no bulk, no fast requests, rate limits respected): one icon every 1.5 s at most, 60 an hour,
  and only for the rows in view (the lazy queue drops the rest: a screen of about ten rows is the most one view asks
  for), after any send, history page or photo in the adapter's step chain; the CDN's request is not Discord's REST API and
  has no per-route bucket (`dc_rest_fetch` is not rate limited), so the spacing is the window's. A failure is remembered
  ten minutes, and `ECN_EV_WAIT` (a pause the network asks for) stops the queue for that service. The bot's own guild
  count is small (`MAXGD` 24), so the **server icons are at most 24 requests**, once, then cached for 60 days.
- **Shown:** the server icon in the title bar beside the active server's name (16 x 16); a direct message's row with the other
  side's avatar (24 x 24); **a channel's row keeps its letter** (every channel of a server would carry the same picture: noise).
  **Not shown:** the sender's avatar beside each message (the chat's bubbles carry names, not pictures): that would be one fetch
  per sender per server and Discord's per-guild member avatars; it is a later step, for the owner to ask for.
- **The rail** (service squares): unchanged, letters; the services' own logos are not fetched and are not ours to ship
  (a trademark question for the owner).

### Signal (through the Gateway: **needs a protocol addition**)

- signal-cli has contacts' and groups' avatars [K: `listContacts`/`getAvatar`-style calls; unverified here], so the **Gateway
  forwards them**: `docs/PROPOSAL-GATEWAY-ICONS.md` is the patch text for the hub: a trailing field on `I` (the version token), a
  verb `ICON <chat> <WxH> <max bytes>`, and an answer `N` with a JPEG block, as `PIC`/`P` is. Protocol 1 grows without a new
  major version (GATEWAY-SIGNAL.md section 2: unknown verbs and fields are ignored), so an old Gateway simply never sends a
  version and the rows keep letters.
- The client side is built here against `tests/standin/signal_standin.py` (fake data: three small generated JPEGs). **Nothing
  of the real Signal's pictures is touched, and nothing is asked of a real Gateway** until the hub has the patch in the Gateway.
- **Signal's pictures are RAM-only by default** (open question to the hub, section 11): GATEWAY-SIGNAL.md 8 and the family's
  guideline 7.3 allow a plain store for the message store only; a contact's face on the Atari's disk is a new kind of data.
  Until the hub decides, a Signal picture lives in the RAM table (32 entries, so about the visible list) and is fetched again
  after a restart (`disk_ok` in `ui/echat.c`: the one line to change).

## 8. Privacy

- **The disk cache holds pictures of the user's contacts** (Telegram profile photos, Discord avatars, and, if the hub allows
  it, Signal's) as **plain files**: JPEG/PNG bytes exactly as the service sent them. Anyone with the disk can open them with any
  picture program. The file names are hashes (no name, number or id), but a picture is a picture. The guide (docs/GUIDE.md,
  Settings > Pictures) says so in one paragraph, and says where the folder is, that "Clear icon cache..." removes it, and
  that switching the check box off stops all of it.
- The family's **7.3 plain-store exception applies only to the message store**: nothing here widens it. Signal's pictures are
  therefore kept out of the disk by default (above), and **the hub is asked** before they are written.
- **The log (ECHAT.LOG and the adapters' `log` lines) never contains a message, a name, a phone number, a code, a key or a
  path**: the icon code logs **counts only** ("icons: 3 asked, 2 from disk, 1 failed"), never an id, a hash, a URL, a version,
  a file name or the cache's folder. The rig's console lines (`NF_LINE`) name no one either: `ECHAT icon ready 3`, never a
  chat. A CDN URL is built on the stack, used, and its buffer wiped (`memset`), as `dc_net.c` does for photo URLs.
- **Requests carry no more than they must:** Telegram's through the signed-in MTProto session as every call; Discord's CDN
  fetch sends `User-Agent` and nothing else (no `Authorization`, no cookies), to `cdn.discordapp.com` only (the
  host is checked; a redirect to another host is refused).
- The RAM table is wiped when pictures are switched off, on sign-out, and on quit.

## 9. The drawing impact, and how it is proved (AESGAP before and after)

- **Nothing new is drawn in a row without a picture:** a row asks the table only when `ITEM.icon` is not 0 and the screen
  has room, so the speed rig's stand-in (no profile photos unless `STANDIN_ICONS=1`) runs the same code path as before.
- **A row with a picture** replaces `blit_shape` (the mask, the letter cut out) by one `vro_cpyfm`, and for a chosen row one
  `blit_shape` for the ring as well. The title bar's server icon is one more call.
- **No icon work in a timed action.** `tests/hatari/speed.py` times actions by keystrokes and clicks; the quiet rule (1.5 s
  after a key or a press) keeps the lazy work out of them, and `icons_turn()` has nothing to do in a turn with no wants but
  loop over 32 entries.
- **Measured** (Falcon-4:16, Hatari, `speed.py`; before = the parent commit's build; the numbers are in the commit message of
  the window's commit): every row within the noise of 5 ms-steps (+/- 20 ms) of before; with the stand-in's pictures (Ann's,
  the club's) the lazy work is the start's sum (1450 -> 1900 of 2000: 20 stretches of 20 ms after the list is drawn) and no
  other row. **Two rows were over their time before and are unchanged** (the photo chat's turns, 60 of 50; the find dialog,
  265 of 150). There is no ST row in EChat's speed rig (Falcon and TT only: TLS.OVL needs a 68020); the ST path is the
  letters, one test per row (`pic_ok` is 0).
- Hatari is not a real Falcon: figures from it are checked on a real machine through a release before the design leans on
  them (CLAUDE.md).

## 10. What is built, and in which order

1. `ui/icons.c`, `ui/icons.h`: the table, the queue, the disk cache, the throttle; unit tests (`tests/icons/test_icons.c`).
2. Telegram: the profile photo's id in the peer table, `get_icon`, `ECN_EV_ICON`; the stand-in's profile photos; `make itest`.
3. The window: the draw (rows and the title bar), `icons_turn()`, the quiet clock; the rig scenario.
4. Discord: avatar and icon hashes, the CDN fetch; `discord_standin.py` serves the pictures.
5. Signal: the client side against `signal_standin.py`; the Gateway's proposal text.
6. Settings > Pictures; GUIDE.md; NEXT.md.

## 11. Open questions

**For the owner** (the user experience is his):

1. The look: pictures in a **round** ring of the avatar's size, letters kept elsewhere; the server icon in the title bar only;
   channel rows keep the `#` letter. Wanted otherwise?
2. **Pictures on by default**, with the privacy paragraph in the guide. (Each user's cache holds their contacts' faces in plain
   files on their own disk.)
3. Sender avatars beside messages in group chats, and the rail's service logos: not in this phase.
4. The ST family stays on letters (section 1).

**For the hub:**

1. **Signal's pictures on disk** (7, 8): a decision on 7.3's reach. Default here: RAM only.
2. **The Gateway patch** for pictures (`docs/PROPOSAL-GATEWAY-ICONS.md`).
3. Does `common/` want the cache as a shared module (EContact's and EMail's sender pictures would use the same)? It is kept in
   EChat's `ui/` until the hub says.
