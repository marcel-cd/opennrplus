# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# OpenNR+ cloud — pnpm with the Node.js of the setup folder (`make
# setup`, setup/sdk.mk). The targets run the package.json scripts; any
# other pnpm command: make pnpm ARGS="...". Postgres and Mosquitto run in
# Docker on the host (infra/docker-compose.yml). `make help`.

-include .makelocal
include ../setup/sdk.mk

PNPM = $(ONRP_SETUP) check node && pnpm

.PHONY: help setup install dev build test typecheck lint format infra-up infra-down broker-address migrate pnpm

help:
	@echo "make setup        Node.js and pnpm, once (setup folder: $(ONRP_SDK_DIR))"
	@echo "make install      the packages (pnpm install)"
	@echo "make dev          backend and frontend in watch mode"
	@echo "make build | test | typecheck | lint | format"
	@echo "make infra-up     Postgres and Mosquitto in Docker (infra-down stops them)"
	@echo "make broker-address [ADDR=<ip>]  the broker's address for the gateways: this"
	@echo "                  machine's in the LAN (found, or ADDR); certificate and MQTT_HOST"
	@echo "make migrate      the database schema (backend db:migrate)"
	@echo "make pnpm ARGS=\"...\"  any other pnpm command"

setup:
	$(ONRP_SETUP) node

install:
	$(PNPM) install

dev build test typecheck lint format:
	$(PNPM) $@

infra-up:
	$(PNPM) infra:up

broker-address:
	@infra/ca/broker-address.sh $(ADDR)

infra-down:
	$(PNPM) infra:down

migrate:
	$(PNPM) --filter @opennrplus/backend db:migrate

pnpm:
	$(PNPM) $(ARGS)
