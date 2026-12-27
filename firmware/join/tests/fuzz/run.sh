#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# One target of the robustness tests with random input, for `make fuzz`:
#   run.sh <name> <build folder> <kept inputs> <seconds>
# The kept inputs first, then <seconds> of new ones (0: none). One line
# when nothing was found; else the report's end and the input's path, and
# exit code 1. An input that takes more than 20 s counts as found, like a
# report (libFuzzer alone would wait 20 minutes): the same limit as the
# stack's and the gateway host's targets have.

name=$1
out=$2
kept=$3
seconds=$4

new=$out/corpus/$name
found=$out/found
log=$out/$name.log
mkdir -p "$new" "$found" "$kept"

if [ "$seconds" -gt 0 ]; then
	how="-max_total_time=$seconds"
else
	how="-runs=0"
fi
if "$out/$name" $how -timeout=20 -print_final_stats=1 -artifact_prefix="$found/$name-" \
	"$new" "$kept" > "$log" 2>&1; then
	runs=$(sed -n 's/^stat::number_of_executed_units: *//p' "$log")
	echo "fuzz $name: $runs runs, $(ls "$kept" | wc -l) inputs kept," \
		"$(ls "$new" | wc -l) new, nothing found"
	exit 0
fi
grep -v '^#\|^INFO:\|^stat::\|^\s*NEW_FUNC' "$log" | tail -n 40
echo "fuzz $name: a report, the whole of it in $log"
input=$(sed -n 's/.*Test unit written to //p' "$log" | tail -n 1)
echo "fuzz $name: the input: ${input:-not written, see the log}"
exit 1
