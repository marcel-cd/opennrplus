# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
#
# OpenNR+ join security — PC unit tests (ztest on native_sim, run by
# twister) and the plain-C check of the portable code. The library is
# built by the firmwares that use it (node, gateway host).

-include .makelocal

NCS_DIR                ?= $(HOME)/_dev/_lib/ncs_3_3_0
ZEPHYR_SDK_INSTALL_DIR ?= $(HOME)/_bin/zephyr-sdk-0.17.4
export ZEPHYR_TOOLCHAIN_VARIANT := zephyr
export ZEPHYR_SDK_INSTALL_DIR
export ZEPHYR_BASE := $(NCS_DIR)/zephyr

PYTHON3     ?= $(firstword $(wildcard $(NCS_DIR)/.venv/bin/python) /usr/bin/python)
PYTHON3_DIR := $(dir $(PYTHON3))
TWISTER     := PATH="$(PYTHON3_DIR):$(ZEPHYR_BASE)/scripts:$$PATH" $(PYTHON3) $(ZEPHYR_BASE)/scripts/twister

TESTS    ?= tests
TEST_OUT ?= build-test

# The portable code: everything but the two crypto backends, compiled with the host
# compiler and no platform include path.
PLAIN_SRC := $(filter-out src/crypto/crypto_psa.c src/crypto/crypto_oberon.c,$(wildcard src/*/*.c))
HOST_CC   ?= cc
PLAIN_FLAGS := -std=c11 -Wall -Wextra -Wno-unused-parameter -Werror -Iinclude

.PHONY: help test test-dk plain-check test-clean

help:
	@echo "make test        [TESTS=tests/edhoc]  plain-C check, then the unit tests on native_sim"
	@echo "make test-dk                          build the suites for the nRF9151 DK (nrf_oberon backend)"
	@echo "make plain-check                      compile the portable code without a platform"
	@echo "make test-clean                       remove $(TEST_OUT)/"

plain-check:
	@for f in $(PLAIN_SRC); do \
		$(HOST_CC) $(PLAIN_FLAGS) -c -o /dev/null $$f || exit 1; \
	done
	@echo "plain C: $(words $(PLAIN_SRC)) files, no platform headers"

test: plain-check
	$(TWISTER) -T $(TESTS) -p native_sim --outdir $(TEST_OUT) --inline-logs \
		--no-detailed-test-id -v

# The node's crypto backend on the DK: built here, run on a board with
# twister --device-testing --device-serial ... (flashes it).
test-dk:
	$(TWISTER) -T $(TESTS) -p nrf9151dk/nrf9151/ns --build-only --outdir $(TEST_OUT)-dk \
		--no-detailed-test-id -v

test-clean:
	rm -rf $(TEST_OUT)
