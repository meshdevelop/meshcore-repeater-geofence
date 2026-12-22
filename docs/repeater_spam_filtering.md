# Spam filtering on MeshCore repeaters

*Nederlandse versie: [repeater_spam_filtering_nl.md](repeater_spam_filtering_nl.md)*

A repeater relays every flood it hears, so one misbehaving node or spammer can fill the airtime of a whole region. This page explains what a repeater can do about that, in two parts:

1. **The packet filter of Dutch-MeshCore (DMC).** Part of DMC's repeater firmware, on top of the MeshCore firmware it is based on.
2. **The additions in this fork** (`meshdevelop/meshcore-repeater-geofence`): a geofence that recognises spam by where it enters the mesh, and a check for packets that went round a loop.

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
| Sender and text rules, `filter sender add …`, `filter text add …` | Block, throttle (one per N seconds) or dose (a percentage) group texts by sender name or text pattern. Only on channels the repeater can read: Public plus the watch list (`filter watch add`). Allow exceptions with `filter allow add`. | None | `filter stats sender`, `filter stats text` |
| Malformed messages, `filter malformed on` | Drops Public group texts with a bad timestamp, structure, empty text or invalid UTF-8. | Off | `filter stats malformed` |
| Message age, `filter age <minutes>` | Drops group texts stamped too far in the past or future (replays). Needs a correct repeater clock. | Off | `filter stats age` |
| Minimum SNR, `filter snr <dB>` | Doesn't relay floods heard below that SNR. Careful at the edge of the mesh. | Off | `filter stats snr` |

Type numbers are listed by `filter types`: `00` request, `01` response, `02` DM, `03` ACK, `04` advert, `05` group text, `06` group data, `07` anonymous request, `08` path, `09` trace, `10` multipart, `11` control.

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

Both rules hook into DMC's filter: they follow `filter on/off` and `filter dryrun`, their drops count towards the saved airtime, and they report their own statistics. Their settings live in their own files (`/geofence_prefs`, `/loop_prefs`), so they survive a firmware update in either direction, including a visit to DMC's firmware, and `filter reset` leaves them alone. On DMC firmware the commands answer `Filter: command error`.

### Geofence: recognising spam by where it enters the mesh

**The problem.** A spammer can pick any sender name and any text, so sender and text rules are easy to dodge. What a spammer cannot fake is the path: every repeater that relays a packet adds its own ID, and the first hops are close to where the packet entered the mesh.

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

**Availability.** The full location list needs the memory of an ESP32, and is only downloaded by observer builds with Wi-Fi. Other boards, such as the SenseCAP Solar (nRF52), use a **prefix list** instead: the 3-byte prefixes of the repeaters inside the circle (up to 256), entered by CLI. It judges paths the same way, and in a test it was slightly more lenient than the full list.

The CLI lines for the Amsterdam circle (52.37 4.90, 15 km) are published daily with the location list, on [the index page](https://meshdevelop.github.io/meshcore-repeater-locations/):

1. **First time:** send the lines of [`geo/amsterdam-15/load.txt`](https://meshdevelop.github.io/meshcore-repeater-locations/geo/amsterdam-15/load.txt) as CLI commands, then `filter geo on`.
2. **Check:** the last line, `filter geo prefix`, replies with the count and CRC; they should match the index page.
3. **Updating:** the list doesn't update itself. Now and then, run `filter geo prefix`, and send the lines of `geo/amsterdam-15/from-<crc>.txt` for the CRC it shows: only the changes. If the index page has no file for that CRC, use `load.txt` again. When the CRC already matches, there is nothing to do.

For another circle, `scripts/geo_prefix_cmds.py` makes the lines from the published `repeaters.csv`:

```
python3 scripts/geo_prefix_cmds.py repeaters.csv 52.37 4.90 15
```

Details in `docs/packet_filter_reference.md`, under "The prefix list".

### Repeated hops: dropping packets that went round a loop

A repeater relays a flood only once, so a path in which the same repeater ID occurs twice means the packet went round a loop somewhere, or the path was forged. Relaying it again only spends airtime.

```
filter loop on                  # off by default
filter loop                     # status and drops
filter stats loop               # drops, with the three packet types most affected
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

Releases are on the [releases page](https://github.com/meshdevelop/meshcore-repeater-geofence/releases), for two boards:

> **⚠️ Do not flash the SenseCAP Solar build (14 Dec 2026).** The first SenseCAP Solar flashed with it (v1.19.0.5 or v1.19.0.6) seemed dead afterwards. The cause is being investigated, and the SenseCAP files are being withdrawn from the releases. If you already downloaded one, don't use it. The Heltec V4 build is not affected.

| Board | Files | Fork additions | Installing |
| --- | --- | --- | --- |
| Heltec V4 MQTT observer | `heltec_v4_repeater_observer_mqtt-…` | Geofence and loop check | From DMC's observer firmware, update over Wi-Fi with `start ota` and upload the plain `.bin` (not `-merged.bin`, which is for a cable flash). |
| SenseCAP Solar repeater (nRF52) | `SenseCap_Solar_repeater-…` | Geofence (prefix list) and loop check | **Withdrawn: do not flash (see the warning above).** |

Going back to DMC's firmware works the same way, and all settings are kept.

A suggested start, in dry run until the counts look right:

```
filter on
filter dryrun on
filter hash 2
filter hops 2 16
filter hops 3 16
filter hops 8 16
filter geo <lat> <lon> <km>     # Heltec build only
filter loop on
```

Then watch `filter`, `filter stats geo`, `filter stats loop`, `filter stats hash` and `filter stats hops` for a few hours, and enforce with `filter dryrun off`.
