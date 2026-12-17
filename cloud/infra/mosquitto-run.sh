#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# Entrypoint of the dev broker (docker-compose.yml). Mosquitto reads the
# certificate revocation list (crlfile in mosquitto.conf) when it starts;
# the backend rewrites that file whenever a gateway's certificate is
# revoked. This script waits for the list, starts mosquitto and, when the
# list's content changed, has mosquitto read it again: a revoked gateway
# is refused a few seconds later, without anybody's hand.
#
# SIGHUP is enough (seen with mosquitto 2.1.2): it reloads the
# configuration, the list with it — the new list takes the old one's
# place, the clients stay connected.
#
# busybox sh only (the image is Alpine).

CRL=/mosquitto/ca/crl.pem
POLL_S=2

sum() { cksum < "$CRL" 2>/dev/null; }

# A sleep that a signal ends at once (the shell runs a trap only between
# commands).
nap() {
    sleep "$POLL_S" &
    wait $!
}

# docker stop: mosquitto saves its database (the retained messages).
pid=
stop() {
    [ -n "$pid" ] || exit 0
    kill -TERM "$pid" 2>/dev/null
    wait "$pid"
    exit $?
}
trap stop TERM INT

# Without the list mosquitto does not start; say what is waited for.
n=0
until [ -s "$CRL" ]; do
    if [ $((n % 5)) -eq 0 ]; then
        echo "mosquitto-run: waiting for $CRL (infra/ca/make-dev-ca.sh or the backend's start writes it)"
    fi
    n=$((n + 1))
    nap
done

# The app listener (mosquitto.conf, 8884): its password file and its
# ACL, anew at every start from APP_MQTT_USER / APP_MQTT_PASSWORD — that
# user on app/# only (doc/cloud/app-messages.org). Without a password the
# file is empty, and nobody gets in there.
APP_USER=${APP_MQTT_USER:-app}
PASSWD=/mosquitto/data/app-passwd
umask 077
: > "$PASSWD"
if [ -n "$APP_MQTT_PASSWORD" ]; then
    mosquitto_passwd -b "$PASSWD" "$APP_USER" "$APP_MQTT_PASSWORD"
fi
printf 'user %s\ntopic readwrite app/#\n' "$APP_USER" > /mosquitto/data/app-acl
umask 022

# Before mosquitto reads the list: a change from here on is seen.
seen=$(sum)

# The image's own entrypoint hands the data directory to the mosquitto
# user and becomes mosquitto: $pid is the broker.
/docker-entrypoint.sh /usr/sbin/mosquitto -c /mosquitto/config/mosquitto.conf &
pid=$!

while kill -0 "$pid" 2>/dev/null; do
    nap
    now=$(sum)
    # Empty: the file is being replaced just now; next round.
    if [ -n "$now" ] && [ "$now" != "$seen" ]; then
        seen=$now
        echo "mosquitto-run: $CRL changed, mosquitto reads it again"
        kill -HUP "$pid"
    fi
done

# Mosquitto ended by itself: its exit code is the container's.
wait "$pid"
exit $?
