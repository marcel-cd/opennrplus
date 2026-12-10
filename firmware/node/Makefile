# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
#
# OpenNR+ node firmware — the project's own node: the demo sensor app and
# the bench tools. Built as every node app is (apps/app.mk, the probes and
# ports in .makelocal there); `make help` lists the targets.

# Measurement builds: no UART, shell, logs or GPIO (app/meas.conf); they
# run on their own from power-on. See doc/node/power.org.
#   MEAS=floor  nothing runs: modem started once and shut down (floor.conf)
#   MEAS=idle   the normal firmware: radio on in its mode, nothing scheduled
# Own build dir each, so they and the normal build can be flashed in
# turn: make flash BOARD=dk MEAS=floor
MEAS ?=
ifeq ($(MEAS),)
  APP_ARGS :=
else ifeq ($(MEAS),floor)
  APP_ARGS := '-Dapp_EXTRA_CONF_FILE=meas.conf;floor.conf'
else ifeq ($(MEAS),idle)
  APP_ARGS := -Dapp_EXTRA_CONF_FILE=meas.conf
else
  $(error MEAS must be empty, floor or idle)
endif

APP_SRC  := app
BUILDDIR ?= build-$(BOARD)$(if $(MEAS),-$(MEAS))
# The project's keys (doc/node/update.org): firmware/keys/, never in git.
SIGN_KEY ?= $(abspath ../keys/node-mcuboot.pem)
OTA_KEY  ?= $(abspath ../keys/node-update.key)

define APP_HELP
@echo "MEAS=floor|idle  with config/build/flash: a measurement build, no UART;"
@echo "                 floor = nothing runs, idle = radio on, nothing scheduled"
endef

include ../../apps/app.mk
