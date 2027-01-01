# Spam filtering on MeshCore repeaters

*Nederlandse versie: [repeater_spam_filtering_nl.md](repeater_spam_filtering_nl.md)*

A repeater relays every flood it hears, so one misbehaving node or spammer can fill the airtime of a whole region. This page explains what a repeater can do about that, in two parts:

1. **The packet filter of Dutch-MeshCore (DMC).** Part of DMC's repeater firmware, on top of the MeshCore firmware it is based on.
2. **The additions in this fork** (`meshdevelop/meshcore-repeater-geofence`): a geofence that recognises spam by where it enters the mesh.

**Why this fork exists.** To escape the spam from the Amsterdam area, some repeater owners stop relaying floods scoped to the whole `nl` region and keep only their own regional scopes. That stops the spam, but also every nationally scoped flood from the rest of the country, however far from Amsterdam it was sent: group texts, but also DMs, their delivery confirmations and path returns. The geofence in this fork is meant as a friendlier alternative: it drops only what enters the mesh near the source of the spam, and keeps relaying everything else, `nl` included.

Everything here only affects what **this** repeater relays. It never changes what other repeaters do, and packets dropped here can still reach people through other routes.

The full command reference is in [packet_filter_reference.md](packet_filter_reference.md); the command contract is in [cli_commands.md](cli_commands.md).

---

## Part 1: DMC's packet filter

### The basics

- **Off by default.** `filter on` switches it on, `filter off` off.
- **Only relayed floods.** Direct-routed packets always pass, and so do packets from or to contacts in the repeater's admin list.
- **Dry run.** `filter dryrun on` counts every drop exactly as it would happen but still relays everything. Use it to size a setting before enforcing it; `filter dryrun off` enforces. The status line ends in `(dry-run)` while it is on.
- **Settings and statistics are kept apart.** `filter <setting>` shows or changes a setting; `filter stats <topic>` shows what that setting dropped since boot or `clear stats`. `filter` alone shows on/off and the drop totals.
- **Saved airtime.** Every drop adds the packet's estimated time on air to a counter, `filter stats air`.
- Settings are stored in `/filter_prefs` and survive reboots and firmware updates.

### The rules

