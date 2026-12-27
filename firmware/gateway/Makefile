# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
# ==============================================================================
# OpenNR+ gateway — host (ESP32, ESP-IDF) and radio (nRF9151, Zephyr).
#
# BOARD=dk (default): host Olimex ESP32-POE-WROVER, radio nRF9151 DK.
# BOARD=reva: the OpenNR+ gateway board, rev A (ESP32-S3 + W5500, nRF9151).
#
#   make flash                       flash both with a release's images (no build)
#   make erase                       both boards as new (before a flash)
#   make host-build                  build (first run configures)
#   make host-test | host-fuzz       its plain logic on the PC: tests, random input
#   make host-flash                  flash over the board's CH340
#   make host-monitor                serial log (idf.py monitor)
#   make host-shell                  dev shell (picocom)
#   make radio-build                 build the radio (first run configures)
#   make radio-flash                 flash the DK over its J-Link
#   make radio-monitor               radio shell on the DK's VCOM0
# ==============================================================================

SHELL := /bin/bash

# Per-developer overrides (gitignored), e.g. HOST_PORT := /dev/ttyUSB1.
# Included before the defaults below so it can override any of them.
-include .makelocal
include ../conf/conf.mk
# The tools come from the setup folder (`make setup`, setup/sdk.mk):
# ESP-IDF for the host, the nRF Connect SDK for the radio.
include ../../setup/sdk.mk
# The boards on USB: J-Link probes and serial ports, Linux and macOS.
include ../../setup/boards.mk

# The gateway's boards (hardware/gateway/README.org); `BOARD := reva` in
# .makelocal for the board of our own. The host's chip decides its board
# (host/main/Kconfig.board). A release has the images of both, each set
# by its RELEASE_BOARD name (release/build.sh).
BOARD ?= dk
ifeq ($(BOARD),dk)
    RELEASE_BOARD := olimex
    RADIO_BOARD := nrf9151dk/nrf9151/ns
    HOST_TARGET ?= esp32
    HOST_PORTS   = $(ONRP_CH340_PORTS)
    HOST_BRIDGE := the Olimex's CH340, VID 1a86
    RADIO_PORT  ?= $(call onrp-jlink-port,$(RADIO_JLINK_SERIAL))
else ifeq ($(BOARD),reva)
    RELEASE_BOARD := reva
    RADIO_BOARD := opennrplus_gateway/nrf9151/ns
    # Its MCUboot's own overlay: the host link on the board's pins.
    RADIO_MCUBOOT_OVERLAY := $(abspath radio/sysbuild/mcuboot_opennrplus_gateway.overlay)
    HOST_TARGET := esp32s3
    HOST_PORTS   = $(call onrp-cp2105-ports,0)
    HOST_BRIDGE := the board's CP2105, its first port
    # The radio's console: the CP2105's second port (a J-Link on the
    # board's SWD connector has none).
    RADIO_PORT  ?= $(call onrp-cp2105-ports,1)
else
    $(error Unknown BOARD=$(BOARD): dk or reva)
endif

# ---------------------------------------------------------------------------
# Host (ESP-IDF on the classic ESP32)
# ---------------------------------------------------------------------------

# Build profile: sdkconfig.defaults.<HOST_MODE>. dev = soft keys, dev
# shell, plain mqtt:// allowed. release = flash encryption + secure boot:
# `make MODE=release host-flash` burns eFuses on first flash (one way).
HOST_MODE ?= dev
ifdef MODE
    HOST_MODE := $(MODE)
endif
ifeq ($(filter $(HOST_MODE),dev release),)
    $(error Unsupported HOST_MODE: $(HOST_MODE). Use dev or release)
endif

# Layered defaults: common → mode → optional sdkconfig.defaults.local
# (gitignored). Paths are resolved against host/ by idf.py.
SDKCONFIG_DEFAULTS_LIST := sdkconfig.defaults;sdkconfig.defaults.$(HOST_MODE)
ifneq ("$(wildcard host/sdkconfig.defaults.local)","")
    SDKCONFIG_DEFAULTS_LIST := $(SDKCONFIG_DEFAULTS_LIST);sdkconfig.defaults.local
