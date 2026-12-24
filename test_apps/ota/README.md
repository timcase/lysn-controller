# Update tests on the board

Uses the controller built with a console trigger and no compiled Wi-Fi
credentials, a throwaway signing key and a local HTTPS server. Never use the
release signing key or publish these images.

The board needs the OTA partition layout and Wi-Fi settings already saved.
Flash a `base` image over USB; its console accepts:

| Command                | Effect                                    |
| ---------------------- | ----------------------------------------- |
| `status`               | version, slot, settings, memory, stacks   |
| `sleep SECONDS`        | save a non-default setting                |
| `ota MANIFEST_URL`     | check, install and restart                |
| `reboot`               | restart                                   |

Build each image with `build.rb DIR VERSION KEY CA [FAULT]`, turn it into a
release with `ALLOW_TEST=1 tools/make_release.rb`, and serve it with
`server.py CERT KEY DIRECTORY`. The server certificate needs the host's IP
address as a subject alternative name. `/cut/` and `/stall/` path prefixes
interrupt a download.
