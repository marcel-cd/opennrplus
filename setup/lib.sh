# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# Helpers for setup.sh: messages, the platform, downloads, archives,
# stamps. Sourced, not run.

say() { printf '\033[1m==> %s\033[0m\n' "$*" >&2; }
die() { printf 'setup: %s\n' "$*" >&2; exit 1; }

# The platform in the names each project uses for its downloads.
platform() {
	case "$(uname -s)/$(uname -m)" in
	Linux/x86_64)
		UV_TRIPLE=x86_64-unknown-linux-gnu ZSDK_HOST=linux-x86_64 NODE_PLAT=linux-x64 ;;
	Linux/aarch64)
		UV_TRIPLE=aarch64-unknown-linux-gnu ZSDK_HOST=linux-aarch64 NODE_PLAT=linux-arm64 ;;
	Darwin/arm64)
		UV_TRIPLE=aarch64-apple-darwin ZSDK_HOST=macos-aarch64 NODE_PLAT=darwin-arm64 ;;
	Darwin/x86_64)
		UV_TRIPLE=x86_64-apple-darwin ZSDK_HOST=macos-x86_64 NODE_PLAT=darwin-x64 ;;
	*)
		die "not supported: $(uname -s) $(uname -m) (Linux, macOS, Windows in WSL2)" ;;
	esac
	# Nordic builds one nrfutil for both Mac CPUs.
	case $UV_TRIPLE in *-apple-darwin) NRFUTIL_TRIPLE=universal-apple-darwin ;; *) NRFUTIL_TRIPLE=$UV_TRIPLE ;; esac
}

# fetch <url> <name>: download once into the cache; prints the file.
fetch() {
	local out=$ONRP_SDK_DIR/cache/download/$2
	if [ ! -s "$out" ]; then
		mkdir -p "${out%/*}"
		say "download $1"
		local bar=-sS
		[ -t 2 ] && bar=--progress-bar
		curl -fL --retry 3 $bar -o "$out.part" "$1" || die "download failed: $1"
		mv "$out.part" "$out"
	fi
	printf '%s\n' "$out"
}

# extract <archive> <dir>: with the setup's Python, so .tar.xz needs no
# xz on the host.
extract() {
	mkdir -p "$2"
	"$ONRP_SDK_DIR/bin/python3" - "$1" "$2" <<-'EOF'
	import sys, tarfile
	with tarfile.open(sys.argv[1]) as t:
	    t.extractall(sys.argv[2], filter="tar")
	EOF
}

# A part is set up when the stamp in its folder holds what it was set up
# with (its versions); anything else means set it up again.
stamp_ok() { [ "$(cat "$1/.onrp-setup" 2>/dev/null)" = "$2" ]; }
stamp_set() { mkdir -p "$1" && printf '%s\n' "$2" >"$1/.onrp-setup"; }

# sum_of <file>: a short checksum, to notice a changed file.
sum_of() { cksum <"$1" | cut -d' ' -f1; }
