#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The lines of src/ that a target's inputs reach, for `make fuzz-cover`:
#   cover.sh <name> <build folder> <kept inputs>
# Over the kept inputs and the new ones of the runs before. One line per
# source file that was reached: lines run of lines in it.

name=$1
out=$2
kept=$3

bin=$out/cover/$name
mkdir -p "$out/corpus/$name" "$kept"
if ! LLVM_PROFILE_FILE="$bin.profraw" "$bin" -runs=0 -artifact_prefix="$bin-" \
	"$out/corpus/$name" "$kept" > "$bin.log" 2>&1; then
	tail -n 20 "$bin.log"
	exit 1
fi
"${FUZZ_PROFDATA:-llvm-profdata}" merge -o "$bin.profdata" "$bin.profraw" || exit 1
# In one piece, so that the targets of a `make -j` do not mix their lines.
lines=$("${FUZZ_COV:-llvm-cov}" report "$bin" -instr-profile="$bin.profdata" src 2>/dev/null |
	awk '$1 ~ /\.c$/ && $8 > $9 { printf "  %-28s %4d of %4d\n", $1, $8 - $9, $8 }')
printf 'fuzz %s: lines reached\n%s\n' "$name" "$lines"
