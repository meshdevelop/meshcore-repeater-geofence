# MeshCore Simple Repeater Packet Filter

## Overview

The filter can selectively block forwarded packets based on:

* Hop count
* Per-packet-type rate limits
* Per-origin advert window (each node's advert at most once per N hours)
* Minimum SNR of a received flood
* Blocked path prefixes (isolate one upstream repeater)
* Minimum path hash size
* Name of a group channel
* Sender name or message text of a group text (block, throttle, or dose),
  with allow exceptions for senders that must always get through
* Malformed group text messages
* Packet type

A **dry-run** mode counts every drop but still forwards, so a setting can be
sized before it is enforced. Every drop also adds the packet's estimated
time-on-air to a **saved airtime** counter.

The filter is **disabled by default**.

Direct-routed packets bypass the filter. Priority packets involving known ACL contacts are also exempt.

Configuration and statistics are kept apart. Every `filter <setting>` command
shows and changes a setting; every `filter stats <topic>` command reports what
that setting actually dropped. See [Statistics](#statistics).

---

# Command Overview

| Command | Purpose |
| ------- | ------- |
| `filter` | Status and the drop totals per reason |
| `filter help` | List every subcommand |
| `filter on` / `filter off` | Enable or disable filtering |
| `filter reset` | Restore all settings to their defaults |
| `filter dryrun` | Current dry-run state |
| `filter dryrun on` / `filter dryrun off` | Count drops without dropping (see [Dry-run](#dry-run)) |
| `filter types` | List the packet type IDs |
| `filter count` | Hop and rate drops per packet type |
| `filter hops` | Current hop limits |
| `filter hops <type> <max_hops>` | Set a hop limit |
| `filter rate` | Current rate limits (incl. soft cutoff) |
| `filter rate <type> <limit> <secs> [soft]` | Set a rate limit (optional soft cutoff) |
| `filter channel list` | Blocked channels |
| `filter channel add [hash]` / `filter channel remove` | Block or unblock a channel (by key, or by hash byte only) |
| `filter hash` | Current minimum path hash size |
| `filter hash <bytes>` | Set the minimum path hash size |
| `filter malformed` | Current malformed scan state |
| `filter malformed on` / `filter malformed off` | Enable or disable the malformed scan |
| `filter advert` | Current per-origin advert window and cache fill |
| `filter advert <hours>` | Set the window (0-720 h; 0 = off) |
| `filter advert clear` | Forget every remembered advert origin |
| `filter snr` | Current minimum SNR and its drops |
| `filter snr <dB>` / `filter snr off` | Do not relay floods heard below this SNR (-30 to 20 dB; see [Minimum SNR](#minimum-snr)) |
| `filter path list` | Blocked path prefixes |
| `filter path add <hex>` / `filter path remove <hex>` | Block or unblock a path prefix |
| `filter sender list` | Sender rules, in evaluation order |
| `filter sender add <name> [secs] [prob]` | Block, throttle or dose a sender (see [Sender and text rules](#sender-and-text-rules)) |
| `filter sender remove <name>` | Remove a sender rule |
| `filter text list` / `filter text add <pattern> [secs] [prob]` / `filter text remove <pattern>` | The same for message text |
| `filter watch list` | Channels the rules can read (Public plus the watch list) |
| `filter watch add <#name>` / `filter watch remove <#name>` | Add or remove a channel the rules read |
| `filter watch add <name> <hex key>` | Add a private channel by its key (see [Private channels](#private-channels)) |
| `filter allow list` | Allow exceptions |
| `filter allow add <sender> [channel]` / `filter allow remove <sender> [channel]` | Let a sender past the sender/text rules (see [Allow exceptions](#allow-exceptions)) |
| `filter age` | Current message age limit and its drops |
| `filter age <minutes>` / `filter age off` | Drop group texts stamped more than this far in the past or future (1-10080 min; see [Message age limit](#message-age-limit)) |
| `filter stats <topic>` | Drops for one topic, in detail |

The same list is available on the device:

```text
filter help
> filter [help|on|off|reset|dryrun|types|count|stats|hops|rate|channel|hash|malformed|advert|path|sender|text|watch|allow|age|snr]
```

Commands that change a setting reply `> Filter: OK` unless noted otherwise.

---

# Enabling the Filter

Display the current status:

```text
filter
> Filter on: Blocked [ Hops: 326 | Rate: 0 | Channel: 0 | Hash: 8097 | Malformed: 0 ]
```

Enable filtering:

```text
filter on
> Filter: on
```

Disable filtering:

```text
filter off
> Filter: off
```

Reset all settings to their defaults:

```text
filter reset
> Filter: preferences reset
```

This resets the settings, not the counters. Statistics are cleared by
`clear stats` and on reboot.

## Dry-run

Not sure a limit is right? Turn on dry-run: every rule is evaluated and every
drop is **counted exactly as it would be**, but the packet is still forwarded.

```text
filter dryrun on
> Filter: dry-run on
```

While it is on, the status line carries a marker so the counters are not
mistaken for real drops:

```text
filter
> Filter on: Blocked [ Hops: 3 | Rate: 12 | Channel: 1 | Hash: 0 | Malformed: 2 ] (dry-run)
```

Watch `filter stats <topic>` and `filter stats air` until the numbers look
right, then switch it off to enforce:

```text
filter dryrun off
> Filter: dry-run off
```

Dry-run is persisted like every other setting, so a repeater left in dry-run
stays in dry-run across a reboot. Default: `off`.

---

# Packet Types

Display the supported packet types:

```text
filter types
```

| ID | Type      |
| -- | --------- |
| 00 | REQ       |
| 01 | RESPONSE  |
| 02 | TXT_MSG   |
| 03 | ACK       |
| 04 | ADVERT    |
| 05 | GRP_TXT   |
| 06 | GRP_DATA  |
| 07 | ANON_REQ  |
| 08 | PATH      |
| 09 | TRACE     |
| 10 | MULTIPART |
| 11 | CONTROL   |

---

# Hop Count Filtering

Display current limits:

```text
filter hops
[TYPE: MAX_HOPS]
00: 8
01: 8
02: 8
03: 8
04: 8
05: 32
06: 8
07: 8
08: 8
09: 8
10: 8
11: 8
```

Set the maximum hop count for a packet type:

```text
filter hops <type> <max_hops>
```

Example:

```text
filter hops 05 16
> Filter: OK
```

A flood packet that already carries `max_hops` hops is not relayed, so the
copies this repeater sends carry at most `max_hops`. Hops are counted as path
entries, whatever the path hash size (a 3-hop path of 2-byte hashes is 3
hops). `0` stops the type entirely. The type and the count must be whole
numbers: anything else, `GRP_TXT` for example, is refused.

The drops this limit caused are reported by `filter stats hops`.

Default limits:

| Packet Type | Max Hops |
| ----------- | -------- |
| REQ         | 8        |
| RESPONSE    | 8        |
| TXT_MSG     | 8        |
| ACK         | 8        |
| ADVERT      | 8        |
| GRP_TXT     | 32       |
| GRP_DATA    | 8        |
| ANON_REQ    | 8        |
| PATH        | 8        |
| TRACE       | 8        |
| MULTIPART   | 8        |
| CONTROL     | 8        |

---

# Rate Limiting

Display current configuration:

```text
filter rate
[TYPE: LIMIT,SECS,SOFT]
00: 5,60,0
01: 5,60,0
02: 20,60,0
03: 5,60,0
04: 10,60,0
05: 20,60,0
06: 5,60,0
07: 5,60,0
08: 5,60,0
09: 5,60,0
10: 5,60,0
11: 5,60,0
```

The third column is the **soft cutoff** (see below); `0` means it is off.

Configure a rate limit:

```text
filter rate <type> <limit> <seconds> [soft]
```

Example:

```text
filter rate 05 20 60
> Filter: OK
```

The drops this limit caused are reported by `filter stats rate`.

This allows up to **20 Group Text packets every 60 seconds**.

Setting the limit to **0** disables rate limiting for that packet type.

All arguments must be whole numbers. Do not use a window of `0` seconds: it
restarts on every packet, so the limit never applies. Set the limit to `0`
instead to turn rate limiting off. A window longer than `2147483647` seconds
is stored as `2147483647`.

Group Text (type 05) is counted last: after the channel block list, the
malformed scan, the age limit and the sender/text rules. Traffic those already
drop never uses up the group-text budget that the remaining channels share.

## Soft cutoff

By default a rate limit is a hard cutoff: once a type reaches its limit inside
the window, every further packet of that type is dropped until the window rolls.
That closes the door abruptly and takes legitimate traffic down with the abuse.

The optional `[soft]` argument turns the drop into a gradual ramp. Below `soft`
every packet is forwarded; between `soft` and the hard `limit` the forward
probability falls linearly to zero; at or above `limit` nothing is forwarded.

```text
filter rate 05 20 60 15
> Filter: OK
```

Group Text now forwards normally up to 15 per minute, then tapers off, reaching
a full stop at 20. `soft` must be **less than** `limit`; `0` (the default) keeps
the hard cutoff. The setting is per packet type and is stored in `/filter_prefs`
like the rest of the rate configuration.

Default limits:

| Packet Type | Limit     |
| ----------- | --------- |
| REQ         | 5 / 60 s  |
| RESPONSE    | 5 / 60 s  |
| TXT_MSG     | 20 / 60 s |
| ACK         | 5 / 60 s  |
| ADVERT      | 10 / 60 s |
| GRP_TXT     | 20 / 60 s |
| GRP_DATA    | 5 / 60 s  |
| ANON_REQ    | 5 / 60 s  |
| PATH        | 5 / 60 s  |
| TRACE       | 5 / 60 s  |
| MULTIPART   | 5 / 60 s  |
| CONTROL     | 5 / 60 s  |

---

# Per-Origin Advert Window

The per-type rate limit caps the *total* advert budget, so a node that
re-advertises every few minutes eats the budget and legitimate nodes get
dropped with it. The advert window works per node instead: **each origin's
flood advert is forwarded at most once every N hours**. It still passes each
node's advert once per window, so every node stays reachable through this
repeater.

Display the current window:

```text
filter advert
> Filter: advert origin window 0h (cache 0/2048)
```

Set the window:

```text
filter advert <hours>
```

Example:

```text
filter advert 48
> Filter: OK
```

Each origin is now re-flooded at most once every 48 hours. Allowed values are
`0` to `720` hours (30 days); `0` or `off` turns the window off, and changing it
forgets every remembered origin. Origins are keyed on the advert's full
32-byte public key.

The memory used is fixed (4 KB) however many nodes advertise: the window is
cut into 8 time slices, and each slice remembers the origins that passed in it
as a compact bit pattern rather than a list. Consequences:

* A repeat inside the window is always caught, also with thousands of nodes.
* An origin is held back for at least the window and at most one slice (1/7
  of the window) longer.
* Rarely a node that never passed looks like one that did, and its advert is
  held back until the slices responsible age out. The cache is sized for
  2048 origins per window, where that happens to about 2 adverts in 100;
  beyond it the share rises gradually.
* `cache` counts the origins remembered in the current window.

The cache lives in RAM, so after a reboot every origin gets one free pass.

Forget every remembered origin without changing the window:

```text
filter advert clear
> Filter: advert cache cleared
```

The window runs *before* the per-type advert rate limit, so a repeat advert
never consumes the budget of a legitimate one. An origin's window only starts
when its advert is actually relayed: an advert the rate limit dropped is not
held back for the rest of the window as well. Drops are reported by
`filter stats advert`.

Default:

```text
0 (off)
```

---

# Minimum SNR

A flood heard very faintly usually comes from far away, where other repeaters
are closer to it and relay it anyway. With a minimum SNR set, the repeater
does not relay a flood it heard below that signal-to-noise ratio:

```text
filter snr
> Filter: min SNR off
filter snr -7.5
> Filter: OK
```

Values run from `-30` to `20` dB, in the radio's quarter-dB steps (`-7`,
`-7.5`, `-7.25`); `off` turns the check off. Direct-routed packets and
priority packets of ACL contacts are never affected. Drops are reported by
`filter stats snr`.

Set it with care: a repeater at the edge of the mesh may be the *only* one
that hears a weak node. Try it in [dry-run](#dry-run) first.

Default:

```text
off
```

---

# Blocked Path Prefixes

Every flood packet carries the IDs of the repeaters that relayed it. When one
upstream repeater keeps injecting junk, block its ID prefix and everything that
travelled through it is dropped here, without needing the key to any channel.

List the blocked prefixes:

```text
filter path list
A1B2,C3
```

With nothing blocked the reply is `None`.

Block a prefix:

```text
filter path add <hex>
```

Example:

```text
filter path add a1b2
> Filter: path A1B2 added
```

A prefix is 2 to 8 hex digits (1 to 4 bytes), case-insensitive. Up to
**8 prefixes** can be blocked. A packet is dropped when **any** entry of its
path starts with a blocked prefix.

Unblock a prefix:

```text
filter path remove A1B2
> Filter: path A1B2 removed
```

Two things to know:

* A prefix is compared against one path entry at a time, aligned to the
  packet's path hash size (chosen by whoever sent the packet). `A1B2` is one
  2-byte ID: it matches an entry starting `A1B2`, never the two 1-byte entries
  `A1` then `B2`. A prefix **longer** than a 2- or 3-byte hash matches an entry
  equal to its first bytes, so a full repeater ID (`A1B2C3D4`) catches that
  repeater on 2-byte (`A1B2`) and 3-byte (`A1B2C3`) traffic.
* A longer prefix is never cut down to a **1-byte** entry: one byte is shared
  by about 1 in 256 repeaters, and a nearby one that happens to share it would
  be blocked too. To block 1-byte traffic through a repeater, add its 2-digit
  prefix (`A1`) as well, knowing it drops every repeater starting with `A1`;
  or drop 1-byte traffic altogether with `filter hash 2`.

Drops per prefix are reported by `filter stats path`.

---

# Sender and Text Rules

Group texts decrypt to `SenderName: message text`. A sender rule matches the
name, a text rule matches the message, and each rule either **blocks** every
match, **throttles** it (one match per N seconds slips past, the rest are
dropped), or **doses** it (the rule decides only a percentage of its matches).
This is the tool for one bot flooding a channel you would rather keep: slow it
down instead of muting the channel.

```text
filter sender add <name> [secs] [prob]
filter text add <pattern> [secs] [prob]
```

| Argument | Meaning |
| -------- | ------- |
| `name` | Sender name, exact and case-sensitive. End it with `*` for a prefix (`Bot*` matches `Bot1`, `BotXY`); a lone `*` matches every sender. Up to 15 characters. See also [Pattern syntax](#pattern-syntax). |
| `pattern` | Text to find anywhere in the message, case-sensitive. Start it with `^` to match only at the beginning, end it with `$` to match only at the end. No literal spaces (the CLI splits at them): write `\s` for a space. Up to 23 characters. See also [Pattern syntax](#pattern-syntax). |
| `secs` | `0` (default) blocks. `1`–`65535` throttles: one matching message per that many seconds passes, the excess is dropped. |
| `prob` | `1`–`100` (default `100`): the share of matches the rule decides. `50` drops half. `0` is rejected: remove the rule instead. |

Examples:

```text
filter sender add SpamBot            # drop everything SpamBot says
filter sender add Bob 60             # Bob gets one message a minute; the rest is dropped
filter sender add Bot* 0 50          # every Bot… name loses half its messages
filter text add ^BEACON              # drop messages that start with BEACON
filter text add RX_in_place 600      # at most one such report per 10 minutes
filter sender remove Bob
```

How the rules are applied:

* Sender rules are evaluated top to bottom, then text rules, on every group
  text the repeater can decrypt. **The first rule that decides drops the
  packet.** A rule that *steps aside* (a failed dosing roll, or a throttle pass
  within budget) leaves the decision to the next rule, so a throttled sender
  can still be caught by a later catch-all.
* A throttle window is not extended by over-rate messages: a sender pushing
  hard still gets exactly one pass per window. Throttle state lives in RAM, so
  the first match after a reboot is a free pass.
* Dosing rolls per received packet with the same random source as the soft
  cutoff; a retransmitted copy rolls again.
* Only **plain** group texts carry a `Sender: text` shape. Binary group data,
  adverts and everything else never match a sender or text rule.
* Up to **8 sender rules** and **8 text rules**. Adding a rule that already
  exists, or beyond the limit, fails.

## Pattern syntax

Beyond the forms above, a sender name or text pattern can use:

| Syntax | Meaning | Example |
| ------ | ------- | ------- |
| `[abc]` `[a-z]` `[^0-9]` | One character from the set (with `^`: not from it) | `Bot[0-9]` matches `Bot7` |
| `x{n}` `x{n,}` `x{n,m}` | The previous character or set exactly n, at least n, or n to m times (0-64) | `Bot[0-9]{2,4}` |
| `.{n,m}` | Any characters, counted (a `.` without a count is a plain dot) | `^BEACON.{0,6}#` |
| `a\|b` | Either alternative; each one follows the sender/text rules on its own | `^ping$\|^test$` |
| `$` at the end | Text must end here (text rules) | `!!!$` |
| `\s` | One whitespace character (space, tab, line break); also inside a set. The CLI splits commands on spaces, so this is the only way to match a space | `koop\snu`, `.{0,64}\s` (sender ending in a space) |
| `\c` | The character `c` literally (a `\` at the very end is a plain backslash) | `5\$`, `Bob\*` |

A pattern without `[`, `{`, `|`, `\` or `$` is matched exactly as before.
Matching is byte by byte, so a set holds plain ASCII characters, not
multi-byte emoji. Before `\s` existed, `\s` meant a plain `s`; a rule
written that way now matches whitespace instead. A pattern with broken syntax (`Bot[0-9`, `a{2`) is refused
with `> Filter: error bad <pattern> syntax`. The matcher works within a fixed
step budget, so no pattern can stall the repeater: one that runs out counts
as *no match* and the message is forwarded.

Names that end in a space look like an existing name and are a common way to
impersonate someone. To drop them, and the replies that mention them:

```text
filter sender add .{0,64}\s          # sender name ends in whitespace
filter text add @\[.{1,32}\s\]      # a mention like @[Name ] ...
```

## Allow exceptions

An allow exception lets a sender's messages past every sender and text rule,
for example a club station that must always get through a catch-all:

```text
filter allow add <sender> [channel]
filter allow remove <sender> [channel]
filter allow list
```

`sender` takes the same patterns as a sender rule. `channel` is `Public`, a
channel on the watch list (a private one by its name), or a `#name`; leave it
out (or write `any`) for every channel the rules read. Remove an exception
with the same channel it was added with.

```text
filter sender add *                  # nobody may talk ...
filter allow add PA1XYZ Public       # ... except PA1XYZ on Public
> Filter: allow PA1XYZ on Public added
filter allow list
PA1XYZ@Public
filter stats allow
PA1XYZ@Public: 14
```

An exception only skips the sender and text rules. The rate limit, the
message age limit and channel blocking still apply. Up to **8** exceptions;
like the rules they match the name *in the message*, not a verified identity.
`filter stats allow` counts every message from a sender an exception covers,
whether or not a rule would have dropped it.

## Which channels the rules can read

The rules only see traffic the repeater can decrypt. **Public** is always
readable. For a `#name` channel the key is derived from the name, exactly as
the companion apps do, so add it to the watch list and it becomes readable too:

```text
filter watch add #bots
> Filter: watch #bots added
filter watch list
Public (11),#bots (a3)
```

The name must start with `#`, since the key is derived from the whole name;
`filter watch add bots` is refused. A name without `#` is only accepted
together with a key (below).

Channels share a one-byte hash, so a watched channel may share it with another
watched channel or with Public. Every key with the packet's hash byte is tried
until one opens it, so each of them is read.

Up to **4** watched channels. A watched channel is *read*, not blocked; to block one use
`filter channel add`. A message on a watched channel is only decrypted when
at least one sender or text rule exists or the [message age limit](#message-age-limit)
is on, so the watch list costs nothing until you use it.

### Private channels

A private channel has a random key instead of one derived from a name. Add it
with that key, as 32 hex digits (128-bit) or 64 hex digits (256-bit), and a
name of your choice to refer to it:

```text
filter watch add ops 8b3387e9c5cdea6ac9e5edbaa115cd72
> Filter: watch ops added (private key)
filter watch list
Public (11),#bots (a3),ops (5f key)
```

The key is never shown again: not in the reply, the list or the statistics.
It is stored in `/filter_prefs` (like the companion apps store their channel
keys), so anyone with access to the repeater's admin CLI or its flash can read
the channel. Only add a key you are entitled to use, and remove it with
`filter watch remove ops`, which also wipes it from the file.

Drops per rule are reported by `filter stats sender` and `filter stats text`;
throttle passes are shown alongside.

---

# Channel Blocking

List blocked channels, with the channel hash byte the filter matches on:

```text
filter channel list
#bot (a3),#test (5c hash)
```

`hash` marks an entry added with `filter channel add hash` (see below).

With nothing blocked the reply is `None`. Drops per channel are reported by
`filter stats channel`.

Add a blocked channel:

```text
filter channel add <channel_name>
```

Examples:

```text
filter channel add #bot
> Filter: channel #bot added
```

The channel hash is one byte, so about one channel in 256 shares it with
`#bot`. A packet with a matching hash byte is therefore only dropped when its
MAC also checks out under the key of `#bot` (the key the apps derive from the
name). Other channels with the same hash byte are still forwarded.

A channel name starts with `#` (the key is derived from the whole name, `#`
included), or is `Public`. Any other name, `bots` or `public` for example,
would block a channel no app uses, so it is refused with
`> Filter: error channel is #name or Public`. A name is at most 31
characters, including the `#`; a longer one is refused with `Failed`.

Block on the hash byte alone, including every other channel that shares it:

```text
filter channel add hash <channel_name>
```

Example:

```text
filter channel add hash #test
> Filter: channel #test added (hash only)
```

Adding a channel that is already on the list switches it between the two
modes. Entries saved by older firmware load as key entries.

Remove a blocked channel:

```text
filter channel remove <channel_name>
```

Example:

```text
filter channel remove #test
> Filter: channel #test removed
```

Up to **16 channels** can be blocked.

Only **Group Text (GRP_TXT)** packets are affected.

---

# Minimum Path Hash Size

Display the current value:

```text
filter hash
> Filter: minimal 1 bytes path hash size
```

Configure the minimum path hash size:

```text
filter hash <bytes>
```

Allowed values:

```text
1
2
3
```

Example:

```text
filter hash 2
> Filter: OK
```

Packets containing fewer path hash bytes than configured are discarded.

Be careful with this one. Nodes flood with 1-byte path hashes by default, so a
minimum of `2` discards nearly all flood traffic rather than just the abusive
part. `filter stats hash` shows exactly that.

Default:

```text
1
```

---

# Malformed Group Message Filtering

Display the current setting:

```text
filter malformed
> Filter: malformed text scan off
```

Enable validation:

```text
filter malformed on
> Filter: malformed scan on
```

Disable validation:

```text
filter malformed off
> Filter: malformed scan off
```

When enabled, Group Text packets are checked for:

* Valid timestamp
* Timestamp within ±1 week
* Valid message structure
* Non-empty text
* Valid UTF-8 encoding

The ±1 week check is skipped while the repeater's clock has not been set (see
[Message age limit](#message-age-limit)); a zero timestamp is always rejected.
The malformed scan reads the Public channel only. A packet the Public key cannot
open (a private channel whose hash byte happens to equal Public's, `11`) is not
judged and passes.

Default:

```text
off
```

---

# Message Age Limit

Drops group texts whose timestamp is more than a set number of minutes away
from the repeater's clock, in either direction. Old messages that are replayed
or trickle in late are not repeated again, and neither are messages stamped
ahead of time (a spammer setting the date days into the future).

```text
filter age 60
> Filter: OK
filter age
> Message age: max 60m, dropped 0
filter age off
> Filter: OK
```

* Range **1-10080 minutes** (one week). `off` or `0` turns it off. Default: off.
* It checks the time the **sender** put in the message against the repeater's
  own clock. The same limit applies to stamps in the future: with
  `filter age 60` a message stamped more than an hour ahead is dropped too.
* Only channels the repeater can read are checked: **Public**, plus every
  channel on the [watch list](#which-channels-the-rules-can-read) (`#name` or
  private). Direct
  messages and other channels are encrypted with keys the repeater does not
  have, so their age cannot be read and they are never dropped by this.
* It works independently of `filter malformed`.

**The repeater's clock must be right.** A repeater without a battery-backed
clock or GPS starts at a default date after a reboot, until it is synced (for
example with `clock sync` from a companion app). While the clock reads earlier
than 2026, the age limit does nothing, and `filter age` shows
`(clock not set, inactive)`. A clock that is set but wrong makes the limit
wrong in the same way, so check `clock` before relying on it. A repeater that
cannot be synced by hand can take its time from the adverts it hears with
`clock mesh on` (see the CLI reference); that time is plausible, not
authoritative.

**Choose a margin for other people's clocks.** A phone or node whose clock runs
behind stamps its messages in the past, one whose clock runs ahead stamps them
in the future. With a tight limit either kind is dropped. Start generous (for example `filter age 60`), try it with
`filter dryrun on`, and check `filter stats age` before going lower.

---

# Statistics

Display filter status:

```text
filter
> Filter on: Blocked [ Hops: 3 | Rate: 12 | Channel: 1 | Hash: 0 | Malformed: 2 ]
```

Display per-packet-type statistics:

```text
filter count
[TYPE: HOPS, RATE]
00: 0, 0
01: 0, 0
02: 0, 0
03: 0, 0
04: 0, 0
05: 2, 10
06: 0, 0
07: 0, 0
08: 0, 0
09: 0, 0
10: 0, 0
11: 0, 0
```

Meaning:

* Packet Type 05 (Group Text)
* 2 packets blocked by hop limit
* 10 packets blocked by rate limiting

## Per-topic detail

`filter` answers *how much was dropped*; `filter stats <topic>` answers *why,
and against which setting*. Each topic gets its own reply, so it has room for
detail that would not fit on the summary line.

```text
filter stats
> filter stats [ hops | rate | channel | hash | malformed | top | advert | path | air | sender | text | allow | age | snr ]
```

An unknown topic returns that same list.

Until something has actually been dropped, each topic says so rather than
printing an empty table:

| Command | Reply when nothing was dropped |
| ------- | ------------------------------ |
| `filter stats hops` | `> Filter: no hop drops recorded` |
| `filter stats rate` | `> Filter: no rate drops recorded` |
| `filter stats hash` | `> Filter: no path hash drops recorded` |
| `filter stats malformed` | `> Filter: no malformed drops recorded` |
| `filter stats top` | `> Filter: no source drops recorded` |
| `filter stats channel` | `None`, when no channels are blocked |
| `filter stats advert` | `> Filter: advert origin limit off`, when the window is 0 |
| `filter stats path` | `None`, when no prefixes are blocked |
| `filter stats air` | `> Filter: no airtime saved yet` |
| `filter stats sender` / `filter stats text` | `None`, when no rule is set |
| `filter stats age` | `> Filter: message age limit off`, when no limit is set |
| `filter stats allow` | `None`, when no exception is set |
| `filter stats snr` | `> Filter: min SNR off`, when no minimum is set |

The counters live in RAM, so this is also what you see after a reboot or a
`clear stats`.

### hops and rate

Only the packet types that dropped something are listed, with the limit that
caused it in brackets:

```text
filter stats hops
[TYPE: DROPS(MAX)]
04: 326(8)
05: 8097(32)

filter stats rate
[TYPE: DROPS(LIMIT/SECS)]
02: 12(20/60)
```

Type 05 dropped 8097 packets against a hop limit of 32; type 02 dropped 12
against a limit of 20 per 60 seconds. That is the whole question — *is this
limit doing work, and is it set right* — in one line.

### hash

```text
filter stats hash
> Blocked 8097 [1B:8097 2B:0 3B:0]
  Top types: 04:5012 05:2100 02:985
```

The split is the path hash size the dropped packets carried. A large `1B`
figure against a minimum of 2 means the setting is rejecting ordinary traffic
rather than abuse — nodes flood with 1-byte path hashes by default.

### channel

```text
filter stats channel
#bot (a3): 412, #test (5c): 0
```

### malformed

```text
filter stats malformed
> Blocked 12 [ short:1 time:8 empty:0 utf8:3 ]
```

The reasons match the checks in order: payload too short, timestamp zero or
outside the one-week window, plain-text message with no text, and text that is
not valid UTF-8.

### top

```text
filter stats top
> Top drops: a3:412 5c:288 11:190
```

The source identities responsible for the most drops, worst first. The value on
the left is the 1-byte identity hash, which is all a packet carries, so distinct
nodes sharing a leading byte are counted together — treat it as a lead, not as
proof of which node is responsible.

Sources can only be attributed where the payload carries an identity: adverts,
and REQ, RESPONSE, TXT\_MSG, ANON\_REQ and PATH packets. ACK and TRACE hold no
identity and group traffic is encrypted, so those drops appear only in the
totals.

### advert

```text
filter stats advert
> Advert origins: window 48h, dropped 132, cache 87/2048
```

The window in force, the adverts dropped because their origin had already
passed inside it, and how many origins the cache remembers against the number
it is sized for (more still work; see [Per-Origin Advert Window](#per-origin-advert-window)).

### snr

```text
filter stats snr
> Min SNR: -7.5dB, dropped 204
```

### age

```text
filter stats age
> Message age: max 60m, dropped 37
```

The limit in force and the group texts it dropped. While the clock is not set
the line ends in `(clock not set, inactive)`.

### path

```text
filter stats path
A1B2: 412, C3: 0
```

Drops per blocked prefix, so you can tell which entry is doing the work.

### sender and text

```text
filter sender list
Bob throttle 60s,Bot* block 50%,SpamBot block

filter stats sender
Bob: 12 (pass 3), Bot*: 40, SpamBot: 5
```

The setting view shows each rule's mode; the stats view shows the drops it
caused and, for a throttle, how many messages it let pass within budget.

### air

```text
filter stats air
> Filter: saved airtime 214500 ms (3m 34s)
```

The estimated time-on-air the dropped packets would have taken to retransmit,
using the same estimate the repeater bills its own airtime with. In dry-run it
is what the drops *would* have saved. This is usually the number that matters
on a shared channel.

## Geofence

*Added in the meshdevelop fork (`meshdevelop/meshcore-repeater-geofence`); not part of DMC firmware. All boards: with the full location list on ESP32, with the [prefix list](#the-prefix-list-nrf52-and-boards-without-wi-fi) elsewhere.*

Spam that keeps coming from one area can be recognised by where it enters the mesh. The sender name and text of a group text can be anything, but the path is added hop by hop by the repeaters that actually relay it, and its first hops are near the sender. The geofence drops a group text whose path starts inside a circle, on the channels it is set for, and leaves everything else alone.

```
filter geo 52.37 4.90 15        # 15 km around Amsterdam, switches it on
filter geo channel add #test    # Public is listed by default; up to 4
filter geo                      # > Geo: on 52.37000,4.90000 15km, list 6014, dropped 12 of 340, ch Public,#test
filter geo channel add *        # every group text, whatever its channel
filter geo channel              # > Geo: channels * (all group texts), kept: Public,#test
```

**How a path is judged.** Each hop hash is looked up in a list of repeater locations (`/geofence.bin`, the `repeaters.bin` published by `meshdevelop/meshcore-repeater-locations`; prefix plus coordinates of the repeaters on the MeshCore map in and around the Netherlands). A hop whose matches are all inside the circle votes inside, all outside votes outside. A hop with matches on both sides is settled by its nearest hop with a single match (within 80 km, and at least twice as close as the other candidate); failing that, hop 1 votes inside, later hops don't vote. The first three voting hops decide by majority; a tie, or no vote, keeps the packet. Exception: when the first voting hop is inside and each next one lies further from the centre (each on a single location), the route heads out of the circle and the packet is dropped, even if most of those hops are already outside: unknown first hops would otherwise shift the vote to where a packet has left a small circle. Not with the prefix list, which has no coordinates. A 3-byte hop 1 that matches exactly one repeater decides alone. A hash that occurs twice in one path is a forged prefix: it counts once, and only towards inside. 1-byte paths are not judged: a 1-byte hash matches repeaters everywhere.

**What it touches.** Only flood group texts on a listed channel (matched on the hash byte and the MAC, like the channel block list), with a 2- or 3-byte path. With `*` listed, every flood group text counts, private channels included: the verdict rests on the path, which is outside the encryption, so no key is needed. The named channels stay in the list for when `*` is removed, and `*` takes one of the 4 slots. Group data (`GRP_DATA`), direct messages and every other type are never touched. It runs after the channel block list and before the content rules, so it needs no decryption. Drops go through the same path as every other rule: `filter dryrun on` counts them without dropping, and they add to the saved airtime. With `filter off` the geofence is off too.

**The list.** Without a list (`filter geo list` says `list none`), or with one that fails its checks (`list bad (...)`), nothing is dropped. The list is held in PSRAM; `list no memory` means it could not be.

**Downloading it** (Observer builds, which have Wi-Fi). 90 seconds after boot, and then once a day while the geofence is on, the repeater fetches `version.txt` from the list URL (`filter geo url`, HTTPS only) and downloads `repeaters.bin` only when its checksum differs from the list in use, so most days nothing is written to flash. The download streams to `/geofence.tmp` and is checked on the way (header, size, checksum), then read back and checked in full before it replaces the list in memory and `/geofence.bin`; anything wrong and the old list stays. It runs in its own task, so forwarding carries on, and the MQTT bridge is left running: a download only starts when the internal heap has room for one more TLS session, otherwise it waits and tries again in 5 minutes. A failed download is retried after an hour. `filter geo update` fetches right away, even while the geofence is off.

```
filter geo list     # > Geo: list 6014, built 2026-12-06 12:41Z, checked 3h ago, unchanged
                    # > Geo: list none, fetch waiting: low memory 58k/20k
                    # > Geo: list 6014, built 2026-12-06 12:41Z, fetch failed 12m ago: list HTTP 404
```

**Statistics.** `filter stats geo` shows what the rule did since boot or `clear stats`, e.g. `> Geo stats: active, checked 340, judged 300, dropped 12, list 6014, checked 3h ago, unchanged` (`would drop` under dry run). The same counts go out in the MQTT `filter` message as `totals.geo` and a `geo` block (see [geo](#geo-meshdevelop-fork) below).

**Settings** are stored in `/geofence_prefs`, a file of their own with a magic and a version, so they survive DMC adding fields to `/filter_prefs`. A save that fails (a full file system) is reported as `> Geo: error could not save settings`; the change is then in use until the next reboot.

### The prefix list (nRF52, and boards without Wi-Fi)

> **⚠️ The SenseCAP Solar build is withdrawn (14 Dec 2026):** the first device flashed with it seemed dead afterwards. Don't flash it until this is resolved; see `docs/repeater_spam_filtering.md`.

The full list (~43 KB) needs PSRAM, and its download needs Wi-Fi. Boards without them, such as the nRF52-based SenseCAP Solar, judge with a **prefix list** instead: only the 3-byte prefixes of the repeaters *inside* the circle, up to 256, entered by CLI. The list itself is the circle, so `filter geo <lat> <lon> <km>` is refused on these builds, as are `filter geo list`, `update` and `url`.

**Published lists.** The daily build of `meshdevelop/meshcore-repeater-locations` publishes the CLI lines for the circles in its `circles.json` (for now `amsterdam-15`: 52.37 4.90, 15 km) under `geo/<circle>/`, with the count and CRC of each on [the index page](https://meshdevelop.github.io/meshcore-repeater-locations/):

| File | Use |
| --- | --- |
| `load.txt` | First load: `filter geo prefix clear`, then the `add` lines |
| `from-<crc>.txt` | Update for a repeater whose `filter geo prefix` shows `<crc>`: `remove` lines, then `add` lines (new prefixes and changed flags); one per recent build |
| `from-00000000.txt` | The same as `load.txt` without the `clear`, for an empty list |
| `error.txt` | Only when more than 256 repeaters are inside the circle; then no command files are published |

Each line holds up to 12 entries, so it fits a CLI command sent over LoRa, and every file ends with `filter geo prefix`, whose reply should show the CRC from the index page. Without a file for the repeater's CRC (too old, or edited by hand), use `load.txt`.

```
# the lines of geo/amsterdam-15/load.txt:
filter geo prefix clear
filter geo prefix add 011EA4 018CBD ...        # 12 per line
filter geo prefix                              # > Geo: prefix list 132 of 256, crc 65a796cc
filter geo on                                  # > Geo: on
filter geo                                     # > Geo: on prefix list, list 132, dropped 0 of 0, ch Public
```

**Another circle.** `scripts/geo_prefix_cmds.py` makes the same lines from the published `repeaters.csv`, and prints the CRC to expect:

```
python3 scripts/geo_prefix_cmds.py repeaters.csv 52.37 4.90 15 > mycircle.txt
# 132 prefixes (...), 15.0 km around 52.37,4.9; expect: prefix list 132 of 256, crc 65a796cc
``` A line with a bad entry, or one that would take the list past 256, changes nothing. The list is written to `/geofence_pfx` (own magic, version and checksum) once per command.

**Flags.** A prefix that a repeater outside the circle shares could be either repeater when it shows up in a path. `:2` marks a prefix whose first 2 bytes an outside repeater shares (ambiguous on 2-byte paths), `:3` one whose 3 bytes it shares (ambiguous on 2- and 3-byte paths). The script sets them.

**How it judges.** The same rules as with the full list, with the prefix list standing in for it: a hop on the list votes inside; a hop not on the list votes outside (with the full list, a repeater that isn't on the map doesn't vote); a flagged hop is ambiguous, and as there are no coordinates to settle it, hop 1 votes inside and later hops don't vote. A 3-byte hop 1 that is on the list and not flagged `:3` decides alone, and so does one that isn't on the list (keep). In a synthetic test mesh of 8000 paths, the prefix list kept 21 that the full list dropped, and dropped 1 that it kept (an ambiguous hop 1 that the full list resolved to outside).

**On ESP32.** The prefix list works there too, as a fallback: when the full list is loaded and a circle set, that is used; otherwise the prefix list is (status: `list none (prefix list 132)`).

| Command | Reply |
| --- | --- |
| `filter geo prefix` | `> Geo: prefix list 132 of 256, crc 1a2b3c4d` |
| `filter geo prefix add AA0101 AA0202:2` | `> Geo: prefix list 134 of 256, added 2` (`, changed 1` for a changed flag) |
| `filter geo prefix remove AA0101 CC0000` | `> Geo: prefix list 133 of 256, removed 1, not listed 1` |
| `filter geo prefix clear` | `> Geo: prefix list cleared` |
| `filter geo prefix list 2` | `> Geo: prefixes 13-24 of 133: ...` / `> Geo: prefix list empty` |
| a bad entry | `> Geo: error prefix is 6 hex digits, optional :2 or :3` |
| past 256 | `> Geo: error prefix list full (256)` |
| a page out of range | `> Geo: error page range is 1-12` |
| `filter geo <lat> <lon> <km>` without the full list | `> Geo: circle not supported on this build, use 'filter geo prefix add'` |
| `filter geo list`, `update`, `url` without the full list | `> Geo: list not supported on this build` |
| `filter geo on` with no prefixes (without the full list) | `> Geo: error 'filter geo prefix add' first` |

## Repeated hops

*Added in the meshdevelop fork (`meshdevelop/meshcore-repeater-geofence`); not part of DMC firmware. All boards.*

A repeater relays a flood only once, so a path in which the same repeater hash occurs twice means the packet went round a loop somewhere, or the path was forged. Either way, relaying it again only spends airtime. With the rule on, such a flood is dropped.

```
filter loop on                  # off by default
filter loop                     # > Loop: on, dropped 12
filter stats loop               # > Loop stats: on, dropped 12, top 05:9 04:3
```

**What it touches.** Every flood (and transport flood) with a 2- or 3-byte path, whatever its payload type: group texts, adverts, DMs, requests. A 1-byte path is never judged: one byte matches repeaters everywhere, so a repeat there is no sign of a loop. Direct-routed packets and packets involving ACL contacts are never touched, as with every rule. The check needs no decryption and no list.

**Not `loop.detect`.** `set loop.detect` (DMC's NL settings use `minimal`) counts how often *this* repeater's own hash is already in the path. The repeated-hop rule looks at every hash, so it also catches a loop between two other repeaters before it reaches this one. Both can be on.

**Where it runs.** Right after the minimal path hash size (`filter hash`) and before the path block list, the hop limits and the rate limits, so a looped packet never uses up a rate budget. Drops go through the same path as every other rule: `filter dryrun on` counts them without dropping, and they add to the saved airtime. With `filter off` the rule is off too.

**Statistics.** `filter stats loop` gives the total and the three payload types with most drops (two-digit type numbers, as in `filter types`); `would drop` under dry run. The `filter` summary line is unchanged. The counts go out in the MQTT `filter` message as `totals.loop` and a `loop` block (see [loop](#loop-meshdevelop-fork) below).

**Settings** are stored in `/loop_prefs`, a file of their own with a magic and a version, like the geofence's. `filter reset` leaves it. A save that fails is reported as `> Loop: error could not save settings`.

## Limits

Counters saturate rather than wrap, so a busy repeater reports `4294967295`
instead of rolling back to a small number. A per-entry count (channel, path
prefix, sender or text rule) belongs to the entry: removing it clears its
count, so the next entry added in its place starts from zero. The totals keep
every drop. Any reply clipped by the 160-byte
reply buffer ends in `..`.

Statistics are reset together with the repeater statistics.

---

# Publishing statistics over MQTT (observer builds)

On observer/MQTT firmware the filter statistics are also published as a single
JSON message to a dedicated **`filter`** topic (the same topic prefix as the
`status`/`packets`/`neighbors` messages, with the suffix `filter`). This lets an
analyzer monitor a repeater's shaping live, instead of polling `filter stats`
over RF. Unlike the CLI reply there is no single-packet size limit, so the whole
counter set plus the per-type configuration is sent uncut.

The message carries: an identity envelope (`origin`, `origin_id`, `timestamp`,
`uptime_secs`, `boot_id`, `enabled`, `dryrun`); `totals` per reason (`hops`,
`rate`, `channel`, `hash`, `malformed`, `advert`, `path`, `sender`, `text`, `age`, `snr`, `allow`); `air_ms`, the
estimated time-on-air the drops saved; per-type `hops` and `rate` drops
(non-zero types only); the `hash` size split and top blocked types;
`malformed` reasons; per-channel `channels`; the worst `top_sources`; the
`advert` window state; the `age` limit state; the blocked `paths` with their drops; the `senders` and
`texts` rules with their drops and passes, the `watch` list (and
`watch_private`), the `allow` exceptions and the `snr` minimum; a `config`
block with each type's `limit`/`secs`/`soft`/`hops_max`; a `region_gate`
block with the live duty-cycle region-gating state; a `battery_gate` block
with the live battery-gate state; and `clock_mesh`, `radio2` and `fleet`
blocks with the state of those repeater features.

### dryrun, advert, age, paths, air_ms

```json
"dryrun": false,
"air_ms": 214500,
"advert": { "window_h": 48, "cache": 87, "cache_size": 256 },
"age": { "max_mins": 60, "clock_set": true },
"paths": [ { "prefix": "A1B2", "drops": 412 }, { "prefix": "C3", "drops": 0 } ]
```

| Field | Meaning |
| --- | --- |
| `dryrun` | `true` while [dry-run](#dry-run) is on: every counter in the message then reports what *would* have been dropped, and nothing was. |
| `totals.advert` | Adverts dropped by the [per-origin advert window](#per-origin-advert-window). |
| `totals.path` | Packets dropped by the [blocked path prefixes](#blocked-path-prefixes). |
| `air_ms` | Cumulative estimated time-on-air (ms) the drops saved, same estimate as `filter stats air`; in dry-run, what they would have saved. |
| `advert.window_h` | The configured window in hours, `0` = off. |
| `advert.cache` / `advert.cache_size` | Origins currently remembered and the cache capacity; `cache` at capacity means the oldest origins are being forgotten early. |
| `paths[]` | One entry per blocked prefix (upper-case hex) with its drops. Omitted when nothing is blocked. |
| `totals.sender` / `totals.text` | Drops by the [sender and text rules](#sender-and-text-rules). |
| `senders[]` / `texts[]` | One entry per rule, in evaluation order: `pattern`, `secs` (0 = block), `prob`, `drops`, and `pass` (throttle passes within budget). Omitted when no rule is set. |
| `watch[]` | Channel names the rules may read besides Public. Omitted when empty. |
| `watch_private[]` | The names from `watch[]` that are [private channels](#private-channels) (a stored key). The key itself is never published. Omitted when there are none. |
| `totals.allow` / `allow[]` | Group texts an [allow exception](#allow-exceptions) kept from the sender/text rules, in total and per exception: `pattern`, `channel` (`any`, `Public`, a watched channel's name, or `null` when the channel is no longer on the watch list), `hash` (the channel hash byte, absent for `any`) and `hits`. `allow[]` is omitted when none is set. |
| `totals.snr` / `snr.min_db` | Flood packets not relayed because they were heard below the [minimum SNR](#minimum-snr), and the configured minimum in dB (`null` = off). |
| `totals.age` | Group texts dropped by the [message age limit](#message-age-limit). |
| `age.max_mins` | The configured limit in minutes, `0` = off. |
| `age.clock_set` | `false` while the repeater's clock is not set; the limit is then inactive and drops nothing. |

Because the counters are cumulative and saturate, an analyzer derives drop
**rates** by differencing consecutive samples, and uses `boot_id`/`uptime_secs`
to detect a reboot (counter reset) and rebaseline. The `config.soft` vs
`config.limit` pair distinguishes the probabilistic soft cutoff (graceful
shaping) from a hard block.

### region_gate

The current state of duty-cycle **region gating** (see
[Duty-cycle region gating](cli_commands.md#duty-cycle-region-gating) and
`get dc.gate.status` in the CLI docs).
Unlike the drop counters this is instantaneous state, not a cumulative counter,
so it is read directly each sample:

```json
"region_gate": {
  "enabled": true,
  "duty": 74,
  "level": 2,
  "max_level": 4,
  "threshold": 70,
  "hysteresis": 10
}
```

| Field | Meaning |
| --- | --- |
| `enabled` | Whether the feature is switched on (`set dc.gate 1`). |
| `duty` | Live TX duty cycle, 0–100 % of the permitted airtime budget. |
| `level` | Outer region layers currently gated: `0` = none, `1` = wildcard `*`, higher = broader named regions inward. Always protects the innermost cluster and the home region. |
| `max_level` | Highest gate level this repeater's region hierarchy allows (`0` when it has no named regions and thus never gates). |
| `threshold` | Config: start gating when `duty` exceeds this. |
| `hysteresis` | Config: recover (re-open regions) once `duty` falls below `threshold − hysteresis`. |

Plotting `duty` and `level` across the mesh shows, live, which repeaters are
shedding inter-region traffic and how hard — the intended congestion signal.
`enabled: false` means the repeater is not gating; `duty` is still reported and
is useful on its own.

### battery_gate

The current state of the [battery gate](cli_commands.md#battery-gate-repeater-only)
(`get bat.gate.status` in the CLI). Always present; read `enabled` first.

```json
"battery_gate": {
  "enabled": true,
  "state": "suspended",
  "mv": 3381,
  "cut_mv": 3400,
  "resume_mv": 3600,
  "secs_in_state": 1260,
  "suspends": 1,
  "held": 412
}
```

| Field | Meaning |
| --- | --- |
| `enabled` | Whether the gate is switched on (`set bat.gate on`). |
| `state` | `forwarding` or `suspended` (not relaying other nodes' traffic). |
| `mv` | Last battery reading the gate used; `null` when the board has no battery reading (it then never suspends) or the gate has not read it yet. |
| `cut_mv` / `resume_mv` | Config: suspend below `cut_mv`, resume at or above `resume_mv`. |
| `secs_in_state` | Seconds since the last change of `state` (or since the gate was switched on). |
| `suspends` | Times relaying was suspended. Cumulative; reset by `clear stats` and on reboot. |
| `held` | Packets not relayed while suspended. Cumulative, saturating; reset by `clear stats` and on reboot. |

### clock_mesh, radio2, fleet

State of [mesh clock sync](cli_commands.md) (`clock mesh`), the second LoRa
preset (`radio2 status` / `radio2 stats`) and [fleet jobs](fleet_reference.md)
(`fleet stats`). Always present; read `enabled` first.

```json
"clock_mesh": { "enabled": true, "state": "standby", "source": "NTP", "sources": 0, "quorum": 5,
                "syncs": 0, "last_sync": null, "last_step_s": 0, "refused": 0, "rejected": 2 },
"radio2": { "enabled": true, "state": "home", "queue": 1, "queue_size": 8,
            "rx": [1520, 37], "tx": [880, 12], "air_s": [410, 9], "cross_in": 30, "cross_out": 11,
            "windows": { "run": 140, "skipped": 3, "cut": 0 },
            "drops": { "full": 0, "expired": 1, "listen": 0, "pool": 0 } },
"fleet": { "enabled": true, "busy": false, "rx": 6, "run": 4, "failed": 0, "bad": 0, "untargeted": 1,
           "dup": 1, "stale": 0, "bad_sig": 0, "denied": 0, "expired": 0, "rate_limited": 0,
           "busy_refused": 0, "acks": 4, "ack_suppressed": 0 }
```

| Field | Meaning |
| --- | --- |
| `clock_mesh.state` | `off`, `waiting` (collecting adverts for the first sync), `synced` (the mesh set the clock) or `standby` (someone else owns the clock). |
| `clock_mesh.source` | In `standby` only: `clock already set`, `set by admin`, `GPS`, `NTP` (an NTP server answered; on observers this is the usual state) or `set elsewhere`. |
| `clock_mesh.sources` / `quorum` | Distinct origins in the current batch, and how many must agree. |
| `clock_mesh.syncs` / `last_sync` / `last_step_s` | Times the mesh set the clock, the RTC time right after the last one (`null` = never) and the step it made in seconds. |
| `clock_mesh.refused` / `rejected` | Re-syncs refused as too large a step; samples ignored as implausible. |
| `radio2.state` | `off`, `home`, `waiting` (for home to go quiet before a window) or `alt` (on the second preset). |
| `radio2.queue` / `queue_size` | Packets waiting for the alt preset, and the queue capacity. |
| `radio2.rx` / `tx` / `air_s` | Per preset, `[home, alt]`: packets received and sent, and TX airtime in seconds. |
| `radio2.cross_in` / `cross_out` | Packets carried alt → home and home → alt. |
| `radio2.windows` / `drops` | Alt windows run, skipped and cut short; packets for alt dropped because the queue was full, they expired, alt is listen-only, or the packet pool was empty. |
| `fleet.enabled` / `busy` | Fleet jobs switched on (with a channel set); a job running or scheduled. |
| `fleet.*` counters | Same as `fleet stats`: jobs received, run, failed; refused as malformed, not for this node, duplicate, stale, bad signature, denied, expired, rate-limited (`rate_limited` = verify + exec limits), or busy (`busy_refused`); acks sent and suppressed (duty-cycle or battery gate). |

All counters are cumulative and reset by `clear stats` and on reboot.

The `config` topic carries the matching settings: `radio.rxps`,
`power.cpu_freq` (configured, `0` = build default) and `power.cpu_mhz` (the
clock now), `clock_mesh` (`enabled`, `quorum`, `window`, `timeout`), `radio2`
(`enabled`, `freq`, `bw`, `sf`, `cr`, `period_s`, `window_ms`, `wait_ms`,
`ttl_s`, `tx`, `cross`, `dir`) and `fleet.enabled`. Fleet keys and the fleet
channel secret are never published.

### geo (meshdevelop fork)

Only in builds with the [geofence](#geofence); DMC builds publish neither `geo`
nor `totals.geo`, and nothing else in the message changes. The centre of the
circle is not published.

```json
"totals": { ..., "geo": 12 },
"geo": { "enabled": true, "active": true, "radius_km": 15, "channels": 1, "all_channels": true,
         "list": "loaded", "list_entries": 6014, "list_built": 1796169600,
         "fetch": "unchanged", "fetch_age_s": 10800,
         "checked": 340, "judged": 300, "dropped": 12, "heading_out": 3 }
```

| Field | Meaning |
| --- | --- |
| `totals.geo` / `geo.dropped` | Group texts whose path started inside the circle: dropped, or counted only under dry run. Included in `air_ms`. |
| `geo.enabled` / `active` | Switched on; and actually judging (circle set and a list loaded). |
| `geo.radius_km` / `channels` / `all_channels` | The radius; how many named channels are listed; `true` when `*` is listed and every group text is judged (absent otherwise). |
| `geo.list` / `list_entries` / `list_built` | `none`, `loaded`, `bad` or `no_memory`; repeaters in the list; Unix time it was built (absent without a list). |
| `geo.fetch` / `fetch_age_s` / `fetch_detail` | Last download: `unsupported` (no Wi-Fi build), `never`, `running`, `new`, `unchanged`, `failed` or `waiting`; seconds since; why it failed or waits. |
| `geo.checked` / `judged` | Group texts on a watched channel (any channel with `*`) with a 2- or 3-byte path, and those of which at least one hop could be placed. |
| `geo.heading_out` | Part of `geo.dropped`: routes that started inside and headed straight out of the circle, dropped although most of their voting hops were outside. |

Counters reset with `clear stats` and on reboot, like the others.

### loop (meshdevelop fork)

Only in builds with the [repeated-hop rule](#repeated-hops); DMC builds publish
neither `loop` nor `totals.loop`, and nothing else in the message changes.

```json
"totals": { ..., "loop": 12 },
"loop": { "enabled": true, "dropped": 12, "types": { "04": 3, "05": 9 } }
```

| Field | Meaning |
| --- | --- |
| `totals.loop` / `loop.dropped` | Floods with the same 2- or 3-byte hash twice in their path: dropped, or counted only under dry run. Included in `air_ms`. |
| `loop.enabled` | `filter loop on`. |
| `loop.types` | Drops per payload type (two-digit type number); types without drops are left out. |

Counters reset with `clear stats` and on reboot, like the others.

## Interval

```text
set mqtt.filter.interval <seconds>
```

Publishes every `<seconds>` (clamped to the 60–600 s band); `0` disables the
topic. Default **60 s**. Read it with `get mqtt.filter.interval`. The value is
stored in `/mqtt.json`.

---

# Persistent Configuration

Filter settings are stored in:

```text
/filter_prefs
```

The following settings persist across reboots:

* Filter enabled/disabled
* Hop limits
* Rate limits
* Blocked channels
* Minimum hash size
* Malformed message filtering
* Dry-run
* Advert window (hours)
* Blocked path prefixes
* Sender rules, text rules, allow exceptions and the watch list (including private channel keys)
* Minimum SNR
* Message age limit

Files written by older firmware are shorter; the settings they do not contain
load at their defaults. The advert origin cache is not persisted.

---

# Recommended Configuration

In any case, if you want to block the spammer (July 2026), make sure to use the following, which is included in the busy repeater example, but not in the typical repeater.

```text
filter rate 02 5 60
```

## Typical Public Repeater

```text
filter on
filter hash 1
filter malformed on
filter rate 05 20 60
filter rate 02 20 60
filter hops 05 32
```

## Busy or Abused Repeater

```text
filter on
filter hash 2
filter malformed on
filter rate 05 10 60
filter rate 02 5 60
filter rate 04 5 60
filter advert 24
filter hops 05 16
filter hops 02 16
filter hops 04 8
```

Take into account that `filter hash 2` will block (not forward) all "legacy" packets that are not using multibyte paths.

## Blocking a Noisy Channel

```text
filter channel add <channel_name>
```

Monitor the output of:

```text
filter
filter stats channel
```

to understand the effect. `filter stats channel` reports the drops per blocked
channel, so you can tell which entry is doing the work. Take into account that this will prevent your repeater from forwarding the packet to other repeaters and companions, but it will still receive them.

---

## Slowing One Sender Down Instead of Muting Them

```text
filter watch add #test
filter sender add Bob 60
filter stats sender          # Bob: <drops> (pass <passes>)
```

Bob still gets one message a minute through this repeater. Like every sender
rule this matches the *name in the message*, not a verified identity: a
renamed sender evades it.

## Isolating One Upstream Repeater

```text
filter path add <hex prefix>
```

Monitor `filter stats path` to confirm the entry is doing the work, and
remember that a short prefix also catches every other repeater whose ID starts
the same way.

## Sizing a Setting Before Enforcing It

```text
filter dryrun on
... apply the settings you are considering ...
filter stats air
filter dryrun off
```

Nothing is dropped while dry-run is on; the counters show what *would* be.

---

# Important Notes

* Filtering is disabled by default. You have to enable it.
* In dry-run every drop is counted but nothing is dropped; the status line ends in `(dry-run)`.
* Only forwarded packets are filtered.
* Direct-routed packets always bypass the filter.
* Channel blocking only affects `GRP_TXT` packets.
* Malformed message validation only applies to `GRP_TXT` packets.
* Rate limits are applied per packet type, not per sender. The advert window is the exception: it is per origin.
* Path prefixes are matched against one path entry at a time; a prefix longer than a 2- or 3-byte hash matches an entry equal to its first bytes, and is never cut down to a 1-byte entry.
* Sender and text rules read only Public and watched channels (`#name` or private), only plain group texts, and match names as text, not verified identities.
* The minimum SNR applies to every relayed flood; direct-routed and priority packets bypass it.
* The message age limit reads the same channels and trusts the repeater's clock; it is inactive while that clock is not set.
* Statistics live in RAM only. They are cleared on reboot and by `clear stats`, and they are never written to `/filter_prefs`.
* Counters saturate at their maximum rather than wrapping around to zero.
* A reply that does not fit the 160-byte CLI buffer ends in `..`.
* `filter <setting>` shows and changes a setting; `filter stats <topic>` reports what it dropped.

---

# Error Replies

| Reply | Cause |
| ----- | ----- |
| `> Filter: command error` | Unrecognised subcommand |
| `> Filter: error <type> range is 0-11` | Packet type outside `00`–`11`, or not a number |
| `> Filter: error <max_hops> range is 0-64` | Hop limit outside `0`–`64`, or not a number |
| `> Filter: error <limit> and <soft> range is 0-65535` | Rate limit or soft cutoff out of range, or not a number |
| `> Filter: error <secs> must not be negative` | Negative rate window |
| `> Filter: error hash bytes range is 1-3` | Minimum path hash size outside `1`–`3`, or not a number |
| `> Filter: error <hours> range is 0-720` | Advert window outside `0`–`720`, or not a number or `off` |
| `> Filter: error <minutes> range is 1-10080, or off` | Message age limit out of range or not a number |
| `> Filter: error path prefix is 2-8 hex digits` | Path prefix empty, odd-length, longer than 4 bytes, or not hex |
| `> Filter: error <secs> range is 0-65535, <prob> range is 1-100` | Sender/text rule argument out of range or not a number |
| `> Filter: error <pattern> max 15 chars` / `max 23 chars` | Sender name or text pattern too long |
| `> Filter: error bad <pattern> syntax` | Unclosed `[` or `{`, a bad count or an empty alternative |
| `> Filter: error <sender> max 15 chars` | Allow exception sender pattern too long |
| `> Filter: error <hex key> is 32 or 64 hex digits` | Private channel key of the wrong length or not hex |
| `> Filter: error <dB> range is -30 to 20, or off` | Minimum SNR out of range or not a number |
| `> Filter: syntax error 'filter malformed <on \| off>'` | Wrong argument |
| `> Filter: syntax error 'filter dryrun <on \| off>'` | Wrong argument |
| `> Filter: syntax error 'filter hops <type> <max_hops>'` | Wrong number of arguments |
| `> Filter: syntax error 'filter rate <type> <limit> <secs> [soft]'` | Wrong number of arguments, or a window that is not a number |
| `> Filter: error channel is #name or Public` | `filter channel add` with a name that does not start with `#` and is not `Public` (also `filter channel add hash` without a name) |
| `> Filter: error watch is #name, or <name> <hex key>` | `filter watch add` without a key and with a name that does not start with `#` |
| `> Filter: syntax error 'filter channel [list \| add [hash] \| remove] <#name \| Public>'` | Wrong number of arguments |
| `Failed` | `filter channel add` with the list full or a name over 31 characters, or `remove` with no such channel; `filter path add` with the list full or the prefix already blocked, or `remove` with no such prefix; the same for `filter sender`, `filter text`, `filter watch` and `filter allow` (`watch add Public` also fails: it is always watched; `allow add` fails for a channel that is not Public, watched or a `#name`, and `allow remove` needs the channel the exception was added with) |

An unknown `filter stats` topic is not an error: it returns the list of topics.
