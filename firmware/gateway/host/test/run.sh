#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The gateway host's plain logic, tested on the PC: `make host-test` in
# firmware/gateway, or this script from anywhere. Needs a C compiler (CC,
# default cc); ESP-IDF's NVS for the t_store tests only.
#
#   t_rule     cloud/standing_rule.c
#   t_check    cloud/hello_check.c with hello_where.c
#   t_round    cloud/hello_where.c with hello_offer.c
#   t_offer    cloud/hello_offer.c
#   t_builtin  the first two in a build with a built-in cloud
#   t_guard    modules/setup_page/page_guard.c
#   t_confirm  modules/setup_page/page_confirm.c
#   t_conn     modules/setup_page/page_conn.c
#   t_button   modules/join_server/button_press.c
#   t_ssn      modules/join_server/join_ssn.c
#   t_ask      modules/join_server/join_ask.c
#   t_hold     modules/mqtt/pub_hold.c
#   t_netid    modules/net_config/net_id.c
#   t_rekey    modules/net_config/rekey_step.c
#   t_removed  modules/join_server/join_removed_list.c
#   t_smp      modules/radio_image/smp_frame.c (MCUboot's SMP over serial)
#   t_cbor     modules/radio_image/smp_cbor.c
#   t_tlv      modules/radio_image/mcuboot_tlv.c
#   t_head     modules/gw_image/gw_image_head.c
#   t_pin      cloud/enrol_pin.c with keystore/keystore_fp.c: the
#              certificates a gateway takes, the proof of a replaced board.
#              Also needs the host build (its generated protobuf header),
#              openssl (the certificates and a proof are made here at every
#              run: none is kept in the tree) and an mbedtls 3.6 or later on
#              the PC. Skipped with one line where one of them is missing.
#   t_enrol    cloud/enrol_store.c with enrol_pin.c and enrol_broker.c: what
#              a cloud's answer leaves on file. Needs the same as t_pin.
#   t_backup   modules/backup/backup_codec.c and backup_crypt.c. Needs an
#              mbedtls 3.6 or later on the PC (its PSA crypto), as t_pin.
#
#   t_cfg      modules/net_config/net_config_cfg.c with the stack's
#              configuration code (firmware/stack/src/mac/config). Also
#              needs the host build: its generated protobuf code, its
#              nanopb and the settings it was built with (sdkconfig.h).
#              Skipped with one line where that is missing.
#   t_initial  modules/gw_settings/gw_settings_mac.c, the same way.
#   t_settings modules/net_config/net_config_settings.c, the same way.
#   t_osc      modules/join_server/join_osc.c with join_ssn.c and the join
#              library's record (firmware/join/src/member/member_record.c).
#              Also needs the host build: the join server's headers take
#              the generated protobuf header.
#   t_admit    modules/join_server/join_admit.c with join_joined.c, the
#              same way.
#   t_store, t_store_back, t_store_both  modules/join_server/join_store*.c on
#              ESP-IDF's NVS and a
#              flash in memory (flash_sim.c). Needs a C++ compiler (CXX,
#              default c++) and ESP-IDF's sources: IDF_PATH, which
#              `make host-test` sets. Skipped with one line where one is
#              missing.
#   t_keys     the network's key change: net_config's phases and keys with
#              the join server's records and updates, the files KEYS below,
#              in a world of a flash, a few nodes and a cloud
#              (keys_world.h). The power may go before any write. Also
#              needs the host build.
#   t_keys_grace  the same with another change in the grace of the last.
#   t_keys_cloud  the same with the cloud, or a follower, away.
#   t_keys_order  the same with most of the nodes behind another gateway.
#   t_kept_out a node removed at the gateway stays out: the same files and
#              the same world.
#
# Built into test/build/ (ignored by git), never into the sources.
# TEST_LOG=1 shows what the tested code logs. Exit code 1 if a test
# fails or does not build; a skipped one is no failure.

set -eu

cd "$(dirname "$0")"
mkdir -p build

