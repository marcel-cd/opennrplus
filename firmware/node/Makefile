# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
#
# OpenNR+ node firmware — build / flash helpers. `make help` lists the targets.
#
# Per-developer settings (probe serials, paths) go into a gitignored
# .makelocal, e.g.:
#   JLINK_SERIAL_dk     := 1051234567   # the DK's on-board J-Link
#   JLINK_SERIAL_thingy := 507002096    # external J-Link on the Thingy's SWD
#   PORT_thingy         := /dev/ttyACM1 # only if auto-detection picks wrong
# `make probes` lists the connected J-Links and the chip behind each.
# Serial ports are found via /dev/serial/by-id: the DK's VCOM belongs
# to its J-Link serial, the Thingy's console is interface 01 of its
# USB bridge (nRF9151 UART0).

-include .makelocal
include ../conf/conf.mk

NCS_DIR                ?= $(HOME)/_dev/_lib/ncs_3_3_0
ZEPHYR_SDK_INSTALL_DIR ?= $(HOME)/_bin/zephyr-sdk-0.17.4
export ZEPHYR_TOOLCHAIN_VARIANT := zephyr
export ZEPHYR_SDK_INSTALL_DIR
export ZEPHYR_BASE := $(NCS_DIR)/zephyr

# Pin the Python that has Zephyr's dependencies. Sysbuild spawns
# sub-CMake runs that don't inherit -DPython3_EXECUTABLE, so the
# directory also goes first in PATH.
PYTHON3     ?= /usr/bin/python
PYTHON3_DIR := $(dir $(PYTHON3))
WEST        := PATH="$(PYTHON3_DIR):$(ZEPHYR_BASE)/scripts:$$PATH" west

# Target board: dk (nRF9151 DK) or thingy (Thingy:91 X).
BOARD ?= dk
ifeq ($(BOARD),dk)
  ZBOARD := nrf9151dk/nrf9151/ns
else ifeq ($(BOARD),thingy)
  ZBOARD := thingy91x/nrf9151/ns
else
  $(error BOARD must be dk or thingy)
endif

# Measurement builds: no UART, shell, logs or GPIO (app/meas.conf); they
# run on their own from power-on. See doc/node/power.org.
#   MEAS=floor  nothing runs: modem started once and shut down (floor.conf)
#   MEAS=idle   the normal firmware: radio on in its mode, nothing scheduled
# Own build dir each, so they and the normal build can be flashed in
# turn: make flash BOARD=dk MEAS=floor
MEAS ?=
ifeq ($(MEAS),)
  MEAS_ARGS :=
else ifeq ($(MEAS),floor)
  MEAS_ARGS := '-Dapp_EXTRA_CONF_FILE=meas.conf;floor.conf'
else ifeq ($(MEAS),idle)
  MEAS_ARGS := -Dapp_EXTRA_CONF_FILE=meas.conf
else
  $(error MEAS must be empty, floor or idle)
endif

BUILDDIR     ?= build-$(BOARD)$(if $(MEAS),-$(MEAS))
# strip: `X := 123   # comment` in .makelocal keeps the spaces before '#'.
JLINK_SERIAL := $(strip $(or $(JLINK_SERIAL),$(JLINK_SERIAL_$(BOARD))))

BYID := /dev/serial/by-id
ifeq ($(BOARD),dk)
  PORT_AUTO := $(if $(JLINK_SERIAL),$(firstword $(wildcard $(BYID)/usb-SEGGER_J-Link_*$(JLINK_SERIAL)-if00)))
else
  PORT_AUTO := $(firstword $(wildcard $(BYID)/usb-Nordic_Semiconductor_Thingy*_X_UART_*-if01))
endif
PORT := $(strip $(or $(PORT),$(PORT_$(BOARD)),$(PORT_AUTO)))

# Flashing needs an explicit probe: with several J-Links connected,
# nrfutil and west refuse to guess (and guessing could hit the wrong board).
define need-probe
	@if [ -z "$(JLINK_SERIAL)" ]; then \
		echo "No J-Link serial for BOARD=$(BOARD)."; \
		echo "Set JLINK_SERIAL_$(BOARD) := <serial> in .makelocal (or pass JLINK_SERIAL=...)."; \
		echo "Connected probes:"; \
		$(MAKE) --no-print-directory probes; \
		exit 1; \
	fi
endef

# DECT NR+ PHY modem firmware (from Nordic, never committed). Override
# with `make modem-flash MFW_ZIP=…`.
MFW_ZIP ?= $(firstword $(wildcard ../../mfw-nr+-phy_nrf91x1_*.zip) \
                       $(wildcard $(HOME)/Downloads/mfw-nr+-phy_nrf91x1_*.zip))

.PHONY: help config build flash flash-app reset recover modem-flash monitor probes clean compile-commands

help:
	@echo "make config      [BOARD=dk|thingy] [MEAS=floor|idle] CONF=<name>  pristine configure + build"
	@echo "                                    (CONF: the settings file firmware/conf/<name>.conf, or in .makelocal)"
	@echo "                                    (MEAS: no UART; floor = nothing runs, idle = radio on, nothing scheduled)"
	@echo "make build       [BOARD=dk|thingy]  incremental build"
	@echo "make flash       [BOARD=dk|thingy]  flash the build (J-Link $(or $(JLINK_SERIAL),not set)); no recover needed"
	@echo "make flash-app   [BOARD=dk|thingy]  thingy: only the application slot (fast); dk: same as flash"
	@echo "make reset       [BOARD=dk|thingy]  reset the board (open 'make monitor' first to see the boot log)"
	@echo "make recover     [BOARD=dk|thingy]  erase everything incl. UICR, unlock (modem firmware stays)"
	@echo "make modem-flash [BOARD=dk|thingy]  flash the DECT NR+ PHY modem firmware"
	@echo "                                    ($(or $(MFW_ZIP),MFW_ZIP not found))"
	@echo "make monitor     [BOARD=dk|thingy]  shell on $(or $(PORT),<no port found>) (picocom, exit: Ctrl-A Ctrl-X)"
	@echo "make probes                         connected J-Links and the chip behind each"
	@echo "make clean       [BOARD=dk|thingy]"

