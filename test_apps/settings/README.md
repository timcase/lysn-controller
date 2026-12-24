# Settings tests

Tests for `main/settings.c` that run on the board. They use their own NVS
partition at `0x410000`, so the controller's NVS is not touched. They do
replace the firmware, so flash the controller again afterwards.

Requires `main/wifi_credentials.h`. From this directory:

```sh
esptool.py -p PORT --after no_reset erase_region 0x410000 0x6000
idf.py -p PORT flash monitor
```

The board restarts several times and ends with `ALL TESTS PASSED`.
