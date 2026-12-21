# WeatherScreen

Weather display for the Freenove 4.0" ESP32 display (ESP32-32E, ST7796 480x320 landscape, resistive XPT2046
touch, SD slot) in a 3D-printed case. Optional I2C sensors on header P4: BH1750 light, VL53L0X presence, SHT31
indoor temperature and humidity. Public repo: github.com/milligan22963/WeatherDisplay (MIT). The README is the
user-facing description; this file holds what you need to change the code safely.

## Status (keep current)

Confirmed on the real board: everything in the README except the items below. **Not yet seen:** a live NWS
*warning* (red bar and its beep; a Flood Watch has been seen), the battery monitor with a real cell, and
`prepare_sd.py`'s real format path (verified by dry run only). Stability: one run lasted 13.9 days (uptime
1,197,627 s on 2026-12-21, no restart; largest free block steady at 110,580, free heap about 170K). Open ideas are GitHub issues #1 (battery symbol on
the main screen) and #2 (hot-case warning from the SHT31); both wait on the final adapter board and case.

## Layout

- `core/` portable C++17, no Arduino or OS headers: config, Open-Meteo parsing, alerts, power policy, battery,
  indoor sensor decoding, geocoding. Built by both the host tests and the firmware.
- `ui/` LVGL 8.4 screens (daily, hourly, weekly, sun) plus settings and About, portable: the firmware and the host
  preview run the same code. `ui/lv_conf.h` is shared (`WS_HOST` selects host bits).
- `firmware/` ESP32 glue only (PlatformIO, Arduino framework): SD, WiFi, fetching, sensors, backlight, touch,
  speaker, LVGL drivers. `firmware/pins.h` lists the pins and board facts.
- `tools/ws-config/` laptop CLI that writes `weather.json` using core's `parseConfig`/`validateConfig`;
  `tools/prepare-sd/` SD card script; `tools/gen-icons/` draws the icon sets (Pillow, original artwork). Icons
  are `assets/icons/<set>/<name>-{96,48,32}.png`, 12 names that come from `describeCode()` (`freezing-rain` for WMO
  56/57/66/67, `hail` for 96/99); any set may replace a file with its own art of the same name and size.
- `hardware/` the adapter board (`pcb/`, KiCad; `pcb/fabrication/` is what was ordered from JLCPCB on 2026-12-08, a
  record, not regenerated) and the case (`case/`, OpenSCAD plus exported STLs; `make case` re-exports). CC BY-SA 4.0
  (`hardware/LICENSE`), the rest MIT. No `.3mf`
  files (they carry an account id). Freenove's schematic and footprints stay out.
- `test/` host unit tests; `test/fixtures/` are real responses (New York, Florida alerts, Springfield geocoding).
- `weather.example.json` is what users copy and `docs/configuration.md` lists every key; a test fails if the
  example stops parsing or lacks a key the code writes.

## Build and debug

Always go through the top-level `Makefile`: `make test` (C++ tests, ws-config tests, SD script tests),
`make preview` (renders every screen to `build/preview/`, taps through the UI, prints LVGL heap use),
`make screenshots` (preview, copied to `docs/images/`), `make fw`, `make flash`, `make monitor`,
`make monitor-log` (also saves to `build/logs/`, `latest.log` is the newest), `make fw-debug` / `make flash-debug`
(adds a once-a-second sensor line), `make tool`, `make clean`. Every serial line starts with the uptime in seconds.
The monitor targets take `PORT=`; `tools/udev/99-weatherscreen.rules` gives the CH340 the stable name
`/dev/weatherscreen` (it can come back as `ttyUSB1` after a USB blip). `monitor-log` uses `tools/serial-log`
(stdlib only, tested on a pty), **not** `pio device monitor`: on a dropped port pio wakes its keyboard thread with
the `TIOCSTI` ioctl, which kernels with `dev.tty.legacy_tiocsti = 0` refuse (`Disconnected ([Errno 5])` appears only
after a key press; until then the log is silently dead). `make monitor` is still pio and has that fault. The logger
reconnects on error, hangup or a replaced device, reopens after 420 s of silence, sends typed keys to the board,
marks a board restart (uptime going backwards), and adds `===` lines with the wall-clock time.

