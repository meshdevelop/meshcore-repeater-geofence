# Release notes

What changed in each release of this fork, newest first. The "rmb build" workflow
puts the section of the version it releases at the top of the release notes on
GitHub, so add a `## v1.19.0.X` section here before starting a release.

## v1.19.0.8

- **Fixed:** the loop check setting was lost when updating from v1.19.0.6 or older. It now stays on. If you installed v1.19.0.7, check `filter loop`, and use `filter loop on` if it is off.
- **`filter geo channel`** no longer says "kept:" before the named channels when `*` is listed. With `*`, every group text is judged, including those channels.

## v1.19.0.7

- **Geofence:** a route that starts inside the circle and heads straight out of it is now dropped, even when most of its first known hops are already outside. Unknown first hops could let spam slip through. The MQTT `filter` message counts these drops as `geo.heading_out`.
- **DMC's changes up to 19 December 2026 merged in,** including new filter rules (channel whitelist, per-flow limiter, login sweep check, key rules, hop limits for unscoped floods). They are all off by default.
- **`filter loop` is now DMC's own version.** It does the same check, but the replies differ: `filter loop` shows only on or off, and `filter stats loop` has the total. Tools that read the old replies need an update.
- **Known problem, fixed in v1.19.0.8:** the update from an older version switches the loop check off. Use `filter loop on` to switch it on again.
