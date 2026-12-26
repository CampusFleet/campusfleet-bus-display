#!/usr/bin/env python3
"""Collects the three flash images of a build into a release folder with SHA256SUMS and manifest.json.

    python3 tools/release_manifest.py --build build --out dist --idf v5.5.6 --server-key <base64url>

manifest.json is what the platform pins in src/lib/bus-display/firmware.ts:
    {"version", "chip": "ESP32", "idf", "files": [{"name", "offset", "size", "sha256"}], "wiringVersion", "serverKey"}
Offsets come from the build's flasher_args.json and must be the documented ones (bootloader 0x1000,
partition table 0x8000, app 0x10000).
"""
import argparse
import hashlib
import json
import pathlib
import re
import shutil
import sys

WIRING_VERSION = 1  # platform shared/wiring.ts WIRING_VERSION
EXPECTED = {
    "bootloader.bin": 0x1000,
    "partition-table.bin": 0x8000,
    "campusfleet-bus-display.bin": 0x10000,
}
KEY_RE = re.compile(r"^[A-Za-z0-9_-]{42}[AEIMQUYcgkosw048]$")  # 32 bytes, canonical base64url


def fail(message: str) -> None:
    sys.exit("release_manifest: " + message)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", default="build", type=pathlib.Path)
    parser.add_argument("--out", default="dist", type=pathlib.Path)
    parser.add_argument("--idf", required=True, help='ESP-IDF version, e.g. "v5.5.6"')
    parser.add_argument("--server-key", required=True, help="CONFIG_CF_SERVER_SEAL_PUBKEY of this build")
    parser.add_argument("--version-file", default="version.txt", type=pathlib.Path)
    args = parser.parse_args()

    version = args.version_file.read_text(encoding="utf-8").strip()
    if not re.fullmatch(r"\d+\.\d+\.\d+", version):
        fail("version.txt must hold a version like 1.0.0")
    if not KEY_RE.match(args.server_key):
        fail("the server key is not a 43-character base64url X25519 public key")

    desc = json.loads((args.build / "project_description.json").read_text(encoding="utf-8"))
    if desc.get("project_version") != version:
        fail("the build is version %r, version.txt says %r" % (desc.get("project_version"), version))
    if desc.get("target") != "esp32":
        fail("the build is for %r, not esp32" % desc.get("target"))
    config = json.loads((args.build / "config" / "sdkconfig.json").read_text(encoding="utf-8"))
    if config.get("CF_SERVER_SEAL_PUBKEY") != args.server_key:
        fail("the build trusts %r, not the given server key" % config.get("CF_SERVER_SEAL_PUBKEY"))

    flasher = json.loads((args.build / "flasher_args.json").read_text(encoding="utf-8"))
    by_name = {pathlib.Path(path).name: (int(offset, 16), args.build / path) for offset, path in flasher["flash_files"].items()}
    if set(by_name) != set(EXPECTED):
        fail("unexpected flash files: %s" % sorted(by_name))

    args.out.mkdir(parents=True, exist_ok=True)
    files = []
    sums = []
    for name, offset in sorted(EXPECTED.items(), key=lambda item: item[1]):
        built_offset, path = by_name[name]
        if built_offset != offset:
            fail("%s is at 0x%x in this build, expected 0x%x" % (name, built_offset, offset))
        data = path.read_bytes()
        digest = hashlib.sha256(data).hexdigest()
        shutil.copyfile(path, args.out / name)
        files.append({"name": name, "offset": offset, "size": len(data), "sha256": digest})
        sums.append("%s  %s\n" % (digest, name))

    manifest = {
        "version": version,
        "chip": "ESP32",
        "idf": args.idf,
        "files": files,
        "wiringVersion": WIRING_VERSION,
        "serverKey": args.server_key,
    }
    (args.out / "SHA256SUMS").write_text("".join(sums), encoding="utf-8")
    (args.out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(manifest, indent=2))


if __name__ == "__main__":
    main()