Habits that have paid off: prove a new test can fail (break the rule once and watch it go red); copy a pattern
that already exists before writing a new one; check what a screenshot actually differs by before committing it
(the PNG `tIME` chunk changes bytes without changing pixels).

## Decisions and traps

### Config and storage
- Config is `weather.json` on the SD card (WiFi password in plaintext; `ws-config` writes it 0600). Settings
  changed on the device go to `settings.json`, an *overlay* applied on top at boot (`core/src/settings.cpp`); the
  device never rewrites `weather.json`. The overlay carries eight values (units, alert sound, 12/24 h, icon set,
  night start/end, min/max brightness); anything else, and an invalid overlay, is ignored and logged. It is
  written to `settings.tmp` and renamed. Parsers ignore keys they do not know (an old `brightness_pot` is harmless).
- Pre-1.0: change config fields directly, no migration.
- Icon sets are folders under `icons/<set>/` (FAT has no symlinks); `icon_set` names the active one, is limited
  to `[a-z0-9_-]{1,24}` because it becomes a path, and `Ui::iconPath` falls back to `classic` for a missing file.
- Touch calibration is saved as `/touchcal.bin` per rotation. To redo it, hold the screen during the 1.5 s prompt
  at boot (`touchHeldAtBoot`) or use Settings.
- SD init (`mountSd`) tries 4 MHz, 1 MHz, 400 kHz, twice each. Some cards never initialise in SPI mode even
  though a laptop reads them (`f_mount failed: (3)`; a cheap 8 GB card failed, a plain 2 GB card worked on the
  same firmware), so "Cannot read the SD card" is a card problem first. Advice for users is in `docs/configuration.md`.

### Network, time and TLS
- Time comes from NTP (TLS certificate checks need it). There is no timezone database: Open-Meteo's
  `utc_offset_seconds`, refreshed every fetch, gives local time, and `timeformat=unixtime` avoids date strings.
- TLS pins ISRG Root X1 (`firmware/certs/`, valid to 2035), the anchor for Open-Meteo and api.weather.gov. If
  either changes CA, fetches fail until the cert is replaced. The Arduino framework ships no CA bundle.
- `getWithRetry` (firmware/main.cpp): 12 s connect timeout and one immediate retry. On the author's network about
  a quarter of new internet connections lose their first packet (checked from a laptop on the same router; LAN
  connects are instant), and HTTPClient's default 5 s connect timeout (`start_ssl_client: -1`, "connection
  refused", always after exactly 5.0 s) is shorter than lwIP's resend plus one more loss. Out-of-memory failures are
  never retried. `HTTPClient::end()` and `begin()` clear `addHeader` headers, so the helper re-adds the alerts
  `Accept` header. WiFi power save is off (`WiFi.setSleep(false)`): ping latency fell from 126 ms to 29 ms.
- The first WiFi failure ever seen was a mistyped password (disconnect reason 202, shown as "wrong password?" by
  `diagnoseWifi`). Reason 202 also appears for a second at most boots and, after several quick resets, sometimes
  for up to 30 s before the join succeeds anyway; the "wrong password?" text can then be a false alarm.
- Open-Meteo sometimes answers HTTP 503 ("overloaded"); the firmware retries after a minute. The `fetch ok` log
  line only means an HTTP answer arrived, not that it parsed.
- WiFi, NTP and HTTPS run on the main loop, so the UI freezes for the 7-10 s a refresh takes. Move to a task if
  that becomes a problem.

### Memory (no PSRAM)
- LVGL uses partial draw buffers (a full RGB565 frame is 300 KB); icons load from the SD card. `LV_MEM_CUSTOM`
  uses the heap. Only the visible screen is built: navigating builds the target from the stored forecast and
  LVGL deletes the old screen after the slide. A 96 px icon decodes to about 36 KB transiently, the largest single
  allocation, so the largest free block must stay well above that.
- LVGL's image cache is bounded by entry count, not bytes: `Ui::load` clears it on every screen rebuild, and
  `refreshForecast`/`refreshAlerts` clear it before each fetch, because the cache starved the TLS handshake
  (mbedTLS `-32512`, shown as "TLS: out of memory", after which `refreshForecast` restarts the board on the third in a
  row, or after 3 h without a good fetch; the restart is logged).
