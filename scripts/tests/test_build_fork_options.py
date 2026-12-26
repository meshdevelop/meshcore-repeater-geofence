"""Check the fork options in build.sh: FORK_TAG, FORK_OTA_URL and DISABLE_PULL_OTA."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

BUILD = Path(__file__).resolve().parents[2] / "build.sh"
ENV = "heltec_v4_repeater_observer_mqtt"


class ForkOptionsTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        (self.root / "scripts").mkdir()
        (self.root / "bin").mkdir()
        shutil.copy(BUILD, self.root / "build.sh")
        shutil.copy(BUILD.parent / "scripts/poll-ota-variants.txt", self.root / "scripts")
        for path, source in {
            "bin/git": "#!/usr/bin/env bash\necho abcdef0\n",
            "bin/pio": """#!/usr/bin/env bash
if [ "$1" = project ]; then
  echo '[]'
  exit 0
fi
if [ "$1" = run ] && [ "$2" = -e ]; then
  printf '%s\\n' "$PLATFORMIO_BUILD_FLAGS" >> "$BUILD_TEST_FLAGS_LOG"
fi
""",
            "scripts/fetch_mbedtls_4k.sh": "#!/usr/bin/env bash\nexit 0\n",
        }.items():
            script = self.root / path
            script.write_text(source)
            script.chmod(0o755)
        self.flags_log = self.root / "flags.log"
        self.variables = {key: value for key, value in os.environ.items()
                          if key not in ("PLATFORMIO_BUILD_FLAGS", "FORK_TAG", "FORK_OTA_URL", "DISABLE_PULL_OTA")}
        self.variables.update(PATH=str(self.root / "bin") + os.pathsep + os.environ["PATH"],
                              BUILD_TEST_FLAGS_LOG=str(self.flags_log), FIRMWARE_VERSION="v1.19.0")

    def flags(self, **variables):
        result = subprocess.run(["bash", "build.sh", "build-firmware", ENV], cwd=self.root,
                                env={**self.variables, **variables}, text=True, capture_output=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        lines = self.flags_log.read_text().splitlines()
        self.assertEqual(len(lines), 1)
        return lines[0]

    def test_default_keeps_dmc_tag_and_ota(self):
        line = self.flags()
        self.assertIn("-DFIRMWARE_VERSION='\"v1.19.0-dutchmeshcore.nl-observer-mqtt-abcdef0\"'", line)
        for name in ("OTA_MANIFEST_BASE", "OTA_MANIFEST_BASE_STABLE", "OTA_MANIFEST_BASE_DEV",
                     "OTA_MANIFEST_BASE_POLL"):
            self.assertEqual(line.count(f"-D{name}="), 1, name)

    def test_fork_tag(self):
        line = self.flags(FORK_TAG="-rmb")
        self.assertIn("-DFIRMWARE_VERSION='\"v1.19.0-rmb-observer-mqtt-abcdef0\"'", line)
        self.assertNotIn("dutchmeshcore.nl-", line.split("-DOTA_VARIANT")[0])

    def test_disable_pull_ota_removes_every_update_url(self):
        line = self.flags(DISABLE_PULL_OTA="1", PLATFORMIO_BUILD_FLAGS="-DKEEP_ME")
        self.assertNotIn("OTA_MANIFEST_BASE", line)
        self.assertNotIn("ota.dutchmeshcore.nl", line)
        self.assertIn("-DKEEP_ME", line)
        self.assertIn("-DOTA_VARIANT='\"heltec_v4_repeater_observer_mqtt\"'", line)
        self.assertIn("-DFIRMWARE_VERSION=", line)
        self.assertIn("-DFIRMWARE_BUILD_DATE=", line)

    def test_disable_pull_ota_other_values_change_nothing(self):
        self.assertEqual(self.flags(DISABLE_PULL_OTA="0").count("-DOTA_MANIFEST_BASE"), 4)

    def test_default_checks_over_plain_http(self):
        self.assertNotIn("OTA_CHECK_HTTPS", self.flags())

    def test_fork_ota_url_replaces_prod_and_beta_and_drops_poll(self):
        for url in ("https://example.github.io/repo/ota", "https://example.github.io/repo/ota/"):
            with self.subTest(url):
                self.flags_log.unlink(missing_ok=True)
                line = self.flags(FORK_OTA_URL=url)
                for name in ("OTA_MANIFEST_BASE", "OTA_MANIFEST_BASE_STABLE", "OTA_MANIFEST_BASE_DEV"):
                    self.assertEqual(line.count(f"-D{name}='\"https://example.github.io/repo/ota/v\"'"), 1, name)
                self.assertNotIn("OTA_MANIFEST_BASE_POLL", line)   # the firmware refuses checks on that address
                self.assertNotIn("ota.dutchmeshcore.nl", line)
                self.assertIn("-DOTA_CHECK_HTTPS=1", line)

    def test_disable_pull_ota_wins_from_fork_ota_url(self):
        line = self.flags(FORK_OTA_URL="https://example.github.io/repo/ota", DISABLE_PULL_OTA="1")
        self.assertNotIn("OTA_MANIFEST_BASE", line)

    def test_fork_ota_url_must_be_https(self):
        for url in ("http://example.org/ota", "https://example.org/o'ta"):
            result = subprocess.run(["bash", "build.sh", "build-firmware", ENV], cwd=self.root,
                                    env={**self.variables, "FORK_OTA_URL": url}, text=True, capture_output=True)
            self.assertNotEqual(result.returncode, 0, url)


if __name__ == "__main__":
    unittest.main()
