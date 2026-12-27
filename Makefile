# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# OpenNR+ — the repository. Each part builds from its own folder with its
# own Makefile (`make help` there): an app in apps/<name>,
# firmware/gateway, firmware/stack, firmware/join, simulator/engine, cloud.

.PHONY: help setup new-app rules analyze

help:
	@echo "make setup   every tool of every part into the setup folder"
	@echo "             (~/.opennrplus, or ONRP_SDK_DIR); a part's own"
	@echo "             'make setup' sets up only what it needs"
	@echo "make new-app NAME=<name> [OWNER=\"Name <mail>\"] [LICENCE=<SPDX id>] [DIR=<folder> [REF=<tag>]]"
	@echo "             your node app in apps/<name>, made from apps/sensor;"
	@echo "             DIR: in a repository of its own there, with its own"
	@echo "             settings file and OpenNR+ fetched at this commit"
	@echo "             (REF: at a release, e.g. REF=gateway/0.5.1)"
	@echo "make rules   the rules a machine can check: file sizes, licence"
	@echo "             headers, no plan cited in code, the API pages"
	@echo "make analyze gcc's static analyzer over the C code that builds on"
	@echo "             the PC: stack, join library, simulator, gateway host"
	@echo "Then: make -C apps/<name> help, make -C firmware/gateway help (or"
	@echo "      stack, join), make -C simulator/engine help,"
	@echo "      make -C cloud help"

setup:
	setup/setup.sh

new-app:
	@apps/new-app.sh "$(NAME)" "$(OWNER)" "$(LICENCE)" "$(DIR)" "$(REF)"

rules:
	@sh .github/rules.sh

analyze:
	@sh .github/analyze.sh
