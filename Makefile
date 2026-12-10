# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
#
# OpenNR+ — the repository. Each part builds from its own folder with its
# own Makefile (`make help` there): firmware/node, firmware/gateway,
# firmware/stack, firmware/join, simulator/engine, cloud.

.PHONY: help setup

help:
	@echo "make setup   every tool of every part into the setup folder"
	@echo "             (~/.opennrplus, or ONRP_SDK_DIR); a part's own"
	@echo "             'make setup' sets up only what it needs"
	@echo "Then: make -C firmware/node help (or gateway, stack, join),"
	@echo "      make -C simulator/engine help, make -C cloud help"

setup:
	setup/setup.sh
