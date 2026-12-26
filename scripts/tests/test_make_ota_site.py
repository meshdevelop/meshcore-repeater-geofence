"""Check scripts/make_ota_site.py: the files `ota update` reads from GitHub Pages."""
import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from make_ota_site import make_site  # noqa: E402

BASE = "https://meshdevelop.github.io/meshcore-repeater-geofence/ota"
ENV = "heltec_v4_repeater_observer_mqtt"
PARTSIG = "1:2:9000:5000,0:10:10000:640000"


def image(**urls):
    urls = {"native": f"{BASE}/v", "stable": f"{BASE}/v", "dev": f"{BASE}/v", **urls}
    return b"\xe9app" + b"".join(f"ota-base-{n}:{u}".encode() + b"\0" for n, u in urls.items() if u) + b"end"


class MakeOtaSiteTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.out = Path(self.temp.name) / "out"
        self.site = Path(self.temp.name) / "site"
        self.out.mkdir()
        (self.out / f"{ENV}.partsig").write_text(PARTSIG + "\n")

    def add(self, version="v1.19.0.10", data=None, commit="abcdef0"):
        name = f"{ENV}-{version}-{commit}"
        (self.out / f"{name}.bin").write_bytes(image() if data is None else data)
        (self.out / f"{name}-merged.bin").write_bytes(b"\xe9merged")

    def make(self, version="v1.19.0.10", base=BASE):
        return json.loads(make_site(self.out, ENV, version, base, self.site).read_text())

    def test_release(self):
        self.add()
        name = f"{ENV}-v1.19.0.10-abcdef0.bin"
        self.assertEqual(self.make(), {"file": f"{BASE}/fw/{name}", "version": "v1.19.0.10", "baseVersion": "v1.19.0",
                                       "build": 10, "hash": "abcdef0", "partSig": PARTSIG})
        self.assertEqual((self.site / "ota/fw" / name).read_bytes(), image())
        self.assertEqual([p.name for p in (self.site / "ota/fw").iterdir()], [name])

    def test_version_without_build_number(self):
        self.add("v1.20.0")
        manifest = self.make("v1.20.0")
        self.assertEqual(manifest["baseVersion"], "v1.20.0")
        self.assertNotIn("build", manifest)

    def test_refuses_firmware_that_updates_from_elsewhere(self):
        for name in ("native", "stable", "dev", "poll"):
            with self.subTest(name):
                self.add(data=image(**{name: "https://ota.dutchmeshcore.nl/mqtt/v"}))
                with self.assertRaisesRegex(ValueError, f"'{name}'"):
                    self.make()

    def test_refuses_firmware_without_update_address(self):
        self.add(data=b"\xe9app")
        with self.assertRaisesRegex(ValueError, "no update address"):
            self.make()

    def test_refuses_missing_partition_signature(self):
        self.add()
        (self.out / f"{ENV}.partsig").write_text("")
        with self.assertRaisesRegex(ValueError, "partsig"):
            self.make()

    def test_refuses_no_or_two_builds(self):
        with self.assertRaisesRegex(ValueError, "found 0"):
            self.make()
        self.add()
        self.add(commit="1234567")
        with self.assertRaisesRegex(ValueError, "found 2"):
            self.make()

    def test_refuses_what_does_not_fit_the_firmware(self):
        base = "https://example.org/" + "x" * 150
        self.add(data=image(native=f"{base}/v", stable=f"{base}/v", dev=f"{base}/v"))
        with self.assertRaisesRegex(ValueError, "too long"):
            self.make(base=base)

    def test_refuses_plain_http_and_bad_version(self):
        self.add()
        with self.assertRaisesRegex(ValueError, "https"):
            self.make(base="http://example.org/ota")
        with self.assertRaisesRegex(ValueError, "version"):
            self.make(version="1.19")


if __name__ == "__main__":
    unittest.main()
