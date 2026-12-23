# LYSN Controller

A touchscreen remote for [LYSN](https://radio.lysn.bar) internet radio,
running on an ESP32-S3. It lists the stations from an AzuraCast server and
plays them on a Lyrion Music Server (LMS) player.

## Features

- Station list loaded from AzuraCast
- Now playing: artist, title, album, artwork and track progress
- Play, stop, mute and volume control of an LMS player
- Shows when Wi-Fi or LMS is unavailable
- Read-only settings screens: network, AzuraCast, player, display and
  device information. Open them with the gear button.

## Requirements

- Waveshare ESP32-S3-Touch-LCD-4.3B (16 MB flash, octal PSRAM, GT911 touch)
- ESP-IDF 5.5.7 (the version in `dependencies.lock`)
- An AzuraCast server
- A Lyrion Music Server with at least one player

The controller uses the configured player ID. If none is configured, which is
the default, it uses the first player that LMS reports.

## Configuration

Create `main/wifi_credentials.h`, which Git ignores:

```c
#pragma once

#define WIFI_SSID "your-network"
#define WIFI_PASSWORD "your-password"
```

Point the controller at your own servers by editing these defaults in
`main/settings.c`:

| Default                 | Server         |
| ----------------------- | -------------- |
| `DEFAULT_AZURACAST_URL` | AzuraCast      |
| `DEFAULT_LMS_URL`       | LMS            |

The controller reads its settings from NVS at startup. A saved value
overrides its default, and a change takes effect after a reboot. The LMS
address must start with `http://`. There is not yet a way to edit the saved
values on the device.

## Build and flash

With the ESP-IDF environment loaded:

```sh
idf.py build
idf.py -p PORT flash monitor
```

Press `Ctrl-]` to leave the serial monitor.

## License

The LYSN code is released under the [MIT License](LICENSE). Third-party
code and assets keep their own licenses:

- `main/lvgl_port.*`: Apache-2.0, Espressif Systems
- `main/waveshare_rgb_lcd_port.*`: see the file headers
- `main/inter_*.c`: [Inter](https://github.com/rsms/inter) font,
  [SIL Open Font License 1.1](main/inter-OFL.txt)
- `components/`: see the license file in each component
