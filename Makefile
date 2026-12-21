# Main makefile for WeatherScreen
CORES     := $(shell nproc)
HOST_ARCH ?= $(shell uname -m | sed 's/x86_64/amd64/')

SRC_DIR     := $(CURDIR)
BUILD_DIR   := build/$(HOST_ARCH)
DEBUG_DIR   := $(BUILD_DIR)/debug
RELEASE_DIR := $(BUILD_DIR)/release

BUILD_TYPES     := debug release
CLEAN_AREAS     := $(addprefix clean/, $(BUILD_TYPES))

cmake_buildtype_debug   := Debug
cmake_buildtype_release := Release

.PHONY: all debug release tool test test-tools feed-sample case screenshots clean fw flash monitor monitor-log fw-debug flash-debug preview $(CLEAN_AREAS)

all: debug

# ── Host build: core library, ws-config, tests ────────────────────────────────
#   make              debug build
#   make release      release build
#   make test         build and run the unit tests (debug)
#   make tool         build ws-config and copy it to staging/bin/

$(BUILD_TYPES):
	mkdir -p $(BUILD_DIR)/$@
	cd $(BUILD_DIR)/$@ && cmake -DCMAKE_BUILD_TYPE=$(cmake_buildtype_$@) $(SRC_DIR)
	$(MAKE) -C $(BUILD_DIR)/$@ -j$(CORES)
	mkdir -p $(BUILD_DIR)/$@/staging/bin
	cp $(BUILD_DIR)/$@/ws-config $(BUILD_DIR)/$@/staging/bin/ws-config

test: debug test-tools
	cd $(DEBUG_DIR) && ctest --output-on-failure

# The SD-card script's tests: canned lsblk output and temp directories, never a real disk.
test-tools:
	python3 -m unittest discover -s tools/prepare-sd -p 'test_*.py'
	python3 -m unittest discover -s tools/ws-config -p 'test_*.py'
	python3 -m unittest discover -s tools/serial-log -p 'test_*.py'
	python3 -m unittest discover -s tools/feed-sample -p 'test_*.py'

tool: release

# ── LVGL UI preview ──────────────────────────────────────────────────────────
#   make preview   render each view to build/preview/*.png and run the tap/swipe checks
#                  (fetches LVGL on first run)

PREVIEW_DIR := build/preview

preview:
	mkdir -p build/$(HOST_ARCH)/preview $(PREVIEW_DIR)
	cd build/$(HOST_ARCH)/preview && cmake -DWS_UI_PREVIEW=ON -DCMAKE_BUILD_TYPE=Debug $(SRC_DIR)
	$(MAKE) -C build/$(HOST_ARCH)/preview -j$(CORES) ws-ui-preview
	build/$(HOST_ARCH)/preview/ws-ui-preview test/fixtures/forecast.json $(SRC_DIR)/assets $(PREVIEW_DIR)
	for v in daily status-long daily-single storm-longname hourly weekly sun settings about settings-dragged daily-flat daily-outline daily-24h settings-24h storm-soon storm-now hail freezing-rain alert-warning alert-hourly alert-watch alert-flood alert-list alert-list-full; do convert $(PREVIEW_DIR)/$$v.ppm $(PREVIEW_DIR)/$$v.png && rm $(PREVIEW_DIR)/$$v.ppm; done

# README screenshots: the preview renders, copied to docs/images/ (neutral "Home" label).
screenshots: preview
	mkdir -p docs/images
	for v in daily hourly weekly sun settings about alert-warning alert-flood alert-list storm-soon daily-flat daily-outline; do cp $(PREVIEW_DIR)/$$v.png docs/images/$$v.png; done

# ── ESP32 firmware (PlatformIO; `pipx install platformio`) ──────────────────────
#   make fw        build firmware
#   make flash     build and upload over USB
#   make monitor   serial log at 115200
#   make monitor-log   the same, also saved to build/logs/monitor-<date>.log (build/logs/latest.log points at it)
#   Both take PORT=<device>. The USB-serial chip can come back as ttyUSB1 after a USB blip while the monitor waits on
#   ttyUSB0; a by-id name survives that and the monitor reattaches by itself:
#     make monitor-log PORT=/dev/serial/by-id/usb-1a86_USB_Serial-if00-port0
#   or install tools/udev/99-weatherscreen.rules once and the monitor uses /dev/weatherscreen on its own.

PIO ?= pio
# PORT defaults to /dev/weatherscreen when tools/udev/99-weatherscreen.rules is installed, else pio picks the port.
PORT ?= $(firstword $(wildcard /dev/weatherscreen))
MONITOR_PORT = $(if $(PORT),--port $(PORT))

fw:
	$(PIO) run

flash:
	$(PIO) run -t upload

monitor:
	$(PIO) device monitor $(MONITOR_PORT)

# The log kept for later reading. Each run starts a new file; latest.log always points at the newest.
# It uses tools/serial-log, not pio: after a USB drop pio's monitor sits dead until a key is pressed on kernels
# that refuse the TIOCSTI ioctl. Port: PORT, else /dev/weatherscreen if the udev rule is installed (even while the
# board is unplugged), else the first by-id name, else /dev/ttyUSB0.
LOG_PORT = $(or $(PORT),$(if $(wildcard /etc/udev/rules.d/99-weatherscreen.rules),/dev/weatherscreen),$(firstword $(wildcard /dev/serial/by-id/*)),/dev/ttyUSB0)

# Samples VDOT's 511 incident feed into build/feed-samples/ (only what changes) to learn what real road closures
# look like; see road-alerts.md. Ctrl+C quits.
feed-sample:
	python3 tools/feed-sample/feed_sample.py

# Re-exports the case STLs from the OpenSCAD sources (needs openscad). Only commit one if the design changed:
# the bytes differ between runs even when the shape does not.
case:
	for f in weatherstand weatherstand_back; do openscad -q --export-format binstl -o hardware/case/$$f.stl hardware/case/$$f.scad || exit 1; done

monitor-log:
	@mkdir -p build/logs
	@f=monitor-$$(date +%Y%m%d-%H%M%S).log; ln -sf $$f build/logs/latest.log; \
	echo "logging to build/logs/$$f (Ctrl+C quits)"; \
	python3 tools/serial-log/serial_log.py --port $(LOG_PORT) --log build/logs/$$f

#   make fw-debug / flash-debug   same firmware plus live sensor readings on the serial log

fw-debug:
	$(PIO) run -e freenove40-debug

flash-debug:
	$(PIO) run -e freenove40-debug -t upload

# ── Clean ─────────────────────────────────────────────────────────────────────

$(CLEAN_AREAS):
	rm -rf $(BUILD_DIR)/$(notdir $@)

clean: $(CLEAN_AREAS)
	rm -rf .pio
