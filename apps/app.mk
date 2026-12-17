# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The make rules of a node app (apps/<name>/): build,
# update file, flash, monitor. The app's Makefile sets what differs and
# includes this; `make help` lists the targets. It may set, before the
# include:
#   APP_SRC      the folder with the app's CMakeLists.txt (default: .)
#   BUILDDIR     the build folder (default: build-<board>)
#   SIGN_KEY     MCUboot's signing key (default: keys/mcuboot.pem)
#   OTA_KEY      the update key (default: keys/update.key)
#   APP_ARGS     more CMake arguments for the configure
#   APP_HELP     more lines for `make help` (a define, echo commands)
#
# Per-developer settings (probe serials, ports) go into a gitignored
# .makelocal next to the app's Makefile, e.g.:
#   JLINK_SERIAL_dk     := 1051234567   # the DK's on-board J-Link
#   JLINK_SERIAL_thingy := 507002096    # external J-Link on the Thingy's SWD
#   PORT_thingy         := /dev/ttyACM1 # only if auto-detection picks wrong
# `make probes` lists the connected J-Links and the chip behind each.
# Serial ports are found via /dev/serial/by-id: the DK's VCOM belongs
# to its J-Link serial, the Thingy's console is interface 01 of its
# USB bridge (nRF9151 UART0).

ONRP_APPS_DIR := $(patsubst %/,%,$(dir $(abspath $(lastword $(MAKEFILE_LIST)))))
ONRP_ROOT     := $(abspath $(ONRP_APPS_DIR)/..)
# For the app's CMakeLists.txt and Kconfig: an app in a repository of its
# own finds OpenNR+ by it (apps/new-app.sh).
export ONRP_ROOT

-include .makelocal
include $(ONRP_ROOT)/firmware/conf/conf.mk
include $(ONRP_ROOT)/setup/sdk.mk

# The tools come from the setup folder (`make setup`, setup/sdk.mk). Its
# Python has Zephyr's dependencies; sysbuild spawns sub-CMake runs that
# don't inherit -DPython3_EXECUTABLE, so its directory goes first in PATH.
PYTHON3_DIR := $(dir $(PYTHON3))
WEST        := PATH="$(PYTHON3_DIR):$(ZEPHYR_BASE)/scripts:$$PATH" west

# Target board: dk (nRF9151 DK) or thingy (Thingy:91 X).
# MCUboot is built with the app's flash layout (doc/node/update.org): the
# Thingy:91 X's board has it; on the DK it is boards/nrf9151dk_partitions.dtsi,
# which MCUboot gets here. The Thingy's MCUboot gets its trailer's size,
# as the boards in the field have it (boards/thingy91x_mcuboot.conf).
BOARD ?= dk
ifeq ($(BOARD),dk)
  ZBOARD := nrf9151dk/nrf9151/ns
  MCUBOOT_ARGS := -Dmcuboot_EXTRA_DTC_OVERLAY_FILE=$(ONRP_APPS_DIR)/boards/nrf9151dk_partitions.dtsi
else ifeq ($(BOARD),thingy)
  ZBOARD := thingy91x/nrf9151/ns
  MCUBOOT_ARGS := -Dmcuboot_EXTRA_CONF_FILE=$(ONRP_APPS_DIR)/boards/thingy91x_mcuboot.conf
else
  $(error BOARD must be dk or thingy)
endif

APP_SRC      ?= .
BUILDDIR     ?= build-$(BOARD)
# Sysbuild names the app's image after its folder: build-<board>/<it>/.
APP_IMAGE    := $(notdir $(abspath $(APP_SRC)))

# The key MCUboot checks every image with (doc/node/update.org):
# ECDSA P-256, one per product, never in git (keys/ is ignored).
# Made on the first configure if there is none. A board takes only images
# signed with the key its MCUboot was built with: keep the file, give every
# build of the product the same one (`SIGN_KEY := <path>` in .makelocal).
IMGTOOL  := $(NCS_DIR)/bootloader/mcuboot/scripts/imgtool.py
SIGN_KEY ?= $(abspath keys/mcuboot.pem)

