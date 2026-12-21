# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The settings file in the firmwares' Makefiles (doc/stack/
# settings.org): CONF names firmware/conf/$(CONF).conf, or it is the path
# of a file of one's own (it has a "/" or ends in .conf: an app's in its
# repository, conf/<name>.conf). CONF on the command line or in
# .makelocal (CONF := dev); include after .makelocal. Every configure
# stops without it (conf.cmake checks again); a build directory made
# with another file is configured again.

ONRP_CONF_DIR := $(patsubst %/,%,$(dir $(abspath $(lastword $(MAKEFILE_LIST)))))

CONF ?=
# The build gets a path as an absolute one: CMake runs elsewhere.
conf-is-path = $(or $(findstring /,$(1)),$(filter %.conf,$(1)))
export ONRP_CONF := $(if $(call conf-is-path,$(CONF)),$(abspath $(CONF)),$(CONF))
ONRP_CONF_FILE := $(if $(call conf-is-path,$(CONF)),$(ONRP_CONF),$(ONRP_CONF_DIR)/$(CONF).conf)

define need-conf
	@if [ -z "$(CONF)" ]; then \
		echo "No settings file: CONF=<name> (firmware/conf/<name>.conf) or CONF=<path>"; \
		echo "on the command line, or CONF := ... in .makelocal."; \
		exit 1; \
	fi
endef

# $(call conf-stale,<CMakeCache.txt>): non-empty when CONF names another
# settings file than the one that build directory was configured with.
conf-stale = $(if $(CONF),$(filter-out $(ONRP_CONF),$(shell sed -n 's/^ONRP_CONF:STRING=//p' $(1) 2>/dev/null)),)
