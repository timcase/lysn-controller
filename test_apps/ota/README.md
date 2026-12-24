# Update tests on the board

Uses the controller built with a console trigger and no compiled Wi-Fi
credentials, a throwaway signing key and a local HTTPS server. Never use the
release signing key or publish these images.

The board needs the OTA partition layout and Wi-Fi settings already saved.
Flash a `base` image over USB; its console accepts:

| Command                | Effect                                        |
| ---------------------- | --------------------------------------------- |
| `status`               | version, slot, settings, memory, stacks       |
| `sleep SECONDS`        | save a sleep timeout; applies after `reboot`  |
| `url MANIFEST_URL`     | point the on-screen check at a test release   |
| `tap X Y`              | touch the screen, through the real input path |
| `shot [top]`           | dump the screen, or the overlay layer         |
| `ui check`             | ask for two checks and an install at once     |
| `ui guard`             | while held, try to restart and reset          |
| `ota MANIFEST_URL`     | check, install and restart, without the UI    |
| `reboot`               | restart                                       |

`shot` prints `SHOT` lines of base64: run-length encoded RGB565, as pairs of
16-bit little-endian count and pixel. Screenshots can show nearby network
names, so delete them afterwards.

Build each image with `build.rb DIR VERSION KEY CA [FAULT]`, turn it into a
release with `ALLOW_TEST=1 tools/make_release.rb`, and serve it with
`server.py CERT KEY DIRECTORY`. The server certificate needs the host's IP
address as a subject alternative name. `/cut/` and `/stall/` path prefixes
interrupt a download.
