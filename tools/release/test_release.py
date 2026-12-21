"""python3 -m unittest discover -s tools/release  (needs the openssl CLI)."""
import hashlib
import json
import tempfile
import unittest
from pathlib import Path

import release


class ReleaseTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.d = Path(self.tmp.name)
        self.key = self.d / "k" / "release.key"
        self.header = self.d / "ota_pubkey.h"
        release.keygen(self.key, self.header)
        self.bin = self.d / "firmware.bin"
        self.bin.write_bytes(b"\xe9" + b"\x01" * 4000 + b"0.2.0 0.3.0-beta.1")
        (self.d / "bootloader.bin").write_bytes(b"\xe9\x03\x02\x4f" + b"\x02" * 1000)
        (self.d / "partitions.bin").write_bytes(b"\xaa\x50" + b"\x03" * 3070)
        (self.d / "boot_app0.bin").write_bytes(b"\xff" * 4096 + b"\x00" * 4096)
        self.notes = self.d / "notes.txt"
        self.notes.write_text("Corrections « diverses »\n– écran plus net", encoding="utf-8")

    def tearDown(self):
        self.tmp.cleanup()

    def run_release(self, *extra, version="0.2.0"):
        return release.main(["--skip-build", "--allow-dirty", "--version", version, "--key", str(self.key),
                             "--pubkey-header", str(self.header), "--bin", str(self.bin),
                             "--build-dir", str(self.d), "--boot-app0", str(self.d / "boot_app0.bin"),
                             "--notes", str(self.notes), "--out", str(self.d / "out"), *extra])

    def test_version_codes_match_the_device(self):
        self.assertEqual(release.version_code("0.1.0"), 100099)
        self.assertEqual(release.version_code("1.2.3-beta.4"), 100200304)
        self.assertLess(release.version_code("1.2.3-rc.1"), release.version_code("1.2.3"))
        for bad in ("1.2", "1.2.3-beta", "1.2.3-beta.99", "1000.0.0", "v1.0.0"):
            self.assertEqual(release.version_code(bad), 0, bad)

    def test_key_is_private_and_never_replaced(self):
        self.assertEqual(self.key.stat().st_mode & 0o777, 0o600)
        with self.assertRaises(SystemExit):
            release.keygen(self.key, self.header)
        self.assertEqual(len(release.committed_public_key(self.header)), 32)

    def test_release_is_signed_with_the_committed_key(self):
        self.run_release()
        folder = self.d / "out" / "tdeck-plus" / "stable"
        m = json.loads((folder / "manifest.json").read_text(encoding="utf-8"))
        self.assertEqual((folder / m["url"]).read_bytes(), self.bin.read_bytes())
        self.assertEqual(m["build"], 200099)
        self.assertTrue(release.verify(release.signed_message(m), bytes.fromhex(m["signature"]),
                                       release.committed_public_key(self.header)))
        m["notes"] += "!"
        self.assertFalse(release.verify(release.signed_message(m), bytes.fromhex(m["signature"]),
                                        release.committed_public_key(self.header)))

    def test_factory_image_is_what_pio_upload_writes(self):
        self.run_release()
        folder = self.d / "out" / "tdeck-plus" / "stable"
        m = json.loads((folder / "manifest.json").read_text(encoding="utf-8"))
        factory = (folder / m["factory"]).read_bytes()
        self.assertEqual(m["factory"], "bemeshlink-tdeck-plus-0.2.0-factory.bin")
        self.assertEqual((m["factory_size"], m["factory_sha256"]), (len(factory), hashlib.sha256(factory).hexdigest()))
        for offset, name in ((0x0, "bootloader.bin"), (0x8000, "partitions.bin"), (0xE000, "boot_app0.bin")):
            part = (self.d / name).read_bytes()
            self.assertEqual(factory[offset:offset + len(part)], part, name)
        self.assertEqual(factory[1004:0x8000], b"\xff" * (0x8000 - 1004))
        self.assertEqual(factory[0x10000:], self.bin.read_bytes())

    def test_factory_parts_must_not_overlap(self):
        (self.d / "bootloader.bin").write_bytes(b"\xe9" + b"\x00" * 0x8000)
        with self.assertRaises(SystemExit):
            self.run_release()

    def test_refuses_a_key_that_devices_do_not_trust(self):
        other = self.d / "other.h"
        other.write_text(release.pubkey_header(bytes(32)), encoding="utf-8")
        with self.assertRaises(SystemExit):
            self.run_release("--pubkey-header", str(other))

    def test_guards(self):
        with self.assertRaises(SystemExit):   # pre-release on stable
            self.run_release(version="0.3.0-beta.1")
        self.run_release("--channel", "beta", version="0.3.0-beta.1")
        with self.assertRaises(SystemExit):   # image built from another VERSION
            self.run_release(version="0.4.0")

    def test_dry_run_writes_nothing(self):
        self.run_release("--dry-run")
        self.assertFalse((self.d / "out").exists())


if __name__ == "__main__":
    unittest.main()
