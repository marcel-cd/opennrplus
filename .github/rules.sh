#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The repository's rules a machine can check (AGENTS.md), on the files in
# git: a .c or .h file has at most 400 lines; every source file has its
# licence header; no code cites a plan; the API pages are what the
# headers make. Run from anywhere: make rules, or sh .github/rules.sh.

cd "$(dirname "$0")/.." || exit 1
bad=0
fail() {
	echo "$1:"
	printf '%s\n' "$2" | sed 's/^/  /'
	bad=1
}

out=$(git ls-files '*.c' '*.h' | xargs wc -l | awk '$2 != "total" && $1 > 400 { print $2 ": " $1 " lines" }')
[ -z "$out" ] || fail "Over 400 lines (split the file)" "$out"

# Generated files, the lock files and a third party's own file keep theirs.
out=$(git ls-files '*.c' '*.h' '*.py' '*.sh' '*.ts' '*.tsx' '*.js' '*.mjs' '*.cjs' '*.css' \
	'*.cmake' 'CMakeLists.txt' '*Makefile' '*.mk' '*.yml' '*.yaml' '*Kconfig*' '*.proto' \
	'*.conf' '*.overlay' '*.dts' '*.dtsi' '*.lua' '*.html' |
	grep -v -e '/generated/' -e 'pnpm-lock\.yaml$' -e '/proto_thirdparty/' |
	xargs grep -L 'SPDX-License-Identifier')
[ -z "$out" ] || fail "No licence header (SPDX-License-Identifier)" "$out"

out=$(git grep -nE '\b[Pp]lan [0-9]+\.[0-9]+|\btask [0-9]+\.[0-9]+|open-tasks' -- \
	'*.c' '*.h' '*.py' '*.sh' '*.ts' '*.tsx' '*.mjs' '*Kconfig*' '*.proto' '*.conf' \
	'*.mk' '*Makefile' '*.cmake' '*.yml' '*.dts*' ':!.github/rules.sh')
[ -z "$out" ] || fail "Code that cites a plan (cite the rule, the clause or the record)" "$out"

api="doc/node/api.org doc/gateway/sink-api.org"
before=$(cat $api | cksum)
make -s -C doc api >/dev/null || exit 1
[ "$(cat $api | cksum)" = "$before" ] ||
	fail "API pages not made from the headers (made now: look, then commit them)" "$api"

[ $bad -eq 0 ] && echo "rules: ok"
exit $bad