endif

# Serial port: the board's USB bridge (HOST_BRIDGE). With exactly one
# attached it is picked automatically; otherwise set HOST_PORT in
# .makelocal or on the command line.
HOST_PORT ?= $(if $(filter 1,$(words $(HOST_PORTS))),$(HOST_PORTS))
HOST_PORT := $(strip $(HOST_PORT))

define need-port
	@if [ -z "$(HOST_PORT)" ]; then \
		echo "No unique host port ($(HOST_BRIDGE)) found."; \
		echo "Set HOST_PORT := <port> in .makelocal (or pass HOST_PORT=...)."; \
		echo "Serial ports:"; \
		$(ONRP_PORTS_LIST) | sed 's/^/  /' || echo "  (none)"; \
		exit 1; \
	fi
endef

# The host resets a radio it has not heard for 6 s (slip_supervise.c), also
# one half flashed or half erased, and that one comes up locked. With the
# host on USB it waits in its bootloader while the radio is flashed, and
# runs again after.
define hold-host
. $(CURDIR)/release/host_boot.sh; \
	host() { "$(ESPTOOL)" --chip $(HOST_TARGET) -p "$(HOST_PORT)" -b 460800 --before $$ONRP_HOST_BEFORE "$$@" >/dev/null; }; \
	if [ -n "$(HOST_PORT)" ] && [ -x "$(ESPTOOL)" ]; then \
		echo "Host: $(HOST_PORT), held while the radio is flashed"; \
		host_boot "$(ESPTOOL)" $(HOST_TARGET) "$(HOST_PORT)" || { echo "the host does not answer on $(HOST_PORT)"; exit 1; }; \
		trap 'host --after hard-reset flash-id 2>&1 || true' EXIT; \
	else \
		echo "No host on USB: one that runs resets the radio mid-flash (radio-supervise off in its shell first)"; \
	fi
endef

# Configured for another chip (another board): configured again.
target-stale = $(filter-out "$(HOST_TARGET)",$(shell sed -n 's/^CONFIG_IDF_TARGET=//p' host/sdkconfig 2>/dev/null))

HOST_BUILD := host/build
# The radio's signed image the host carries (rule U1, doc/gateway/update.org):
# empty, the host leaves its radio alone (a dev build); `make gateway-image`
# gives it the radio's own. Passed on every build: CMake keeps it cached.
RADIO_IMAGE ?=

# The gateway release that goes with this tree: what `make flash` fetches
# and `make release` builds (tag gateway/<RELEASE>). Another one:
# RELEASE=<version>; images on this machine: IMAGES=<folder>.
RELEASE      ?= 0.5.1
RELEASE_URL  ?= https://github.com/marcel-cd/opennrplus/releases/download

IDF_RUN = set -e; $(ONRP_SETUP) check idf; source $(IDF_PATH)/export.sh >/dev/null; export SDKCONFIG_DEFAULTS="$(SDKCONFIG_DEFAULTS_LIST)"

.DEFAULT_GOAL := help

.PHONY: help setup setup-flash flash erase release gateway-image host-config host-build host-size host-test host-fuzz host-crash host-flash host-monitor host-shell \
        host-menuconfig host-clean host-fullclean host-distclean \
        radio-config radio-build radio-flash radio-reset radio-recover radio-modem-flash radio-modem-update \
        radio-monitor radio-clean probes

