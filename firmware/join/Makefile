# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# OpenNR+ join security — PC unit tests (ztest on native_sim, run by
# twister), the plain-C check of the portable code, and its readers with
# random input (clang's libFuzzer); SAN=1 runs the unit tests with the
# address and undefined-behaviour sanitizers (../sanitize.mk). The library
# is built by the firmwares that use it (node, gateway host).

-include .makelocal
# The tools come from the setup folder (`make setup`, setup/sdk.mk).
include ../../setup/sdk.mk

PYTHON3_DIR := $(dir $(PYTHON3))
TWISTER     := PATH="$(PYTHON3_DIR):$(ZEPHYR_BASE)/scripts:$$PATH" $(PYTHON3) $(ZEPHYR_BASE)/scripts/twister

TESTS    ?= tests
# Twister's own folder in it is emptied by every `make test`; beside it
# stay the random-input builds.
TEST_OUT ?= build-test
include ../sanitize.mk
# With them mbedTLS (the tests' crypto) in C: its i386 assembly does not
# compile with the address sanitizer, which leaves it too few registers.
ifeq ($(SAN),1)
SAN_TWISTER += -x CONFIG_MBEDTLS_HAVE_ASM=n
endif

# The portable code: everything but the two crypto backends, compiled with the host
# compiler and no platform include path.
PLAIN_SRC := $(filter-out src/crypto/crypto_psa.c src/crypto/crypto_oberon.c,$(wildcard src/*/*.c))
HOST_CC   ?= cc
PLAIN_FLAGS := -std=c11 -Wall -Wextra -Wno-unused-parameter -Werror -Iinclude

# The robustness tests with random input (tests/fuzz/README.org): every
# fuzz_<name>.c there is a target, built from the portable code with a
# stand-in for the crypto backend.
FUZZ_CC      ?= clang
FUZZ_SECONDS ?= 60
FUZZ_DIR     := tests/fuzz
FUZZ_OUT     := $(TEST_OUT)/fuzz
FUZZ_ALL     := $(sort $(patsubst $(FUZZ_DIR)/fuzz_%.c,%,$(filter-out $(FUZZ_DIR)/fuzz_common.c,$(wildcard $(FUZZ_DIR)/fuzz_*.c))))
FUZZ         ?= $(FUZZ_ALL)
FUZZ_SHARED  := $(PLAIN_SRC) $(filter-out $(FUZZ_DIR)/fuzz_%.c,$(wildcard $(FUZZ_DIR)/*.c)) $(FUZZ_DIR)/fuzz_common.c
FUZZ_DEPS    := $(FUZZ_SHARED) $(wildcard include/onrp/join/*.h src/*/*.h $(FUZZ_DIR)/*.h)
FUZZ_FLAGS   := -g -O1 -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined
FUZZ_BUILD   := -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Werror -Iinclude -Isrc -I$(FUZZ_DIR)

.PHONY: help setup test test-dk plain-check test-clean fuzz fuzz-clang fuzz-cover fuzz-seeds

help:
	@echo "make setup                            the tools, once (setup folder: $(ONRP_SDK_DIR))"
	@echo "make test        [TESTS=tests/edhoc]  plain-C check, then the unit tests on native_sim"
	@echo "                 [SAN=1]              ... with the sanitizers (address, leaks,"
	@echo "                                      undefined behaviour): a report fails the"
	@echo "                                      test; takes about three times as long"
	@echo "make test-dk                          build the suites for the nRF9151 DK (nrf_oberon backend)"
	@echo "make plain-check                      compile the portable code without a platform"
	@echo "make fuzz  [FUZZ=<name>] [FUZZ_SECONDS=60]  random input for the readers, with clang:"
	@echo "                                      $(FUZZ_ALL)"
	@echo "                                      (FUZZ_SECONDS=0: only the inputs kept in $(FUZZ_DIR)/corpus)"
	@echo "make fuzz-cover [FUZZ=<name>]         the lines of src/ those inputs reach"
	@echo "make fuzz-seeds [FUZZ=<name>]         write the first inputs in $(FUZZ_DIR)/corpus anew"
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
	$(SAN_ENV) $(TWISTER) -T $(TESTS) -p native_sim --outdir $(TEST_OUT)/unit --clobber-output \
		--inline-logs --no-detailed-test-id -v $(SAN_TWISTER) || $(call san-fail,$(TEST_OUT))

# The node's crypto backend on the DK: built here, run on a board with
# twister --device-testing --device-serial ... (flashes it).
test-dk:
	$(call onrp-need,ncs zephyr-sdk)
	$(TWISTER) -T $(TESTS) -p nrf9151dk/nrf9151/ns --build-only --outdir $(TEST_OUT)-dk \
		--no-detailed-test-id -v

.PRECIOUS: $(FUZZ_OUT)/% $(FUZZ_OUT)/cover/%

fuzz-clang:
	@command -v $(FUZZ_CC) >/dev/null 2>&1 || { echo "make fuzz needs clang with libFuzzer ($(FUZZ_CC): not found)"; exit 1; }

$(FUZZ_OUT)/%: $(FUZZ_DIR)/fuzz_%.c $(FUZZ_DEPS) | fuzz-clang
	@mkdir -p $(FUZZ_OUT)
	$(FUZZ_CC) $(FUZZ_FLAGS) $(FUZZ_BUILD) -o $@ $< $(FUZZ_SHARED)

# Each target over its kept inputs, then FUZZ_SECONDS of new ones. New
# inputs stay in $(FUZZ_OUT)/corpus/<name>, one that makes a report in
# $(FUZZ_OUT)/found/, the run's output in $(FUZZ_OUT)/<name>.log.
fuzz: $(addprefix fuzz-run-,$(FUZZ))

fuzz-run-%: $(FUZZ_OUT)/%
	@sh $(FUZZ_DIR)/run.sh $* $(FUZZ_OUT) $(FUZZ_DIR)/corpus/$* $(FUZZ_SECONDS)

# The first inputs of each target, written by the target (fuzz_seeds()):
# after a change of a message or of a target's own input format.
fuzz-seeds: $(addprefix fuzz-seeds-,$(FUZZ))

fuzz-seeds-%: $(FUZZ_OUT)/%
	@mkdir -p $(FUZZ_DIR)/corpus/$*
	@FUZZ_SEEDS=$(FUZZ_DIR)/corpus/$* $(FUZZ_OUT)/$* -runs=0 && echo "fuzz $*: first inputs in $(FUZZ_DIR)/corpus/$*"

# The same sources with clang's coverage instead of the sanitizers, over
# the kept inputs and the new ones of the runs before.
$(FUZZ_OUT)/cover/%: $(FUZZ_DIR)/fuzz_%.c $(FUZZ_DEPS) | fuzz-clang
	@mkdir -p $(FUZZ_OUT)/cover
	$(FUZZ_CC) -g -O1 -fsanitize=fuzzer -fprofile-instr-generate -fcoverage-mapping \
		$(FUZZ_BUILD) -o $@ $< $(FUZZ_SHARED)

fuzz-cover: $(addprefix fuzz-cover-,$(FUZZ))

fuzz-cover-%: $(FUZZ_OUT)/cover/%
	@sh $(FUZZ_DIR)/cover.sh $* $(FUZZ_OUT) $(FUZZ_DIR)/corpus/$*

test-clean:
	rm -rf $(TEST_OUT)
