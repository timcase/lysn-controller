# Device tests

Tests for `main/device.c`, restart and factory reset, that run on the board.
Like the [settings tests](../settings/README.md), they use their own NVS
partition at `0x410000`, so the controller's NVS is not touched. They do
replace the firmware, so flash the controller again afterwards.

Requires `main/wifi_credentials.h`. From this directory:

```sh
esptool.py -p PORT --after no_reset erase_region 0x410000 0x6000
idf.py -p PORT flash monitor
```

The board restarts twice and ends with `ALL TESTS PASSED`.

These tests don't cover the screens. That a failed reset doesn't restart is
decided in `main/ui_settings.c`.
