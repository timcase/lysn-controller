# Over-the-air updates

The firmware can install a signed release over HTTPS into its spare
application slot, and return to the previous one if the new one fails to
start. Updates are started by hand on the screen. Nothing checks or installs
on its own, See
[release hosting](RELEASE_HOSTING.md).

## Updating from the screen

Open Settings, choose Device and tap **Check for updates**. If a newer
release is offered, tap **Install update**, then **Install**. The screen
shows the download and verification, stays on, and can't be left until the
controller restarts or the install fails. Music keeps playing on the player,
but the controls are unavailable for that time, usually under a minute.

A failure says what went wrong and offers **Retry**, which checks again and
asks again before installing. After a rollback a notice appears once, and
the Device page keeps a note until the next download overwrites that slot.

Restart, factory reset and saving a setting that restarts are refused during
an install and while new firmware is still being accepted.

The server is compiled in as `CONFIG_LYSN_UPDATE_MANIFEST_URL`, checked
against the public CA bundle. An empty value disables the
check button.

## Flash layout

16 MB flash:

| Partition  | Offset     | Size      | Use                            |
| ---------- | ---------- | --------- | ------------------------------ |
| bootloader | `0x0`      | 32 KB max | with rollback enabled          |
| table      | `0x8000`   | 4 KB      |                                |
| `nvs`      | `0x9000`   | 24 KB     | settings; unchanged            |
| `otadata`  | `0xf000`   | 8 KB      | which slot to boot             |
| `phy_init` | `0x11000`  | 4 KB      | unused by this configuration   |
| `ota_0`    | `0x20000`  | 6 MB      | application slot               |
| `ota_1`    | `0x620000` | 6 MB      | application slot               |
| free       | `0xc20000` | 3.9 MB    | for later use                  |

A signed image is about 1.8 MB. Changing the partition table needs USB, so
the slots are far larger than needed today.

## Signing key

Every build signs the application with `secure_boot_signing_key.pem` in the
project directory (ignored by Git). Create it once:

```sh
idf.py secure-generate-signing-key --version 2 --scheme rsa3072 \
    secure_boot_signing_key.pem
```

Back it up somewhere safe and offline. The running firmware only accepts
updates signed with the key it was signed with, so losing the key means
updating by USB.

## Migrating a board over USB

Needed once, from a build with the old single `factory` partition.

1. Back up the whole flash. It contains the Wi-Fi password, so keep it
   private and outside the repository:

   ```sh
   umask 077
   mkdir -p ~/.local/share/lysn-controller-backups
   cd ~/.local/share/lysn-controller-backups
   esptool.py -p PORT --after no_reset read_flash 0 0x1000000 flash.bin
   esptool.py -p PORT --before no_reset verify_flash 0 flash.bin
   ```

