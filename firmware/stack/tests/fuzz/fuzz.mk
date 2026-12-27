# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# Robustness tests with random input (README.org here), included by the
# stack's Makefile: every fuzz_<name>.c is one program of clang's
# libFuzzer, built with the address and undefined-behaviour checks from
# the portable code as `plain-check` takes it, plus the configuration's
# protobuf (cfg_pb.c, nanopb from the nRF Connect SDK). Everything made
# goes to $(FUZZ_DIR); the tree only holds the kept inputs (corpus/).

FUZZ_CC      ?= clang
FUZZ_SECONDS ?= 60
FUZZ_COV     ?= llvm-cov
FUZZ_PROF    ?= llvm-profdata
FUZZ_T       := tests/fuzz
FUZZ_DIR     ?= $(TEST_OUT)/fuzz
FUZZ_ALL     := $(patsubst $(FUZZ_T)/fuzz_%.c,%,$(filter-out $(FUZZ_T)/fuzz_common.c, \
                  $(wildcard $(FUZZ_T)/fuzz_*.c)))
FUZZ         ?= $(FUZZ_ALL)
FUZZ_SAN     ?= -g -O1 -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined
# An input over 20 s counts as found, like a report; 4096 octets hold
# the longest series of frames a harness reads.
FUZZ_RUN     := -timeout=20 -max_len=4096 -print_final_stats=1

NANOPB       := $(NCS_DIR)/modules/lib/nanopb
FUZZ_PB      := $(FUZZ_DIR)/pb
FUZZ_PB_H    := $(FUZZ_PB)/mac-config_001.pb.h
FUZZ_INC     := $(PLAIN_FLAGS) -I$(FUZZ_PB) -I$(NANOPB) -I$(FUZZ_T) \
                -DCONFIG_ONRP_NODE_ROUTING=1 -DCONFIG_ONRP_MAC_CONFIG_PB=1 -include $(PLAIN_CONF)
