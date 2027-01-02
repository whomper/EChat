# EChat user guide

EChat is a chat program for the Atari TT and Falcon. Its networks are
services you switch on in Settings, and Telegram is the first: EChat
talks to Telegram itself, straight from the Atari, and shows your chats,
their messages and photos, and the replies you write, in Hebrew as well
as English.

This guide describes what EChat does today. What is still to come is
listed under [Limits](#limits).

## What you need

- A **TT or a Falcon**, or another Atari with a 68020 or better: EChat
  talks to Telegram itself, and that needs the newer processor. On a
  Falcon the DSP does the hardest sums (see
  [Direct connection](#direct-connection)). An ST or STE will reach
  Telegram through the AERA Gateway, which comes later
  ([The Gateway](#the-gateway)).
- On an **accelerated Atari** the same `ECHAT.PRG` runs, the same package:
  - a **68060** (a CT60 or CT63, a Milan, a Hades): the 68060 hands the
    68030's 64-bit multiply and divide to a support package of its own, an
    error where none is installed. `ECHAT.PRG` has none of them (checked
    in the build), and EChat takes **`TLS060.OVL`** in place of `TLS.OVL`
    when it is beside the program. Tried in Hatari's 68060 stand-in, a
    CT63 with no support package at all; not yet on a real CT60 or CT63.
  - a **Vampire V4SA** (a 68080): it does that multiply itself, so EChat
    treats it as a 68030, `TLS.OVL` and `PIC.OVL`, never `TLS060.OVL`,
    whatever number its system gives the processor. Not yet tried on a
    Vampire; its screens' chunky 8-bit modes are an ordinary 256-color
    screen to EChat.
- A **FireBee** has a package of its own, `echat-x.y-firebee.zip`, with the
  same file names: its `ECHAT.PRG` is ColdFire code and its `TLS.OVL` the
  ColdFire build. Each program tells you if it is the wrong package for the
  machine. Tested so far only as code under an emulator of the ColdFire, not
  yet on a FireBee.
- A screen **640 pixels wide** or more: ST high, a TT or Falcon mode, or
  a graphics card. Monochrome, 4, 16 and 256 colors and true color all
  work.
- A **network stack**: STinG, or MiNTnet under FreeMiNT or MagiC, and a
  way onto the internet. Telegram is reached on port 443 (or port 80, see
  [Settings](#settings)).
- **TLS.OVL 1.28 or newer** beside `ECHAT.PRG`: the family's
  cryptography, which EChat uses for Telegram's encryption. An older
  TLS.OVL, or none, and EChat says so when it starts.
- **PIC.OVL** beside `ECHAT.PRG`, for photos on a Falcon: its DSP then
  shares the work of making a photo ready for the screen. Without it the
  68030 does it all, more slowly. `NEAR.DAT` is PIC.OVL's table of the
  screen's nearest colors: if the package has one, keep it beside
  `ECHAT.PRG`; if not, PIC.OVL works it out and writes it when EChat
  quits.
- **CACERT.PEM** beside `ECHAT.PRG`, for Discord: the list of root
  certificates EChat checks Discord's servers against. Without it Discord
  can't connect (the log says "no root certificates"). EChat makes
  `ROOTS.DAT` from it the first time, so later starts are quicker.
- A **Telegram account**, and a phone with Telegram on it or the phone
  number's SMS, to sign in (see [Signing in](#signing-in)).
- A help viewer for this guide: **EHypView** or **ST-Guide**.

## Installing

1. Make a folder for EChat on the hard disk, such as `C:\ECHAT\`.
2. Copy into it, side by side: `ECHAT.PRG`, `TLS.OVL`, `TLS060.OVL`
   (used instead of TLS.OVL on a 68060), `PIC.OVL`, `CACERT.PEM`, `ECHAT.HYP` and
   `ECHAT.REF` (this guide) and, if the package has it, `NEAR.DAT`. The
   `ICONS` folder holds EChat's desktop icons, for the desktop's
   icon file.
3. Start your network stack (STinG, or MiNTnet), then double-click
   `ECHAT.PRG`.

EChat keeps everything it writes in that folder, next to the program:
see [How your chats are kept](#how-your-chats-are-kept). It is a
program only: there is no desk accessory.

The first start opens the window with "Welcome to EChat. Your chats
appear on the left once EChat is connected and you are signed in."
Telegram is switched on from the start, so EChat connects at once and
asks you to sign in.

## Updating

Copy the new `ECHAT.PRG`, `TLS.OVL`, `TLS060.OVL`, `PIC.OVL`,
`CACERT.PEM`, `ECHAT.HYP` and `ECHAT.REF` over the old ones. Keep the rest of the folder: `ECHAT.INF` (your settings),
`ECHAT.KEY` and the `.DAT` files. With them EChat finds itself signed in
after the update; without them it has to make its key with Telegram and
sign in again.

## Signing in

EChat signs in to each service you switch on in **Options >
Settings...** ([Settings](#settings)). Telegram is switched on unless
you uncheck it. Once the connection is up (the status bar says
"Online"), EChat asks for the first step in a dialog titled **Sign in to
Telegram**. Each step answers Telegram's question; Telegram decides
which comes next.

### Your API ID and API hash (once)

Telegram asks every program that signs in for an API ID and API hash
of its own, and EChat comes without one: you bring yours. Get them once:

1. On a computer or phone, go to **my.telegram.org**, sign in with your
   phone number, and choose **API development tools**.
2. Fill in the form (any app title and short name, such as "EChat") and
   press **Create application**. The page shows **App api_id** (a
   number) and **App api_hash** (32 characters, 0 to 9 and a to f).
3. In EChat, open **Options > Settings...**, choose the **Telegram**
   page, type them in **API ID** and **API hash**, and press **OK**.

EChat keeps them encrypted in its folder (`TGAPI.DAT`, with
`ECHAT.KEY`), never in `ECHAT.INF`, and shows them only as stars. Until
both are set, Telegram connects but can't sign in, and EChat says
"Telegram: signing in needs your own API ID and API hash: get them at
my.telegram.org > API development tools and type them in Settings >
Telegram." **Settings...** in that alert opens the Telegram page. Once
they are set, EChat asks for the phone number.

### The phone number

The first dialog shows Telegram's line, "An unofficial client that uses
Telegram's API.", then "Your phone number, with its country code:".

- **Country** is a button with the country's name and its code. EChat
  guesses it from your time zone (TZ in `ECHAT.INF`, else the system's).
  Click it for the **Country** list: type in its **Find** field a "name
  or +code" to jump to it, pick one and press OK. The country's code goes
  in at the start of the number.
- **Number**: your number, with or without spaces.
- **Next** sends it. Telegram then sends you a code.
- **Use a QR code instead** signs in without a number and code (below).
- **Cancel** leaves you signed out.

### The code

The next dialog says where the code went: "A code was sent in Telegram
on another device." (a message in Telegram on your phone or computer),
"by SMS", "by a call" or "elsewhere", and how long it is ("It has 5
digits.").

- Type it in **Code** and press **Sign in**.
- **No code?** The button under it counts down from a minute after the
  code was sent: "Send it again in 0:59". When it reads **Send it again**,
  a click asks Telegram for a new code.
- **Back** goes back to the phone number, **Cancel** leaves you signed
  out.

A wrong code gives "Telegram: that code isn't right." and the code is
asked again. An old one gives "Telegram: the code has expired: ask for a
new one." and the phone number is asked again.

### A new account

If the number has no Telegram account, EChat says "This number has no
Telegram account yet:", "a new one is made with your name.". Type your
**First name** and **Last name** and press **Sign up**.

### A QR code instead

**Use a QR code instead** shows a QR code: "Scan this with Telegram on
your phone:", then where to find the scanner in Telegram: "Settings >
Devices > Link Desktop Device.". Scan the code with the phone and EChat
signs in by itself. Under the code, "A new code in 0:24" counts down to
the next one: the code is renewed while the dialog stays open.

- **Use the number** (also Return) goes back to the phone number's
  dialog.
- **Cancel** leaves you signed out.

### Two-step verification

If your account has a password as well (two-step verification), the next
dialog says "Your account has a password (two-step verification)." and
the hint you gave it ("Hint: ..."), if any. Type it in **Password** (it
is shown as dots) and press **Sign in**.

The Atari then works the password out itself, which takes a long time:
Telegram asks for a hundred thousand rounds of SHA-512. On a stock
Falcon expect about 25 minutes, less on a TT or an accelerated Falcon.
A dialog shows it while it runs: "Checking your password... 12%", then,
once EChat has seen how fast it goes, the time left ("Checking your
password... 23 min left"), the family's progress bar, and **Stop**.
The status bar says the same. When it is done Telegram is asked, the
dialog closes, and EChat is signed in, or says "Telegram: that password
isn't right." and asks again. **Stop** (also Return, Esc or Undo) ends
the check, and the password is asked again.

### Signed in

The status bar says "Signed in" and the chat list fills. EChat keeps
the sign-in: the next start finds itself signed in without asking.

### When Telegram asks you to wait

Telegram limits how often a number may ask for codes. When it says so,
the status bar shows "Telegram asks for a pause: 42 s" until the time
is up, and no sign-in dialog is shown meanwhile. When the pause is over,
the dialog Telegram was at (the number, the code or the password) comes
back by itself. A pause longer than five minutes is said in an alert as
well: "Telegram asks for a pause of 12 minutes before signing in
again."

### Other words you may see

- "Moving to Telegram's data center 4...": the number's account lives in
  another of Telegram's data centers. EChat makes its key there too
  ([Direct connection](#direct-connection)) and asks for the code there.
- "Not signed in": a sign-in dialog was canceled. EChat stays connected
  but asks nothing more until you choose **Options > Account...**, which
  shows the phone number's dialog again.

### Signing out

Signed in, **Options > Account...** signs out. It asks first: "Sign out
of Telegram? This Atari's keys and cache for it are wiped: signing in
again needs a new code." with **Sign out** and **Cancel**. Signed out,
the service's chats leave the list and the phone number's dialog comes
back. If the service can't do it at that moment, EChat says "Telegram
can't sign out now: try again in a moment."
- "Can't sign in here yet": the service asked for a step EChat doesn't
  have yet (a user name, or a server). Telegram never asks for these.

## The Gateway

The AERA Gateway, on a Raspberry Pi in your home network, will let any
Atari (an ST too) reach Telegram through it. For Telegram and Discord it
comes later, in its own release; until then their **Connect** setting has
only **Direct** ([Settings](#settings)). **Signal** is the first service
that needs it: it has no Direct connection, and EChat reaches it through
your Gateway ([Signal](#signal)).

## Direct connection

EChat talks Telegram's own protocol, MTProto, from the Atari itself, to
Telegram's data centers. Telegram encrypts it itself: no Gateway and no
TLS server is in between.

### The key, made once

The first time EChat connects to one of Telegram's data centers, the
Atari and Telegram make a key together: the status bar says "Making
this Atari's key with Telegram (once)...". It is long work for an Atari,
done in small pieces so that the window stays usable. The key is then
kept, encrypted, in EChat's folder (`TGKEY1.DAT` to `TGKEY5.DAT`, one
for each data center), and later starts go straight to "Online".

On a Falcon the DSP does the biggest part of the sums, if **Use the DSP
for the key exchange** is checked (Settings, the service's page; on by
default). Uncheck it only when another program holds the DSP.

Photos sometimes live at another data center than your account. EChat
then makes a key there as well, once, and keeps it beside the others.

### On a FireBee or a Vampire V4SA

Direct is meant to work on both, with no Gateway. What has been checked is code and files, not the machines:
on a FireBee the program and `TLS.OVL` are ColdFire code (the FireBee package), and parts of them (the key
exchange's factoring, `TLS.OVL`'s cryptography) were run as ColdFire code under an emulator; a V4SA takes the 68030's files, `TLS.OVL` and
`PIC.OVL`, and never `TLS060.OVL`. Neither has a DSP that EChat uses, so the **Use the DSP** check box does
nothing there and the key exchange runs on the processor alone. Neither has yet run a Direct connection of
its own: the network stack on each (MiNTnet or STinG, and a driver for the Ethernet) is **to be confirmed by a
tester**. If you try it, check **Options > Write a log** and send in the log's `machine`, `TLS`, `net` and
`key exchange` lines with a report; they hold no names, numbers or keys.

### The way it travels

EChat reaches Telegram over TCP on port 443. Where only web traffic
gets out (some firewalls, some emulators), it can use MTProto's HTTP
transport on port 80 instead: put `TRANSPORT=http` in the `[TELEGRAM]`
section of `ECHAT.INF` ([Settings](#settings)). It is slower to answer;
use it only when TCP doesn't get through.

## The main window

One window, titled EChat ("EChat (3)" while chats have 3 unread
messages, muted chats not counted): the chat list on the left, the open
chat on the right, the reply line under the chat, and the status bar at the
bottom left. Drag the line between the list and the chat to make the
list wider or narrower (EChat keeps the width), and **View > Hide chat
list** (Shift+^S) gives the chat the whole window; the item then reads
**Show chat list**.

### Two or more services

With one service switched on (Settings > Services) the window is as
described below. With two or more, each is one place you switch between,
and the list and the chat belong to the one on show; the others stay
connected and go on counting their unread messages:

- **the rail** (a color screen of 640 pixels or more): a column at the
  window's left with a square for each service, its first letter in white
  on the service's color, the one on show in a heavy frame, its unread
  messages on a red badge at its corner. Click a square to switch;
- **Alt+1**, **Alt+2** (the services in the order they are listed) and
  **Alt+Tab** (the next) switch from the keyboard; the same are in the
  **Service** menu, which is there whatever the screen. On a monochrome or
  small screen there is no rail, and the Service menu is the way; the
  list's heading then shows the service's letter and its unread count at
  the right ("D 5").

Each service keeps its own list position and the chat it had open; a
service with no chat open shows an empty pane.

A service whose chats live in servers (Discord) fills its list as a tree.
The heading names the server on show, with a triangle: click it to pick
another (the one used last comes first). Under it come the **direct
messages**, then the server's channels in their **categories**, each
category a gray heading with a triangle. Click a heading (or press Left
or Right with the keys in the list) to fold or open it; a folded
category's unread messages are counted on its heading. A channel is
opened as any chat.

EChat remembers the view between starts: which service was on show and, for
Discord, the channel that was open (its server comes with it). The next
start opens there when that service is switched on and the channel is
still there; otherwise it opens as it always did, and says nothing. Only
the service's code and the channel's number are kept in `ECHAT.INF`, never
a name or a message.

### The chat list

Its heading is **Chats**, white on blue in color, as the open chat's
name over it. Each chat is a row of two lines, and in color a round
badge before them with the chat's first letter, white on one of six
colors (the chosen row's white with a blue letter):

- its name in bold, and at the right the time of its last message: the
  time today, the day's name this week (Mon, Tue...), else the date
  (12/11);
- its last message, with "You: " before yours and the sender's first
  name before others' in a group. A channel's last post has no name
  before it.

The marks on a row:

- **a bar at its left edge**: the chat has unread messages (blue in
  color, black in monochrome); their number is at the row's end, in
  color white on a small blue badge (gray for a muted chat), in
  monochrome in brackets, as "(2)";
- **a star** before the time: a pinned chat;
- **a bell** before the count, and the row's last line in gray: a muted
  chat.

Pinned chats come first, then the rest, newest first. A name too long
for the row shows whole when the mouse rests on it.

Groups, supergroups and channels (Telegram's broadcast channels) are in
the list with your other chats.

The list starts with your 50 newest chats. Scroll to its end (with the
bar, or Down with the keys in the list) and the next 50 older ones are
asked for and come in below, and so on until you have them all. The list
holds up to 500 chats.

Before EChat is connected the list says "Not connected"; signed in with
no chats, "No chats yet".

Click a chat to open it (it is chosen as you press, and opens as you let
go over it). From the keyboard, **Tab** gives the keys to the list: a
frame shows on the open chat's row (else the first), **Up** and **Down**
move it, and **Return** opens the chat it is on. Tab again, Esc, or
typing gives the keys back to the reply line. A right-click on a chat, or
Insert, opens its menu: **Open**, **Mark as read**, **Mute** and **Pin
to top**, checked while the chat is muted or pinned: choose one again to
undo it. The same for the open chat are in the **Chat** menu, checked the
same way. They are grayed while the service
can't mute or pin; when it refuses, a notice says "Not muted" or "Not
pinned".

**Delete chat...** (in the same menus) takes a chat out of your list and
its messages out of your account, after asking: Cancel is the default.
For a one-to-one chat the box has a check box, **Also delete for** the other
person, which takes their copy of the messages too. For a group you
leave it first, and its messages go; for a supergroup or channel the item
reads **Leave and delete...**. The row goes from the list, and the chat
closes if it was open. A chat the service refuses to delete stays, with
a notice.

**Leave...** is for a group or a channel: it asks first (Cancel is the
default), and the group or channel goes from your list, its messages no
more coming; you may join it again where it lets you. It is grayed in a
one-to-one chat.

### Pictures

Where the window has room for them (a color screen of 16 colors or more with the 8 x 16 font: a Falcon, a TT, a
CT60 or CT63, a FireBee, an emulator), a chat's round badge shows its **picture** in place of the letter: a person's
Telegram profile photo, a group's picture, a Discord direct message's avatar, and, in the heading over the list, a
Discord server's icon before its name. Until a picture is there the letter stays, so a row never changes shape; a
picture that never comes leaves the letter. An ST, an STE and monochrome screens keep the letters: there is no room for a
picture on them.

The pictures come **after** the list is drawn, one at a time, the rows you see first, never while you type or while a
photo is coming, and never faster than the service allows (Discord's, at most one every one and a half seconds). Scroll
away and the ones not yet fetched are dropped. They are kept in a small cache in memory (32 pictures) and on the disk
in the folder `ICONS` next to `ECHAT.INF`, so a second start shows them at once; a changed picture is fetched again by
itself, and the cache keeps at most 400 pictures and 2 MB, the least used going first, and drops any not used for 60 days.

**The cache holds your contacts' pictures as plain files**, the JPEGs the services sent, under names that are numbers.
Anyone who can read the disk can open them with any picture program. **That includes Signal's pictures.** Settings > Pictures has **Show pictures for chats** (off: no picture is
asked for, read or kept, and the letters are back) and **Clear icon cache...**, which removes the folder's pictures after
asking. Signing out of a service clears the cache too. The log never holds a name, an id or a picture's address: only
counts.

### New messages

A new message in a chat that isn't on show (another chat is open, or
EChat's window is behind another or iconified) rings the family's bell,
and, where BGEM.NG runs, shows a notification from EChat: "New
message", with "Ann Levi: See you at 8" (or "3 new messages in Atari
Club"), and **Open** and **Later**. Open brings the window forward with
that chat. Each chat rings and notifies once, until it is read. Muted
chats stay quiet unless Settings says otherwise
([Notices](#notices)).

### The status bar

Along the whole foot of the window, on a light gray ground (white in
monochrome): the connection's words, and, while something is sent or
fetched in parts, a thin bar along its bottom that fills as it goes
("Sending the photo: 12 KB of 30 KB", "Checking your password...
40%"). Words too long for the window end with "..."; an error's whole
words are in the log ([Write a log](#the-other-options)). The words are
the service's own, as it goes:

| Words | What is happening |
|---|---|
| Starting... | EChat has just started |
| Loading TLS.OVL... | the cryptography is being loaded |
| Connecting to Telegram... | the connection is being opened |
| Making this Atari's key with Telegram (once)... | see [Direct connection](#direct-connection) |
| Online | connected; signing in comes next |
| Moving to Telegram's data center 4... | the account lives at another data center |
| Checking your password... 12% | two-step verification, worked out here |
| Signed in | ready: your chats are in the list |
| Not signed in | a sign-in dialog was canceled |
| The phone was not opened for 25 days | Signal's phone has been silent: open Signal on it, or Signal unlinks EChat at 30 days ([Signal](#signal)) |
| Telegram asks for a pause: 42 s | a pause Telegram asked for |
| Offline: trying again in 4 s | the connection was lost; EChat connects again by itself |
| Offline | the connection failed or ended (an alert said why) |
| Offline: no TCP/IP stack | no STinG or MiNTnet was found |
| Offline: no memory | not enough memory to start the service |
| No service switched on: Options > Settings > Services | every service is unchecked |

With more than one service on, the bar gives each service's words in
turn ("Telegram: Signed in  Discord: Online"), so a link that drops shows
in it whichever service is on the screen; while a job runs (a photo
sent), its service's words with the job's fraction come alone. The bar
stays while the chat list is hidden.

Iconified, the window shows EChat's icon, with "offline" under it while
EChat isn't online.

## A chat

The chat's name is at the top, white on blue in color, with "group" at
the right for a group and "channel" for a channel. Under it, the
messages, with 256 colors on a pale blue-gray ground:

- a heading for each day ("Today", "Yesterday", else "12 December
  2026"), centered, with 256 colors white on a small gray-blue pill;
- each message in a rounded bubble: theirs on the left and yours on the
  right; with 256 colors theirs white and yours pale green, with 16
  both pale gray; in monochrome white with a black edge, and yours with
  a shadow;
- in a group, the sender's name at the top of the first bubble of each
  run of their messages, in bold and in one of six dark colors (with 16
  colors or more); a channel's posts are on the left, with no name in
  them;
- each message's time at its bubble's bottom right (in gray with 256
  colors or in monochrome, black with 16), and after yours **one check mark**
  (sent) or **two check marks** (read by the other side; green in color);
- a reply starts with a quoted line in its bubble, with a bar at its
  left (blue in color): an arrow, who wrote the message it answers, and
  that message's start;
- a change to the chat (someone joined or left, a new name) is a gray
  line in the middle: "A change to the chat";
- a photo is a framed box in the message (see [Photos](#photos)); a
  click on it opens it big ([The photo viewer](#the-photo-viewer));
- a sticker, voice message, video, file and the like is named in gray,
  in brackets: "[Sticker]", "[Voice message]", "[Video message]",
  "[Video]", "[GIF]", "[Audio]", "[File]", "[Location]", "[Contact]",
  "[Poll]" or "[Attachment]", with its caption, if any, under it.

In a channel, Telegram shows sponsored messages, and EChat shows them as
Telegram requires: one in a framed box after the newest post, marked
**Sponsored**, with its sponsor, its words, its button and, in gray, who
it is from. Hebrew in it reads right to left, as in the messages: its
lines right-aligned in the box. A click on it says where it leads (EChat has no
browser, as under Links): the alert shows the link, with **Copy link** to put it on the
clipboard. Groups and one-to-one chats have none.

The newest messages show when the chat opens ("Loading..." until they
come, or "The messages can't be asked for now." when the service isn't
signed in). New messages come in as they are sent, and the chat follows
them while you are at its end. Scrolled up to the top, EChat asks for
the messages before the first one shown, 40 at a time, and they come in
above without moving what you are reading; keep scrolling up and they
keep coming, back to the chat's first message.

A chat keeps 160 messages in memory. Far back in a long chat, the
newest ones make room for the older ones; scroll back down and they are
asked for again, 40 at a time, as you reach the end of what is shown.

**Read:** once a chat's messages are in, EChat tells the service you
have read them, and the chat's unread bar and count go. **Chat > Mark as
read** (^M) does it again for the open chat; in the list, a chat's
right-click menu has **Mark as read** too ("Not marked as read" when the
service can't).

Scroll with the window's bar, the arrow keys (with Shift, a page),
Clr/Home (the top; with Shift, the end), or a click in the upper or
lower half of the chat (a page up or down).

A right-click on a message opens its menu: **Reply** and **Copy text**
(which says "Copied to the clipboard."). On a photo it starts with
**Open photo** and ends with **Save photo as...**.

### Finding people, groups and channels

**Chat > Find people and groups...** (Shift+^F) opens a box with a field
and a list. Your own chats whose names hold what you type are listed at
once, as you type. When you stop typing for half a second, and have
typed three letters or more, EChat asks Telegram, and what it finds is
added below your chats, each marked **person**, **group** or **channel**.
**Return**, a double click or **Open** opens the chat in the list's row
(one that is not in your list yet is put at its end); **Esc** empties the
field, and **Esc** again, **Undo** or **Cancel** closes the box. A line
in the box says where it is: "Your chats, until you type.", "From 3
letters on, more people and groups are looked for.", "Looking for
more..." and "Nothing more found."

### Links

A web address (http:// or https://), a **t.me** link and a **@name** in
a message are drawn underlined, in blue where the screen has color. A
click on one that leads to a chat opens the chat:

- **t.me/name** or **@name** opens that person, group or channel, even if
  it is not in your chat list (it is then listed at its end);
- **t.me/name/12** (or **t.me/c/1234/12**, a link to a post of a channel
  you are in) opens the chat at that message: it is at the top, and the
  messages after it come as you scroll down;
- **t.me/+code** (or **t.me/joinchat/code**) is an invite: an alert shows
  the group or channel with its members, and **Join** joins it and opens
  it. **Cancel** (or Esc) leaves it.

A group or channel that is not in your list (found by **@name**, a
link or **Find people and groups...**) first asks **Join** it or **Look**:
Look opens it to read, Join (the default) joins it, and it is then in
your list.

EChat can't open a web address (it has no browser): a click on one says
where it leads, with **Copy link** to put it on the clipboard. A name or
an invite that Telegram doesn't know, or one that has run out, says so in
an alert.

## Writing

The reply line is under the chat: "> " and "Write a message..." while it
is empty ("Pick a chat on the left" while no chat is open), with a
**Send** button at its right, blue with white words in color while
there is something to send, grayed while there isn't. In a channel only its admins can post: in
one you only read, the line is gray and says "Only the channel's admins
can post.", and nothing you type goes in; in one you run, you write as
in any chat. Type, and press **Return** (or click
Send) to send. A long message wraps, and the line grows to four rows as
you type; **Shift+Return** starts a new line in the message. The line
empties, and your message shows in the chat, with its check mark, once the
service has confirmed it. If it can't
go, the text stays in the line and a gray notice at the top right of the
chat says "Not sent" (or "Pick a chat first").

- **Replying:** right-click a message and choose **Reply**, or press ^R
  for their newest message. "Reply to Ann x" shows over the line: click
  the x, or press Esc while the line is empty, to drop it. **Chat >
  Reply** does as ^R.
- **Editing:** Left and Right move (in Hebrew the other way round), with
  Shift to the start or end, with Control a word at a time; Backspace and
  Delete; **Shift+Delete** empties the line. **Esc** never empties it:
  it stops what is running, and drops the reply while the line is empty.
- **The clipboard:** ^C copies the line, ^X cuts it, ^V pastes at the
  cursor (Edit > Cut, Edit > Copy, Edit > Paste). Text dropped on the window goes
  into the line as well. A message is up to 1000 characters; in pasted
  or dropped text line breaks become spaces, and what doesn't fit is
  left out ("Only the start fits").

## Photos

A photo shows in the chat in a box with a thin frame, at most 240 pixels
wide (half as high in ST medium). The box is **gray while the photo
loads**: EChat asks for it as its box comes into view, at the size
Telegram makes for chats, then makes it ready for your screen in small
steps so the window stays usable. On a Falcon the DSP decodes ordinary
(baseline) JPEGs and, with PIC.OVL, shares the dithering.

- **Esc** (or **Undo**) stops the photos: the one being fetched or made
  ready, and those waiting for their turn. Their boxes say "Photo not
  loaded" until the chat is opened again.
- A **progressive JPEG** is shown **blurred** for now: EChat draws it
  from each 8 by 8 block's average color.
- A photo that can't be fetched or read stays a gray box saying "Photo
  not loaded" (a box too small for the words has a cross over it), and
  a gray notice at the top right says why, in the service's words, or
  "The photo didn't come" or "Not enough memory for the photo".
- While the photo comes, its box says "Loading the photo..." (in a
  narrow box "Loading..."), until the tiny preview the service sends
  with the message comes, shown enlarged and blurred, then the photo.

EChat keeps the eight photos shown last in memory, and lets them go when
you open another chat.

### The photo viewer

A click on a photo, or **Open photo** in its menu, opens it in a window
of its own, titled with who sent it and when ("EChat - Photo: Dana
Cohen, 09:53"). EChat asks for the photo's big size and makes it fit the screen;
until it is ready the window shows the chat's size of it, or
"Loading...". **Left** and **Right** show the chat's photo before or
after. **Esc**, **Undo**, ^U or the window's closer close it; ^W goes
round EChat's windows. Where the AES iconifies windows (MagiC, XaAES,
N.AES), the viewer iconifies too, as EChat's icon. Opening another chat closes it.

**File > Save photo as...** (^S, also in the photo's menu) saves the
photo as it came, a JPEG, through the family's file dialog, proposing a
name from the sender and the time (`dana0953.jpg`). EChat says "Photo
saved", or "Couldn't write that file. Is the disk write-protected or
full?". Asked before the photo has come, the window's title says so
("EChat - Photo: Dana Cohen, 09:53 (saved when it has come)") and the dialog
opens once it has come; the title is as before once it is saved.

### Sending a photo

**File > Send photo...** (^T) opens the family's file dialog on JPEG and
PNG files (it opens in the folder you last sent from). Pick one and
press **Send**. What is in the reply line goes with it as its caption,
and the line empties. The status bar follows it ("Sending the photo:
12 KB of 30 KB", then "Photo sent"), and the photo shows in the chat
once the service has it. A photo over 10 MB is refused: "That photo is
over 10 MB: EChat sends photos of up to 10 MB. Pick a smaller one."
Esc or Undo stops it on its way. The item is grayed while no chat is
open or its service can't send photos. A file EChat can't read (the disk,
or a file that has gone) says "EChat can't read that file. Check the
disk, or pick another photo." The dialog's list of recent folders says "No photo
sent yet" until you have sent one (for Save photo as...: "No photo saved
yet").

A JPEG or PNG photo dropped on EChat's window, or handed to EChat by the
desktop or another program (VA_START), is sent the same way to the chat
that is open, with the reply line as its caption; with no chat open,
EChat says "Open a chat first". Any other file is refused: "EChat can't
send NAME: it sends photos, JPEG and PNG files, only." EChat's window
comes back from its icon and to the front first.

## Settings

**Options > Settings...** (^,) is the family's Settings dialog: its pages
on the left, Cancel and OK at the bottom right. Nothing changes until OK.

### Services

A check box for each service:

- **Telegram**: an unofficial client that uses Telegram's API.
  Checked, EChat connects to Telegram and signs in; unchecked (and OK),
  EChat closes the connection and its chats leave the list.
- **Discord**: an unofficial client. By default it signs in as a bot
  ([Discord](#discord)); **My account** on its page signs in as you
  ([Using your own account](#using-your-own-account)). Off until you check
  it; EChat then asks for the bot's token, or your account's.
- **Signal**: an unofficial client, reached through your own Gateway. Off until you check it; EChat then asks
  for the Gateway's address and its pairing secret, and shows a code to scan with your phone
  ([Signal](#signal)).

### Telegram

- **Connect:** **Direct**, EChat's own connection
  ([Direct connection](#direct-connection)). **Gateway** is grayed: it
  comes later ([The Gateway](#the-gateway)).
- **Use the DSP for the key exchange**: on a Falcon, the DSP does the
  key's biggest sums. On by default.
- **API ID** and **API hash**: your own, from **my.telegram.org > API
  development tools** ([Your API ID and API hash](#your-api-id-and-api-hash-once)).
  Both are shown as stars. The API ID is a number and the API hash 32
  characters, 0 to 9 and a to f; anything else gives an alert ("The API
  ID is a number: the App api_id that my.telegram.org > API development
  tools shows." or "The API hash is 32 characters, 0 to 9 and a to f:
  the App api_hash that my.telegram.org > API development tools
  shows.") and Settings stays open. Empty both to take them away.
  Changed, Telegram connects again and signs in with them.

### The Discord page

The same two lines as Telegram's page, **Connect** (Direct; Gateway is grayed) and **Use the DSP for the key
exchange**, and no API ID or hash: Discord's one secret is the token, asked for when the service is
switched on ([Connecting EChat](#connecting-echat)).

Under them, **Account**: **Bot** (the default: a bot you made, [Making the bot](#making-the-bot-once-on-a-computer-with-a-browser))
or **My account** (your own, [Using your own account](#using-your-own-account)). Choosing My account and OK shows a
short alert first: EChat is unofficial and subject to Discord's own Terms of Service, which it points to
(discord.com/terms), and it suggests a spare account if unsure; **Cancel** (the default) keeps Bot. Changing the choice signs the
service in again, with the token of the new kind (EChat keeps the two apart, so changing back needs no new token).

### The Signal page

One line: the **Gateway address**, the host name or number of the Raspberry Pi or Linux box that runs your
Gateway, with `:port` after it if the port is not 8880, the Gateway's port (`192.168.1.x`, or `gateway.local:9000`). No
**Connect** (Signal comes only through the Gateway) and no DSP (nothing on the Atari needs it). A wrong
shape gives the alert "The Gateway's address is a host name or number, with :port if it is not 8880." and
Settings stays open. Changed, Signal connects again at the new address. The pairing secret is not shown or
kept in Settings: EChat asks for it when it connects ([Connecting EChat to the Gateway](#connecting-echat-to-the-gateway)).
The **Pairing secret...** button opens the same "Sign in to Signal" box at once, to give EChat a new one (the
Gateway was installed again): choose **Sign in** and Signal connects again with it; Cancel leaves everything as it
was. Signal has to be switched on (Services) for the button to have a Gateway to give it to.

### Notices

- **Ring a bell for a new message**: the family's bell. On by default.
- **Show a notification**: a notice through BGEM.NG, where it runs
  (without it, nothing shows). On by default.
- **Also for muted chats**: off by default; checked, muted chats ring,
  notify and count in the window's title too.

### Pictures

- **Show pictures for chats**: on by default where the screen has room ([Pictures](#pictures)); grayed where it has none.
- **Clear icon cache...**: removes the saved pictures after asking ("Remove the saved pictures? They are fetched again as chats come into view."); the next time chats come into view they are fetched again.

### The other options

- **Options > Account...**: signs in again a service that isn't signed
  in, or signs out of one that is ([Signing out](#signing-out)).
- **Options > Font...**: the font of the list, the chat and the reply
  line ([Hebrew](#hebrew)).
- **Options > Write a log**: checked, EChat writes `ECHAT.LOG` next to the
  program as things happen, for finding faults: the machine and its
  screen, each connection opened (through which stack, how long it took),
  the key's four steps, what came back from Telegram's data center and
  when, why a line closed and when EChat tries again, the sign-in's steps
  without what you typed, and the steps through the quit. It never holds
  a message, a name, a phone number, a code, a key or a path. Off unless
  you check it.

### ECHAT.INF

EChat keeps its settings in `ECHAT.INF`, next to `ECHAT.PRG`, a text
file with a note over each setting. It writes it only when a setting
changed. Most of it is set from the menus; a few lines only here:

| Line | What it does |
|---|---|
| `FONT=System font,0` | the text font and its size in points (system font: 0, 8 small, 16 large); set in Options > Font... |
| `LOG=0` | 1: write ECHAT.LOG as things happen (Options > Write a log) |
| `BELL=1` | 0: no bell for a new message (Settings > Notices) |
| `NOTIFY=1` | 0: no BGEM.NG notification (Settings > Notices) |
| `NOTIFY_MUTED=0` | 1: muted chats notify too (Settings > Notices) |
| `PICTURES=1` | 0: no pictures for chats and servers, the letters only (Settings > Pictures) |
| `PANES=0` | the chat list's width in pixels; 0: EChat's choice (drag its edge) |
| `PHOTO_DIR=C:\PHOTOS\` | the folder File > Send photo... opens at: the one you last sent from |
| `WINDOW=x,y,w,h` | the window's place and size, kept at the quit |
| `LAST_SERVICE=discord` | the service on show at the last switch or quit, kept by EChat; delete the line to start on the first service |
| `LAST_CHANNEL=1234` | the Discord channel that was open (its number), kept by EChat; delete the line to start with none |
| `TZ=Europe/London` | the time zone, for the messages' times and the country guess; empty: the system's TZ, else UTC |
| `[SERVICES]` | the services, each `NAME=1` (on) or `0` (off): `TELEGRAM=1` (Settings > Services) |
| `DISCORD=0` | in `[SERVICES]` too: 1 switches Discord on (Settings > Services); its token is kept encrypted, not here |
| `[DISCORD]` | Discord's own settings: `ACCOUNT=bot` (a bot) or `ACCOUNT=user` (your own account; Settings > Discord > Account), `COMPRESS=0` (the Gateway's compression off) and `SERVER=host:port` (a stand-in, for testing) |
| `[TELEGRAM]` | Telegram's own settings: |
| `DSP=1` | the DSP for the key exchange (Settings > Telegram) |
| `TRANSPORT=http` | MTProto's HTTP transport on port 80; left out, TCP on port 443 |
| `TEST=1` | Telegram's test data centers, for testing EChat; left out, the real ones |
| `SERVER=host:port` | one address for every data center, for testing EChat against a stand-in |
| `DEVICE=` `SYSTEM=` `APP_VERSION=` | what Telegram's list of your devices calls this one (left out: Atari, TOS, EChat) |

`NATFEATS=1` is for EChat's test rigs in an emulator. EChat writes the
file back as it found it: your own `;` notes and the lines it doesn't
know stay where they are, its own lines get their new values, and a
setting the file lacks is added, with its note, at the end of its
section.

## Discord

EChat can show a Discord server's channels beside your Telegram chats, with a **bot account**: a bot is
the way Discord lets a program like EChat in. It sees only the servers you invite it to, and no one's
private messages, yours included. It needs a Falcon or better (Discord's connection is encrypted with
TLS, which the ST can't do), and the service is off until you switch it on. A bot is the safer route.
To see your own servers and private messages instead, see [Using your own account](#using-your-own-account).

### Making the bot (once, on a computer with a browser)

1. Open **discord.com/developers/applications**, sign in, and choose **New Application**. Its name
   becomes the bot's name.
2. On its **Bot** page, choose **Reset Token** and copy the token it shows. It is shown once: a long
   line of letters, digits, dots and dashes that is the bot's password. Anyone who has it can act as your
   bot, so keep it to yourself, and never put it in a file or a message. If it leaks, **Reset Token** again
   (the old one stops working).
3. Still on the **Bot** page, under **Privileged Gateway Intents**, switch on **Message Content Intent**
   and save. Without it Discord sends the bot messages with no words in them, and EChat tells you so
   ("Discord needs Message Content Intent turned on for this bot"). **Server Members** and **Presence**
   stay off: EChat doesn't use them.
4. Invite the bot to your server. On the **OAuth2** page (or **Installation**), pick the scope **bot**
   and these permissions: **View Channels**, **Send Messages**, **Read Message History** and **Attach
   Files**. Open the link it makes, choose the server (you need the right to manage it) and
   **Authorize**. The bot then shows in the server's member list, offline until EChat connects.
5. The permissions a bot has in each channel are the server's to decide (roles, and each channel's own
   settings). A channel the bot may not write in shows in EChat as read only.

### Connecting EChat

Check **Discord** in **Options > Settings... > Services** (it is off until you do) and EChat asks for
**the bot's token**: a "Sign in to Discord" box with the line "The bot's token (developer portal, Bot page):"
and a **Token** field that shows stars as you type. Enter the token and choose **Sign in** (Return). EChat keeps
it encrypted next to the program (the same way it keeps your Telegram API ID and hash), never in
`ECHAT.INF`, never in the log. When Discord accepts it the status bar says "Online" for Discord, as it
does for Telegram. **Options > Account...** signs the bot out again and forgets the token (with Telegram
signed in too, it asks about Telegram first; switch the service off in Settings and choose Account... for the other).

A token Discord doesn't accept is asked for again with "Discord did not accept that token"; one that is
too short to be a token, with "That does not look like a bot token".

### What you see

- The list is a tree ([Several services in one window](#two-or-more-services)): the server on
  show in the heading, then the direct messages, then its channels under their categories. A channel
  is a chat titled "#channel", with the unread count and the newest message's start. EChat's unread
  count is EChat's own: a bot has none at Discord. A person's message to the bot in a direct message
  makes its chat appear when it comes.
- Text channels and announcement channels. Threads, forum channels and voice channels are not shown yet.
- A message shows its sender's name and its text. A **reply** shows the message it answers as a quote
  line above it. A picture attached to a message (JPEG, PNG, GIF or WebP) is shown as a photo, as
  Telegram's are ([Photos](#photos)); other files, embedded links and stickers are named in square
  brackets ("[notes.pdf]", "[embed: title]", "[sticker]") and reactions as a line of counts.
- Messages arrive as they are written; EChat keeps the link up, and connects again by itself when it
  drops. A message written meanwhile is fetched when it is back.

### Writing

- Type in the reply line as in Telegram; Return sends. The bot writes as itself (its name, not yours).
- A message is at most **2000 characters** (Hebrew and other scripts count by letters, not bytes). EChat
  doesn't cut a longer one: it stays in the reply line and the status bar says how long it is.
- **Reply** to a message works as it does in Telegram.
- **File > Send photo...** sends a JPEG or PNG file of up to 8 MB, with what is in the reply line as its
  caption.
- Typing `@everyone` or `@name` mentions nobody: the bot's messages never ping anyone.
- Not yet: changing or deleting the messages the bot sent, and a typing sign.

### If something doesn't work

| What it says | What to do |
|---|---|
| Discord did not accept that token | copy the token again from the **Bot** page (**Reset Token** for a new one) |
| Discord needs Message Content Intent turned on for this bot (developer portal, Bot page) | switch it on, see step 3 above, then sign in again |
| Discord refused this bot's connection | the bot is set up in a way EChat doesn't handle; report it |
| Discord: the bot may not post in this channel | the server's roles don't let the bot write there: change them in Discord, or write elsewhere |
| The bot may not read this channel | the same, for reading |
| Too long for Discord: N characters, 2000 at most | shorten it |
| Too big for EChat's Discord: N KB, 8192 KB at most | a smaller photo |
| Discord is rate limiting: the message was not sent | wait a moment and send it again |
| Can't reach Discord... | the connection is down: check the network; EChat tries again by itself |

In `ECHAT.INF` the `[DISCORD]` section may hold `ACCOUNT=user` (your own account: [Using your own
account](#using-your-own-account); `bot` or nothing: a bot), `COMPRESS=0` (the Gateway's compression off: on by
default, as it makes a big server's start much lighter on the Atari) and `SERVER=host:port` (a stand-in
for testing EChat).

### Using your own account

**Settings > Discord > Account > My account** makes EChat sign in as you, not as a bot: your direct messages
and group chats, and all your servers, as in Discord's own app. This part of EChat is prepared against a
stand-in Discord only and has not been tried on a real account; what is said here about Discord's side is from
memory and not verified (marked **[K]**).

**Read this first.** EChat is an unofficial program, not made or approved by Discord. Using your own account is
subject to Discord's own Terms of Service; read the current terms at discord.com/terms, and use a spare account first
if unsure. A bot ([Making the bot](#making-the-bot-once-on-a-computer-with-a-browser)) sees less: no private
messages. EChat says this in a short alert when you choose My account.

**The token.** EChat asks for **the account's token**: a "Sign in to Discord" box with the line "Your account token:"
and a **Token** field that shows stars. The token is the account's password in another form: whoever has it is you,
without a password or a code. **Never share it, never put it in a file or a message, never send it to anyone.**
EChat keeps it encrypted next to the program, as it keeps the bot's token (apart from it), and never writes it
in `ECHAT.INF` or the log. Discord shows no screen that gives it: it is a key your browser keeps once you are signed in
to Discord there, and fetching it is a step you take yourself, in your own browser. This guide
doesn't give the steps. If it leaks, change the account's password in Discord: the old token stops working **[K]**.

EChat doesn't sign in with an e-mail address and a password, and can't answer what Discord asks of a login: a
code from your phone (two-step verification), a captcha, or a check of an unusual login. Typing an e-mail address
gives "A password won't do: EChat needs the token". If Discord wants such a check from the account (EChat then
says "Discord wants a check (code, captcha or unusual login) EChat can't do. Do it on discord.com, then sign in
again."), do it on discord.com or in Discord's own app, then sign in to EChat again. A token Discord doesn't
accept (changed password, ended account) is asked for again with "Discord did not accept that token".

**What you see.** Direct messages and group chats first (a group chat without a name is titled with its members'
names), then your servers with the newest messages, their channels under their categories, as for a bot. Photos,
replies and sending work as for a bot. EChat has room for **256 chats**: up to 64 direct chats, then servers,
up to 24 of them and up to 40 channels of each. A larger account shows what fits and the status bar says so
("Online: 8 servers and 120 chats don't fit and are left out"); the servers with the oldest messages go first.
If Discord's start data is too large for the Atari's memory, EChat shows your direct messages only and says so
("Online: too much data for servers: direct messages only").
- The unread mark is from Discord's own read state **[K]**: a chat shows 1 when it has a newer message than you
  read there (or its count of mentions), not a count of messages. EChat never tells Discord what you have read:
  opening a chat clears the mark in EChat only, and your friends see no "read".
- A direct message arrives as it is written. A message in a server may not arrive live in every channel **[K]**
  (Discord's own app asks for it per server; EChat doesn't): it shows as an unread mark, and the chat has it when
  you open it.
- A channel you may not write in isn't known beforehand: sending to it says "Discord: you may not post in this
  channel" and the chat turns read only.

**What EChat does and doesn't do on your account.** It only reads until you send something yourself: it sends
nothing by itself. It shows no typing sign, tells Discord nothing about reading, doesn't join, leave or change
anything, and connects as "invisible" **[K]**, so your friends don't see you online. It is slow on purpose:
at least a second between its requests to Discord, and no more than thirty a minute, a chat's history only when
you open it, never every chat's at the start; when Discord says to wait, it waits. If Discord keeps refusing a
session, EChat stops after three tries and says so, rather than asking again.

**If something doesn't work**

| What it says | What to do |
|---|---|
| A password won't do: EChat needs the token | you typed an e-mail address or a password; EChat takes the account's token only |
| That does not look like an account token | the token is one long line without spaces; copy it again |
| Discord did not accept that token | it was changed or the account ended: get a new one, or use a bot |
| Discord wants a check (code, captcha or unusual login) EChat can't do. Do it on discord.com, then sign in again. | do it in Discord's own app or on discord.com, wait a while, then switch Discord off and on in Settings |
| Discord refused EChat's connection for this account. Its client protocol may have changed. | EChat's way of connecting as an account no longer matches Discord's: use a bot, and report it |
| Discord: you may not post in this channel | the server's roles don't let you write there |
| Online: N chats don't fit and are left out | EChat's list is full: see What you see above |

## Signal

EChat can show your Signal chats beside the others. It does not sign up a phone number of its own: it is a
**linked device** of your phone's Signal, like Signal on a computer, and it reaches Signal through your own
**Gateway**, the small program that runs on a Raspberry Pi or a Linux box in your home network and talks to
Signal for it. Nothing about Signal is kept on the Atari but the Gateway's address and the pairing secret. The
service is off until you switch it on.

EChat is an unofficial program, not made or approved by Signal. Using it is subject to Signal's own Terms of Service; read the current terms at signal.org/legal/#terms-of-service, and use a spare account first if unsure.

### What you need

- A Gateway, **version 2.12 or later**, with its Signal part installed and running ([The Gateway](#the-gateway)).
- The Gateway's **pairing secret**: 16 letters and digits (shown as `ABCD-EFGH-JKMN-PQRS`), **shown once when the
  Gateway was installed**. It proves to the Gateway that this Atari is yours, and the Gateway proves itself to the
  Atari with it; it is never sent over the network.
- Your phone, with Signal, for the one scan.

### Connecting EChat to the Gateway

1. Check **Signal** in **Options > Settings... > Services**.
2. EChat asks for the Gateway's address (the alert "Signal needs your Gateway's address: its host, or host:port
   (8880 if no port)." with **Settings...**, which opens the Signal page: [The Signal page](#the-signal-page)).
3. Then a "Sign in to Signal" box asks for **the Gateway's pairing secret (shown once when the Gateway was
   installed)**, in a **Secret** field that shows stars. Enter it and choose **Sign in** (Return). EChat keeps it
   encrypted next to the program, never in `ECHAT.INF` and never in the log. A secret the Gateway does not accept
   is asked for again with "The Gateway does not accept that secret"; one that is not 16 letters and digits, with
   "That is not a pairing secret: 16 letters and digits".

### Linking by QR code (once)

A box "Link EChat to Signal" shows a QR code:

1. On your phone open Signal, then **Settings > Linked devices**.
2. Choose **Link new device** and scan the code on the screen.

The code is renewed while the box is open ("A new code in 0:42" counts the time left); it is redrawn in
place, so you can scan whichever is there. When the phone has scanned it the box closes and the chats come.
EChat appears in the phone's Linked devices as "EChat". **Cancel** closes the box and leaves Signal not signed
in; **Options > Account...** shows a new code later.

### What you see

Signal's chats are a flat list, newest first, as Telegram's are, with the unread count on each row and on Signal's
square in the rail ([Several services in one window](#two-or-more-services)). People and groups are chats; a group
you may not write in is read only. A message shows its sender in a group, a **reply** shows the message it answers,
and a photo is shown as a photo ([Photos](#photos)); other attachments are named in square brackets.

On an ST or STE the Gateway makes each photo ready for the screen's own colors, as the pens EChat can draw at once
(a 68000 could not decode a JPEG in any useful time); on a Falcon, a TT or a faster machine it sends a JPEG and EChat
makes it ready itself. A Gateway installed without its picture tool cannot do this for an ST or STE: the photo's box then says
"Pictures for this screen are not available". A photo made for the screen cannot be saved as a picture file
(**Save photo as...** says "Can't save: made for this screen").

### Writing

Type in the reply line; Return sends. **Reply**, and **File > Send photo...** (JPEG or PNG), work as in Telegram.
Signal's limits are the Gateway's: a message is at most 2000 bytes, and a photo to send up to the size the Gateway
announces (1 MB for Signal for now).

### Staying linked

Signal drops a linked device whose phone has not been in touch for 30 days. The Gateway warns from 7 days: the
status bar says "The phone was not opened for N days", and from 25 days an alert says so; open Signal on the
phone and it clears. If EChat is unlinked (on the phone, or by the Gateway) an alert offers **Link** to show a
code again.

**Options > Account...** (signed in) asks "Sign out of Signal?": the Gateway forgets the account and its messages;
EChat stays in the phone's Linked devices list until you remove it there.

### If something doesn't work

| What it says | What to do |
|---|---|
| The Gateway does not answer. Is it running, and is its address right? | check the address in Settings > Signal and that the Gateway runs; EChat tries again by itself |
| The Gateway does not accept that secret | type the pairing secret again, exactly as it was shown |
| The Gateway has locked this address out for a while. | too many wrong secrets: wait a few minutes |
| This Gateway speaks another version of the Signal protocol. Update it or EChat. | update the Gateway or EChat |
| The code ran out before it was scanned. | **New code**, and scan it within the minute |
| The phone refused to link EChat. | **New code** and accept on the phone |
| The phone has too many linked devices | remove one in Signal, Settings > Linked devices, then **New code** |
| EChat was unlinked from Signal (on the phone or by the Gateway). Link again? | **Link** for a new code |
| The phone has not been opened for N days | open Signal on the phone |
| No Gateway address (status), or "Signal needs your Gateway's address" | give the Gateway's address in Settings > Signal |
| That is not an address | the address is a host name or number, with :port if it is not 8880 |
| Signal is switched off. Check it under Services, press OK, then try again. | check Signal under Services, then try the button again |
| The Gateway does not know that secret | the Gateway has no such secret: type it again, or install the Gateway again for a new one |
| Offline: the Gateway is not answering, trying again | the Gateway is off or out of reach; EChat tries again by itself |
| The link to the Gateway was lost: the last message may not have been sent. | look in the chat whether it arrived before you send it again |
| The Gateway did not confirm the message. It may or may not have been sent. | the same: look before sending again |
| The Gateway refused that. / This Gateway does not serve Signal. | the Gateway is another kind, or has no Signal part: update it or install its Signal part |
| Linking to Signal failed. Get a new code? | **New code** |
| Phone seen again (status) | the phone's silence is over; nothing to do |

`ECHAT.INF` holds `SIGNAL=1` in `[SERVICES]` and, in `[SIGNAL]`, `SERVER=host:port`, the Gateway's address.

## Hebrew

EChat shows and types Hebrew as every AERA program does.

- **Reading:** Telegram's Hebrew is shown in the Atari's Hebrew
  characters, and every line goes through the family's bidi: a Hebrew
  message, a chat's name or a preview reads right to left, with English
  and numbers in it the right way round.
- **Typing:** **F10** switches the Hebrew keyboard (SI-1452) on and off,
  in the window and in every dialog. While it is on, the family's Hebrew
  badge shows at the right of the chat's heading (in a dialog, of its
  title band). It is always off at the start.
- **Options > Font...** opens the family's Font dialog: Family, Style and
  Size, from the system font and the GDOS fonts under NVDI. Its Type line
  says where a font's Hebrew comes from; a font without Hebrew letters
  takes them from the system font. The font is for the chat list, the
  chat and the reply line; menus, dialogs and alerts keep the system
  font. EChat keeps the font list it found in `ECHAT.FNT`.

## Keys

| Key | What it does |
|---|---|
| Return | send what you typed; with the list's frame on a chat, open that chat |
| Shift+Return | a new line in the message |
| Tab, Shift+Tab | the keys to the chat list and back to the reply line |
| Insert | the menu of the framed chat (else the open one): Open, Mark as read, Mute, Pin to top, Delete chat, Leave |
| Shift+^S | hide or show the chat list (View > Hide chat list) |
| ^T | send a photo (File > Send photo...) |
| ^S | save the viewer's photo (File > Save photo as...); with no photo open, nothing |
| Up, Down | scroll the chat a line; with Shift, a page; with the keys in the list, move its frame |
| Left, Right (the viewer) | the photo before or after |
| Clr/Home | the chat's top; with Shift, its end |
| Left, Right | move in the reply line; with Shift, to its start or end; with Control, a word |
| Backspace, Delete | delete in the reply line |
| Shift+Delete | empty the reply line |
| ^R | reply to their newest message (Chat > Reply) |
| ^M | mark the open chat as read (Chat > Mark as read) |
| Shift+^F | Chat > Find people and groups... |
| Esc | stop what the service is doing and the photos; drop the reply while the line is empty; give the keys back from the list; close the photo viewer. It never empties the reply line (Shift+Delete does) |
| Undo | stop what the service is doing and the photos |
| ^C ^X ^V | copy, cut, paste in the reply line |
| F10 | the Hebrew keyboard, on and off |
| ^, | Settings |
| Help | this guide |
| ^U | close the window in front (File > Close window): the photo viewer; the chat's window quits |
| ^Q | quit |
| ^W | the next of EChat's windows, the chat's and the photo viewer's, in turn (File > Next window) |

**Help > EChat help** opens this guide, as the Help key does. **Help >
Keys...** shows the main keys in the family's Keys box; OK, Return,
Esc or Undo closes it. The right mouse button opens a chat's menu in the list
and a message's menu in the chat.

## How your chats are kept

EChat keeps no copy of your chats or messages on the disk: the chat list
and each chat's messages come from the service every time. What it does
keep, next to `ECHAT.PRG`:

| File | What it holds |
|---|---|
| `ECHAT.INF` | the settings ([Settings](#settings)) |
| `ECHAT.KEY` | the key that encrypts the `.DAT` files, made at the first start |
| `TGKEY1.DAT` ... `TGKEY5.DAT` | Telegram's key for each data center EChat has used, and whether this Atari is signed in there |
| `TGAPI.DAT` | your API ID and API hash (Settings > Telegram) |
| `TGHOME.DAT` | which of Telegram's data centers holds your account |
| `TGSTATE.DAT` | how far EChat has read Telegram's updates, so that what came while it was away comes in at the next start |
| `NEAR.DAT` | PIC.OVL's table of the screen's nearest colors |
| `ECHAT.FNT` | the fonts the Font dialog found |
| `ECHAT.LOG` | the connections and the steps through the quit, written as they happen, with Options > Write a log checked |
| `CRASH.LOG` | what happened, should EChat crash |

EChat writes these names in lower case (`echat.inf`, `tgkey1.dat`), as
every program of the family does: on a drive of MiNT's that tells the
cases apart (ext2), a program asking for `echat.inf` doesn't find
`ECHAT.INF`. TOS's drives take a name in either case. After an EChat
that wrote them in capitals, on such a drive, start afresh: delete the
folder and install the new release.

The `.DAT` files of a service are **encrypted** with `ECHAT.KEY`: a copy
of them without that file is no use to anyone. Keep `ECHAT.KEY` to
yourself, and don't give the folder away. Delete `ECHAT.KEY` (or the
`TGKEY` files) and EChat makes a new key with Telegram and asks you to
sign in again.

## When something goes wrong

### Alerts at the start

- **"EChat needs TLS.OVL 1.28 or later beside ECHAT.PRG: copy it from
  EChat's release."** TLS.OVL is missing, or older than 1.28. Copy the
  one from EChat's package next to `ECHAT.PRG`. Meanwhile EChat is
  "Offline".
- **"TLS.OVL is damaged: copy it again from the release"**, or
  **"TLS.OVL 1.27 doesn't suit this program: take the one from its
  release"**: as above.
- **"a Direct connection needs a 68020 or better (a TT, a Falcon): use
  the Gateway"**: EChat was started on an ST or STE. It can't connect
  there yet ([The Gateway](#the-gateway)).
- **"EChat needs a screen 640 pixels wide: ST medium or high, or a TT or
  Falcon mode."**: change the screen mode on the desktop first.
- **"EChat hasn't the memory it needs to start."**, **"EChat can't open
  its window: the AES has no more."** or **"EChat can't open its screen:
  the VDI has no memory for it."**: close a program or a window, or
  remove an accessory, then start EChat again.
- **"ECHAT.PRG is for the ST, TT and Falcon. On the FireBee, install
  EChat's FireBee package."**: EChat was started on a FireBee, which it
  doesn't run on yet.
- **"No network software (STinG or MiNTnet) is running, so Telegram
  can't connect. Start it, then switch the service on again."**: shown
  once per session, with the name of the service you switched on (Discord
  or Signal say their own name). Start STinG or MiNTnet, then switch the
  service on again. The status bar says "Offline: no
  TCP/IP stack" meanwhile.
- **"EChat crashed last time ... What happened is in CRASH.LOG, next to
  ECHAT.PRG."** with **Show** and **OK**: Show shows the log. Please send
  it in with a report of what you did.

### Stuck on "Connecting to Telegram..."

If the status bar stays on "Connecting to Telegram..." or says
"Offline: trying again in ...", check **Options > Write a log**, quit, start
EChat again, wait a minute and look in `ECHAT.LOG`:

- "the stack couldn't open ...": STinG or MiNTnet has no route out:
  check its setup (a ping from the Atari).
- "closed: Telegram's data center doesn't answer (... nothing came
  back ...)": the line opened but nothing came back on port 443, as where
  a router or a proxy holds it: try `TRANSPORT=http` in `[TELEGRAM]` of
  [ECHAT.INF](#echatinf).
- "what came isn't Telegram's: it starts ...": something on the way (a
  proxy, a captive page, a router's or a provider's filter on port 443)
  answered instead. EChat then uses `TRANSPORT=http` by itself until it
  quits ("HTTP on port 80 from now on"); put it in
  [ECHAT.INF](#echatinf) to start that way.
- "our clock is off by ... s: Telegram's taken": the Atari's clock (or
  `TZ`) doesn't give UTC; EChat goes by Telegram's time and carries on.
  Messages' times show right once the clock and `TZ` are set.
- "key exchange 1/4" with no "2/4" after it: the data center didn't take
  the first step: send the log in with a report.

### Telegram's alerts

Telegram's alerts start with "Telegram:". Most say what went wrong and
what to do. When the connection is lost, the alert says why once, and
the status bar says "Offline: trying again in 1 s", then "Connecting to
Telegram...": EChat connects again by itself, waiting longer after each
try (up to a minute), and goes on where it was, signed in. To try at
once, uncheck Telegram in Settings > Services, press OK, then check it
again (or start EChat again).

- **"Telegram: signing in needs your own API ID and API hash: get them
  at my.telegram.org > API development tools and type them in Settings
  > Telegram."** with **Settings...** and **OK**: see
  [Your API ID and API hash](#your-api-id-and-api-hash-once). Telegram
  stays "Online" but can't sign in until they are set.
- **"The API ID and hash couldn't be kept: ECHAT.KEY can't be written.
  They are used until EChat quits. Check that the disk isn't locked or
  full."**: EChat's folder is write-protected or full; EChat never keeps
  them unencrypted.
- **"Telegram: Telegram's data center doesn't answer."**, **"Telegram:
  the connection closed."**, **"Telegram: Telegram closed the
  connection."** or **"Telegram: Telegram stopped answering."**: check
  the network stack and the internet connection. If TCP doesn't get
  through where you are, try `TRANSPORT=http`
  ([Direct connection](#direct-connection)).
- **"Telegram: Telegram's web transport refused the request."**: the HTTP
  transport was refused; use TCP (take `TRANSPORT=http` out).
- **"Telegram: Telegram's transport error ..."** with a number: Telegram
  refused the connection. Switch Telegram off and on. (When Telegram no
  longer knows a kept key, EChat makes a new one by itself, with no
  alert.)
- **"Telegram: there isn't the memory for the connection."**: free some
  memory and switch Telegram off and on.
- Alerts about the key, such as **"Telegram: the DC offered none of the
  keys EChat knows."** or **"Telegram: pq would not factor."**: the
  key couldn't be made. Switch Telegram off and on to try again; if it
  keeps happening, write a log and report it.
- **"Telegram: an answer EChat can't read."**, **"Telegram: a chat list
  EChat can't read."**, **"Telegram: messages EChat can't read."**,
  **"Telegram: a packed answer EChat can't unpack."** or **"Telegram: an
  answer to signing in that EChat doesn't know."**: Telegram sent
  something this version doesn't understand. Report it, with the log.

While signing in:

| Alert | What to do |
|---|---|
| Telegram: that phone number isn't valid. | type it again, with its country code |
| Telegram: that code isn't right. | type the code again |
| Telegram: the code has expired: ask for a new one. | give the number again for a new code |
| Telegram: that phone number is banned. | Telegram won't sign this number in |
| Telegram: that name isn't accepted. | give another first name |
| Telegram: that password isn't right. | type the password again (it is checked again from the start) |
| Telegram: the check took too long: please type the password again | type it again |
| Telegram: the password couldn't be checked (...). | type it again; if it repeats, report it |
| Telegram: this account's password uses a method EChat doesn't know. | the account can't be signed in here yet |
| Telegram: this EChat's api_id isn't accepted. | check the API ID and API hash in Settings > Telegram |

### Other alerts

- **"No help viewer is running: install EHypView or ST-Guide as an
  accessory."** (under MiNT or MagiC: **"No help viewer found. Install
  EHypView and run it once: then it starts by itself when needed."**):
  the Help key found no viewer for this guide. **Keys** shows EChat's keys
  instead.
- **"Not enough memory for the settings."**: close something and open
  Settings again.
- **"Signal isn't connected yet. Account opens once it is."** (with the
  reason under it where there is one; it names the service): **Options >
  Account...** was chosen before the service is online. Wait for "Online"
  in the status bar, or follow the reason.
- **"EChat can't open links. It goes to: ..."** with **Copy link** and
  **OK**: a click on a web address; Copy link puts it on the clipboard
  ([Links](#links)).

### Notices

Short notices show in gray at the top right of the chat for a few
seconds: "Copied to the clipboard.", "Couldn't write the clipboard.",
"Only the start fits", "Pick a chat first", "Only its admins post" (in a
channel you only read), "Not sent", "Sending comes
later", "Not marked as read", "Not muted", "Not pinned", "Sending the
photo...", "Photo saved", "The photo can't be asked for now", and why
a photo didn't come (see [Photos](#photos)).

## Limits

EChat is being built. What it doesn't do yet:

- **Through the Gateway**, and so on an ST or STE: later.
- **Discord** is a bot account by default: only the servers it is invited to, and no one's private
  messages. Your own account ([Using your own account](#using-your-own-account)) is prepared but untried on a
  real one. Threads and forum channels, and changing or deleting what you sent,
  are still to come ([Discord](#discord)).
- **Stickers, voice messages, videos and files** are only named ("[Voice
  message]"): they can't be played, shown or saved. The chat list shows
  "[Attachment]" for them.
- **The chat list** holds up to 500 chats; older ones past that aren't
  asked for.
- **Two-step verification** isn't done on the Gateway yet.
- **Emoji** and scripts the Atari's fonts don't have show as "?".
- A **desk accessory**: not yet.

## Terms of service

Each service has its own terms, and they are the service's to write and to change. EChat doesn't repeat or
summarize them, so they can't go out of date here: read the current ones.

- **Telegram:** EChat is an unofficial program, not made or approved by Telegram. Using it is subject to Telegram's own Terms of Service; read the current terms at telegram.org/tos, and use a spare account first if unsure.
- **Discord:** EChat is an unofficial program, not made or approved by Discord. Using it is subject to Discord's own Terms of Service; read the current terms at discord.com/terms, and use a spare account first if unsure.
- **Signal:** EChat is an unofficial program, not made or approved by Signal. Using it is subject to Signal's own Terms of Service; read the current terms at signal.org/legal/#terms-of-service, and use a spare account first if unsure.

## About EChat

EChat is made by AERA | Erez Yaary, free software under the GNU GPL,
version 2 or later: github.com/whomper/EChat. Telegram's part is an
unofficial client that uses Telegram's API. Its secure parts are
BearSSL's (MIT), in TLS.OVL; its photos are decoded by ChaN's TJpgDec;
Telegram's schema is TDLib's (Boost Software License). It belongs to the
AERA family of Atari programs (ECal, EContact, EMail, EFTP, EHypView,
ClaudeST, EWeb) and looks and works as they do.

**EChat > About EChat...** shows the version, "Chats on your Atari",
how EChat is connected (the network stack, Direct, and "online" with a
connection open, else "ready"),
how many chats are in the list, and the memory; and, in its small print,
each service's own line.
