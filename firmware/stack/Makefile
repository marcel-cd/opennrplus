# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
#
# OpenNR+ stack — PC unit tests (ztest on native_sim, run by twister).
# The stack itself is built by the firmwares that use it
# (node, gateway/radio). `make help` lists the targets.

-include .makelocal

NCS_DIR                ?= $(HOME)/_dev/_lib/ncs_3_3_0
ZEPHYR_SDK_INSTALL_DIR ?= $(HOME)/_bin/zephyr-sdk-0.17.4
export ZEPHYR_TOOLCHAIN_VARIANT := zephyr
export ZEPHYR_SDK_INSTALL_DIR
export ZEPHYR_BASE := $(NCS_DIR)/zephyr

# A Python with twister's dependencies: the NCS venv if there is one,
# else the one node/Makefile uses for Zephyr.
PYTHON3     ?= $(firstword $(wildcard $(NCS_DIR)/.venv/bin/python) /usr/bin/python)
PYTHON3_DIR := $(dir $(PYTHON3))
TWISTER     := PATH="$(PYTHON3_DIR):$(ZEPHYR_BASE)/scripts:$$PATH" $(PYTHON3) $(ZEPHYR_BASE)/scripts/twister

# One suite directory per area under tests/; TESTS=tests/mac runs one.
TESTS    ?= tests
TEST_OUT ?= build-test

.PHONY: help test test-clean

help:
	@echo "make test        [TESTS=tests/mac]  build and run the unit tests on native_sim"
	@echo "make test-clean                     remove $(TEST_OUT)/"

test:
	$(TWISTER) -T $(TESTS) -p native_sim --outdir $(TEST_OUT) --inline-logs \
		--no-detailed-test-id -v

test-clean:
	rm -rf $(TEST_OUT)
