#!/usr/bin/env bash
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The broker's address for the gateways: this machine's address in the LAN,
# or the one given. It goes into the broker's certificate (issued anew from
# the dev CA, with the broker's key it has) and into .env as MQTT_HOST: the
# cloud hands it to every gateway it adds, so no gateway firmware names it.
# Run at the first start after make-dev-ca.sh and `cp .env.example .env`,
# and again when this machine's address changes (then add the gateways
# anew, or let them renew: they keep the address they were given).
#
#   ./infra/ca/broker-address.sh [address]    `make broker-address [ADDR=...]`
#   EXTRA_SAN="DNS:myhost.local" ...           more names in the certificate
set -euo pipefail

CA="$(cd "$(dirname "$0")" && pwd)"
CLOUD="$(cd "$CA/../.." && pwd)"
addr=${1:-}

detect() {
	case "$(uname -s)" in
	Linux) ip -4 route get 1.1.1.1 2>/dev/null | sed -n 's/.* src \([0-9.]*\).*/\1/p' ;;
	Darwin) ipconfig getifaddr "$(route -n get default 2>/dev/null | awk '/interface:/{print $2}')" ;;
	esac
}

[ -n "$addr" ] || addr=$(detect || true)
if ! [[ $addr =~ ^[0-9]{1,3}(\.[0-9]{1,3}){3}$ ]]; then
	echo "No address found: make broker-address ADDR=<this machine's IPv4 address in the LAN>" >&2
	exit 1
fi
[ -f "$CA/root.pem" ] && [ -f "$CA/root-key.pem" ] && [ -f "$CA/broker-key.pem" ] ||
	{ echo "No dev CA yet: ./infra/ca/make-dev-ca.sh first" >&2; exit 1; }
[ -f "$CLOUD/.env" ] || { echo "No .env yet: cp .env.example .env first" >&2; exit 1; }

# The broker's certificate for that address too, signed by the root as
# make-dev-ca.sh does; the key stays.
cd "$CA"
SAN="DNS:localhost,DNS:mosquitto,IP:127.0.0.1,IP:$addr${EXTRA_SAN:+,$EXTRA_SAN}"
openssl req -new -key broker-key.pem -sha256 -subj "/CN=localhost" -out broker.csr
printf '%s\n' "subjectAltName=$SAN" "basicConstraints=CA:FALSE" \
	"keyUsage=critical,digitalSignature,keyAgreement" "extendedKeyUsage=serverAuth" > broker.ext
openssl x509 -req -in broker.csr -CA root.pem -CAkey root-key.pem -CAcreateserial \
	-days 365 -extfile broker.ext -out broker.pem -sha256 2>/dev/null
rm -f broker.csr broker.ext
chmod 644 broker.pem

# MQTT_HOST in .env, the address the cloud gives a gateway it adds. The
# file holds secrets: written back in place (its mode stays), the copy
# in between user-only.
env_file="$CLOUD/.env"
tmp=$(umask 077 && mktemp "$env_file.XXXXXX")
if grep -q '^MQTT_HOST=' "$env_file"; then
	awk -v a="$addr" '/^MQTT_HOST=/{print "MQTT_HOST=" a; next} {print}' "$env_file" > "$tmp"
else
	{ cat "$env_file"; echo "MQTT_HOST=$addr"; } > "$tmp"
fi
cat "$tmp" > "$env_file"
rm -f "$tmp"

echo "Broker address $addr: in the broker's certificate ($SAN) and MQTT_HOST in .env."
if docker ps --format '{{.Names}}' 2>/dev/null | grep -qx opennrplus-mosquitto; then
	docker restart opennrplus-mosquitto >/dev/null && echo "The broker restarted with it."
fi
echo "Restart 'make dev' if it runs: a gateway added from now on gets the address."
