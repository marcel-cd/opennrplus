# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# demo — the project's sensor demo: the Thingy:91 X's sensors, its button
# and motion as events, the LED; the firmware of the project's bench, with
# the stack's shell and radio test tools. Build, update file, flash,
# monitor: the rules every node app shares (../app.mk). `make help`.

# Measurement builds: no UART, shell, logs or GPIO (meas.conf); they
# run on their own from power-on. See doc/node/power.org.
#   MEAS=floor  nothing runs: modem started once and shut down (floor.conf)
#   MEAS=idle   the normal firmware: radio on in its mode, nothing scheduled
# Own build dir each, so they and the normal build can be flashed in
# turn: make flash BOARD=dk MEAS=floor
MEAS ?=
BENCH ?=
ifeq ($(MEAS),)
  EXTRA :=
else ifeq ($(MEAS),floor)
  EXTRA := meas.conf floor.conf
else ifeq ($(MEAS),idle)
  EXTRA := meas.conf
else
  $(error MEAS must be empty, floor or idle)
endif
EXTRA += $(if $(BENCH),bench.conf)
semi := ;
APP_ARGS := $(if $(strip $(EXTRA)),'-Ddemo_EXTRA_CONF_FILE=$(subst $() ,$(semi),$(strip $(EXTRA)))')

BUILDDIR ?= build-$(BOARD)$(if $(MEAS),-$(MEAS))$(if $(BENCH),-bench)
# The project's keys (doc/node/update.org): firmware/keys/, never in git.
SIGN_KEY ?= $(abspath ../../firmware/keys/node-mcuboot.pem)
OTA_KEY  ?= $(abspath ../../firmware/keys/node-update.key)

define APP_HELP
@echo "MEAS=floor|idle  with config/build/flash: a measurement build, no UART;"
@echo "                 floor = nothing runs, idle = radio on, nothing scheduled"
@echo "BENCH=1          with config/build/flash: the radio's test tools (pp, radio)"
@echo "                 and the threads' stack use on the shell"
endef

include ../app.mk