| Rule | What it does | Default | Statistics |
| --- | --- | --- | --- |
| Hop limit, `filter hops <type> <max>` | Doesn't relay a flood that already carries `max` hops. Per packet type. | Group texts 32, all other types 8 | `filter stats hops` |
| Rate limit, `filter rate <type> <limit> <secs> [soft]` | At most `limit` packets of a type per `secs` seconds. With `soft`, the drop starts gradually instead of as a hard cutoff. | Group texts 20/min, DMs 20/min, adverts 10/min, others 5/min | `filter stats rate` |
| Minimum path hash size, `filter hash <1-3>` | Drops floods whose path uses fewer bytes per hop. `filter hash 2` drops every packet with a 1-byte path. | 1 (off) | `filter stats hash` |
| Advert window, `filter advert <hours>` | Relays each node's flood advert at most once per window, so one node advertising every few minutes can't use up the advert budget. | Off | `filter stats advert` |
| Blocked channels, `filter channel add <#name>` | Drops group texts on that channel. | None | `filter stats channel` |
| Blocked path prefixes, `filter path add <hex>` | Drops everything that came through a repeater whose ID starts with that prefix: for one upstream repeater that keeps injecting junk. | None | `filter stats path` |
| Made-up hops, `filter forged add <hash,…>` | Drops channel messages whose first 3 hops are all on a list you enter. See [below](#made-up-hops-the-filter-for-one-spam-generator). | Empty list (off) | `filter stats forged` |
| Sender and text rules, `filter sender add …`, `filter text add …` | Block, throttle (one per N seconds) or dose (a percentage) group texts by sender name or text pattern. Only on channels the repeater can read: Public plus the watch list (`filter watch add`). Allow exceptions with `filter allow add`. Up to 64 of each from v1.19.0.13, 8 before that; `filter rules` shows how many are in use. | None | `filter stats sender`, `filter stats text` |
| Malformed messages, `filter malformed on` | Drops Public group texts with a bad timestamp, structure, empty text or invalid UTF-8. | Off | `filter stats malformed` |
| Message age, `filter age <minutes>` | Drops group texts stamped too far in the past or future (replays). Needs a correct repeater clock. | Off | `filter stats age` |
| Minimum SNR, `filter snr <dB>` | Doesn't relay floods heard below that SNR. Careful at the edge of the mesh. | Off | `filter stats snr` |

Type numbers are listed by `filter types`: `00` request, `01` response, `02` DM, `03` ACK, `04` advert, `05` group text, `06` group data, `07` anonymous request, `08` path, `09` trace, `10` multipart, `11` control.

### Made-up hops: the filter for one spam generator

*In DMC's development firmware since 25 December 2026; in this fork from v1.19.0.9.*

A sender writes the start of the path itself, so spam can begin with hops it never took. According to DMC, one generator behind most spam on the Dutch channels puts 3 to 6 made-up hops in front, picked from a fixed list of real repeater IDs. `filter forged` drops a channel message when its first 3 hops are **all** on your list.

```
filter dryrun on                # try it first; holds for the whole filter
filter forged add 011e,01c8,…   # the three lines with all 52 hashes: see the link below
filter forged list              # what is on the list
filter stats forged             # what it dropped
filter dryrun off               # enforce
```

- The list is empty until you fill it. The three lines to copy are in [packet_filter_reference.md](packet_filter_reference.md#list-for-the-dutch-spam-generator).
- DMC measured the list against 30 days of channel messages: it catches 89% of this generator's spam, and 1 genuine message.
- These are IDs of **real repeaters**. Remove the ones that real routes near you start with: `filter forged remove <hash>`.
- The spammer can switch to other hops at any time. The list then stops working and needs replacing.
- From v1.19.0.13, `filter forged dm on` also drops direct messages that start with 3 hops from the list. It is off by default: a direct message is encrypted, so the repeater can't see whether it is spam.

How it compares with the geofence of this fork: [see part 2](#geofence-or-made-up-hops).

### Things to know

- **Sender names are just text in the message.** A sender rule matches the name a sender typed, not a verified identity; a renamed sender gets past it.
- **`filter hash 2` cuts off nodes on old settings.** Nodes that still flood with 1-byte path hashes no longer get through this repeater. In the Netherlands most of the mesh uses 2-byte hashes (`set path.hash.mode 1`), so the share is usually small; check `filter stats hash` in dry run first.
- **Hop limits apply to DMs too.** A first DM from far away goes out as a flood. With DMC's default of 8 hops, DMs, their ACKs and path returns from further away are dropped, and the conversation never finds a direct route. Consider `filter hops 2 16`, `filter hops 3 16` and `filter hops 8 16`.
- DMC's own recommended configurations (a typical public repeater, a busy or abused one) are in [packet_filter_reference.md](packet_filter_reference.md#recommended-configuration).

---

## Part 2: additions in this fork

### An alternative to dropping the `nl` region

Dropping the `nl` region is a blunt tool. The region check is not about channels or message types: a repeater that only relays its own regional scopes (say `nl-gr` or `nl-noord`) drops **every** flood that carries the `nl` scope, whatever it is and whoever sent it. In practice that means:

- **Group texts** from anywhere in the country: a message from Zwolle or Maastricht is treated exactly like the spam from Amsterdam.
- **Direct messages.** A DM goes out as a flood whenever the sender has no route yet: the first DM to someone, or after a route broke. A DM scoped to `nl` doesn't get through this repeater either.
- **Everything that makes DMs work.** Delivery confirmations, path returns and requests to repeaters (logins, status) are floods too when no route is known. When those are dropped, a DM that did arrive looks lost to the sender, the conversation never finds a direct route, and the app keeps resending as a flood: more airtime, not less.
- **Your own replies** to people elsewhere in the country, scoped to `nl`, the same way in the other direction.

It also only helps as long as the spammer uses the `nl` scope.

The geofence turns that around. It looks at where each message entered the mesh and only drops **group texts** whose path starts inside a small circle around the source of the spam. DMs, delivery confirmations, path returns, adverts and requests are never touched, and all `nl`-scoped traffic from the rest of the country keeps flowing. The cost is limited to group texts from the area inside the circle, and you choose how large that is.

If you dropped the `nl` region because of the spam, the suggested path is: put `nl` back (`region put nl`, `region save`), switch the geofence on in dry run, add the channels the spam also uses (`filter geo channel add #nl`, or `*` for every channel), and check with `filter stats geo` that it catches the spam before you enforce it.

The geofence hooks into DMC's filter: it follows `filter on/off` and `filter dryrun`, its drops count towards the saved airtime, and it reports its own statistics. Its settings live in their own file (`/geofence_prefs`), so they survive a firmware update in either direction, including a visit to DMC's firmware, and `filter reset` leaves them alone. On DMC firmware the commands answer `Filter: command error`.

### Geofence: recognising spam by where it enters the mesh

**The problem.** A spammer can pick any sender name and any text, so sender and text rules are easy to dodge. The path says more: every repeater that relays a packet adds its own ID, so the first hops normally show where the packet entered the mesh. A sender can put made-up hops in front, though. Until 29 December 2026 the spam mostly used IDs of repeaters around Amsterdam for that, so the geofence recognised it all the same. Since then it starts with repeaters from elsewhere; [`filter geo jump`](#made-up-hops-from-elsewhere-the-impossible-jump) finds the real start.

**What it does.** The geofence looks up the first hops of a group text's path in a list of repeater locations, and drops the message when it started inside a circle you set.

```
filter geo 52.37 4.90 15        # 15 km around Amsterdam; switches the geofence on
filter geo                      # status: circle, list, drops, channels
filter geo channel add #nl      # watch more channels besides Public (up to 4)
filter geo channel add *        # or: every group text, whatever its channel
filter geo off                  # switch it off; the circle is kept
```

**How a path is judged.**

- Each hop's ID is looked up in the list. A hop whose possible matches are all inside the circle votes "inside", all outside votes "outside". An ambiguous hop is settled by a nearby hop with a single match where possible; if that fails, the first hop counts as "inside" and later hops don't vote.
- The first three hops that can vote decide by majority. A tie, or no vote at all, keeps the message: when in doubt, it is relayed.
- Exception: a route that starts inside and then moves steadily away from the centre, hop by hop, is dropped even if most of those hops are already outside. Unknown first hops would otherwise let spam slip out of a small circle. This needs coordinates, so it doesn't apply with the prefix list.
- 1-byte paths are never judged: one byte matches repeaters all over the country.
- A hash that occurs twice in one path counts once, and only towards "inside": a typical sign of a forged path.

**What it touches.** Only flood group texts on a listed channel (Public by default) with a 2- or 3-byte path. With `*` it judges group texts on every channel, private ones included; no channel key is needed, because the path is not encrypted. DMs, adverts and every other type are never touched.

**The location list.** It is built daily by a GitHub Action in [meshdevelop/meshcore-repeater-locations](https://github.com/meshdevelop/meshcore-repeater-locations) from the repeaters on the MeshCore map in and around the Netherlands, and published at [meshdevelop.github.io/meshcore-repeater-locations](https://meshdevelop.github.io/meshcore-repeater-locations/). Observer builds (with Wi-Fi) download it 90 seconds after boot and then once a day while the geofence is on, and only when it changed. Without a list nothing is dropped. `filter geo list` shows its size, build time and the last download. A repeater only appears in the list once it is on the map, so set `set lat` and `set lon` on your own repeater.

**The trade-off.** Everything that starts inside the circle is dropped, including real messages from people in that area. Keep the circle small and around the source of the spam.

**Statistics.** `filter stats geo`, for example `Geo stats: active, checked 78, judged 78, would drop 59, list 6071, …`: group texts considered, those whose path could be placed, and those that started inside the circle.

**Availability.** The full location list needs the memory of an ESP32, and is only downloaded by observer builds with Wi-Fi. The plain Heltec V4 repeater and boards such as the SenseCAP Solar (nRF52) use a **prefix list** instead: the 3-byte prefixes of the repeaters inside the circle (up to 256), entered by CLI. It judges paths the same way, and in a test it was slightly more lenient than the full list.

The CLI lines for the Amsterdam circle (52.37 4.90, 15 km) are published daily with the location list, on [the index page](https://meshdevelop.github.io/meshcore-repeater-locations/):

1. **First time:** send the lines of [`geo/amsterdam-15/load.txt`](https://meshdevelop.github.io/meshcore-repeater-locations/geo/amsterdam-15/load.txt) as CLI commands, then `filter geo on`.
2. **Check:** the last line, `filter geo prefix`, replies with the count and CRC; they should match the index page.
3. **Updating:** the list doesn't update itself. Now and then, run `filter geo prefix`, and send the lines of `geo/amsterdam-15/from-<crc>.txt` for the CRC it shows: only the changes. If the index page has no file for that CRC, use `load.txt` again. When the CRC already matches, there is nothing to do.

**On the plain Heltec V4 repeater**, you can't set a circle with `filter geo <lat> <lon> <km>` or use `filter geo jump`: both need the full list. Be careful with v1.19.0.13: it accepts both commands, but they do nothing. Later versions refuse them.

For another circle, `scripts/geo_prefix_cmds.py` makes the lines from the published `repeaters.csv`:

```
python3 scripts/geo_prefix_cmds.py repeaters.csv 52.37 4.90 15
```

Details in `docs/packet_filter_reference.md`, under "The prefix list".

### Made-up hops from elsewhere: the impossible jump

*In this fork from v1.19.0.11, only on the Heltec V4 observer: it needs the full location list. Off by default.*

Since 29 December 2026 the spammer puts 3 to 5 repeaters from a random area in front of the path, a different area for almost every message. Then the real path follows, and that still starts in Amsterdam. A message then seems to go from Limburg to Amsterdam in one hop, which no radio link does.

```
filter geo jump on              # steps of more than 25 km per hop
filter geo jump                 # distance, and how many it dropped
filter geo jump 40              # another distance (10-300 km)
filter geo jump off
```

After such a jump, the geofence judges the path again from the hop behind it. Only messages that then start inside your circle are dropped; a real message with a strange jump somewhere else is still relayed. In doubt, for example when several repeaters share an ID, the shortest possible distance counts.

- **Tested** on 583 channel messages of 28 and 29 December: all 12 spam messages dropped, and 18 messages of others that the spammer had resent with a made-up path and extra spaces at the end. None of the other 553 were dropped.
- **What it misses:** made-up hops close to the circle, or repeaters that are not on the map.
- `filter forged` does not help against this: the hops keep changing.

### During a spam run: block the area for a while

*In this fork from v1.19.0.12. Off by default. Needs the geofence to be on; it works with the prefix list too.*

Some spam looks almost real: the made-up start happens to lie close to the circle, so neither the geofence nor the jump rule stops it. But it usually comes in the middle of a lot of spam that *is* recognised. `filter geo run` uses that. A spam run is on while one of these is true:

- **Fast:** 10 or more channel messages were dropped by a spam rule in the last 10 minutes.
- **Slow:** 20 or more channel messages came through your circle in the last 30 minutes, dropped or not.

As long as it lasts, every message that came through the circle is dropped, wherever it started, on the channels you choose. It ends by itself.

```
filter geo run on
filter geo run                          # is a run going on, and how much was dropped
filter geo run channel add #nl          # Public is already on the list
filter geo run fast 10 10               # count and minutes
filter geo run slow 20 30
filter geo run off
```

- **Tested** on 2,430 channel messages of 28 to 30 December, 1,063 of them spam: with the geofence, the jump rule and the loop check, 26 spam messages were missed; with the run block added, 11.
- **The price:** during a run, real messages through the area are lost as well, for up to 30 minutes after it ends. In the same test that was 8 extra.
- **What it misses:** the first messages of a run, and spam that trickles in slowly.

### Block the repeater where the spam enters

A spammer can make up the start of the path, but not the repeater that really picks up his signal. In December 2026 nearly all of this spam entered through `C337` or `8BF0`, both in Amsterdam:

```
filter path add c337
filter path add 8bf0
filter path first                       # must say: any hop
```

In the same test this left 1 spam message out of 1,063, at the price of 4 extra real ones. **Mind the price:** it blocks *everything* that floods through those two repeaters, direct messages and adverts included. It stops working when the spammer moves, so check now and then whether you still need it (`filter stats path`), and undo it with `filter path remove`.

### Geofence or made-up hops?

Both look at the first hops of a channel message, but they ask a different question. The geofence asks: *does this message seem to start in this area?* `filter forged` asks: *does this message look like that one spammer?*

| | Geofence, `filter geo` | Made-up hops, `filter forged` |
| --- | --- | --- |
| From | This fork | DMC, also in this fork |
| Catches | Every group text that starts inside the circle | Only spam that starts with hops from the list |
| Real messages from that area | Dropped too | Nearly all relayed |
| Spammer picks other hops inside the circle | Keeps working | Stops working until the list is replaced |
| Spammer picks hops outside the circle | Misses it, unless [`filter geo jump`](#made-up-hops-from-elsewhere-the-impossible-jump) is on | Works if those hops are on the list |
| Paths | 2- and 3-byte | 2-byte with DMC's list; 3-byte only if you add 3-byte hashes |
| Applies to | Group texts | Group texts and group data |

How much they overlap depends on the board, because the geofence works differently there:

| | Full list: Heltec V4 observer (Wi-Fi) | Prefix list: plain Heltec V4 repeater, and nRF52 such as the SenseCAP Solar ([build withdrawn for now](#getting-the-firmware)) |
| --- | --- | --- |
| Geofence list | All known repeaters with their location | Only the prefixes of repeaters inside the circle |
| Updating that list | By itself, daily | By hand, with CLI commands |
| A hop that is not on the list | Is skipped; the next hop gets the vote | Counts as "outside" |
| What `filter forged` adds | Little: the geofence already catches most of this spam | More: some hops on DMC's list are not on the prefix list. Two of those among the first three and the geofence relays the message |
| Loading the `filter forged` list | 3 commands | 3 commands, against about 11 for the prefix list |

**Which one?**

- **Full list:** use both. It costs the repeater almost nothing.
- **Prefix list:** use both as well. If you want only one, start with `filter forged`: it is quicker to load and lets normal messages from the area through.
- **Is the geofence still needed?** `filter forged` runs first, so with both on, `filter stats geo` counts only what `filter forged` missed. If that stays low for a few days, or turns out to be mostly genuine messages, consider `filter geo off`. The circle is kept, so `filter geo on` brings it back when the spammer changes his hops.

### Loop check: dropping packets that went round a loop

*First an addition of this fork; part of DMC's own filter since 18 December 2026.*

A repeater relays a flood only once, so a path in which the same repeater ID occurs twice means the packet went round a loop somewhere, or the path was forged. Relaying it again only spends airtime.

```
filter loop on                  # off by default
filter loop                     # on or off
filter stats loop               # drops, per packet type
```

- Every flood type is judged, with a 2- or 3-byte path. 1-byte paths and direct-routed packets are never touched.
- Unlike `set loop.detect`, which only counts this repeater's own ID in the path, it catches a loop between any repeaters on the way.
- It runs right after `filter hash`, before the rate limits, so a looped packet never uses up a rate budget.
- No list needed: it works on every board.

### Results from one repeater

A Heltec V4 observer near Groningen, first overnight on a desk and then in a shed, all in dry run:

- Overnight, 78 Public group texts with a 2- or 3-byte path came by. The geofence (15 km around Amsterdam) could place every path and would have dropped 59 of them. The 19 it would have let through matched the messages a separate client-side geofence filter showed, give or take one.
- The loop check would have dropped 9 group texts that night, and no other types.
- `filter hash 2` would have dropped 66 packets with a 1-byte path, about 5% of the unique floods.

### Getting the firmware

Releases are on the [releases page](https://github.com/meshdevelop/meshcore-repeater-geofence/releases), for the Heltec V4 in two versions:

- **Observer:** for a place with Wi-Fi. It keeps its repeater list up to date by itself, and can update over the internet.
- **Plain repeater** (from v1.19.0.13): for a place without Wi-Fi. You fill and update the prefix list yourself.

> **⚠️ Do not flash the SenseCAP Solar build (14 Dec 2026).** The first SenseCAP Solar flashed with it (v1.19.0.5 or v1.19.0.6) seemed dead afterwards. The cause is being investigated, and the SenseCAP files are being withdrawn from the releases. If you already downloaded one, don't use it. The Heltec V4 builds are not affected.

| Board | Files | Fork additions | Installing |
| --- | --- | --- | --- |
| Heltec V4 MQTT observer | `heltec_v4_repeater_observer_mqtt-…` | Geofence (full list), impossible jump, spam run block | From DMC's observer firmware, update over Wi-Fi with `start ota` and upload the plain `.bin` (not `-merged.bin`, which is for a cable flash). |
| Heltec V4 repeater, without MQTT | `heltec_v4_repeater-…` | Geofence (prefix list), spam run block | For a first install, flash the `-merged.bin` at `0x0` by cable. Updating: `start ota` with the plain `.bin`, or by cable. |
| SenseCAP Solar repeater (nRF52) | `SenseCap_Solar_repeater-…` | Geofence (prefix list), spam run block | **Withdrawn: do not flash (see the warning above).** |

**Updating later.** From v1.19.0.10, the Heltec V4 observer can fetch new releases of this fork itself:

1. `ota check` shows whether there is a newer release. A new one can take about 10 minutes to show up.
2. `ota update` downloads and installs it, and then restarts the repeater. Your settings are kept.
3. `ver` shows the new version.

The repeater needs an internet connection for this, but you can also give the commands over LoRa. It never updates by itself. On an older version, or if `ota update` doesn't work, use `start ota` as in the table. The plain repeater has no `ota check` and `ota update`: always use `start ota` or the cable. For `start ota` you have to be near the repeater: without Wi-Fi it opens a network of its own, which you connect to.

Going back to DMC's firmware works with `start ota` and DMC's own `.bin`, and all settings are kept.

A suggested start, in dry run until the counts look right:

```
filter on
filter dryrun on
filter hash 2
filter hops 2 16
filter hops 3 16
filter hops 8 16
filter geo <lat> <lon> <km>     # observer only; otherwise load the prefix list, then: filter geo on
filter geo jump on              # observer only
filter loop on
```

Then watch `filter`, `filter stats geo`, `filter stats loop`, `filter stats hash` and `filter stats hops` for a few hours, and enforce with `filter dryrun off`.
