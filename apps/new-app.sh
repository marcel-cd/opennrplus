#!/usr/bin/env bash
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# A new node app from the example (apps/sensor): apps/<name>/ with the
# developer's copyright line and licence, its own product ID for updates,
# version 0.1.0 — or, with a folder, an app in a repository of its own
# there, which fetches OpenNR+ at this repository's commit. Run by
# `make new-app NAME=<name> [DIR=<folder>]` at the repository's root.
#
#   new-app.sh <name> [owner] [licence] [folder]
#   owner:   default "<git user.name> <<git user.email>>"
#   licence: an SPDX identifier, default Apache-2.0
#   folder:  a repository of its own there; default apps/<name> in this one

set -euo pipefail

apps=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
root=$(cd "$apps/.." && pwd)
name=${1:-}
owner=${2:-"$(git config user.name) <$(git config user.email)>"}
licence=${3:-Apache-2.0}
outside=${4:-}
year=$(date +%Y)

[[ $name =~ ^[a-z][a-z0-9_-]*$ ]] || { echo "NAME: lower case letters, digits, - or _ (e.g. NAME=meter)" >&2; exit 1; }
[ "$owner" != " <>" ] || { echo "no owner: OWNER=\"Name <mail>\" (or git config user.name / user.email)" >&2; exit 1; }
dst=${outside:-$apps/$name}
[ -e "$dst" ] && { echo "$dst exists already" >&2; exit 1; }

mkdir -p "$dst"
dst=$(cd "$dst" && pwd)
# The example's files as the repository has them: none of its builds, keys,
# local settings or an editor's caches.
if files=$(git -C "$apps/sensor" ls-files . 2>/dev/null) && [ -n "$files" ]; then
	(cd "$apps/sensor" && printf '%s\n' "$files" | tar -cf - -T -) | tar -C "$dst" -xf -
else
	tar -C "$apps/sensor" --exclude='build*' --exclude=keys --exclude=.makelocal \
		--exclude=compile_commands.json --exclude=.cache -cf - . | tar -C "$dst" -xf -
fi

# A repository of its own: its Makefile fetches OpenNR+ at this commit.
if [ -n "$outside" ]; then
	ref=$(git -C "$root" rev-parse HEAD)
	url=$(git -C "$root" remote get-url origin 2>/dev/null || echo "$root")
	url=$(echo "$url" | sed -E 's|^git@([^:]+):|https://\1/|')
	cat > "$dst/Makefile" <<EOF
# SPDX-FileCopyrightText: Copyright $year $owner
# SPDX-License-Identifier: Apache-2.0
#
# sensor — an example node app, in a repository of its own.
# Build, update file, flash, monitor, simulator: the rules every node app
# shares, OpenNR+'s apps/app.mk. \`make help\`.
#
# OpenNR+ at ONRP_REF: the first make fetches it into the setup folder.
# To work on OpenNR+ too, a clone of your own: ONRP_ROOT := <path> in
# .makelocal.

ONRP_REF := $ref
ONRP_URL := $url

-include .makelocal
ONRP_ROOT ?= \$(or \$(ONRP_SDK_DIR),\$(HOME)/.opennrplus)/opennrplus/\$(ONRP_REF)

include \$(ONRP_ROOT)/apps/app.mk

\$(ONRP_ROOT)/apps/app.mk:
	@echo "OpenNR+ \$(ONRP_REF) from \$(ONRP_URL) into \$(ONRP_ROOT)"
	@mkdir -p \$(ONRP_ROOT)
	@cd \$(ONRP_ROOT) && git init -q && git fetch -q --depth 1 \$(ONRP_URL) \$(ONRP_REF) && \\
		git checkout -q FETCH_HEAD
EOF
	printf '%s\n' 'build/' 'build-*/' 'keys/' '.makelocal' 'compile_commands.json' > "$dst/.gitignore"
fi

uuid=$(cat /proc/sys/kernel/random/uuid 2>/dev/null || uuidgen | tr 'A-Z' 'a-z')
find "$dst" -path "$dst/.git" -prune -o -type f -print0 | xargs -0 sed -i.bak \
	-e "s|SPDX-FileCopyrightText: Copyright [0-9]* [^\`]*|SPDX-FileCopyrightText: Copyright $year $owner|" \
	-e "s|SPDX-License-Identifier: Apache-2.0|SPDX-License-Identifier: $licence|" \
	-e "s|project(sensor)|project($name)|" \
	-e "s|mainmenu \"sensor\"|mainmenu \"$name\"|" \
	-e "s|module-str = sensor|module-str = $name|" \
	-e "s|AGENTS.md — sensor|AGENTS.md — $name|" \
	-e "s|sensor — an example node app|$name — a node app, made from the example|" \
	-e "s|CONFIG_ONRP_NODE_UPDATE_PRODUCT_UUID=\".*\"|CONFIG_ONRP_NODE_UPDATE_PRODUCT_UUID=\"$uuid\"|"
find "$dst" -name '*.bak' -delete

# A repository of its own, its files staged (not committed): Zephyr's build
# needs the index of a folder that is a repository.
if [ -n "$outside" ] && ! git -C "$dst" rev-parse --git-dir >/dev/null 2>&1; then
	git init -q "$dst" && git -C "$dst" add -A
fi

where=${outside:-apps/$name}
echo "$where: made from apps/sensor. Next:"
[ -n "$outside" ] && echo "  OpenNR+ comes from $url at $ref: that commit must be there (pushed)"
echo "  cd $where && make setup && make build BOARD=dk CONF=dev"
echo "  make sim CONF=dev    # the app in the simulator, no board needed"
echo "  its rules for you and your coding agent: $where/AGENTS.md"
echo "  AGENTS.md's first lines and sim/first.sim still say what the example does: make them your app's"
