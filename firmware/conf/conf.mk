# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
#
# The settings file in the firmwares' Makefiles (plan 4.10, doc/stack/
# settings.org): firmware/conf/$(CONF).conf. CONF on the command line or
# in .makelocal (CONF := dev); include after .makelocal. Every configure
# stops without it (conf.cmake checks again); a build directory made
# with another file is configured again.

CONF ?=
export ONRP_CONF := $(CONF)

define need-conf
	@if [ -z "$(CONF)" ]; then \
		echo "No settings file: CONF=<name> (firmware/conf/<name>.conf) on the command line,"; \
		echo "or CONF := <name> in .makelocal."; \
		exit 1; \
	fi
endef

# $(call conf-stale,<CMakeCache.txt>): non-empty when CONF names another
# settings file than the one that build directory was configured with.
conf-stale = $(if $(CONF),$(filter-out $(CONF),$(shell sed -n 's/^ONRP_CONF:STRING=//p' $(1) 2>/dev/null)),)
