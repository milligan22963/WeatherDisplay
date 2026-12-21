# WeatherScreen

A small always-on weather display for the Freenove 4.0" ESP32 touch screen: current conditions, the
next hours, the week ahead, storm warnings you can read across the kitchen, and a light and
distance sensor so the screen dims with the room and wakes when someone walks up.

| Today | Hourly | Week |
|---|---|---|
| ![Today](docs/images/daily.png) | ![Hourly](docs/images/hourly.png) | ![Week](docs/images/weekly.png) |

| Sun | Settings | About |
|---|---|---|
| ![Sun](docs/images/sun.png) | ![Settings](docs/images/settings.png) | ![About](docs/images/about.png) |

| Warning | Flood watch |
|---|---|
| ![Warning](docs/images/alert-warning.png) | ![Flood watch](docs/images/alert-flood.png) |

*(Screenshots are renders from the host preview, `make screenshots`, running the same UI code as the
firmware.)*

## What it does

- **Four views**, swipe or tap to move between them: today, the next eight hours, seven days, and
  sunrise, sunset and daylight length for the week. The today view also shows the next sunrise or
  sunset under the clock.
- **Other places** (optional): tap the place name, marked with a small arrow, to look at the weather
  somewhere else, such as a relative's town or a place you are travelling to. It goes back home after
  five minutes untouched.
