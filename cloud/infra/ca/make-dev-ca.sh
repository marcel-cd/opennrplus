#!/usr/bin/env bash
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# Dev IoT PKI bootstrap. Generates every key locally at run time (nothing
# is shipped in the repository) and produces, inside this directory:
#
#   root.pem          EC P-384, self-signed, 10-year root.
#   iot.pem           EC P-256, 5-year IoT issuing CA, signed by root.
#                     Used to sign gateway client certs only.
#   broker.pem        EC P-256, 1-year broker server cert (CN=localhost),
#                     signed directly by root. Mosquitto presents this on
#                     the TLS listener.
#   test-client.pem   EC P-256, 1-year test gateway client cert, signed
#                     by the IoT CA. Lets us verify the full chain with
#                     mosquitto_pub before the real enrolment flow is up.
#   crl.pem           A first, empty certificate revocation list of the
#                     IoT CA, so Mosquitto (`crlfile`) starts before the
#                     backend ran. The backend rewrites it at every start
#                     and whenever a gateway's certificate is revoked.
#
# Plus the convenience bundle:
#   ca-chain.pem      iot.pem + root.pem — what Mosquitto loads as
#                     `cafile` so client-cert chains terminate at root.
#
# Dev only: the keys sit in plain files (gitignored). A production signer
# would replace PkiService (backend/src/gateways/pki.service.ts).
#
# Usage:
#   ./infra/ca/make-dev-ca.sh
#   EXTRA_SAN="IP:192.168.1.20,DNS:myhost.local" ./infra/ca/make-dev-ca.sh
# EXTRA_SAN adds names to the broker cert. The address the gateways
# connect to (MQTT_HOST) goes in with broker-address.sh (`make
# broker-address`), after .env exists: it issues the broker cert anew.
# Refuses to overwrite an existing PKI, so a second run never rotates keys
# that gateways or Mosquitto already trust.
set -euo pipefail

DIR="$(cd "$(dirname "$0")" && pwd)"
cd "$DIR"

if [ -f "root.pem" ] || [ -f "iot.pem" ] || [ -f "broker.pem" ]; then
  echo "PKI already exists in $DIR — refusing to overwrite."
  echo "Delete the existing PEMs manually if you really want to rotate."
  exit 1
fi

# --- Root CA (P-384, 10 years) ---
echo "==> root CA (P-384, 10y)"
openssl ecparam -name secp384r1 -genkey -noout -out root-key.pem
openssl req -x509 -new -nodes -key root-key.pem -sha384 \
    -subj "/CN=OpenNR\+ Dev Root CA" \
    -days 3650 \
    -out root.pem \
    -addext "basicConstraints=critical,CA:TRUE" \
    -addext "keyUsage=critical,keyCertSign,cRLSign"

# --- IoT issuing CA (P-256, 5 years, signed by root) ---
echo "==> IoT issuing CA (P-256, 5y, signs gateway certs)"
openssl ecparam -name prime256v1 -genkey -noout -out iot-key.pem
openssl req -new -key iot-key.pem -sha256 \
    -subj "/CN=OpenNR\+ Dev IoT Issuing CA" \
    -out iot.csr
cat > iot.ext <<'EOF'
basicConstraints=critical,CA:TRUE,pathlen:0
keyUsage=critical,keyCertSign,cRLSign
EOF
openssl x509 -req -in iot.csr -CA root.pem -CAkey root-key.pem \
    -CAcreateserial -days 1825 \
    -extfile iot.ext \
    -out iot.pem -sha256
rm iot.csr iot.ext

# --- Broker server cert (P-256, 1 year, signed by root) ---
# Kept off the IoT CA so a compromise of either chain doesn't take
# down the other half. CN=localhost so a dev gateway connecting to
# localhost:8883 validates without disabling hostname verification.
echo "==> broker server cert (P-256, 1y, CN=localhost)"
openssl ecparam -name prime256v1 -genkey -noout -out broker-key.pem
openssl req -new -key broker-key.pem -sha256 \
    -subj "/CN=localhost" \
    -out broker.csr
SAN="DNS:localhost,DNS:mosquitto,IP:127.0.0.1${EXTRA_SAN:+,$EXTRA_SAN}"
cat > broker.ext <<EOF
subjectAltName=$SAN
basicConstraints=CA:FALSE
keyUsage=critical,digitalSignature,keyAgreement
extendedKeyUsage=serverAuth
EOF
openssl x509 -req -in broker.csr -CA root.pem -CAkey root-key.pem \
    -CAcreateserial -days 365 \
    -extfile broker.ext \
    -out broker.pem -sha256
rm broker.csr broker.ext

# --- Test gateway client cert (P-256, 1 year, signed by IoT CA) ---
echo "==> test gateway client cert (P-256, 1y, CN=GW-TEST-01)"
openssl ecparam -name prime256v1 -genkey -noout -out test-client-key.pem
openssl req -new -key test-client-key.pem -sha256 \
    -subj "/CN=GW-TEST-01" \
    -out test-client.csr
cat > test-client.ext <<'EOF'
basicConstraints=CA:FALSE
keyUsage=critical,digitalSignature
extendedKeyUsage=clientAuth
EOF
openssl x509 -req -in test-client.csr -CA iot.pem -CAkey iot-key.pem \
    -CAcreateserial -days 365 \
    -extfile test-client.ext \
    -out test-client.pem -sha256
rm test-client.csr test-client.ext

# --- First revocation list (empty, issued by the IoT CA) ---
# 400 days like the backend's (pki.service.ts): a broker refuses every
# client once its list's nextUpdate has passed.
echo "==> revocation list of the IoT CA (empty, 400 days)"
: > crl-index.txt
cat > crl.cnf <<'EOF'
[ca]
default_ca = iot
[iot]
database = crl-index.txt
default_md = sha256
EOF
openssl ca -gencrl -config crl.cnf -cert iot.pem -keyfile iot-key.pem \
    -crldays 400 -out crl.pem
rm -f crl.cnf crl-index.txt crl-index.txt.attr

# --- Bundle for Mosquitto's cafile ---
cat iot.pem root.pem > ca-chain.pem

# --- Permissions ---
# Private keys user-only, except the broker key: Mosquitto in the
# container runs as uid 1883 and can't read a mode-600 file of the host
# user. Acceptable for a dev PKI (gitignored, one per clone).
chmod 600 root-key.pem iot-key.pem test-client-key.pem
chmod 644 broker-key.pem
chmod 644 root.pem iot.pem broker.pem test-client.pem ca-chain.pem crl.pem

echo
echo "PKI ready in $DIR:"
echo "  root.pem            10y root, self-signed (P-384)"
echo "  iot.pem             5y IoT issuing CA, signed by root (P-256)"
echo "  broker.pem          1y broker TLS cert, CN=localhost (P-256)"
echo "  test-client.pem     1y test gateway cert, CN=GW-TEST-01 (P-256)"
echo "  ca-chain.pem        cafile bundle (iot + root) for Mosquitto"
echo "  crl.pem             revocation list of the IoT CA, empty"
echo
echo "Next: docker-compose mounts $DIR into /mosquitto/ca/, mosquitto.conf"
echo "      switches to listener 8883 with require_certificate true."