help:
	@echo "BOARD=$(BOARD)                                dk: Olimex + nRF9151 DK; reva: the OpenNR+ gateway board, rev A"
	@echo "make setup                               the tools, once (setup folder: $(ONRP_SDK_DIR))"
	@echo "make setup-flash                         the tools to flash a release only (no SDK, no ESP-IDF)"
	@echo "make flash           [RELEASE=$(RELEASE)]      flash radio and host with a release's images, from GitHub ($(RELEASE_BOARD))"
	@echo "make erase                               both boards as new: the host's key, network, cloud go (modem firmware stays)"
	@echo "make release                             build the images of release $(RELEASE) from the last commit, both boards"
	@echo "make gateway-image                       the update file: radio, then host with the radio inside"
	@echo "make host-build      [MODE=dev|release]  build the host (first run configures)"
	@echo "make host-size                           image and memory usage"
	@echo "make host-test       [SAN=0|1]           the host's plain logic on the PC (cc, c++), with the"
	@echo "                                         compiler's sanitizers (SAN=0: without, SAN=1: no run without)"
	@echo "make host-fuzz [FUZZ=<name>] [FUZZ_SECONDS=60]  its robustness tests with random input on the PC (clang; 0: the kept inputs only)"
	@echo "make host-crash ADDR=\"0x.. 0x..\" [ELF=<file>]  the functions and lines at the addresses of a crash"
	@echo "                                         a gateway reported (ELF: that version's symbols; default: this build's)"
	@echo "make host-flash                          flash over $(or $(HOST_PORT),<no unique host port>)"
	@echo "make host-monitor                        serial log (idf.py monitor, exit: Ctrl-])"
	@echo "make host-shell                          dev shell (picocom, exit: Ctrl-A Ctrl-X)"
	@echo "make host-menuconfig"
	@echo "make host-clean | host-fullclean | host-distclean (also drops host/sdkconfig)"
	@echo "make radio-config                       pristine configure + build of the radio ($(RADIO_BOARD))"
	@echo "make radio-build                        incremental build (configures on first run)"
	@echo "make radio-flash                        flash the radio (J-Link $(or $(RADIO_JLINK_SERIAL),not set))"
	@echo "make radio-reset                        reset the radio (open radio-monitor first to see the boot log)"
	@echo "make radio-recover                      erase everything incl. UICR, unlock (modem firmware stays)"
	@echo "make radio-modem-flash                  flash the DECT NR+ PHY modem firmware ($(or $(MFW_ZIP),MFW_ZIP not found))"
	@echo "make radio-modem-update                 the same over the radio's console, no J-Link (a radio that runs our firmware)"
	@echo "make radio-monitor                      radio shell on $(or $(RADIO_PORT),<no port found>) (picocom, exit: Ctrl-A Ctrl-X)"
	@echo "make radio-clean"
	@echo "make probes                             connected J-Links and the chip behind each"

setup:
	$(ONRP_SETUP) ncs zephyr-sdk nrfutil idf

setup-flash:
	$(ONRP_SETUP) nrfutil esptool

host-config:
	$(need-conf)
	$(IDF_RUN) && idf.py -C host set-target $(HOST_TARGET)

# Configures again when the settings file changed; starts from an empty
# build directory when it was made with another ESP-IDF.
host-build:
	@if [ -n "$(call idf-stale,$(HOST_BUILD)/CMakeCache.txt)" ]; then rm -rf $(HOST_BUILD); fi
	@if [ ! -f host/sdkconfig ] || [ ! -d $(HOST_BUILD) ] || [ -n "$(target-stale)" ] || \
	    [ -n "$(call conf-stale,$(HOST_BUILD)/CMakeCache.txt)" ]; then \
		$(MAKE) --no-print-directory host-config; fi
	$(IDF_RUN) && idf.py -C host -DRADIO_IMAGE=$(RADIO_IMAGE) build

# The gateway's update file: the radio, then the host with the radio's signed
# image inside, as build/gateway-<version>.bin (Updates › Gateways in the cloud).
gateway-image: radio-build
	@$(MAKE) --no-print-directory host-build \
		RADIO_IMAGE=$(abspath $(RADIO_BUILD)/radio/zephyr/zephyr.signed.bin)
	@v=$$($(PYTHON3) -c 'import json,sys; print(json.load(open(sys.argv[1]))["project_version"])' \
		$(HOST_BUILD)/project_description.json); \
	mkdir -p build && cp $(HOST_BUILD)/onrp_gateway_host.bin build/gateway-$$v.bin && \
	echo "Gateway image: build/gateway-$$v.bin ($$(wc -c < build/gateway-$$v.bin | tr -d ' ') octets)"