- **Parse after the TLS client is gone.** The largest free block was sometimes dropping from 110,580 to 77,812
  (or 73,716) on a boot's first fetch with free heap unchanged. The cause (found with `probeHeap`): the forecast's
  arrays were allocated while the TLS client's two 16 KB buffers were alive, landed just above them, and the hole
  could not rejoin the free block when the client was destroyed. `fetchForecast` now does the network part in its own
  scope. Ten resets in a row kept 110,580. Healthy numbers: about 172K free and a largest block of 110,580.
- `probeHeap` logs the free pieces and the bytes between them, once per boot if the largest block shrinks by more
  than 10 KB during the fetch, and on demand when `h` is typed in the serial monitor. It copies the bytes while the
  pieces are held (after freeing, neighbours merge and headers go stale). **Never use `heap_caps_dump()`:** it
  holds the heap locked while printing about 1,100 lines, the interrupt watchdog fires after about 127, and the
  board reboot-looped.

### UI
- Swipe or tap is decided once on release in `Ui::onRelease` (40 px or more is a swipe; a tap on the left third
  goes back, elsewhere forward), not with LVGL's gesture event.
- Backgrounds are condition-coloured gradients drawn in code; full-screen PNGs cannot be decoded in RAM here.
- Settings window (gear, bottom right): units, icon style, alert sound with a 12/24-hour switch on the same row,
  night hours, min/max brightness, recalibrate, and About (build, WiFi, memory, SD, uptime and last start reason,
  forecast and alert freshness, battery, credits with the Open-Meteo attribution). It closes itself after 30 s or
  when an NWS alert arrives. Units changes refetch from `loop()`, not inside the LVGL event; sliders save on release.
  Row geometry is in `ws::layout` (ui.h) so the preview's tap test uses the same numbers.
- More places: `more_locations` (up to 6) cycles by tapping the place name; the screen returns home after 5 min
  (`kAwayTimeoutMs`) and after a settings change. Night hours and presence use home's UTC offset; alerts are for
  home only, but a warning brings the screen home. The forecast for the new place is fetched before the name
  changes, and a failed fetch goes back home.
- Sun view and the "Sunrise/Sunset" line: `sunrise`/`sunset` unixtime; 0 means none (polar day or night), shown as "--".
- The About screen has eight lines (`kAboutLines`); the credits start below them, near the bottom edge.

### Weather and alerts
- Storm cadence: `stormOutlook()` is active when the current code or any of the next 3 h is thunder (WMO 95-99);
  `winterHazardSoon()` covers freezing rain/drizzle (56/57/66/67) and heavy snow (75/86). While either is active the
  firmware polls every `storm_refresh_minutes` (default 5, else `refresh_minutes`, 15, the rate Open-Meteo's
  `current` block updates). Only thunder shows the pill at the top.
- The main screen's RAIN is `rainChanceRestOfToday()` (look-ahead), not Open-Meteo's daily max, which kept 100% up
  under clear skies after a wet morning. The weekly view keeps the daily max.
- NWS alerts (opt-in `nws_alerts`, `nws_contact`, US only, `core/src/alerts.cpp`). Banner priority: Tornado Warning,
  Severe Thunderstorm Warning, Ice Storm / Blizzard Warning, Flash Flood Warning, Winter Storm Warning, anything
  rated Extreme, Tornado Watch, Severe Thunderstorm Watch, Winter Storm Watch, Flood Watch. Advisories,
  statements, river and coastal flood alerts and wind alerts are ignored on purpose (they last for days; a
  Flood Advisory was declined, 2026-11-25). Hail of an inch or more counts as a Severe Thunderstorm Warning.
  The response is streamed through an ArduinoJson filter (a real alert is 7-12 KB). The contact string is config,
  never source, and may not contain control characters (it goes into a header).
- A warning (red bar) keeps the screen on at 60% or brighter even at night. It beeps only if alert sound is on, only
  for a new warning, and not during the night hours (`shouldBeep`, core). Watches never beep. Nothing plays at
  boot; switching sound on in Settings plays a short chirp. The bar stops short of the gear (`kAlertBarW`) so
  settings stay reachable during a day-long watch.