- **Weather** from [Open-Meteo](https://open-meteo.com): no account or API key.
- **Storm awareness.** When thunder, freezing rain or heavy snow is forecast within three hours it
  checks every 5 minutes instead of every 15, and thunder shows an amber or red pill on every screen.
- **National Weather Service warnings** (US, opt-in): tornado, severe thunderstorm (which includes
  hail of an inch or more), flash flood, ice storm, blizzard and winter storm warnings, and the
  matching watches and flood watches, as a bar across the bottom: red for a warning, amber for a watch.
  A warning keeps the screen on, even at night. The bar stops short of the gear, so settings stay
  reachable while one is up. Advisories, statements and river or coastal flood warnings are ignored on
  purpose: they last for days.
- **Light and presence sensors** (optional): brightness follows the room, the screen sleeps at night
  and when nobody is near, and a touch wakes it.
- **Settings on the device:** units, icon style, alert sound, 12/24-hour clock, night hours, brightness limits,
  touch recalibration. The gear is at the bottom right. **About** (from settings) shows diagnostics:
  network, memory, SD card, uptime and why the board last started (handy for spotting a silent restart or a
  weak USB supply), and how fresh the data is, plus the credits.
- **Three icon sets** (classic, flat, outline), and you can add your own by copying a folder.
- **Battery backup** (optional): the board has a LiPo charger and connector. The battery voltage is read
  every 30 s and shown on **About**, with an estimate of the charge and whether the cell is charging or
  discharging; a discharging cell below 3.75 V shows "Low battery". **Read [Battery backup](#battery-backup-read-this-first)
  before connecting one.**
- **Several alerts:** the bar shows the most urgent one with `+N` for the rest. Tap the bar to see them all
  (up to six, red for warnings and amber for watches); Done, 30 seconds untouched, or the alerts clearing closes the list.
- **Optional alert tone** through the board's speaker amplifier: a warning (the red bar) beeps, a watch
  does not, and nothing beeps during your night hours (the screen still lights up). Switching alert sound on in the settings plays a short chirp so you can check the speaker;
  nothing plays at boot.

## What you need

- A **Freenove 4.0" ESP32 display** (ST7796, 480×320 landscape, resistive touch). It was developed on
  the version sold for the NerdMiner (FNK0103S). Its SD slot, speaker amplifier and I2C header are
  used.
- An **SD card**: FAT32, 32 GB or less, from a reputable brand. Very cheap cards may not start up in
  the SPI mode the board uses; a plain 2 GB card is plenty (the files total about 1 MB).
- Optional: a **BH1750** light sensor, a **VL53L0X** distance sensor, an **SHT31** room temperature sensor, a
  small 8 Ω speaker, and a single-cell 3.7 V **LiPo battery with its own protection board** (see below).
- A Linux computer with `cmake`, `g++`, `python3`, `curl` and [PlatformIO](https://platformio.org)
  (`pipx install platformio`).

### Tools for the hardware side (only if you build the board or case)

The firmware needs none of this; the folder is [hardware/](hardware).

- **[KiCad](https://www.kicad.org) 9** to open or change the adapter board (`hardware/pcb`). Earlier versions
  will not open the files.
- **[OpenSCAD](https://openscad.org)** only to change the case; the exported STL files are included, so printing needs just a
  slicer. `make case` re-exports them.
- A **3D printer** (PETG, ASA or ABS rather than PLA; see "Building a case") and a **soldering iron** for the
  connectors.
- **Connectors are hand-soldered by default.** The fabrication files in `hardware/pcb/fabrication` ask
  JLCPCB to assemble only the small resistors and the capacitor; the JST connectors (XH, XA and ZH series)
  are left off to keep the build cost down. Order the bare board with that assembly, then solder the
  connectors yourself. To have them fitted too, add them to the BOM and position files.

### Wiring (everything optional)

| Part | Where | Notes |
|---|---|---|
| BH1750 and VL53L0X | Header **P4**: pin 1 3V3, pin 2 SDA (IO32), pin 3 SCL (IO25), pin 4 GND | The board already has pull-ups. BH1750 at address 0x23 (ADDR low), VL53L0X at 0x29. |
| SHT31 (optional room temperature and humidity) | Same P4 pins as above, in parallel | Address 0x44, or 0x45 with the ADDR pad bridged. Shows "Indoor 72°F  41%" under the sunrise/sunset line; mount it away from the board and screen, and trim it with `indoor_temp_offset_c`. |
| Speaker | Across **JP1** (SP+ and SP−) | A bridge output: connect neither lead to ground. Enable with `"alert_sound": true`. |
| Battery | Connector **JP2**: pin 1 **+**, pin 2 **−** | Single-cell LiPo only. No reverse-polarity protection: see the next section. |

### Battery backup: read this first

A battery lets the display ride out a short power cut. It also adds a fire risk that the rest of this
project does not have, so please read this before you connect one. The software is not a safety device,
and, as the [licence](LICENSE) says, it comes without any warranty.

- **Check the polarity with a meter before the first connection.** On the board, JP2 pin 1 is the
  positive terminal and pin 2 is ground. There is **no reverse-polarity protection**. Cells and their
  plugs from different makers use the same connector with opposite wiring, so never trust the wire
  colours or assume a plug fits correctly because it fits physically.
- **Use a single-cell 3.7 V lithium-polymer or lithium-ion cell that has its own protection board** (the
  small circuit at the end of the cell where the wires leave). As far as the board's schematic shows,
  the board only charges the cell: it does not guard against over-discharge, over-current or a short
  circuit. Do not use a bare cell.
- **The charger is built for 4.2 V cells.** Do not use LiFePO4 or any other chemistry.
- **Capacity:** the charger delivers about 300 mA, so a cell of about 600 mAh or more is comfortable.
  The author plans to use a 2000 mAh cell, which should run the display for a few hours on battery,
  less with the screen lit and WiFi busy. That is an estimate, not a measurement.
- **Heat is the enemy.** Lithium cells should not be charged above about 45 °C or kept above about
  60 °C, and they age much faster when warm. The board sits on USB power with the cell held at full
  charge, so the cell is always a little warm in a closed case. See [Building a case](#building-a-case)
  for what to do about it.
- **Check the cell now and then.** If the pouch swells, gets hot to the touch, smells, or is
  damaged, disconnect it and replace it. Do not squeeze, pierce or bend the cell, and do not glue it
  hard against anything. Dispose of old cells at a battery recycling point, not in the bin.
- **The readings are estimates.** The charge percentage is guessed from the voltage and will be off,
  especially under load. Whether the cell is charging or discharging is judged from the trend over about
  five minutes, because nothing on the board says whether USB is present. With no cell fitted the display
  shows about 4.2 V and "full". The board is expected to shut down when the cell is nearly flat, at roughly 3.7 V (the regulator's
  limit; not yet measured).

## Quick start

```sh
git clone https://github.com/milligan22963/WeatherDisplay.git && cd WeatherDisplay

make tool                                   # builds the ws-config setup tool
python3 tools/prepare-sd/prepare_sd.py --list      # shows the cards it would touch
python3 tools/prepare-sd/prepare_sd.py --dry-run   # rehearses, changing nothing
python3 tools/prepare-sd/prepare_sd.py             # formats the card you choose, copies the icons,
                                                   # and walks you through weather.json

make flash                                  # builds and uploads the firmware over USB
```

`prepare_sd.py` erases the card you pick, only after you type its device path, and refuses disks
that look like part of your system. `ws-config` asks for your WiFi (the password twice), and finds your
location from a ZIP code or town name, or by guessing from your internet connection if you allow it
(approximate: a provider's network is often in another town).

Put the card in the board and power it on. On the first boot it asks you to touch the corner
arrows (the calibration is saved on the card). To redo it later, use **Settings → Recalibrate
touch**, or hold a finger on the screen during the "Hold the screen now" prompt at boot.

To do it by hand: format a card FAT32, copy `assets/icons/` to `icons/` on it, and put a
`weather.json` at its root; start from [`weather.example.json`](weather.example.json). Every setting
is listed in [docs/configuration.md](docs/configuration.md).

## Using it

- **Swipe** left or right, or **tap** (the left third goes back, anywhere else goes forward).
- **Gear** (bottom right): settings. They are saved in `settings.json` on the card and applied on top
  of `weather.json`, which the device never rewrites, so your WiFi password is never touched.
- **Icon style:** each folder under `icons/` on the card is a set, and the settings window lists
  whatever it finds. A set missing a file falls back to `classic` for that icon.
- **Updating later:** put the card in your computer and run
  `python3 tools/prepare-sd/prepare_sd.py --target /path/to/mounted/card`. It copies the icons
  and keeps your `weather.json` and `settings.json`.

## Building a case

The author's case is 3D-printed. A first draft of the design (OpenSCAD source and STL files) is in
[hardware/case](hardware/case); it is not finished or tested yet, so treat it as a starting point. If you
design your own, these points are worth following:

- **Heat comes from inside.** The ESP32, the backlight and the battery charger all warm the case. Leave
  vents low and high on the back so warm air can rise out and cooler air can come in (slots about 2 mm
  wide keep fingers out). A sealed box will run noticeably warm.
- **Keep the battery cool and free.** Mount the cell away from the display board, the charger and the
  regulator, with a few millimetres of air or an insulating sheet between them. Hold it in a tray or
  with foam tape and leave room for a slight swell: do not squeeze it. Keep it where you can see it
  and replace it.
- **Choose a filament that tolerates warmth.** PLA softens at about 55–60 °C, so PETG, ASA or ABS is
  safer for a case that holds a warm cell and a charger.
- **Sensor windows:** the VL53L0X distance sensor sees a cone of about 25°, so give it a window larger
  than the chip, keep wires and the case lip out of the cone, and preferably leave it as an open hole
  (a cover can reflect the beam and read as a constant short distance). The BH1750 light sensor needs
  a small opening, and an opaque wall between it and the screen so the backlight cannot leak into it.
  An SHT31 mounted inside reads the air in the case, not the room: put it low near an intake vent,
  away from the boards and the cell, and trim the reading with `indoor_temp_offset_c`.
- **Speaker and access:** leave an open grille in front of the speaker, and keep the USB port and the SD
  card reachable with the case closed.

## Building and testing

```sh
make test          # C++ unit tests, the setup tool's tests and the SD script's tests
make preview       # renders every screen to build/preview/*.png and taps through the UI
make screenshots   # the same, copied to docs/images/
make fw            # firmware only;  make fw-debug adds a live sensor line to the serial log
make monitor       # serial log at 115200
make monitor-log   # a log saved to build/logs/ (latest.log points at the newest) that survives USB dropouts
```

`make monitor-log` reconnects by itself after a USB drop (a KVM switch, a loose cable), marks the lines it adds with
`===` and the time, and says when the board has restarted. Stop it with Ctrl+C before `make flash`. (`make monitor` is
PlatformIO's own monitor, which on recent Linux kernels can sit dead after a drop until you press a key.) A board that
comes back under a new name (`/dev/ttyUSB1`) is easiest to follow after installing
`tools/udev/99-weatherscreen.rules` (the commands are in the file), which adds `/dev/weatherscreen`. `PORT=<device>`
picks a port by hand.

In the serial monitor, typing `h` prints a short map of the free pieces of the heap, and the board prints
the same once by itself if the largest free block shrinks by more than 10 KB during the first forecast fetch;
this is how the heap fragmentation described in `CLAUDE.md` is being investigated.

`make preview` needs ImageMagick (`convert`) and network access the first time (it fetches LVGL).
`make fw-debug` / `make flash-debug` print distance, light and brightness once a second, with how
many distance readings arrived and whether any timed out, which helps when wiring up the sensors.
Every serial line starts with the uptime in seconds.

## How it is put together

| Folder | What is in it |
|---|---|
| `core/` | Portable C++ with no Arduino headers: config, forecast parsing, backlight and presence rules, NWS alerts, location lookup. Built by both the firmware and the host tests. |
| `ui/` | The LVGL screens. The firmware and the host preview run the same code. |
| `firmware/` | ESP32 glue: SD, WiFi, fetching, sensors, display and touch drivers. |
| `tools/` | `ws-config` (setup tool), `prepare-sd` (SD card script), `gen-icons` (draws the icon sets). |
| `test/`, `docs/`, `assets/` | Tests and real-response fixtures; documentation; the icons. |

Design notes worth knowing: the ESP32 on this board has no PSRAM, so only the visible screen is
built, decoded icons are dropped before each network request (TLS needs a large block of heap),
and the board restarts itself if repeated requests fail for lack of memory. Time comes from NTP;
there is no timezone database, because each forecast carries its UTC offset.

## Troubleshooting

| You see | It means |
|---|---|
| "wrong password?" at the bottom left | The WiFi password in `weather.json` is wrong (a typo is the usual cause: `ws-config` now asks twice). |
| "SSID not visible (2.4GHz?)" | The ESP32 has no 5 GHz radio, or the network is out of range. |
| "Cannot read the SD card" | The card didn't start up. Re-seat it, then try another (reputable) card; the serial log says what happened. |
| "Time server not answering" | WiFi is up but the time servers did not reply (common for a moment after a reboot). It retries every 10 seconds until the first forecast arrives. If it never clears, your network may block NTP (UDP port 123). |
| "HTTP error connection refused" at the bottom left, for a minute | The network dropped the first packets of a connection. It already waited 12 seconds and retried once; it tries again a minute later. A few a day on a busy or flaky connection is normal. |
| "HTTP 503: Open-Meteo: The service is overloaded" in the serial log | Open-Meteo's free service was busy. It retries every minute until it gets through. |
| "TLS: out of memory" | Rare; the board restarts itself after three in a row. Please report it with the serial log. |
| "No data" boxes where icons should be | The card has no `icons/<set>/` folders: run `prepare_sd.py --target`. |
| "no sensors" at the bottom left | No BH1750 or VL53L0X was found on boot (reset the board after fitting them). |

## Status

Developed and tried on one board, which ran for a day with every sensor attached without a restart
or a memory problem. Tested on real hardware: the display and touch, WiFi and TLS fetching (including
the retry after a dropped connection), the SD card preparation, the settings window, the icon sets,
the places switch, the light, distance and room temperature sensors, the speaker, and a live
National Weather Service flood watch shown on the screen. **Not yet tested on hardware** at the time
of writing: a live National Weather Service *warning* (the red bar and its beep): none was active
during development, so the parser is tested against real alert data only.

The Open-Meteo free API is for non-commercial use.

## Credits and licence

Weather data by [Open-Meteo.com](https://open-meteo.com) (CC BY 4.0); warnings from the US
[National Weather Service](https://www.weather.gov). Built with LVGL, TFT_eSPI, ArduinoJson and
others, listed with their licences in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). The
Freenove sample code was deliberately not used; this project is not affiliated with Freenove.

The code and the icon artwork are released under the [MIT licence](LICENSE). The hardware (the board and
the case, in [hardware/](hardware)) is released under [CC BY-SA 4.0](hardware/LICENSE).