host-size:
	$(IDF_RUN) && idf.py -C host size

# The host's plain logic on the PC (host/test/run.sh says what and what
# it needs): no build with ESP-IDF, no settings file. With the compiler's
# sanitizers where it has them (host/test/san.sh); SAN=0: without,
# SAN=1: no run without them. SKIP_MAX=<n> (host-fuzz too): more than n
# skipped is a failure.
host-test:
	@sh host/test/run.sh

# The host's robustness tests with random input on the PC, clang with
# libFuzzer and its address and undefined-behaviour checks
# (host/test/fuzz/README.org): every target, or FUZZ=<name>, over its kept
# inputs and FUZZ_SECONDS of new ones (0: the kept ones only, the quick
# check). An input that makes a report: its path, exit code 1.
FUZZ_CC      ?= clang
FUZZ_SECONDS ?= 60
host-fuzz:
	@FUZZ="$(FUZZ)" FUZZ_SECONDS="$(FUZZ_SECONDS)" FUZZ_CC="$(FUZZ_CC)" \
		FUZZ_CFLAGS="$(FUZZ_CFLAGS)" sh host/test/fuzz/run.sh

# The addresses in the line a gateway sends after a crash (its events in the
# cloud), as functions and lines. They belong to the image that crashed: ELF
# names its symbols, a release's gateway-<version>-<board>.elf (unpacked
# from the download), by default this build's.
ELF ?= $(HOST_BUILD)/onrp_gateway_host.elf
host-crash:
	@[ -n "$(ADDR)" ] || { echo 'host-crash: ADDR="0x4201abcd 0x42012345", the addresses of the crash'; exit 1; }
	@[ -f "$(ELF)" ] || { echo "host-crash: no symbols at $(ELF) (ELF=<file>)"; exit 1; }
	@$(ONRP_SETUP) check idf && . $(IDF_PATH)/export.sh >/dev/null 2>&1 && \
		xtensa-esp-elf-addr2line -pfiaC -e "$(ELF)" $(ADDR)

host-flash:
	$(need-port)
	$(IDF_RUN) && idf.py -C host -p $(HOST_PORT) flash

host-monitor:
	$(need-port)
	$(IDF_RUN) && idf.py -C host -p $(HOST_PORT) monitor

# idf.py monitor mangles linenoise's escapes; the dev shell needs a raw TTY.
host-shell:
	$(need-port)
	@command -v picocom >/dev/null || { echo 'picocom not installed'; exit 1; }
	picocom -b 115200 --imap lfcrlf $(HOST_PORT)

host-menuconfig:
	$(IDF_RUN) && idf.py -C host menuconfig

host-clean:
	rm -rf $(HOST_BUILD)

host-fullclean:
	$(IDF_RUN) && idf.py -C host fullclean

# Also drops host/sdkconfig so the next build regenerates it from the
# defaults. Needed when switching MODE.
host-distclean: host-fullclean
	rm -f host/sdkconfig host/sdkconfig.old

# ---------------------------------------------------------------------------
# A release: host and radio from one commit, with the default settings file
# ---------------------------------------------------------------------------
flash:
	@$(ONRP_SETUP) check nrfutil esptool || { echo "(to flash only: make setup-flash)"; exit 1; }
	$(need-port)
	$(need-probe)
	@RELEASE="$(RELEASE)" RELEASE_URL="$(RELEASE_URL)" RELEASE_BOARD=$(RELEASE_BOARD) \
		HOST_TARGET=$(HOST_TARGET) IMAGES="$(IMAGES)" ESPTOOL="$(ESPTOOL)" \
		release/flash.sh "$(HOST_PORT)" "$(RADIO_JLINK_SERIAL)"

