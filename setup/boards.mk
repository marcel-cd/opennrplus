# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The boards attached to this machine, for the Makefiles that flash them
# and open their consoles (firmware/gateway/Makefile, apps/app.mk): the
# J-Link probes and the serial ports, on Linux and macOS. Linux names a
# port by its USB IDs in /dev/serial/by-id; macOS by its driver and the
# USB serial number in /dev/cu.*.
#
#   $(call onrp-jlink-port,<serial>)  a J-Link's first serial port (a DK's VCOM0)
#   ONRP_CH340_PORTS                   the CH340 bridges (the Olimex's, USB vendor 1a86)
#   $(call onrp-cp2105-ports,<0|1>)     the CP2105 bridges' first or second port
#                                      (the OpenNR+ gateway board's; Linux only)
#   ONRP_THINGY_PORT                   a Thingy:91 X's console (Linux only)
#   ONRP_PORTS_LIST                    a command that lists the serial ports
#   ONRP_PROBES                        a recipe: one line per J-Link

ifeq ($(shell uname -s),Darwin)
# /dev/cu.usbmodem<serial, 12 digits><interface>: the lowest one is VCOM0.
onrp-jlink-port = $(if $(1),$(firstword $(sort $(wildcard /dev/cu.usbmodem*$(strip $(1))*))))
# WCH's own driver, else Apple's (which names other USB bridges the same way).
ONRP_CH340_PORTS := $(or $(wildcard /dev/cu.wchusbserial*),$(wildcard /dev/cu.usbserial-*))
ONRP_THINGY_PORT :=
onrp-cp2105-ports =
ONRP_PORTS_LIST  := ls -1 /dev/cu.* 2>/dev/null
onrp-jlink-ports-sh = ls /dev/cu.usbmodem* 2>/dev/null | grep -c "$$sn"
else
ONRP_BYID := /dev/serial/by-id
onrp-jlink-port = $(if $(1),$(firstword $(wildcard $(ONRP_BYID)/usb-SEGGER_J-Link_*$(strip $(1))-if00)))
ONRP_CH340_PORTS := $(wildcard $(ONRP_BYID)/usb-1a86_*)
onrp-cp2105-ports = $(wildcard $(ONRP_BYID)/usb-Silicon_Labs_CP2105_*-if0$(strip $(1))-port0)
ONRP_THINGY_PORT := $(firstword $(wildcard $(ONRP_BYID)/usb-Nordic_Semiconductor_Thingy*_X_UART_*-if01))
ONRP_PORTS_LIST  := ls -1 $(ONRP_BYID) 2>/dev/null
onrp-jlink-ports-sh = ls $(ONRP_BYID) 2>/dev/null | grep -c "J-Link_0*$$sn-"
endif

# macOS has no timeout(1): perl's alarm does the same.
ONRP_TIMEOUT := $(if $(shell command -v timeout),timeout,perl -e 'alarm shift; exec @ARGV')

# One line per J-Link: serial, product, target chip. A DK's on-board
# J-Link also has serial ports; an external probe shows the chip it is
# wired to, or nothing if the target is unpowered or not connected.
define ONRP_PROBES
	@nrfutil device list --traits jlink 2>/dev/null \
	| awk 'NF==1{sn=$$1} /^Product/{$$1=""; sub(/^ +/,""); print sn "|" $$0}' \
	| while IFS='|' read -r sn prod; do \
		chip=$$($(ONRP_TIMEOUT) 20 nrfutil device device-info --serial-number $$sn 2>/dev/null \
			| awk '/deviceName:/{print $$2}'); \
		ports=$$($(onrp-jlink-ports-sh)); \
		printf "  %-12s %-13s %-10s %s\n" "$$sn" "$$prod" "$${chip:-no target}" \
			"$$( [ $$ports -gt 0 ] && echo '(on-board, has VCOM)')"; \
	done
endef
