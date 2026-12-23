# Firmware releases and over-the-air updates

The T-Deck checks bemeshlink.app for a newer firmware at boot (15 s after start, once Wi-Fi is up) and
then every 6 hours, and the user can check from the **Mise à jour** app at any time. When a newer
version exists, the app tile gets a badge and a toast says so. Nothing installs without the user's
consent, and the device never restarts on its own.

```
release machine                    bemeshlink.app (home origin)            T-Deck
tools/release/release.py  ──────▶  /srv/firmware/tdeck-plus/<channel>/ ──▶ GET manifest.json
  pio run, sha256, Ed25519 sign      manifest.json (no-cache)               verify signature (ota_pubkey.h)
                                     bemeshlink-tdeck-plus-<v>.bin          stream .bin into the idle slot
                                     (immutable)                            sha256 == manifest? switch slot
```

## Manifest

`GET <api_base>/firmware/tdeck-plus/<channel>/manifest.json`, `<channel>` = `stable` or `beta`
(`api_base` defaults to `https://bemeshlink.app`, setting `api_base`).

```json
{
  "format": 1,
  "device": "tdeck-plus",
  "channel": "stable",
  "version": "0.2.0",
  "build": 200099,
  "git": "4f2c9e1",
  "date": "2026-12-18T09:30:00Z",
  "url": "bemeshlink-tdeck-plus-0.2.0.bin",
  "size": 2047693,
  "sha256": "55955d76…3978",
  "min_battery": 30,
  "notes": "Messages : les réactions…\nCarte : …",
  "signature": "dde3b251…0e0c"
}
```

| field | meaning |
|---|---|
| `format` | 1. A device rejects other values, so a breaking change gets a new number. |
| `device` | `tdeck-plus`. |
| `channel` | Must equal the path's channel: a stable device never installs a manifest copied from beta. |
| `version` | `MAJOR.MINOR.PATCH`, or `MAJOR.MINOR.PATCH-<tag>.N` on beta (`0.3.0-beta.1`). Components < 1000, N 1–98. |
| `build` | The version as one integer: `((MAJOR*1000 + MINOR)*1000 + PATCH)*100 + (N, or 99 for a release)`. The device recomputes it from `version` and rejects a mismatch, then offers the update only if it is greater than its own (`BML_VERSION`). A release sorts after its pre-releases; nothing older is ever offered, so replaying an old signed manifest cannot downgrade a device. |
| `url` | The image, relative to the manifest's folder (default) or absolute `https://`. Not signed: the `sha256` binds the bytes, wherever they come from. |
| `size`, `sha256` | Exact length and SHA-256 of the `.bin`. The download fails on any difference. |
| `min_battery` | Percent required unless on USB. The device never goes below 30. |
| `notes` | Release notes in French, plain UTF-8, one paragraph per line, at most 2000 bytes. Shown on the device. |
| `factory`, `factory_size`, `factory_sha256` | Factory image for a first install over USB from https://bemeshlink.app/flash.html: bootloader at 0x0, partition table at 0x8000, `boot_app0` at 0xE000 and the app at 0x10000, merged into one file for 0x0 (the web page writes it around the `nvs` partition, 0x9000 to 0xE000, so settings survive unless the user asks to erase). Relative to the manifest's folder. Not signed and ignored by devices; the web page checks the size and SHA-256 before writing. |
| `git`, `date` | Informational (`date` is shown as « publiée le 18 déc. »). |
| `signature` | Ed25519 signature (hex, 64 bytes) of the message below. |

Unknown keys are ignored, so fields can be added without breaking older devices.

### Signed message

The device rebuilds these exact UTF-8 bytes from the parsed fields and checks the signature with the
public key compiled into the firmware (`src/core/ota_pubkey.h`):

```
bemeshlink-firmware/1
device=<device>
channel=<channel>
version=<version>
build=<build>
size=<size>
sha256=<lowercase hex>
min_battery=<min_battery>
notes=<notes>
```

