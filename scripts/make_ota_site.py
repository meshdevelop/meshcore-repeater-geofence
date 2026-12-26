#!/usr/bin/env python3
"""Make the files `ota update` reads (meshdevelop fork), for GitHub Pages.

    <site>/ota/v/<env>.json     version, partition signature and address of the firmware
    <site>/ota/fw/<file>.bin    the firmware

Published at <base-url>, e.g. https://meshdevelop.github.io/meshcore-repeater-geofence/ota.
Stops when the firmware would not follow this address itself, so a published
build can always be updated again.
"""
import argparse
import json
from pathlib import Path
import re
import shutil
import sys

# Buffer sizes in ESP32Board::otaFromManifestImpl, terminator included.
MAX_URL, MAX_VERSION, MAX_HASH, MAX_PARTSIG = 200, 40, 24, 256

VERSION = re.compile(r"^(v\d+\.\d+\.\d+)(?:\.(\d+))?$")
CHANNEL = re.compile(rb"ota-base-(native|stable|dev|poll):([^\0]+)\0")


def fail(message):
    raise ValueError(message)


def find_firmware(out, env, version):
    pattern = re.compile(re.escape(f"{env}-{version}-") + r"([0-9a-f]{7,})\.bin$")
    found = [(p, m.group(1)) for p in sorted(Path(out).iterdir()) if (m := pattern.match(p.name))]
    if len(found) != 1:
        fail(f"expected one {env}-{version}-<hash>.bin in {out}, found {len(found)}")
    return found[0]


def check_channels(image, base):
    channels = {name.decode(): url.decode("ascii", "replace") for name, url in CHANNEL.findall(image)}
    if "native" not in channels:
        fail("the firmware has no update address")
    for name, url in channels.items():
        if url != f"{base}/v":
            fail(f"update channel '{name}' of the firmware is {url}, not {base}/v")


def make_site(out, env, version, base_url, site):
    base = base_url.rstrip("/")
    if not base.startswith("https://"):
        fail("the base address must be https")
    parsed = VERSION.match(version)
    if not parsed:
        fail(f"version must look like v1.19.0.1, got '{version}'")
    firmware, commit = find_firmware(out, env, version)
    image = firmware.read_bytes()
    if image[:1] != b"\xe9":
        fail(f"{firmware.name} is not an ESP32 app image")
    check_channels(image, base)
    partsig_file = Path(out) / f"{env}.partsig"
    partsig = partsig_file.read_text().strip() if partsig_file.exists() else ""
    if not partsig:
        fail(f"{partsig_file.name} is missing or empty")

    manifest = {"file": f"{base}/fw/{firmware.name}", "version": version, "baseVersion": parsed.group(1),
                "hash": commit, "partSig": partsig}
    if parsed.group(2):
        manifest["build"] = int(parsed.group(2))
    for key, size in (("file", MAX_URL), ("version", MAX_VERSION), ("hash", MAX_HASH), ("partSig", MAX_PARTSIG)):
        if len(manifest[key]) >= size:
            fail(f"'{key}' is too long for the firmware: {len(manifest[key])} characters, at most {size - 1}")

    root = Path(site) / "ota"
    (root / "v").mkdir(parents=True, exist_ok=True)
    (root / "fw").mkdir(exist_ok=True)
    shutil.copy(firmware, root / "fw" / firmware.name)
    path = root / "v" / f"{env}.json"
    path.write_text(json.dumps(manifest) + "\n")
    return path


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("out", "env", "version", "base-url", "site"):
        ap.add_argument(f"--{name}", required=True)
    args = ap.parse_args()
    try:
        path = make_site(args.out, args.env, args.version, args.base_url, args.site)
    except ValueError as error:
        print(f"::error::{error}", file=sys.stderr)
        return 1
    print(path.read_text(), end="")
    return 0


if __name__ == "__main__":
    sys.exit(main())