2. From the project, build with `wifi_credentials.h` present and your
   signing key in place, then flash:

   ```sh
   idf.py build
   idf.py -p PORT flash monitor
   ```

   This replaces the bootloader and partition table, writes the app to
   `ota_0` and initializes `otadata`. It does not write `nvs`. Don't use
   `erase-flash`, which deletes the saved settings. Don't disconnect the
   board while flashing; if it is interrupted, run the command again (the
   ROM bootloader can't be damaged this way).

To go back, restore the backup:

```sh
esptool.py -p PORT write_flash 0 flash.bin
```

Use `idf.py flash`, not `app-flash`, from then on: `app-flash` writes only
`ota_0`, even when the board is booting `ota_1`.

## Releases

Images are published to [GitHub Releases][releases]. The manifest is served
from `updates.controller.lysn.bar`, a static Cloudflare Worker in `updates/`,
so the images can move without stranding installed controllers. Published
images must not contain Wi-Fi credentials.

Set the version in `version.txt` (`MAJOR.MINOR.PATCH`), commit and push.
Then, with the ESP-IDF environment loaded and `gh` signed in and
`cf auth login` done:

```sh
tools/publish_release.rb build
tools/publish_release.rb publish
```

`publish` uploads the image, checks the download, then deploys the
manifest. Commit and push the manifest it writes.

### Testing before publishing

Between `build` and `publish`, flash the release build over USB:

```sh
idf.py -B release/build -D SDKCONFIG=release/build/sdkconfig \
    -p PORT flash monitor
```

It has no compiled credentials, so use a board with Wi-Fi already saved.
This tests the firmware, not the download. To test that too, put the
previous release back with a development build, then after publishing,
update from the screen:

```sh
git fetch --tags
git checkout vPREVIOUS
idf.py -p PORT flash
git checkout main
```

### If publishing fails

Fix the cause and run `publish` again. It reuses a GitHub release that
already exists, as long as the image matches the build. Don't run `build`
again: if the new image differs, `publish` refuses it, and you need a new
version.

### Withdrawing a release

Put the previous manifest back and deploy it. Find its commit with
`git log updates/public/waveshare-4.3b/manifest.json`, then:

```sh
git checkout COMMIT -- updates/public/waveshare-4.3b/manifest.json
(cd updates && env -u CLOUDFLARE_API_TOKEN cf deploy ./public)
git commit -m 'Withdraw firmware X.Y.Z'
git push
```

If there is no previous manifest, `git rm` the current one instead; checks
then fail with a network error. Controllers that already installed the
release won't downgrade, so publish a fixed, higher version.

[releases]: https://github.com/timcase/lysn-controller/releases

## Manifest

```json
{
  "format": 1,
  "project": "lysn_controller",
  "version": "0.2.1",
  "hardware": "waveshare-esp32-s3-touch-lcd-4.3b",
  "chip": "esp32s3",
  "url": "https://host/path/lysn_controller-0.2.1.bin",
  "size": 1839104,
  "sha256": "64 lowercase hex digits",
  "settings_schema": 1
}
```

All fields are required. `size` and `sha256` describe the signed file.
`settings_schema` is the newest settings layout the release reads.

## What is checked

Before downloading: the manifest's product, board and chip; a version newer
than the running one; `settings_schema` not older than the running one;
room in the spare slot; and that this version hasn't already been rolled
back here.

While and after downloading: the project name and version inside the image;
the file length; the SHA-256 of what was written; ESP-IDF's image and chip
checks; and the signature.

Saved settings are not touched by an update. A board that has never saved
any runs on compiled defaults, so before installing, those are written to
NVS. From then on the saved values apply, even if a later release changes
its defaults.

## Accepting new firmware

A new image starts unconfirmed. It is accepted after 30 consecutive seconds
in which:

- every service task started,
- the display's LVGL task is running,
- the settings are readable (not corrupt, repaired or from a newer schema),
- at least 16 KB of internal RAM is free.

No network or server is needed. If it isn't accepted within 90 seconds,
crashes, is reset by a watchdog or loses power first, the board returns to
the previous image. Restarting it by hand in that window also rolls back.

A release that changes the settings schema must not save the new layout
before it is accepted, or a rollback would lose the settings.

## Security

Authenticity comes from the RSA-3072 signature on the image, which the
running firmware checks before selecting it. TLS, verified against the
public CA bundle, protects the download. The manifest is not signed; the
version that matters is read from inside the signed image.

Limits:

- No hardware Secure Boot: the bootloader doesn't check signatures, and
  anyone with USB access can flash anything.
- No flash or NVS encryption: the Wi-Fi password can be read over USB.
- No anti-rollback eFuse. Over the air only newer versions are accepted,
  but USB can install old ones.
- A server can withhold updates or offer any release you signed that is
  newer than the running one.
- There is no key rotation or revocation over the air.
- A rolled back version is remembered only until the next download starts.
  After that it can be offered and installed again, and would roll back
  again.

## Testing

`test_apps/manifest/run.sh` tests manifest and version handling on the
host. [test_apps/ota](../test_apps/ota/README.md) covers updates on the
board.
