# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# OpenNR+ join security — PC unit tests (ztest on native_sim, run by
# twister) and the plain-C check of the portable code. The library is
# built by the firmwares that use it (node, gateway host).

-include .makelocal
# The tools come from the setup folder (`make setup`, setup/sdk.mk).
include ../../setup/sdk.mk

PYTHON3_DIR := $(dir $(PYTHON3))
TWISTER     := PATH="$(PYTHON3_DIR):$(ZEPHYR_BASE)/scripts:$$PATH" $(PYTHON3) $(ZEPHYR_BASE)/scripts/twister

TESTS    ?= tests
TEST_OUT ?= build-test

# The portable code: everything but the two crypto backends, compiled with the host
# compiler and no platform include path.
PLAIN_SRC := $(filter-out src/crypto/crypto_psa.c src/crypto/crypto_oberon.c,$(wildcard src/*/*.c))
HOST_CC   ?= cc
PLAIN_FLAGS := -std=c11 -Wall -Wextra -Wno-unused-parameter -Werror -Iinclude

.PHONY: help setup test test-dk plain-check test-clean

help:
	@echo "make setup                            the tools, once (setup folder: $(ONRP_SDK_DIR))"
	@echo "make test        [TESTS=tests/edhoc]  plain-C check, then the unit tests on native_sim"
	@echo "make test-dk                          build the suites for the nRF9151 DK (nrf_oberon backend)"
	@echo "make plain-check                      compile the portable code without a platform"
	@echo "make test-clean                       remove $(TEST_OUT)/"

setup:
	$(ONRP_SETUP) ncs zephyr-sdk

plain-check:
	@for f in $(PLAIN_SRC); do \
		$(HOST_CC) $(PLAIN_FLAGS) -c -o /dev/null $$f || exit 1; \
	done
	@echo "plain C: $(words $(PLAIN_SRC)) files, no platform headers"

test: plain-check
	$(call onrp-need,ncs zephyr-sdk)
	$(TWISTER) -T $(TESTS) -p native_sim --outdir $(TEST_OUT) --clobber-output --inline-logs \
		--no-detailed-test-id -v

# The node's crypto backend on the DK: built here, run on a board with
# twister --device-testing --device-serial ... (flashes it).
test-dk:
	$(call onrp-need,ncs zephyr-sdk)
	$(TWISTER) -T $(TESTS) -p nrf9151dk/nrf9151/ns --build-only --outdir $(TEST_OUT)-dk \
		--no-detailed-test-id -v

test-clean:
	rm -rf $(TEST_OUT)