# One line per J-Link: serial, product, target chip. A DK's on-board
# J-Link also has serial ports; an external probe shows the chip it is
# wired to, or nothing if the target is unpowered / not connected.
probes:
	@nrfutil device list --traits jlink 2>/dev/null \
	| awk 'NF==1{sn=$$1} /^Product/{$$1=""; sub(/^ +/,""); print sn "|" $$0}' \
	| while IFS='|' read -r sn prod; do \
		chip=$$(timeout 20 nrfutil device device-info --serial-number $$sn 2>/dev/null \
			| awk '/deviceName:/{print $$2}'); \
		ports=$$(ls $(BYID) 2>/dev/null | grep -c "J-Link_0*$$sn-"); \
		printf "  %-12s %-13s %-10s %s\n" "$$sn" "$$prod" "$${chip:-no target}" \
			"$$( [ $$ports -gt 0 ] && echo '(on-board, has VCOM)')"; \
	done

config:
	$(need-conf)
	rm -rf $(BUILDDIR)
	$(WEST) build -b $(ZBOARD) -p always --build-dir $(BUILDDIR) app -- \
		-DPython3_EXECUTABLE=$(PYTHON3) -DCMAKE_EXPORT_COMPILE_COMMANDS=ON $(MEAS_ARGS)
	@$(MAKE) --no-print-directory compile-commands

# Incremental; configures first if the build directory doesn't exist yet.
build:
	@if [ ! -d $(BUILDDIR) ] || [ -n "$(call conf-stale,$(BUILDDIR)/app/CMakeCache.txt)" ]; then \
		$(MAKE) --no-print-directory config; else \
		$(WEST) build --build-dir $(BUILDDIR) app && \
		$(MAKE) --no-print-directory compile-commands; fi

# Sysbuild puts the app's compile_commands.json one level down.
compile-commands:
	@if [ -f $(BUILDDIR)/app/compile_commands.json ]; then \
		ln -sf app/compile_commands.json $(BUILDDIR)/compile_commands.json; \
		ln -sf $(BUILDDIR)/compile_commands.json compile_commands.json; \
	fi

# DK: west flash (erases only the ranges it writes; the settings
# partition with the MAC keys stays).
# Thingy: the build carries b0's provisioning data in UICR/OTP, which a
# range-erasing flash refuses to overwrite ("contains UICR data") — so
# nrfutil erases the internal flash and UICR itself (ERASE_ALL) and
# leaves the external flash alone: the MAC keys (settings_storage on the
# external SPI NOR) survive. The modem firmware is not touched.
flash:
	$(need-probe)
ifeq ($(BOARD),thingy)
	nrfutil device program --serial-number $(JLINK_SERIAL) --firmware $(BUILDDIR)/merged.hex \
		--options chip_erase_mode=ERASE_ALL,ext_mem_erase_mode=ERASE_NONE,reset=RESET_SYSTEM
else
	$(WEST) flash --build-dir $(BUILDDIR) --dev-id $(JLINK_SERIAL)
endif

# Thingy: only the MCUboot primary slot (signed TF-M + app, 0x30000 on):
# b0, MCUboot, UICR/OTP and the external flash stay. Needs a board that
# got the full image once (`make flash`) with the same signing keys.
flash-app:
	$(need-probe)
ifeq ($(BOARD),thingy)
	nrfutil device program --serial-number $(JLINK_SERIAL) --firmware $(BUILDDIR)/mcuboot_primary.hex \
		--options chip_erase_mode=ERASE_RANGES_TOUCHED_BY_FIRMWARE,ext_mem_erase_mode=ERASE_NONE,reset=RESET_SYSTEM
else
	$(WEST) flash --build-dir $(BUILDDIR) --dev-id $(JLINK_SERIAL)
endif

# ERASEALL via CTRL-AP (app flash, UICR, AP-Protect off), then nrfutil
# writes a small image that keeps the access port open. The modem
# firmware stays. Flash the app afterwards. Needed when `flash` fails
# with "contains UICR data, but your device already has data there"
# (e.g. over the Thingy's factory image, whose b0 key hashes sit in
# UICR — flash only erases the image's ranges and can't clear UICR),
# or when the chip is locked.
# Reset over J-Link: start `make monitor` in another terminal first to
# catch the boot log from the first line.
reset:
	$(need-probe)
	nrfutil device reset --serial-number $(JLINK_SERIAL)

recover:
	$(need-probe)
	nrfutil device recover --serial-number $(JLINK_SERIAL)

# Full modem firmware update over J-Link. Needed once per board, and
# whenever Nordic ships a new mfw-nr+-phy.
modem-flash:
	@test -n "$(MFW_ZIP)" || (echo "MFW_ZIP not found — pass MFW_ZIP=path/to/mfw-nr+-phy_nrf91x1_x.y.z.zip"; exit 1)
	$(need-probe)
	nrfutil device program --firmware "$(MFW_ZIP)" --serial-number $(JLINK_SERIAL)

monitor:
	@test -n "$(PORT)" || (echo "No serial port for BOARD=$(BOARD) — set PORT_$(BOARD) in .makelocal"; exit 1)
	picocom -b 115200 "$(PORT)"

clean:
	rm -rf $(BUILDDIR)