CC=${CC:-cc}
FLAGS="-std=gnu11 -Wall -Wextra -Werror -Wno-unused-parameter -include stub/compat.h"
FLAGS="$FLAGS -I. -Istub -I../main -I../main/cloud"
if [ -n "${TEST_LOG:-}" ]; then
	FLAGS="$FLAGS -DTEST_LOG"
fi

run=0
failed=0
skipped=0

# t <name> <flags, sources, libraries>...: built, then run in build/.
t() {
	name=$1
	shift
	run=$((run + 1))
	# shellcheck disable=SC2086 # the flags are words
	if ! $CC $FLAGS "$@" -o "build/$name"; then
		echo "$name: does not build"
		failed=$((failed + 1))
	elif ! (cd build && "./$name"); then
		failed=$((failed + 1))
	fi
}

skip() {
	echo "$1: skipped, $2"
	skipped=$((skipped + 1))
}

# The tested files and the world around them (hello_script.c).
HELLO="hello_script.c ../main/cloud/hello_where.c ../main/cloud/hello_check.c"
HELLO="$HELLO ../main/cloud/hello_offer.c ../main/cloud/cloud_url.c ../main/bus/events.c"

# shellcheck disable=SC2086
{
	t t_rule t_rule.c ../main/cloud/standing_rule.c
	t t_check t_check.c $HELLO
	t t_round t_round.c $HELLO
	t t_offer t_offer.c $HELLO
	t t_builtin '-DCONFIG_ONRP_CLOUD_URL="cloud.example"' t_builtin.c $HELLO
	t t_guard t_guard.c ../main/modules/setup_page/page_guard.c
	t t_confirm t_confirm.c ../main/modules/setup_page/page_confirm.c
	t t_conn t_conn.c ../main/modules/setup_page/page_conn.c
	t t_button t_button.c ../main/modules/join_server/button_press.c
	t t_ssn t_ssn.c ../main/modules/join_server/join_ssn.c
	t t_hold t_hold.c ../main/modules/mqtt/pub_hold.c
	t t_peer_hold t_peer_hold.c ../main/modules/mesh_relay/peer_hold.c \
		../main/modules/mesh_relay/peer_frame.c ../main/modules/mqtt/pub_hold.c
	t t_ask t_ask.c ../main/modules/join_server/join_ask.c
	t t_update t_update.c ../main/modules/update/update_file.c
	t t_netid t_netid.c ../main/modules/net_config/net_id.c
	t t_rekey t_rekey.c ../main/modules/net_config/rekey_step.c
	t t_removed t_removed.c ../main/modules/join_server/join_removed_list.c
	t t_smp t_smp.c ../main/modules/radio_image/smp_frame.c \
		../main/modules/update/update_file.c
	t t_cbor t_cbor.c ../main/modules/radio_image/smp_cbor.c
	t t_tlv t_tlv.c ../main/modules/radio_image/mcuboot_tlv.c
	t t_head t_head.c ../main/modules/gw_image/gw_image_head.c
}

# ---- t_pin -------------------------------------------------------------

# An mbedtls with these flags: there, 3 or later, and it links and starts.
probe() {
	cat > build/probe.c <<'C'
#include <mbedtls/build_info.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>
#if MBEDTLS_VERSION_NUMBER < 0x03060000
#error "older than 3.6"
#endif
int main(void)
{
	mbedtls_x509_crt crt;

	mbedtls_x509_crt_init(&crt);
	return psa_crypto_init() == PSA_SUCCESS ? 0 : 1;
}
C
	# shellcheck disable=SC2086
	$CC $MBED_CFLAGS build/probe.c $MBED_LIBS -o build/probe 2>/dev/null && build/probe
}