# The update file of a build (doc/node/update.org, "The update file"): its
# signed image compressed and encrypted with the product's update key
# (AES-128, made once like SIGN_KEY, never in git; every node of the
# product gets it once: `update key` in its shell), for the product's UUID
# (the build's CONFIG_ONRP_NODE_UPDATE_PRODUCT_UUID).
OTA_TOOL := $(ONRP_ROOT)/firmware/tools/ota/onrp_ota.py
OTA_KEY  ?= $(abspath keys/update.key)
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
	$(call onrp-need,nrfutil)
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
MFW_ZIP ?= $(firstword $(wildcard $(ONRP_ROOT)/mfw-nr+-phy_nrf91x1_*.zip) \
                       $(wildcard $(HOME)/Downloads/mfw-nr+-phy_nrf91x1_*.zip))

.PHONY: help setup config build ota flash flash-all flash-app reset recover modem-flash monitor probes clean compile-commands

help:
	@echo "make setup                          the tools, once (setup folder: $(ONRP_SDK_DIR))"
	@echo "make config      [BOARD=dk|thingy] CONF=<name>  pristine configure + build"
	@echo "                                    (CONF: the settings file firmware/conf/<name>.conf, or in .makelocal)"
	@echo "make build       [BOARD=dk|thingy]  incremental build"
	@echo "make sim                            the app in the simulator: the scenarios in sim/"
	@echo "                                    (SCENARIO=<file>), behind the settings file CONF"
	@echo "make ota         [BOARD=dk|thingy]  the build's update file, build-<board>/zephyr.ota, for the cloud"
	@echo "make flash     [BOARD=dk|thingy]  flash the build (J-Link $(or $(JLINK_SERIAL),not set)); no recover needed"
	@echo "make flash-all                      every probe in .makelocal: JLINK_SERIAL_dk* with build-dk,"
	@echo "                                    JLINK_SERIAL_thingy* with build-thingy, one after another"
	@echo "make flash-app   [BOARD=dk|thingy]  only the application slot (fast; after one 'make flash')"
	@echo "make reset       [BOARD=dk|thingy]  reset the board (open 'make monitor' first to see the boot log)"
	@echo "make recover     [BOARD=dk|thingy]  erase everything incl. UICR, unlock (modem firmware stays)"
	@echo "make modem-flash [BOARD=dk|thingy]  flash the DECT NR+ PHY modem firmware"
	@echo "                                    ($(or $(MFW_ZIP),MFW_ZIP not found))"
	@echo "make monitor     [BOARD=dk|thingy]  shell on $(or $(PORT),<no port found>) (picocom, exit: Ctrl-A Ctrl-X)"
	@echo "make probes                         connected J-Links and the chip behind each"
	@echo "make clean       [BOARD=dk|thingy]"
	$(APP_HELP)
	@echo "OpenNR+: $(ONRP_ROOT)"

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

setup:
	$(ONRP_SETUP) ncs zephyr-sdk nrfutil

$(SIGN_KEY):
	$(call onrp-need,ncs)
	@mkdir -p $(dir $@)
	$(PYTHON3) $(IMGTOOL) keygen -k $@ -t ecdsa-p256
	@chmod 600 $@
	@echo "New signing key $@ — keep it: a board flashed with it takes only images signed with it."

config: $(SIGN_KEY)
	$(need-conf)
	$(call onrp-need,ncs zephyr-sdk)
	rm -rf $(BUILDDIR)
	$(WEST) build -b $(ZBOARD) -p always --build-dir $(BUILDDIR) $(APP_SRC) -- \
		-DPython3_EXECUTABLE=$(PYTHON3) -DCMAKE_EXPORT_COMPILE_COMMANDS=ON $(APP_ARGS) $(MCUBOOT_ARGS) \
		'-DSB_CONFIG_BOOT_SIGNATURE_KEY_FILE="$(SIGN_KEY)"'
	@$(MAKE) --no-print-directory compile-commands
	@$(MERGED_HEX) $(BUILDDIR)

# Incremental; configures first if the build directory doesn't exist yet,
# or again when the settings file or the SDK changed.
build:
	$(call onrp-need,ncs zephyr-sdk)
	@if [ ! -d $(BUILDDIR) ] || [ -n "$(call conf-stale,$(BUILDDIR)/$(APP_IMAGE)/CMakeCache.txt)" ] || \
	    [ -n "$(call sdk-stale,$(BUILDDIR)/$(APP_IMAGE)/CMakeCache.txt)" ]; then \
		$(MAKE) --no-print-directory config; else \
		$(WEST) build --build-dir $(BUILDDIR) $(APP_SRC) && \
		$(MAKE) --no-print-directory compile-commands && \
		$(MERGED_HEX) $(BUILDDIR); fi