Lines end with `\n`; `notes` is last and may itself contain newlines; there is no trailing newline.
Implementations: `otam::signed_message()` (`src/apps/update/ota_manifest.cpp`) and `signed_message()`
(`tools/release/release.py`). `tests/test_update_manifest.cpp` checks a manifest written by `release.py`
against MeshCore's Ed25519 verifier, so the two cannot drift apart silently.

A manifest that fails the signature check is never offered; the app says « La version publiée n'a pas
la signature BeMeshLink. Elle est ignorée. »

## Release key

- Private key: `~/.config/bemeshlink/release-ed25519.key` (PEM, mode 600, folder 700) on the release
  machine. **Never in git.** Back it up offline: without it, no device running this firmware can be
  updated over the air again (only over USB).
- Public key: `src/core/ota_pubkey.h`, committed.
- Created once with `tools/release/release.py --keygen` (refuses to overwrite an existing key).

Rotating the key: generate a new pair, commit the new `ota_pubkey.h`, and ship that firmware signed with
the **old** key. Devices accept it, and from then on only the new key.

## Publishing a release

Every release goes to beta first, is tried on a real device, then is promoted: stable gets the very bytes
that were tested.

```sh
echo 0.6.0 > VERSION && git commit -am "Release 0.6.0"      # plain X.Y.Z: it can be promoted
# /tmp/notes.txt: the version's paragraph of CHANGELOG.md, in French, at most 2000 bytes
tools/release/release.py --channel beta --notes /tmp/notes.txt
tools/release/release.py --promote                           # after the checks below
tools/release/release.py --dry-run                           # print the manifest, write nothing
```

`release.py` reads `VERSION`, refuses uncommitted **or untracked** files (PlatformIO compiles every source
under `src/`, committed or not) and a version whose tag points elsewhere, runs `pio run`, then
`tests/run.sh` and the tool's own tests, and only then signs. It also refuses a pre-release on stable, an
image that does not contain the version string or does not fit an OTA slot, and a key that does not match
the committed public key. It writes `dist/firmware/tdeck-plus/<channel>/` with the image first and the
manifest last, and tags the commit `v<version>` (push it: `git push origin v<version>`). `--allow-dirty`
skips the tree checks and creates no tag.

`--promote` reads `dist/firmware/tdeck-plus/beta/` (checking its signature and hashes), writes the same
image and factory image to `stable/` and signs the manifest again for that channel; nothing is built.
Pass `--notes` to replace the notes. It refuses a pre-release such as `0.6.0-beta.1` (the version is
inside the image, so publish `0.6.0` to beta first) and a version older than what stable offers.

Upload the tree to the server's firmware folder (see the operator notes in brumesh-insight
`deploy/home/README.md`), images before manifests:

```sh
rsync -av --exclude manifest.json dist/firmware/ ops@<home>:~/.local/share/brumesh-home/firmware/
rsync -av dist/firmware/ ops@<home>:~/.local/share/brumesh-home/firmware/
```

To withdraw a release, put the previous manifest back; devices that already installed it keep it (no
downgrades), others stop seeing it.

Tests of the tool: `python3 -m unittest discover -s tools/release` (needs the `openssl` CLI).

## Release checklist

1. CI is green on the commit to release.
2. `CHANGELOG.md` has the version's paragraph, `docs/GUIDE.md` matches what changed, `VERSION` is bumped.
3. The release key is backed up offline.
4. Publish to beta, upload, and check that `curl https://bemeshlink.app/firmware/tdeck-plus/beta/manifest.json`
   shows the version.
5. On a real T-Deck running the previous stable, on the beta channel: install over the air, restart, wait
   60 s for « BeMeshLink X.Y.Z est installé », then send and receive a message.
