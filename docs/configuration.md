# Configuration

The display reads `weather.json` from the root of its SD card. The easiest way to make one is
`ws-config` (build it with `make tool`), or `tools/prepare-sd/prepare_sd.py`, which runs it for you
while setting up a card. At a terminal `ws-config` can find your latitude and longitude for you: type
a ZIP code or town name (looked up in Open-Meteo's geocoding service), or let it guess from your
internet connection (approximate, and it asks first because the lookup shows your IP address to a
third party). The result is written to `weather.json` as plain coordinates, which you can edit. To write it by hand, copy [`weather.example.json`](../weather.example.json)
and edit it. Only `wifi.ssid` and `location.lat` / `location.lon` are required; everything else has
the default shown below. A test keeps the example file in step with this list.

| Key | Default | Meaning |
|---|---|---|
| `wifi.ssid` | (required) | Network name, 2.4 GHz (the ESP32 has no 5 GHz radio). |
| `wifi.password` | `""` | 8-63 characters, or empty for an open network. Stored in plain text. |
| `location.lat`, `location.lon` | (required) | Decimal degrees. |
| `location.name` | none | Label shown at the top left of the screen. |
| `more_locations` | none | Up to 6 other places, each `{"name": "Tokyo", "lat": 35.68, "lon": 139.65}`. With any, the place name shows a small down arrow and tapping it cycles through them (home first); the screen returns home after 5 minutes untouched. NWS warnings are always home's. |
| `units` | `"imperial"` | `"imperial"` (°F, mph) or `"metric"` (°C, km/h). |
| `refresh_minutes` | `15` | Forecast refresh, 5-1440. Open-Meteo's current conditions only change every 15 minutes. |
| `storm_refresh_minutes` | `5` | Refresh used instead while thunder, freezing rain or heavy snow is forecast within 3 hours. |
| `night.start_hour`, `night.end_hour` | `22`, `6` | The screen stays off between these local hours. Equal values mean never. |
| `brightness.min`, `brightness.max` | `15`, `100` | Percent range the light sensor dims within. |
| `presence_mm` | `1000` | Distance under which the distance sensor counts someone as present. |
| `indoor_temp_offset_c` | `0` | Trim for the optional indoor sensor (SHT31 on the I2C header), in degrees C, -10 to 10 whatever `units` is. The case warms the sensor, so this is usually negative: compare with a thermometer in the room after an hour and subtract the difference. |
| `nws_alerts` | `false` | US only: show National Weather Service warnings and watches. |
| `nws_contact` | none | A website or email sent to the NWS to identify this device. No control characters. |
| `clock_24h` | `false` | `true` shows 16:15 instead of 4:15 PM, everywhere a time appears. Also a switch in the settings window. |
| `alert_sound` | `false` | Beep for a new warning (a speaker on the board's JP1 header). Watches never beep, and neither does anything during the `night` hours. |
| `icon_set` | `"classic"` | Which folder under `icons/` the icons come from: `classic`, `flat` or `outline`, or your own. |
| `rotate180` | `false` | Flip the landscape orientation (for a case with the USB port on the other side). |

## Settings made on the device

The settings window (the gear at the bottom right) changes units, icon style, alert sound, night
hours and the brightness limits. Those are saved in `settings.json` on the card, which is applied
on top of `weather.json` at boot. The device never rewrites `weather.json`, so your WiFi password
is never touched. Delete `settings.json` to go back to what `weather.json` says.

## Icon sets

Each set is a folder under `icons/` on the card holding the same 36 files, `<name>-<size>.png` for
12 conditions at sizes 96, 48 and 32. The settings window lists whatever folders it finds, so
adding a set is just copying a folder onto the card. A set that lacks a file falls back to the
`classic` one for that icon. `tools/gen-icons/gen_icons.py` draws the three built-in sets.

## The SD card

Use a FAT32 card of 32 GB or less (SDHC or smaller); `tools/prepare-sd/prepare_sd.py` formats one
correctly. Cards over 32 GB (SDXC) ship as exFAT, which the board cannot read.

Pick a reputable brand. Very cheap or unbranded cards can read fine in a laptop and still never
initialise in the SPI mode the ESP32 uses. The symptom is the "Cannot read the SD card" screen, and
in the serial log `f_mount failed: (3) The physical drive cannot work` at every clock speed it tries.
That is the card, not the format: try a different card. The whole payload is about 1 MB, so a small
old card works as well as a big new one (a plain 2 GB card worked first time during development).
