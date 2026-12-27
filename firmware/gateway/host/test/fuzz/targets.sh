# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The targets of the robustness tests with random input, for run.sh and
# cover.sh (which read this file in host/test/ and bring target() and
# skip()): per target its name, its longest input, and what is built with
# fuzz_<name>.c — the firmware's files it is for, and what stands around
# them here.

FLAGS="-std=gnu11 -Wall -Wextra -Werror -Wno-unused-parameter -include stub/compat.h"
FLAGS="$FLAGS -Ifuzz -Ifuzz/stub -I. -Istub -I../main -I../main/cloud"

M=../main/modules

# ---- plain C: nothing but a compiler ------------------------------------

target page_guard 256 $M/setup_page/page_guard.c
target page_conn 512 $M/setup_page/page_conn.c
target page_confirm 1024 $M/setup_page/page_confirm.c
target page_form 4096 -DCONFIG_LWIP_IPV6=1 $M/setup_page/setup_page_req.c \
	$M/setup_page/setup_page_multipart.c $M/setup_page/page_guard.c
target cloud_url 256 ../main/cloud/cloud_url.c
target standing_rule 512 ../main/cloud/standing_rule.c
target gw_image_head 256 $M/gw_image/gw_image_head.c
target mcuboot_tlv 1024 $M/radio_image/mcuboot_tlv.c
target update_file 256 $M/update/update_file.c
target smp 2048 $M/radio_image/smp_frame.c $M/radio_image/smp_cbor.c $M/update/update_file.c
target peer_frame 256 $M/mesh_relay/peer_frame.c
target join_removed_list 1024 $M/join_server/join_removed_list.c
target join_ask 2048 $M/join_server/join_ask.c

# ---- with the PC's mbedtls (find_mbedtls.sh) -----------------------------

. ./find_mbedtls.sh
# One that links with the flags of this run (none of 32 bit on most PCs).
find_fuzz_mbedtls() {
	cc_was=$CC
	CC="$CC ${FUZZ_CFLAGS:-}"
	find_mbedtls
	found=$?
	CC=$cc_was
	return $found
}

if ! find_fuzz_mbedtls; then
	skip backup "no mbedtls 3.6 or later on this PC (pkg-config mbedcrypto, or its usual places)"
else
	# shellcheck disable=SC2086
	target backup 20000 $MBED_CFLAGS $M/backup/backup_crypt.c $M/backup/backup_codec.c $MBED_LIBS
fi

# ---- with the host build's generated code (make host-build) --------------

