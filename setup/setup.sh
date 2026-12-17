#!/usr/bin/env bash
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# Sets up the tools of the builds in the setup folder: ONRP_SDK_DIR,
# ~/.opennrplus unless set. Nothing goes elsewhere; the host's Python is
# never used. Versions: setup/versions and setup/west.yml.
#
#   setup.sh [part...]        set up these parts (all without one)
#   setup.sh check part...    stop with a hint if one is missing or old
#
# Parts: python ncs zephyr-sdk nrfutil esptool idf node emsdk. Every
# Makefile has a `make setup` that names the parts it needs.

set -euo pipefail

SETUP_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
ONRP_SDK_DIR=${ONRP_SDK_DIR:-$HOME/.opennrplus}
export ONRP_SDK_DIR

. "$SETUP_DIR/versions"
. "$SETUP_DIR/lib.sh"
for f in "$SETUP_DIR"/parts/*.sh; do . "$f"; done

# uv keeps everything in the setup folder.
export UV_PYTHON_INSTALL_DIR=$ONRP_SDK_DIR/python
export UV_CACHE_DIR=$ONRP_SDK_DIR/cache/uv
export UV_PYTHON_PREFERENCE=only-managed
export UV_PYTHON_INSTALL_BIN=0
export UV_NO_CONFIG=1
export PATH=$ONRP_SDK_DIR/bin:$PATH

ALL="python ncs zephyr-sdk nrfutil esptool idf node emsdk"

fn_of() {
	local fn=${1//-/_}
	declare -F "${fn}_install" >/dev/null || die "no such part: $1 (parts: $ALL)"
	printf '%s\n' "$fn"
}

do_check() {
	local part fn
	for part in "$@"; do
		fn=$(fn_of "$part")
		stamp_ok "$("${fn}_dir")" "$("${fn}_want")" ||
			die "$part is not set up, or not in the version this tree wants: make setup"
	done
}

do_install() {
	local part fn
	for part in "$@"; do
		fn=$(fn_of "$part")
		stamp_ok "$("${fn}_dir")" "$("${fn}_want")" && continue
		say "set up $part"
		"${fn}_install"
		stamp_set "$("${fn}_dir")" "$("${fn}_want")"
	done
}

platform
if [ "${1:-}" = check ]; then
	shift
	do_check "$@"
	exit 0
fi
[ $# -gt 0 ] || set -- $ALL
# Every other part needs the setup's Python.
do_install python "$@"
# A known path for agents and editors: the SDK's sources under .sdk/.
ln -sfn "$ONRP_SDK_DIR" "$SETUP_DIR/../.sdk"
say "done: $* in $ONRP_SDK_DIR"
