# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
#
# OpenNR+ stack — PC unit tests (ztest on native_sim, run by twister)
# and the plain-C check of the portable code. The stack itself is built
# by the firmwares that use it (node, gateway/radio). `make help` lists
# the targets.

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

# The portable code: PHY port helpers, MAC codec, configuration and core,
# MAC security with the portable AES (not the nrf_oberon backend), DLC /
# CVG codecs and the data service, CDD and the update, simulator. Compiled with the host compiler and no Zephyr include path,
# so a Zephyr (or Nordic) header there fails the build (doc/architecture.org,
# "Dependencies only point down").
PLAIN_SRC := $(filter-out src/mac/config/cfg_pb.c, \
               $(wildcard src/phy/*.c src/mac/pdu/*.c src/mac/config/*.c src/mac/core/*.c \
                          src/dlc/*.c src/cvg/*.c src/net/*.c src/cdd/*.c src/ota/*.c \
                          src/node/*.c sim/src/*.c)) \
             $(filter-out src/mac/sec/aes_oberon.c,$(wildcard src/mac/sec/*.c))
HOST_CC   ?= cc
PLAIN_FLAGS := -std=c11 -Wall -Wextra -Wno-unused-parameter -Werror -Iinclude -Isim/include

.PHONY: help test plain-check test-clean

help:
	@echo "make test        [TESTS=tests/mac]  plain-C check, then the unit tests on native_sim"
	@echo "make plain-check                    compile the portable code without Zephyr"
	@echo "make test-clean                     remove $(TEST_OUT)/"

# The settings' defaults (Kconfig.conf, plan 4.10) and the data service's
# buffers (Kconfig.net, plan 4.8) as a header: Zephyr builds get them from
# Kconfig.
PLAIN_CONF := $(TEST_OUT)/plain/onrp_conf.h

$(PLAIN_CONF): Kconfig.conf Kconfig.net scripts/plain.Kconfig scripts/conf_header.py
	@mkdir -p $(dir $@)
	@$(PYTHON3) scripts/conf_header.py $(ZEPHYR_BASE)/scripts/kconfig scripts/plain.Kconfig $@

plain-check: $(PLAIN_CONF)
	@for f in $(PLAIN_SRC); do \
		$(HOST_CC) $(PLAIN_FLAGS) -DCONFIG_ONRP_NODE_ROUTING=1 -include $(PLAIN_CONF) \
			-c -o /dev/null $$f || exit 1; \
	done
	@for f in src/node/*.c; do \
		$(HOST_CC) $(PLAIN_FLAGS) -include $(PLAIN_CONF) -c -o /dev/null $$f || exit 1; \
	done
	@echo "plain C: $(words $(PLAIN_SRC)) files, no Zephyr headers"

test: plain-check
	$(TWISTER) -T $(TESTS) -p native_sim --outdir $(TEST_OUT) --clobber-output --inline-logs \
		--no-detailed-test-id -v

test-clean:
	rm -rf $(TEST_OUT)
