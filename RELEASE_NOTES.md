# Release notes

What changed in each release of this fork, newest first. The "rmb build" workflow
puts the section of the version it releases at the top of the release notes on
GitHub, so add a `## v1.19.0.X` section here before starting a release.

## v1.19.0.14

- **Less memory used, Heltec V4 observer only:** once the web panel has been used, it keeps 8 KB less memory. `get mqtt.stacks` shows how much room it has left, behind `a=`.
- **Changed, plain Heltec V4 repeater only:** it now refuses `filter geo <lat> <lon> <km>` and `filter geo jump`. They need the full repeater list, which this build can't download, so they did nothing there. Use the prefix list: `filter geo prefix add ...`, then `filter geo on`.

## v1.19.0.13

**After updating, check the memory:** run `ota check` and `filter geo update` once. This version needs about 10 KB more memory. If one of them complains about memory, please report it.

- **New: a plain Heltec V4 repeater,** for places without Wi-Fi: `heltec_v4_repeater`. The geofence uses the prefix list there, which you load with commands. `filter geo run` works too. `filter geo jump` and a circle do nothing on it, and there is no `ota update`.
- **Changed:** the largest MQTT filter message fits again, with room to spare, now that DMC's part has grown.

**New from DMC:**

- **More rules:** 64 sender rules and 64 text rules instead of 8 of each, and longer ones. `filter rules` shows how many are in use.
- **`filter forged dm on`** also drops direct messages that start with made-up hops. Off by default.
- **Fixed:** saving custom MQTT broker settings from the app could restart a Heltec V4.
- **MQTT:** packets carry the time they were heard and their frequency error. Neighbours are now sent to the Dutch and EU analyzers by default; `set mqtt.neighbors off` stops that.

## v1.19.0.12

**After updating, switch the new rule on:** `filter geo run on`. It is off by default, and needs the geofence to be on.

- **New: `filter geo run`,** for the spam that looks almost real. During a spam run, the repeater drops every channel message that came through your geofence circle, until the run is over. A run is on while spam rules dropped 10 messages in 10 minutes, or 20 messages came through the circle in 30 minutes. It works on Public only, unless you add channels: `filter geo run channel add #nl`. `filter geo run` shows whether a run is going on.
- **What to expect:** on two days of messages, 11 of 1,063 spam messages were missed instead of 26. The price is real messages through that area during a run: 8 more were dropped. It works with the prefix list too.
- **Also new in the documentation:** how to block the repeater where the spam enters. That needs no new firmware.

**Changed by DMC:** a radio fix (protection against a receiver that gets stuck) now also works with receive power save, `radio.rxps`. With power save off, the default, you should notice nothing. DMC had not tested it on a radio yet.

**MQTT:** the `geo` block has a `run` part (`active`, `dropped`, `runs`) while the new rule is on.

## v1.19.0.11

**After updating, switch the new rule on:** `filter geo jump on`. It is off by default.

- **New: `filter geo jump`,** against the spam that has been getting past the geofence since 29 December. The spammer now starts the path with a few made-up hops from another part of the country. The rule finds the impossible jump from there to where the message really entered the mesh, and lets the geofence judge the path from that point. On one evening of messages it caught all 12 spam messages. It also dropped 18 ordinary messages with the same kind of made-up path, which the spammer probably resent, and none of the other 553. Needs the geofence to be on.

**Changed by DMC, so you may notice:**

- **The web panel** only answers on the IP address or a local name (such as `name.local` or `name.lan`). With another DNS name, your browser is sent on to the IP address. It has a new Neighbours tab with a list and a map.
- **The page behind `start ota`** now asks for user `admin` and your admin password.

**MQTT:** the `geo` block has `jump_km` and `jump` when the new rule is used.

## v1.19.0.10

- **New: `ota check` and `ota update` work, and install the latest release of this fork.** The repeater downloads it over its own network connection, so you can also give the command over LoRa. It never updates by itself. A new release can take 10 minutes to show up.
- **`ota branch prod` and `beta` both mean this fork's latest release,** and `poll` is not available. No channel leads to an official DMC build.
- **Install this version with `start ota` once more:** older versions don't have `ota update`.

Nothing else has changed since v1.19.0.9.

## v1.19.0.9

DMC's changes up to 26 December 2026 merged in. The geofence itself has not changed.

- **New: `filter forged`** drops channel messages whose first hops are all on a list of made-up hops. The list is empty, so the rule does nothing until you fill it. `docs/packet_filter_reference.md` has a list for the generator behind most spam on the Dutch channels. These are hashes of real repeaters, so try it with `filter dryrun on` first. The rule runs before the geofence: what it drops is no longer in the geofence's count.
- **New: `filter air`** shows how much airtime each neighbour used in the past hour. `filter air gate on` (off by default) stops relaying channel messages and adverts from a neighbour at the limit. It also hits busy repeaters that do nothing wrong, so look at the numbers first.
- **Fixed:** overlong commands and malformed radio packets could read or write outside their memory.
- **Fixed:** `set mqttN.extras` answered OK, but went back to the default at every save. If you changed it before, check it with `get mqttN.extras`.
- **Fixed:** group data on a blocked channel no longer uses up the rate limit that allowed channels share.
- **Changed:** the repeater's name on your network is now `meshcore-<name>-<6 characters of its key>`, also on Wi-Fi.
- **Changed:** `ping` and `ota check` over LoRa answer with the result instead of "started".
- **MQTT:** the `filter` message has two extra blocks, `forged` and `air_gate`. The `config` topic is on by default for new installs only; an update keeps your setting.

## v1.19.0.8

- **Fixed:** the loop check setting was lost when updating from v1.19.0.6 or older. It now stays on. If you installed v1.19.0.7, check `filter loop`, and use `filter loop on` if it is off.
- **`filter geo channel`** no longer says "kept:" before the named channels when `*` is listed. With `*`, every group text is judged, including those channels.

## v1.19.0.7

- **Geofence:** a route that starts inside the circle and heads straight out of it is now dropped, even when most of its first known hops are already outside. Unknown first hops could let spam slip through. The MQTT `filter` message counts these drops as `geo.heading_out`.
- **DMC's changes up to 19 December 2026 merged in,** including new filter rules (channel whitelist, per-flow limiter, login sweep check, key rules, hop limits for unscoped floods). They are all off by default.
- **`filter loop` is now DMC's own version.** It does the same check, but the replies differ: `filter loop` shows only on or off, and `filter stats loop` has the total. Tools that read the old replies need an update.
- **Known problem, fixed in v1.19.0.8:** the update from an older version switches the loop check off. Use `filter loop on` to switch it on again.