# The PC's mbedtls 3.6 or later into MBED_CFLAGS and MBED_LIBS: by pkg-config, else
# where distributions and Homebrew put it (its crypto library is
# mbedcrypto in mbedtls 3, tfpsacrypto in 4). 1: none.
find_mbedtls() {
	for crypto in mbedcrypto tfpsacrypto; do
		if command -v pkg-config >/dev/null 2>&1 && pkg-config --exists mbedx509 "$crypto"; then
			MBED_CFLAGS=$(pkg-config --cflags mbedx509 "$crypto")
			MBED_LIBS=$(pkg-config --libs mbedx509 "$crypto")
			if probe; then
				return 0
			fi
		fi
	done
	for at in : /usr/include/mbedtls3:/usr/lib/mbedtls3 /usr/local/include:/usr/local/lib \
		/opt/homebrew/include:/opt/homebrew/lib /opt/local/include:/opt/local/lib; do
		inc=${at%%:*}
		lib=${at#*:}
		for crypto in mbedcrypto tfpsacrypto; do
			MBED_CFLAGS=${inc:+-I$inc}
			MBED_LIBS="${lib:+-L$lib -Wl,-rpath,$lib }-lmbedx509 -l$crypto"
			if probe; then
				return 0
			fi
		done
	done
	return 1
}

# The certificates of t_pin.c (their list is there) into build/pki, made
# anew at every run. `openssl ca` and not `x509 -req`: it sets the dates
# of a certificate in every openssl 1.1.1 and later.
make_pki() (
	set -e
	mkdir -p build/pki/issued
	cd build/pki
	: > index.txt
	echo 1000 > serial
	cat > ca.cnf <<'CNF'
[req]
distinguished_name = dn
[dn]
[ca]
default_ca = test_ca
[test_ca]
database = index.txt
serial = serial
new_certs_dir = issued
default_md = sha256
default_days = 365
unique_subject = no
policy = any
[any]
commonName = supplied
[v3_ca]
basicConstraints = critical,CA:TRUE
keyUsage = critical,keyCertSign,cRLSign
[v3_leaf]
basicConstraints = CA:FALSE
keyUsage = critical,digitalSignature
extendedKeyUsage = clientAuth
CNF
	key() { openssl ecparam -name prime256v1 -genkey -noout -out "$1.key"; }
	der() { openssl x509 -in "$1.pem" -outform DER -out "$1.der"; }
	root() {
		key "$1"
		openssl req -new -x509 -config ca.cnf -extensions v3_ca -key "$1.key" \
			-subj "/CN=$2" -days 3650 -out "$1.pem"
		der "$1"
	}
	# issue <name> <CN> <key> <issuer> <extensions> [validity]: a CA
	# named like its key gets a new key.
	issue() {
		name=$1 cn=$2 k=$3 by=$4 ext=$5
		shift 5
		if [ "$k" = "$name" ]; then
			key "$k"
		fi
		openssl req -new -config ca.cnf -key "$k.key" -subj "/CN=$cn" -out "$name.csr"
		openssl ca -batch -config ca.cnf -notext -cert "$by.pem" -keyfile "$by.key" \
			-extensions "$ext" -in "$name.csr" -out "$name.pem" "$@"
		der "$name"
	}
	ended="-startdate 20200101000000Z -enddate 20210101000000Z"
	not_yet="-startdate 20900101000000Z -enddate 20910101000000Z"

	key gw    # the gateway's
	key other # another board's
	# The gateway's cloud.
	root root "Test Root"
	issue issuing "Test Issuing CA" issuing root v3_ca -days 1825
	issue leaf GW-01 gw issuing v3_leaf
	issue leaf2 GW-01 gw issuing v3_leaf -days 400
	issue leaf_other GW-01 other issuing v3_leaf
	# shellcheck disable=SC2086 # two options each
	{
		issue leaf_expired GW-01 gw issuing v3_leaf $ended
		issue leaf_future GW-01 gw issuing v3_leaf $not_yet
		issue issuing_old "Test Issuing CA" issuing root v3_ca $ended
	}
	# It changed its issuing CA below the same root.
	issue issuing2 "Test Issuing CA 2" issuing2 root v3_ca -days 1825
	issue leaf_ca2 GW-01 gw issuing2 v3_leaf
	# Another cloud, which added the same gateway.
	root froot "Other Cloud Root"
	issue fissuing "Other Cloud Issuing CA" fissuing froot v3_ca -days 1825
	issue fleaf GW-07 gw fissuing v3_leaf
	# What the gateway pinned: the chain of its first answer.
	cat issuing.pem root.pem > pin.pem
	cat issuing_old.pem root.pem > pin_old.pem
	# The hash of the gateway's key (SHA-256 of its SubjectPublicKeyInfo,
	# DER), and the cloud's proof that a new board took its place in the
	# network 0x5C3A91E7: "onrp-replaced" || that hash || the Network ID
	# (big endian) || the hello's nonce (16 random octets), signed by the
	# issuing CA (DER here, t_pin.c makes it r || s).
	openssl pkey -in gw.key -pubout -outform DER | openssl dgst -sha256 -binary > gw.fp
	openssl rand -out replaced.nonce 16
	{ printf 'onrp-replaced'; cat gw.fp; printf '\134\072\221\347'; cat replaced.nonce; } \
		> replaced.msg
	openssl dgst -sha256 -sign issuing.key -out replaced.sig replaced.msg
)

PB=../build/esp-idf/main/proto_gen
NANOPB=$(find ../managed_components -name pb.h 2>/dev/null | head -n 1)
NANOPB=${NANOPB%/pb.h}

if [ ! -f "$PB/cloud-enrol_001.pb.h" ] || [ -z "$NANOPB" ]; then
	skip t_pin "the host is not built (make host-build): no generated protobuf header"
	skip t_enrol "the same"
elif ! command -v openssl >/dev/null 2>&1; then
	skip t_pin "no openssl to make its certificates with"
	skip t_enrol "the same"
elif ! find_mbedtls; then
	skip t_pin "no mbedtls 3.6 or later on this PC (pkg-config mbedx509, or its usual places)"
	skip t_enrol "the same"
else
	set +e
	(make_pki) > build/pki.log 2>&1
	made=$?
	set -e
	if [ "$made" -ne 0 ]; then
		echo "t_pin, t_enrol: their certificates could not be made, see host/test/build/pki.log"
		run=$((run + 2))
		failed=$((failed + 2))
	else
		# shellcheck disable=SC2086
		t t_pin $MBED_CFLAGS "-I$PB" "-I$NANOPB" t_pin.c ../main/cloud/enrol_pin.c \
			../main/keystore/keystore_fp.c $MBED_LIBS
		# shellcheck disable=SC2086
		t t_enrol $MBED_CFLAGS "-I$PB" "-I$NANOPB" t_enrol.c ../main/cloud/enrol_store.c \
			../main/cloud/enrol_pin.c ../main/cloud/enrol_broker.c \
			../main/keystore/keystore_fp.c $MBED_LIBS
	fi
fi

# ---- t_backup ----------------------------------------------------------

if ! find_mbedtls; then
	skip t_backup "no mbedtls 3.6 or later on this PC (pkg-config mbedcrypto, or its usual places)"
else
	# shellcheck disable=SC2086
	t t_backup $MBED_CFLAGS t_backup.c ../main/modules/backup/backup_codec.c \
		../main/modules/backup/backup_crypt.c $MBED_LIBS
fi

# ---- t_cfg, t_initial --------------------------------------------------

STACK=../../../stack
JOIN=../../../join
SDKCONFIG=../build/config/sdkconfig.h
NANOPB_SRC=${NANOPB%/*}/src # next to its headers
# The MAC configuration as the host compiles it (main/CMakeLists.txt).
MAC_CFG="$PB/mac-config_001.pb.c $STACK/src/mac/config/cfg_defaults.c"
MAC_CFG="$MAC_CFG $STACK/src/mac/config/cfg_airtime.c $STACK/src/mac/config/cfg_airtime_keys.c"
MAC_CFG="$MAC_CFG $STACK/src/mac/config/cfg_pb.c $STACK/src/mac/pdu/codes.c"
MAC_CFG="$MAC_CFG $NANOPB_SRC/pb_common.c $NANOPB_SRC/pb_encode.c $NANOPB_SRC/pb_decode.c"

# The gateway's key changes and removed nodes, and the world around them.
JS=../main/modules/join_server
NC=../main/modules/net_config
KEYS="keys_world.c keys_stub.c keys_store.c ../main/bus/events.c $NC/net_config.c"
KEYS="$KEYS $NC/net_config_keys.c $NC/net_config_join.c $NC/net_config_role.c"
KEYS="$KEYS $NC/net_config_rekey.c $NC/net_config_rekey_run.c $NC/rekey_step.c"
KEYS="$KEYS $JS/join_osc.c $JS/join_ssn.c $JS/join_update.c $JS/join_update_send.c"
KEYS="$KEYS $JS/join_joined.c $JS/join_admit.c $JS/join_import.c $JS/join_need.c"
KEYS="$KEYS $JS/join_ask.c $JS/join_registry.c $JS/join_roster.c $JS/join_events.c"
KEYS="$KEYS $JS/join_forget.c $JS/join_removed.c $JS/join_removed_list.c"
KEYS="$KEYS $JOIN/src/member/member_plan.c $JOIN/src/member/member_record.c"

if [ ! -f "$PB/mac-config_001.pb.c" ] || [ -z "$NANOPB" ] || [ ! -f "$SDKCONFIG" ]; then
	skip t_cfg "the host is not built (make host-build): no generated protobuf code"
	skip t_initial "the host is not built (make host-build): no generated protobuf code"
	skip t_osc "the host is not built (make host-build): no generated protobuf header"
	skip t_admit "the host is not built (make host-build): no generated protobuf header"
	skip t_settings "the host is not built (make host-build): no generated protobuf header"
	skip t_keys "the host is not built (make host-build): no generated protobuf header"
	skip t_keys_grace "the host is not built (make host-build): no generated protobuf header"
	skip t_keys_cloud "the host is not built (make host-build): no generated protobuf header"
	skip t_keys_order "the host is not built (make host-build): no generated protobuf header"
	skip t_kept_out "the host is not built (make host-build): no generated protobuf header"
else
	# shellcheck disable=SC2086
	{
		t t_cfg -include "$SDKCONFIG" "-I$STACK/include" "-I$PB" "-I$NANOPB" t_cfg.c \
			../main/modules/net_config/net_config_cfg.c $MAC_CFG
		t t_initial -include "$SDKCONFIG" "-I$STACK/include" "-I$PB" "-I$NANOPB" \
			t_initial.c ../main/modules/gw_settings/gw_settings_mac.c $MAC_CFG
		t t_settings -include "$SDKCONFIG" "-I$STACK/include" "-I$PB" "-I$NANOPB" \
			t_settings.c ../main/modules/net_config/net_config_settings.c \
			"$NANOPB_SRC/pb_common.c" "$NANOPB_SRC/pb_encode.c" "$NANOPB_SRC/pb_decode.c"
		t t_osc "-I$STACK/include" "-I$JOIN/include" "-I$PB" "-I$NANOPB" t_osc.c \
			../main/modules/join_server/join_osc.c \
			../main/modules/join_server/join_ssn.c $JOIN/src/member/member_record.c \
			$JOIN/src/member/member_plan.c
		t t_admit -include "$SDKCONFIG" "-I$STACK/include" "-I$JOIN/include" "-I$PB" \
			"-I$NANOPB" t_admit.c ../main/modules/join_server/join_admit.c \
			../main/modules/join_server/join_joined.c $JOIN/src/member/member_plan.c
		t t_keys -include "$SDKCONFIG" "-I$STACK/include" "-I$JOIN/include" "-I$PB" \
			"-I$NANOPB" t_keys.c $KEYS
		t t_keys_grace -include "$SDKCONFIG" "-I$STACK/include" "-I$JOIN/include" "-I$PB" \
			"-I$NANOPB" t_keys_grace.c $KEYS
		t t_keys_cloud -include "$SDKCONFIG" "-I$STACK/include" "-I$JOIN/include" "-I$PB" \
			"-I$NANOPB" t_keys_cloud.c $KEYS
		t t_keys_order -include "$SDKCONFIG" "-I$STACK/include" "-I$JOIN/include" "-I$PB" \
			"-I$NANOPB" t_keys_order.c $KEYS
		t t_kept_out -include "$SDKCONFIG" "-I$STACK/include" "-I$JOIN/include" "-I$PB" \
			"-I$NANOPB" t_kept_out.c $KEYS
	}
fi

# ---- t_store, t_store_back, t_store_both -------------------------------

. ./run_store.sh

echo "host-test: $run run, $failed failed, $skipped skipped"
[ "$failed" -eq 0 ]