# The harnesses' helpers: every other .c file here.
FUZZ_HELP    := $(FUZZ_T)/fuzz_common.c $(filter-out $(FUZZ_T)/fuzz_%.c,$(wildcard $(FUZZ_T)/*.c))
FUZZ_SRC     := $(PLAIN_SRC) src/mac/config/cfg_pb.c $(FUZZ_HELP)
FUZZ_OBJ     := $(FUZZ_SRC:%.c=$(FUZZ_DIR)/obj/%.o) \
                $(addprefix $(FUZZ_DIR)/obj/nanopb/,pb_common.o pb_decode.o pb_encode.o mac-config_001.pb.o)
FUZZ_LIB     := $(FUZZ_DIR)/libstack.a
FUZZ_BIN     := $(FUZZ:%=$(FUZZ_DIR)/fuzz_%)

# The source files a target is for: `make fuzz-cover` reports their lines.
FUZZ_FOR_plcf    := src/phy/plcf.c
FUZZ_FOR_mac_hdr := src/mac/pdu/hdr.c
FUZZ_FOR_mac_mux := src/mac/pdu/mux.c
FUZZ_FOR_mac_ie  := src/mac/pdu/pdu.c src/mac/pdu/ie_capability.c src/mac/pdu/ie_control.c \
                    src/mac/pdu/ie_load.c src/mac/pdu/ie_resource.c src/mac/pdu/msg_assoc.c \
                    src/mac/pdu/msg_beacon.c src/mac/pdu/sec_info.c
FUZZ_FOR_mac_pdu := src/mac/pdu/pdu.c src/mac/pdu/mux.c src/mac/pdu/hdr.c
FUZZ_FOR_mac_sec := src/mac/sec/sec.c src/mac/sec/sec_ctr.c src/mac/sec/crypto.c
FUZZ_FOR_dlc     := src/dlc/dlc_pdu.c src/dlc/dlc_ext.c src/dlc/dlc_route.c
FUZZ_FOR_cvg     := src/cvg/cvg_pdu.c src/cvg/cvg_arq.c
FUZZ_FOR_cdd     := src/cdd/cdd_pdu.c src/cdd/cdd.c
FUZZ_FOR_ota     := src/ota/ota_msg.c src/ota/ota_ctl.c src/ota/ota_file.c
FUZZ_FOR_net_fmt := src/net/net_fmt.c
FUZZ_FOR_net_rx  := src/net/net.c src/net/net_reasm.c src/net/net_flow.c src/net/net_arq.c
FUZZ_FOR_cfg_pb  := src/mac/config/cfg_pb.c src/mac/config/cfg_defaults.c src/mac/config/cfg_derive.c \
                    src/mac/config/cfg_airtime_keys.c
FUZZ_FOR_stack   := src/mac/core/updu.c src/mac/core/dpdu_open.c src/mac/core/ft_assoc.c \
                    src/mac/core/ft_data.c src/mac/core/ft_ra.c src/mac/core/beacon_rx.c \
                    src/mac/core/pt_resp.c src/mac/core/pt_dl.c src/mac/core/pt_cb.c \
                    src/mac/core/pt_word.c src/mac/core/pt_win_rx.c src/net/net_mac_rx.c \
                    src/net/net.c src/net/net_fwd.c src/net/net_down.c src/net/net_route.c \
                    src/node/node_ind.c src/node/node_svc.c src/node/node_cfg.c src/cdd/cdd.c \
                    src/ota/ota.c src/ota/ota_pull.c src/ota/ota_serve.c

.PHONY: fuzz-need

# clang with libFuzzer, before anything is built.
fuzz-need:
	@command -v $(FUZZ_CC) >/dev/null 2>&1 || \
		{ echo "make fuzz needs clang with libFuzzer ($(FUZZ_CC) not found)"; exit 1; }

$(FUZZ_PB_H): ../../proto/mac-config_001.proto ../../proto/mac-config_001.options | fuzz-need
	$(call onrp-need,ncs)
	@mkdir -p $(FUZZ_PB)
	@$(PYTHON3) $(NANOPB)/generator/nanopb_generator.py -q -I ../../proto -D $(FUZZ_PB) $<

$(FUZZ_DIR)/obj/%.o: %.c $(PLAIN_CONF) | $(FUZZ_PB_H) fuzz-need
	@mkdir -p $(dir $@)
	@$(FUZZ_CC) $(FUZZ_SAN) $(FUZZ_INC) -MMD -MP -c -o $@ $<

# nanopb and what its generator made: not our code, no warnings asked.
$(FUZZ_DIR)/obj/nanopb/%.o: $(NANOPB)/%.c | $(FUZZ_PB_H) fuzz-need
	@mkdir -p $(dir $@)
	@$(FUZZ_CC) $(FUZZ_SAN) -w -I$(NANOPB) -c -o $@ $<

$(FUZZ_DIR)/obj/nanopb/mac-config_001.pb.o: $(FUZZ_PB_H)
	@mkdir -p $(dir $@)
	@$(FUZZ_CC) $(FUZZ_SAN) -w -I$(NANOPB) -I$(FUZZ_PB) -c -o $@ $(FUZZ_PB)/mac-config_001.pb.c

$(FUZZ_LIB): $(FUZZ_OBJ)
	@rm -f $@
	@ar rcs $@ $(FUZZ_OBJ)

$(FUZZ_DIR)/fuzz_%: $(FUZZ_T)/fuzz_%.c $(FUZZ_T)/fuzz_common.h $(FUZZ_LIB)
	@$(FUZZ_CC) $(FUZZ_SAN) $(FUZZ_INC) -o $@ $< $(FUZZ_LIB)

-include $(FUZZ_OBJ:.o=.d)

fuzz-build: $(FUZZ_BIN)

# Each target over its kept inputs, then FUZZ_SECONDS of new ones (kept in
# $(FUZZ_DIR)/new/<name>). An input that makes a report ends the run: its
# path and the report's are printed. `make -j3 fuzz` runs three at a time.
fuzz: $(FUZZ:%=fuzz-run-%)

fuzz-run-%: $(FUZZ_DIR)/fuzz_%
	@new=$(FUZZ_DIR)/new/$*; found=$(FUZZ_DIR)/found/$*/; log=$(FUZZ_DIR)/$*.log; \
	mkdir -p $$new $$found; \
	if [ "$(FUZZ_SECONDS)" = 0 ]; then \
		$< $(FUZZ_RUN) -artifact_prefix=$$found -runs=0 $(FUZZ_T)/corpus/$* > $$log 2>&1; \
	else \
		$< $(FUZZ_RUN) -artifact_prefix=$$found -max_total_time=$(FUZZ_SECONDS) \
			$$new $(FUZZ_T)/corpus/$* > $$log 2>&1; \
	fi || { \
		echo "fuzz $*: FOUND, input $$(sed -n 's/.*Test unit written to //p' $$log | tail -1)"; \
		echo "fuzz $*: the report is in $$log"; \
		exit 1; \
	}; \
	echo "fuzz $*: $$(sed -n 's/^stat::number_of_executed_units: *//p' $$log) inputs, nothing found"

# The harnesses write their first inputs themselves (fuzz_common.h); the
# inputs that once found a fault (fixed-*) stay.
fuzz-seeds: $(FUZZ:%=fuzz-seeds-%)

fuzz-seeds-%: $(FUZZ_DIR)/fuzz_%
	@mkdir -p $(FUZZ_T)/corpus/$*; rm -f $(FUZZ_T)/corpus/$*/seed-*
	@FUZZ_SEEDS=$(FUZZ_T)/corpus/$* $< -runs=0 > $(FUZZ_DIR)/$*.seeds.log 2>&1 || \
		{ echo "fuzz $*: no inputs written, see $(FUZZ_DIR)/$*.seeds.log"; exit 1; }
	@echo "fuzz $*: $$(ls $(FUZZ_T)/corpus/$* | wc -l) inputs kept"

# Which lines the kept inputs and the new ones of the last runs reach: a
# second build that counts lines instead of checking memory.
FUZZ_CDIR := $(TEST_OUT)/fuzz-cover
fuzz-cover: $(FUZZ:%=fuzz-lines-%)

fuzz-cover-build:
	@$(MAKE) --no-print-directory fuzz-build FUZZ="$(FUZZ)" FUZZ_DIR=$(FUZZ_CDIR) \
		FUZZ_SAN="-g -O1 -fsanitize=fuzzer -fprofile-instr-generate -fcoverage-mapping"

fuzz-lines-%: fuzz-cover-build
	@mkdir -p $(TEST_OUT)/fuzz/new/$*
	@LLVM_PROFILE_FILE=$(FUZZ_CDIR)/$*.profraw $(FUZZ_CDIR)/fuzz_$* -runs=0 \
		$(FUZZ_T)/corpus/$* $(TEST_OUT)/fuzz/new/$* > $(FUZZ_CDIR)/$*.log 2>&1
	@$(FUZZ_PROF) merge -o $(FUZZ_CDIR)/$*.profdata $(FUZZ_CDIR)/$*.profraw
	@echo "fuzz $*: lines reached"
	@$(FUZZ_COV) report $(FUZZ_CDIR)/fuzz_$* -instr-profile=$(FUZZ_CDIR)/$*.profdata \
		$(FUZZ_FOR_$*) | awk '$$1 ~ /\.c$$/ \
		{ sub(/.*\//, "", $$1); printf "  %-32s %5d of %5d lines (%s)\n", $$1, $$8 - $$9, $$8, $$10 }'
