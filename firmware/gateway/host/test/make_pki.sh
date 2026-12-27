# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The certificates of the tests of a cloud's answer (t_pin, t_enrol and
# the robustness test with random input fuzz/fuzz_hello.c), for run.sh and
# fuzz/run.sh (which read this file in host/test/; build/ is there). None
# is kept in the tree: made anew at every run, with openssl.

# The certificates of t_pin.c (their list is there) into the folder $1,
# made anew at every run: build/pki, the tests', if none is named; the
# random-input run names its own, so that both can run at the same time.
# `openssl ca` and not `x509 -req`: it sets the dates of a certificate in
# every openssl 1.1.1 and later. A step that fails ends it (set -e): call
# it as a command of its own, not in a condition, where the shell does
# not stop at a failed step.
make_pki() (
	set -e
	dir=${1:-build/pki}
	mkdir -p "$dir/issued"
	cd "$dir"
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
