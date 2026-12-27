#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The gateway host's robustness tests with random input (README.org):
# `make host-fuzz` in firmware/gateway, or this script from anywhere.
#
#   FUZZ=<name>       one target (targets.sh has them); none: all
#   FUZZ_SECONDS=<n>  new inputs for so long per target, default 60; 0: only
#                     the inputs in corpus/ again, the quick check
#   FUZZ_CC=<cc>      a clang with libFuzzer, default clang
#   FUZZ_CFLAGS=<f>   more flags, e.g. -m32: lengths of 32 bit as on the
#                     ESP32 (the targets that need a library of the PC are
#                     skipped then)
#
# Built into test/build/fuzz/ (ignored by git); the new inputs of a run
# stay there in new/<name>/ and are run again the next time. An input that
# makes a report: its path is said, exit code 1.

set -eu

cd "$(dirname "$0")/.."

CC=${FUZZ_CC:-clang}
ONLY=${FUZZ:-}
SECS=${FUZZ_SECONDS:-60}
B=build/fuzz
SAN="-g -O1 -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined"

mkdir -p "$B/found"
# Its files carry this run's number: two runs at a time do not share them.
probe=$B/probe$$
printf 'int LLVMFuzzerTestOneInput(const unsigned char *d, unsigned long n) { return 0; }\n' \
	> "$probe.c"
# shellcheck disable=SC2086 # the flags are words
if ! command -v "$CC" >/dev/null 2>&1 || ! $CC $SAN "$probe.c" -o "$probe" 2>/dev/null; then
	rm -f "$probe.c"
	echo "host-fuzz: needs clang with libFuzzer ($CC is none; FUZZ_CC=<clang>)"
	exit 1
fi
rm -f "$probe.c" "$probe"

seen=0
failed=0
skipped=0

skip() {
	[ -n "$ONLY" ] && [ "$ONLY" != "$1" ] && return 0
	seen=$((seen + 1))
	skipped=$((skipped + 1))
	echo "$1: skipped, $2"
}

# target <name> <longest input> <flags, sources, libraries>...: built with
# fuzz_<name>.c, then run over corpus/<name> and what earlier runs found.
target() {
	name=$1
	max=$2
	shift 2
	[ -n "$ONLY" ] && [ "$ONLY" != "$name" ] && return 0
	seen=$((seen + 1))
	# shellcheck disable=SC2086
	if ! $CC $SAN $FLAGS ${FUZZ_CFLAGS:-} "fuzz/fuzz_$name.c" fuzz/fuzz_common.c "$@" \
		-o "$B/$name" > "$B/$name.build.log" 2>&1; then
		echo "$name: does not build, see host/test/$B/$name.build.log"
		failed=$((failed + 1))
		return 0
	fi
	mkdir -p "$B/new/$name"
	how="-max_total_time=$SECS"
	[ "$SECS" -eq 0 ] && how="-runs=0"
	if (cd "$B" && "./$name" "$how" "-max_len=$max" -timeout=20 -print_final_stats=1 \
		"-artifact_prefix=found/$name-" "new/$name" "../../fuzz/corpus/$name") \
		> "$B/$name.log" 2>&1; then
		runs=$(sed -n 's/^stat::number_of_executed_units: *//p' "$B/$name.log")
		echo "$name: $runs inputs, nothing found"
	else
		input=$(sed -n 's/.*Test unit written to //p' "$B/$name.log" | tail -n 1)
		echo "$name: FAILED with the input host/test/$B/${input:-(none written)}"
		echo "  the report: host/test/$B/$name.log"
		failed=$((failed + 1))
	fi
}

. fuzz/targets.sh

if [ "$seen" -eq 0 ]; then
	echo "host-fuzz: no target $ONLY (host/test/fuzz/targets.sh has them)"
	exit 1
fi
echo "host-fuzz: $seen targets, $failed failed, $skipped skipped"
# SKIP_MAX=<n>: more skipped targets than that is a failure too.
if [ -n "${SKIP_MAX:-}" ] && [ "$skipped" -gt "$SKIP_MAX" ]; then
	echo "host-fuzz: $skipped skipped, SKIP_MAX allows $SKIP_MAX"
	exit 1
fi
[ "$failed" -eq 0 ]