6. On a second device, try the factory image (flash.html only serves stable, so flash it by USB; this erases
   the settings): `pio pkg exec -p platformio/tool-esptoolpy -- esptool.py --chip esp32s3 write_flash 0x0
   dist/firmware/tdeck-plus/beta/bemeshlink-tdeck-plus-X.Y.Z-factory.bin`
7. `--promote`, upload, check the stable manifest (version, `sha256` equal to beta's) and that
   https://bemeshlink.app/flash.html shows the version.
8. `git push origin v<version>`.

## Updating a dependency

Every entry of `lib_deps` is exact, transitive libraries included, and MeshCore is a commit (a tag can be
moved). To update one: change its version or SHA in `platformio.ini`, `rm -rf .pio`, then `pio run`,
`tests/run.sh` and `sim/build.sh`; check `pio pkg list` for a new or floating transitive dependency and
update `docs/THIRD-PARTY.md`. GitHub actions in `.github/workflows` are pinned by commit too.

## On the device

### Download and install (`src/core/ota_device.cpp`)

- Requires Wi-Fi and battery ≥ max(30 %, `min_battery`) or USB power, checked when the user taps
  **Installer**.
- The network worker (`net::run`, core 0, task watchdog suspended for the job) streams the body (`HTTPClient::writeToStream`, chunked or not) into the
  idle OTA slot with `Update.h`, hashing every byte (SHA-256). It never touches LVGL or the shared SPI
  bus; the UI polls `ota::progress()`. The user can leave the screen (the status bar shows
  `⬇ 42 %`) or cancel.
- Any failure (Wi-Fi lost, 20 s without data, HTTP error, wrong length, flash error, SHA-256 mismatch,
  image rejected by ESP-IDF's own check) aborts the slot. The boot slot is not touched until every check
  has passed, so the running firmware is always intact, and a retry starts from zero. Starting a new
  download first points the boot back at the running slot, in case an earlier download was ready but
  never rebooted into.
- On success the device asks before restarting (« Redémarrer » / « Plus tard »).

### Boot guard (rollback)

ESP-IDF's app rollback rolls back after one unconfirmed boot (a power cut included), and the Arduino
core marks every image valid immediately anyway. BeMeshLink keeps its own guard in NVS
(`ota_pend`, `ota_boots`, `ota_exp`, `ota_prev`, `ota_ver`, `ota_res`, `ota_skip`):

1. Just before switching slots, the download task records the new and previous slot labels and sets
   `ota_pend`.
2. Every boot, `initVariant()` (Arduino hook, after NVS init and before `setup()`) runs
   `ota::guard::on_boot()`: while pending, each boot of the new slot is counted.
3. After 60 s of mesh + UI running, the update app calls `ota::confirm()`: pending is cleared and the
   user gets « BeMeshLink 0.2.0 est installé. ».
4. A 4th boot that finds the counter at 3 (three boots that never reached 60 s) switches back to the
   previous slot and restarts. The old firmware then says « BeMeshLink 0.2.0 n'a pas pu démarrer.
   Retour à 0.1.0. » and stops badging that version (`ota_skip`); the user can still install it by hand.
5. If the slot that boots is not the expected one (bootloader fallback, USB flash), the guard forgets
   the update.

The decision logic is plain C++ in `core/ota.h` and tested on the host (`tests/test_update_guard.cpp`).

### Storage

NVS only: the keys above plus `ota_chan` (0 stable, 1 beta) and `ota_last` (epoch of the last
successful check). No SPIFFS.

## Simulator

Fixtures: `sim/fixtures/bemeshlink.app/firmware/tdeck-plus/{stable,beta}/manifest.json` (signed with a
throwaway key; the simulator does not check signatures). `BML_OTA_SIM` picks a scenario:
`uptodate`, `offline`, `battery`, `badsig`, `net`, `hash`, `confirming`, `rolledback`.
`src/apps/update/scenes.sh` renders every screen to `sim/out/upd_*.png`.
