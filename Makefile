# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
#
# OpenNR+ — the repository. Each part builds from its own folder with its
# own Makefile (`make help` there): an app in apps/<name>, firmware/node,
# firmware/gateway, firmware/stack, firmware/join, simulator/engine, cloud.

.PHONY: help setup new-app

help:
	@echo "make setup   every tool of every part into the setup folder"
	@echo "             (~/.opennrplus, or ONRP_SDK_DIR); a part's own"
	@echo "             'make setup' sets up only what it needs"
	@echo "make new-app NAME=<name> [OWNER=\"Name <mail>\"] [LICENCE=<SPDX id>] [DIR=<folder>]"
	@echo "             your node app in apps/<name>, made from apps/sensor;"
	@echo "             DIR: in a repository of its own there, with OpenNR+"
	@echo "             fetched at this commit"
	@echo "Then: make -C apps/<name> help, make -C firmware/node help (or"
	@echo "      gateway, stack, join), make -C simulator/engine help,"
	@echo "      make -C cloud help"

setup:
	setup/setup.sh

new-app:
	@apps/new-app.sh "$(NAME)" "$(OWNER)" "$(LICENCE)" "$(DIR)"
