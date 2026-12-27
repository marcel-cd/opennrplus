#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# How far the robustness tests with random input get into the code they
# are for (README.org): each target built to count the lines it runs, over
# corpus/<name> and what the runs on this PC left in test/build/fuzz/new/.
# Per firmware source of a target: lines run of lines there are. A target
# whose first source stays low is stuck at a first check: it needs a seed.
#
#   FUZZ=<name>   one target; none: all
#   FUZZ_CC=<cc>  the clang, default clang (llvm-profdata and llvm-cov of
#                 the same version beside it)

set -eu

cd "$(dirname "$0")/.."

CC=${FUZZ_CC:-clang}
ONLY=${FUZZ:-}
B=build/fuzz
C=$B/cover

for tool in "$CC" llvm-profdata llvm-cov; do
	if ! command -v "$tool" >/dev/null 2>&1; then
		echo "cover: needs clang with llvm-profdata and llvm-cov (no $tool)"
		exit 1
	fi
done
mkdir -p "$C"
seen=0   # targets.sh counts what it could not set up
failed=0

skip() {
	[ -n "$ONLY" ] && [ "$ONLY" != "$1" ] && return 0
	echo "$1: skipped, $2"
}

target() {
	name=$1
	shift 2
	[ -n "$ONLY" ] && [ "$ONLY" != "$name" ] && return 0
	mkdir -p "$B/new/$name"
	# shellcheck disable=SC2086 # the flags are words
	if ! $CC -g -O1 -fsanitize=fuzzer -fprofile-instr-generate -fcoverage-mapping $FLAGS \
		"fuzz/fuzz_$name.c" fuzz/fuzz_common.c "$@" -o "$C/$name" > "$C/$name.build.log" 2>&1; then
		echo "$name: does not build, see host/test/$C/$name.build.log"
		return 0
	fi
	if ! (cd "$B" && LLVM_PROFILE_FILE="cover/$name.profraw" "cover/$name" -runs=0 "new/$name" \
		"../../fuzz/corpus/$name") > "$C/$name.log" 2>&1; then
		echo "$name: an input makes a report, see host/test/$C/$name.log"
		return 0
	fi
	llvm-profdata merge -o "$C/$name.profdata" "$C/$name.profraw"
	# The firmware's sources among what the target is built of.
	for src in "$@"; do
		case $src in
		../main/*.c | ../../../*/src/*.c) ;;
		*) continue ;;
		esac
		llvm-cov report "$C/$name" "-instr-profile=$C/$name.profdata" "$src" 2>/dev/null |
			awk -v t="$name" -v f="${src##*/}" 'index($1, "/" f) > 0 {
				printf "%-18s %-26s %4d of %4d lines\n", t, f, $8 - $9, $8 }'
	done
}

. fuzz/targets.sh