# Both boards as new, before a flash: the host's whole flash (its key, its
# network, its cloud, the join records), the radio's as radio-recover does
# it. The modem firmware stays.
erase:
	@$(ONRP_SETUP) check nrfutil esptool || { echo "(to flash only: make setup-flash)"; exit 1; }
	$(need-port)
	$(need-probe)
	@$(hold-host); \
	echo "Radio: J-Link $(RADIO_JLINK_SERIAL), erased"; \
	nrfutil device recover --serial-number $(RADIO_JLINK_SERIAL) && \
	echo "Host: $(HOST_PORT), erased" && host --after no-reset erase-flash && \
	echo "Both erased: make flash. It makes a new network: its nodes join anew (join forget in their shell)."

# What it makes and how it gets to GitHub: release/build.sh.
release:
	$(call onrp-need,ncs zephyr-sdk idf)
	@release/build.sh "$(RELEASE)"

# ---------------------------------------------------------------------------
# Radio (nRF9151, Zephyr / NCS) — same toolchain setup as a node app (apps/app.mk)
# ---------------------------------------------------------------------------
# The setup's Python has Zephyr's dependencies (sysbuild sub-CMake runs
# don't inherit -DPython3_EXECUTABLE, so it also goes first in PATH).
PYTHON3_DIR := $(dir $(PYTHON3))
WEST         = PATH="$(PYTHON3_DIR):$(ZEPHYR_BASE)/scripts:$$PATH" west

# MCUboot's signing key of the radio (rule U1, doc/gateway/update.org): made
# at the first build, never in git. A radio flashed with it takes only images
# signed with it, from the host too: keep it, and use the same one for every
# build of the gateway (`RADIO_SIGN_KEY := <path>` in .makelocal).
RADIO_SIGN_KEY ?= $(abspath radio/keys/mcuboot.pem)
IMGTOOL        := $(NCS_DIR)/bootloader/mcuboot/scripts/imgtool.py
# Fixed path (not overridable): radio-config / radio-clean delete it.
RADIO_BUILD := radio/build
# Built for another board: configured again.
board-stale = $(filter-out $(RADIO_BOARD),$(shell sed -n 's/^BOARD:STRING=//p' $(1) 2>/dev/null))
# MCUboot and the radio as one file, radio/build/merged.hex: what `west
# flash` writes, for the release (release/build.sh).
RADIO_MERGED_HEX = $(PYTHON3) ../tools/merged_hex.py $(RADIO_BUILD)
# strip: `X := 123   # comment` in .makelocal keeps the spaces before '#'.
RADIO_JLINK_SERIAL := $(strip $(RADIO_JLINK_SERIAL))
RADIO_PORT := $(strip $(RADIO_PORT))

# DECT NR+ PHY modem firmware (from Nordic, never committed).
MFW_ZIP ?= $(firstword $(wildcard ../../mfw-nr+-phy_nrf91x1_*.zip) \
                       $(wildcard $(HOME)/Downloads/mfw-nr+-phy_nrf91x1_*.zip))

# Flashing needs an explicit probe: with several J-Links connected,
# nrfutil and west refuse to guess (and guessing could hit the wrong board).
define need-probe
	$(call onrp-need,nrfutil)
	@if [ -z "$(RADIO_JLINK_SERIAL)" ]; then \
		echo "No J-Link serial for the radio."; \
		echo "Set RADIO_JLINK_SERIAL := <serial> in .makelocal (or pass RADIO_JLINK_SERIAL=...)."; \
		echo "Connected probes:"; \
		$(MAKE) --no-print-directory probes; \
		exit 1; \
	fi
endef

probes:
	$(ONRP_PROBES)

