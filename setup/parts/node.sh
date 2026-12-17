# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# Node.js and pnpm for the cloud and the simulator's tests.

node_dir() { printf '%s\n' "$ONRP_SDK_DIR/node/v$NODE_VERSION"; }
node_want() { printf '%s\n' "$NODE_VERSION pnpm $PNPM_VERSION"; }

node_install() {
	local d a name=node-v$NODE_VERSION-$NODE_PLAT
	d=$(node_dir)
	a=$(fetch "https://nodejs.org/dist/v$NODE_VERSION/$name.tar.xz" "$name.tar.xz")
	rm -rf "$d" "$d.extract"
	extract "$a" "$d.extract"
	mv "$d.extract/$name" "$d"
	rmdir "$d.extract"
	PATH=$d/bin:$PATH npm_config_cache=$ONRP_SDK_DIR/cache/npm \
		"$d/bin/npm" install -g -s --prefix "$d" "pnpm@$PNPM_VERSION"
}
