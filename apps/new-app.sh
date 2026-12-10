#!/usr/bin/env bash
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
#
# A new node app from the example (apps/sensor): apps/<name>/ with the
# developer's copyright line and licence, its own product ID for updates,
# version 0.1.0. Run by `make new-app NAME=<name>` at the repository's root.
#
#   new-app.sh <name> [owner] [licence]
#   owner:   default "<git user.name> <<git user.email>>"
#   licence: an SPDX identifier, default Apache-2.0

set -euo pipefail

apps=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
name=${1:-}
owner=${2:-"$(git config user.name) <$(git config user.email)>"}
licence=${3:-Apache-2.0}
year=$(date +%Y)

[[ $name =~ ^[a-z][a-z0-9_-]*$ ]] || { echo "NAME: lower case letters, digits, - or _ (e.g. NAME=meter)" >&2; exit 1; }
[ -e "$apps/$name" ] && { echo "apps/$name exists already" >&2; exit 1; }
[ "$owner" != " <>" ] || { echo "no owner: OWNER=\"Name <mail>\" (or git config user.name / user.email)" >&2; exit 1; }

dst=$apps/$name
mkdir -p "$dst"
tar -C "$apps/sensor" --exclude='build*' --exclude=keys --exclude=.makelocal \
	--exclude=compile_commands.json -cf - . | tar -C "$dst" -xf -

uuid=$(cat /proc/sys/kernel/random/uuid 2>/dev/null || uuidgen | tr 'A-Z' 'a-z')
find "$dst" -type f -print0 | xargs -0 sed -i.bak \
	-e "s|SPDX-FileCopyrightText: Copyright [0-9]* [^\`]*|SPDX-FileCopyrightText: Copyright $year $owner|" \
	-e "s|SPDX-License-Identifier: Apache-2.0|SPDX-License-Identifier: $licence|" \
	-e "s|project(sensor)|project($name)|" \
	-e "s|mainmenu \"sensor\"|mainmenu \"$name\"|" \
	-e "s|module-str = sensor|module-str = $name|" \
	-e "s|AGENTS.md — sensor|AGENTS.md — $name|" \
	-e "s|sensor — an example node app|$name — a node app, made from the example|" \
	-e "s|CONFIG_ONRP_NODE_UPDATE_VENDOR=\".*\"|CONFIG_ONRP_NODE_UPDATE_VENDOR=\"$uuid\"|"
find "$dst" -name '*.bak' -delete

echo "apps/$name: made from apps/sensor. Next:"
echo "  cd apps/$name && make setup && make build BOARD=dk CONF=dev"
echo "  make sim CONF=dev    # the app in the simulator, no board needed"
echo "  its rules for you and your coding agent: apps/$name/AGENTS.md"