STACK=../../../stack
JOIN=../../../join
PB=../build/esp-idf/main/proto_gen
NANOPB=$(find ../managed_components -name pb.h 2>/dev/null | head -n 1)
NANOPB=${NANOPB%/pb.h}
NANOPB_SRC=${NANOPB%/*}/src
SDKCONFIG=../build/config/sdkconfig.h
NANOPB_C="$NANOPB_SRC/pb_common.c $NANOPB_SRC/pb_encode.c $NANOPB_SRC/pb_decode.c"
# Every generated message: they name each other.
PB_C="$(echo $PB/*.pb.c) $PB/google/protobuf/timestamp.pb.c $NANOPB_C"
# The MAC configuration as the host compiles it (main/CMakeLists.txt).
MAC_CFG="$STACK/src/mac/config/cfg_defaults.c $STACK/src/mac/config/cfg_airtime.c"
MAC_CFG="$MAC_CFG $STACK/src/mac/config/cfg_airtime_keys.c $STACK/src/mac/config/cfg_pb.c"
MAC_CFG="$MAC_CFG $STACK/src/mac/pdu/codes.c"
BUILT="-include $SDKCONFIG -I$STACK/include -I$JOIN/include -I$PB -I$NANOPB"

built=yes
if [ ! -f "$PB/mac-config_001.pb.c" ] || [ -z "$NANOPB" ] || [ ! -f "$SDKCONFIG" ]; then
	built=no
	for n in slip cloud_cmd join_records hello; do
		skip "$n" "the host is not built (make host-build): no generated protobuf code"
	done
else
	# shellcheck disable=SC2086
	{
		target slip 4096 $BUILT $M/slip_bridge/slip_codec.c $M/slip_bridge/slip_bridge.c \
			$M/slip_bridge/slip_ctrl.c $M/slip_bridge/slip_airtime.c \
			$M/slip_bridge/slip_diag.c $M/slip_bridge/slip_settings.c \
			$M/slip_bridge/slip_test.c $M/mesh_relay/mesh_relay.c \
			$M/mesh_relay/mesh_update.c $M/mesh_relay/mesh_result.c \
			$M/mesh_relay/mesh_peer.c $M/mesh_relay/peer_frame.c \
			$M/mesh_relay/peer_hold.c $M/mqtt/pub_hold.c $M/app_msgs/app_msgs.c \
			$M/join_server/join_frames.c $M/join_server/join_inbox.c \
			$M/update/update_link.c $JOIN/src/jrc/jrc_door.c $JOIN/src/coap/coap.c \
			$JOIN/src/cojp/cojp_coap.c $JOIN/src/cbor/cbor_r.c ../main/bus/events.c \
			fuzz/slip_world.c $PB_C
		target cloud_cmd 2048 $BUILT $M/net_config/net_config_mqtt.c \
			$M/net_config/net_config_take.c $M/net_config/net_config_owner.c \
			$M/net_config/net_config_settings.c $M/net_config/net_config_cfg.c \
			$M/net_config/net_id.c $M/join_server/join_cmd.c $M/mesh_relay/mesh_down.c \
			$M/mesh_relay/mesh_peer_down.c $M/mesh_relay/peer_frame.c \
			$M/update/update_ctl.c $M/gw_diag/gw_diag.c \
			$M/device_roster/device_roster_decode.c ../main/bus/events.c \
			fuzz/cloud_world.c $MAC_CFG $PB_C
		target join_records 1024 $BUILT $M/join_server/join_registry.c \
			$M/join_server/join_osc.c $M/join_server/join_ssn.c \
			$JOIN/src/member/member_record.c $JOIN/src/member/member_plan.c \
			fuzz/records_world.c
	}
fi

# ---- with both, and openssl for the certificates (make_pki.sh) -----------

. ./make_pki.sh
HELLO="../main/cloud/hello_ask.c ../main/cloud/enrol_store.c ../main/cloud/enrol_pin.c"
HELLO="$HELLO ../main/cloud/enrol_broker.c ../main/cloud/hello_where.c"
HELLO="$HELLO ../main/cloud/hello_check.c ../main/cloud/hello_offer.c ../main/cloud/cloud_url.c"
HELLO="$HELLO ../main/keystore/keystore_fp.c ../main/bus/events.c"

if [ "$built" = no ]; then
	: # said above
elif ! command -v openssl >/dev/null 2>&1; then
	skip hello "no openssl to make its certificates with"
elif ! find_fuzz_mbedtls; then
	skip hello "no mbedtls 3.6 or later on this PC (pkg-config mbedx509, or its usual places)"
elif [ -n "$ONLY" ] && [ "$ONLY" != hello ]; then
	: # not this one
else
	# Into this run's own folder ($B/pki): `make host-test` makes its set
	# in build/pki, maybe at the same time. Not in a condition: only so a
	# failed step of openssl ends make_pki (as run.sh calls it).
	set +e
	(make_pki "$B/pki") > "$B/pki.log" 2>&1
	made=$?
	set -e
	if [ "$made" -ne 0 ]; then
		seen=$((seen + 1))
		failed=$((failed + 1))
		echo "hello: its certificates could not be made, see host/test/$B/pki.log"
	else
		# shellcheck disable=SC2086
		target hello 8192 $MBED_CFLAGS -DCONFIG_ONRP_GW_HW_MODEL=1 "-I$STACK/include" \
			"-I$PB" "-I$NANOPB" $HELLO fuzz/hello_world.c fuzz/hello_pki.c \
			"$PB/cloud-enrol_001.pb.c" $NANOPB_C $MBED_LIBS
	fi
fi
