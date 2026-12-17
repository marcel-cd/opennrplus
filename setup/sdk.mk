# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The tools of every build, from the setup folder (setup/setup.sh). A
# Makefile includes this after its .makelocal, has a `setup` target that
# runs $(ONRP_SETUP) with the parts it needs, and starts a build with
# $(call onrp-need,<part>...).
#
# ONRP_SDK_DIR: the setup folder, ~/.opennrplus unless set (environment,
# command line or .makelocal).

ONRP_SETUP_DIR := $(patsubst %/,%,$(dir $(abspath $(lastword $(MAKEFILE_LIST)))))
ONRP_SDK_DIR   ?= $(HOME)/.opennrplus
export ONRP_SDK_DIR

include $(ONRP_SETUP_DIR)/versions

ONRP_SETUP := $(ONRP_SETUP_DIR)/setup.sh
# $(call onrp-need,<part>...): a recipe line; stops with a hint when a
# part is missing or older than setup/versions.
onrp-need = @$(ONRP_SETUP) check $(1)

# nRF Connect SDK, Zephyr SDK, and the Python venv of their builds
# (west, cmake, ninja), first in PATH: `python3` in a recipe is that one.
NCS_DIR                ?= $(ONRP_SDK_DIR)/ncs/$(NCS_VERSION)
ZEPHYR_SDK_INSTALL_DIR ?= $(ONRP_SDK_DIR)/zephyr-sdk-$(ZEPHYR_SDK_VERSION)
ONRP_VENV              ?= $(ONRP_SDK_DIR)/venv/ncs-$(NCS_VERSION)
PYTHON3                ?= $(ONRP_VENV)/bin/python
export ZEPHYR_TOOLCHAIN_VARIANT := zephyr
export ZEPHYR_SDK_INSTALL_DIR
export ZEPHYR_BASE := $(NCS_DIR)/zephyr

# $(call sdk-stale,<CMakeCache.txt>): non-empty when that build was
# configured with another Zephyr (it is configured again).
sdk-stale = $(filter-out $(ZEPHYR_BASE),$(shell sed -n 's/^ZEPHYR_BASE:PATH=//p' $(1) 2>/dev/null))

# ESP-IDF (gateway host): its export.sh puts its own Python and tools first.
IDF_PATH       ?= $(ONRP_SDK_DIR)/esp-idf/$(IDF_VERSION)
IDF_TOOLS_PATH ?= $(ONRP_SDK_DIR)/espressif
export IDF_PATH IDF_TOOLS_PATH

# $(call idf-stale,<CMakeCache.txt>): non-empty when that build ran with
# the Python of another ESP-IDF: each major.minor has its own env beside the
# others in IDF_TOOLS_PATH.
IDF_MM    := $(shell echo '$(IDF_VERSION)' | sed 's/^v//' | cut -d. -f1,2)
idf-stale = $(if $(filter-out $(IDF_TOOLS_PATH)/python_env/idf$(IDF_MM)_py%,$(shell sed -n 's/^PYTHON:UNINITIALIZED=//p' $(1) 2>/dev/null)),stale)

# Node.js and pnpm; Emscripten; esptool; nrfutil with its commands.
NODE_DIR  ?= $(ONRP_SDK_DIR)/node/v$(NODE_VERSION)
EMSDK_DIR ?= $(ONRP_SDK_DIR)/emsdk/$(EMSDK_VERSION)
ESPTOOL   ?= $(ONRP_SDK_DIR)/venv/esptool-$(ESPTOOL_VERSION)/bin/esptool
export NRFUTIL_HOME ?= $(ONRP_SDK_DIR)/nrfutil

export PATH := $(ONRP_VENV)/bin:$(ONRP_SDK_DIR)/bin:$(NODE_DIR)/bin:$(PATH)