$(RADIO_SIGN_KEY):
	$(call onrp-need,ncs)
	@mkdir -p $(dir $@)
	$(PYTHON3) $(IMGTOOL) keygen -k $@ -t ecdsa-p256
	@chmod 600 $@
	@echo "New signing key $@ — keep it: a radio flashed with it takes only images signed with it."

radio-config: $(RADIO_SIGN_KEY)
	$(need-conf)
	$(call onrp-need,ncs zephyr-sdk)
	rm -rf radio/build
	$(WEST) build -b $(RADIO_BOARD) -p always --build-dir $(RADIO_BUILD) radio -- \
		-DPython3_EXECUTABLE=$(PYTHON3) -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
		-DBOARD_ROOT=$(abspath radio) \
		$(if $(RADIO_MCUBOOT_OVERLAY),-Dmcuboot_DTC_OVERLAY_FILE=$(RADIO_MCUBOOT_OVERLAY)) \
		'-DSB_CONFIG_BOOT_SIGNATURE_KEY_FILE="$(RADIO_SIGN_KEY)"'
	@ln -sf radio/compile_commands.json $(RADIO_BUILD)/compile_commands.json
	@$(RADIO_MERGED_HEX)

radio-build:
	$(call onrp-need,ncs zephyr-sdk)
	@if [ ! -d $(RADIO_BUILD) ] || [ -n "$(call conf-stale,$(RADIO_BUILD)/radio/CMakeCache.txt)" ] || \
	    [ -n "$(call board-stale,$(RADIO_BUILD)/radio/CMakeCache.txt)" ] || \
	    [ -n "$(call sdk-stale,$(RADIO_BUILD)/radio/CMakeCache.txt)" ]; then \
		$(MAKE) --no-print-directory radio-config; \
	else $(WEST) build --build-dir $(RADIO_BUILD) radio && $(RADIO_MERGED_HEX); fi

radio-flash:
	$(need-probe)
	@$(hold-host); \
	$(WEST) flash --build-dir $(RADIO_BUILD) --dev-id $(RADIO_JLINK_SERIAL)

# Reset over J-Link: start `make radio-monitor` in another terminal first
# to catch the boot log from the first line.
radio-reset:
	$(need-probe)
	nrfutil device reset --serial-number $(RADIO_JLINK_SERIAL)

# ERASEALL incl. UICR and unlock; the modem firmware stays. Flash after.
radio-recover:
	$(need-probe)
	@$(hold-host); \
	nrfutil device recover --serial-number $(RADIO_JLINK_SERIAL)

radio-modem-flash:
	@test -n "$(MFW_ZIP)" || (echo "MFW_ZIP not found — pass MFW_ZIP=path/to/mfw-nr+-phy_nrf91x1_x.y.z.zip"; exit 1)
	$(need-probe)
	@$(hold-host); \
	nrfutil device program --firmware "$(MFW_ZIP)" --serial-number $(RADIO_JLINK_SERIAL)

# The same without a J-Link: over the radio's console (USB), taken by the
# radio's own firmware (its `modem_update`). A new or erased radio has
# none yet: radio-modem-flash.
radio-modem-update:
	@test -n "$(MFW_ZIP)" || (echo "MFW_ZIP not found — pass MFW_ZIP=path/to/mfw-nr+-phy_nrf91x1_x.y.z.zip"; exit 1)
	@$(ONRP_SETUP) check esptool || { echo "(make setup-flash)"; exit 1; }
	@test -n "$(RADIO_PORT)" || (echo "The radio's console not found — pass RADIO_PORT=<port>:"; $(ONRP_PORTS_LIST); exit 1)
	@$(hold-host); \
	"$(dir $(ESPTOOL))python" ../tools/modem_update.py "$(RADIO_PORT)" "$(MFW_ZIP)"

radio-monitor:
	@test -n "$(RADIO_PORT)" || (echo "No radio port — set RADIO_JLINK_SERIAL (or RADIO_PORT) in .makelocal"; exit 1)
	picocom -b 115200 "$(RADIO_PORT)"

radio-clean:
	rm -rf radio/build