- Tapping the alert bar opens a list of every alert worth a banner (`AlertBanner::items`, most urgent first, capped at
  `kAlertListMax` = 6 with `hidden` counting the rest; built by `pickBanner`). It is a screen of its own like Settings
  (one screen at a time, no PSRAM), closes on Done, after 30 s untouched or when the alerts clear, and redraws when the
  set changes. Never open together with Settings. Road alerts (road-alerts.md) are meant to add their items to it. GitHub #3.

### Sensors, battery and pins
- Pins (from the board's schematic, in `firmware/pins.h`): I2C is header P4 (pin 1 3V3, 2 SDA = IO32, 3 SCL = IO25,
  4 GND) with 10 k pull-ups fitted; JP3 exposes IO35 (pin 1) and IO39 (pin 2), input-only, no internal pull-ups,
  unused; audio is IO26 (tone) and IO4 (`AUDIO_EN`, active low; it also lights the RGB LED's green channel).
- VL53L0X: about a 25 degree cone; a wire or case edge inside it reads as a constant near distance (about 70 mm);
  clear space reads 8190. A timeout reading counts as "present" in `power.cpp` (a dark screen you cannot explain is
  worse than a lit one). Presence hold is 30 s.
- SHT31 (0x44/0x45): `core/src/indoor.cpp` decodes the frame and checks both CRCs; `pollIndoor` takes a single-shot
  reading every 10 s, and three bad reads blank the line. `indoor_temp_offset_c` (-10..10, always C) trims warming;
  humidity is not corrected for it (a warm sensor reads dry).
- Battery (`core/src/battery.cpp`, `pollBattery`): BAT_ADC is IO34, the midpoint of a 100 k / 100 k divider, so the
  cell is twice the pin. 16 reads are averaged every 30 s; a `battery:` line is logged every 5 minutes. The percentage
  is a typical 1S LiPo curve from voltage alone (it sags under load, so it is approximate). Charging or discharging
  is a trend over about 5 minutes (median of three samples against median of three, 10 mV threshold) because
  nothing on the board says whether USB is present; a full cell on USB cannot be told from no cell (both read about
  4.2 V). "Low battery" shows in the status line when discharging below 3.75 V. Board facts: connector JP2 pin 1 is
  BAT+, pin 2 GND, with no reverse-polarity or cell protection; TP4054 charger at about 300 mA; a P-FET back-feeds
  VCC5V from the cell when USB is absent; the ME6217 regulator needs about 3.7 V, so the board browns out near
  there. P2 pin 1 carries the USB-side 5 V (0 V when USB is absent): through a divider (for example 18 k over 33 k)
  into IO39 it would give an instant "on USB" input. Not built.

### Licensing and the public repo
- MIT (code, icons; `hardware/` is CC BY-SA 4.0). `THIRD_PARTY_NOTICES.md` lists every dependency and service with its terms (Font Awesome Free via LVGL's
  symbol font, Montserrat OFL, LodePNG zlib, the LGPL Arduino core, Open-Meteo CC BY 4.0, NWS). Keep dependencies and
  assets MIT-compatible. **Freenove's sample code is CC BY-NC-SA: never copy it in**; hardware facts (pins) are fine.
- ArduinoJson is vendored in `third-party/ArduinoJson` (7.4.2); it parses numbers at float precision, so compare with
  a tolerance in tests. TFT_eSPI and LVGL come from PlatformIO.
- Nothing personal in the repo: no real WiFi, town or coordinates. Samples use New York, Florida alerts and
  Springfield; the example password is a placeholder; `weather.json`, `settings.json` and `touchcal.bin` are
  gitignored (never `git add -f`). Commits here use the GitHub no-reply address, set repo-locally. GitHub's C++
  `.gitignore` template ignores `Makefile`, so `!Makefile` overrides it.
- `prepare_sd.py` (Linux, stdlib only) lists cards, erases and formats one only after the exact device path is typed,
  and refuses non-removable disks, anything over 256 GB, and disks holding `/`, `/boot`, `/home`, swap or LVM/RAID/
  LUKS; each guard has a test that fails when it is weakened, using canned `lsblk` output, never a real disk.
- `ws-config` location lookup: Open-Meteo geocoding by ZIP or town (shows the county), an opt-in IP guess that says who
  sees the IP and asks before using the result, or typed coordinates. It runs `curl` directly with no shell and
  percent-encodes the query (both tested); piped input keeps the plain lat/lon prompts. The device never geocodes.