$(OTA_KEY):
	$(call onrp-need,ncs)
	$(PYTHON3) $(OTA_TOOL) keygen $@

ota: $(OTA_KEY)
	@test -f $(BUILDDIR)/$(APP_IMAGE)/zephyr/zephyr.signed.bin || \
		(echo "No signed image: make build BOARD=$(BOARD) first."; exit 1)
	@vendor=$$(sed -n 's/^CONFIG_ONRP_NODE_UPDATE_PRODUCT_UUID="\(.*\)"/\1/p' $(BUILDDIR)/$(APP_IMAGE)/zephyr/.config); \
	test -n "$$vendor" || (echo "The build has no CONFIG_ONRP_NODE_UPDATE_PRODUCT_UUID."; exit 1); \
	$(PYTHON3) $(OTA_TOOL) pack $(BUILDDIR)/$(APP_IMAGE)/zephyr/zephyr.signed.bin $(BUILDDIR)/zephyr.ota \
		--key $(OTA_KEY) --vendor $$vendor

# Everything `west flash` writes, as one file: build-<board>/merged.hex
# (`make flash` on the Thingy).
MERGED_HEX := $(PYTHON3) $(ONRP_ROOT)/firmware/tools/merged_hex.py

# Sysbuild puts the app's compile_commands.json one level down.
compile-commands:
	@if [ -f $(BUILDDIR)/$(APP_IMAGE)/compile_commands.json ]; then \
		ln -sf $(APP_IMAGE)/compile_commands.json $(BUILDDIR)/compile_commands.json; \
		ln -sf $(BUILDDIR)/compile_commands.json compile_commands.json; \
	fi

# DK: west flash — MCUboot and the first slot (doc/node/update.org);
# it erases only the ranges it writes: the settings partition with the
# MAC keys stays.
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

# Every board in .makelocal: the serials of JLINK_SERIAL_dk* (dk1, dk2,
# ...) get build-dk, those of JLINK_SERIAL_thingy* build-thingy — one after
# another (one build directory per board type), stopping at the first that
# fails. It flashes what the build directories hold: build first.
FLASH_ALL_dk     := $(sort $(foreach v,$(filter JLINK_SERIAL_dk%,$(.VARIABLES)),$(strip $($(v)))))
FLASH_ALL_thingy := $(sort $(foreach v,$(filter JLINK_SERIAL_thingy%,$(.VARIABLES)),$(strip $($(v)))))

flash-all:
	@if [ -z "$(FLASH_ALL_dk)$(FLASH_ALL_thingy)" ]; then \
		echo "No JLINK_SERIAL_dk* / JLINK_SERIAL_thingy* in .makelocal."; exit 1; fi
	@set -e; for s in $(FLASH_ALL_dk); do \
		echo "== dk $$s"; $(MAKE) --no-print-directory flash BOARD=dk JLINK_SERIAL=$$s; done
	@set -e; for s in $(FLASH_ALL_thingy); do \
		echo "== thingy $$s"; $(MAKE) --no-print-directory flash BOARD=thingy JLINK_SERIAL=$$s; done

# Only MCUboot's first slot (signed TF-M + app; DK 0x10000 on, Thingy
# 0x30000 on): the bootloader(s), UICR/OTP, the settings and the external
# flash stay. Needs a board that got the full image once (`make flash`)
# with the same signing key.
flash-app:
	$(need-probe)
	nrfutil device program --serial-number $(JLINK_SERIAL) --firmware $(BUILDDIR)/$(APP_IMAGE)/zephyr/zephyr.signed.hex \
		--options chip_erase_mode=ERASE_RANGES_TOUCHED_BY_FIRMWARE,ext_mem_erase_mode=ERASE_NONE,reset=RESET_SYSTEM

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
	rm -rf $(BUILDDIR) $(SIM_OUT)

# The app in the simulator: `make sim` (simulator/app/app.mk).
include $(ONRP_ROOT)/simulator/app/app.mk
