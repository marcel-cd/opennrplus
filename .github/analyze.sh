#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# gcc's static analyzer over the C code that builds on the PC: make analyze,
# or sh .github/analyze.sh from anywhere. It runs the builds there are with
# analyze_cc.sh as their compiler, so it sees the files and the flags they
# see, and a report stops it (a warning is an error in each of them):
#
#   the stack's portable code       make -C firmware/stack plain-check
#   the join library's              make -C firmware/join plain-check
#   the simulator's engine          make -C simulator/engine plain-check
#   the gateway host's logic and    make -C firmware/gateway host-test SAN=0
#   its tests                       (they run too; a test it skips is not
#                                   analyzed: host/test/run.sh says what
#                                   each one needs)
#
# The host's tests without the sanitizers here: the analyzer reads the
# checks they put into the code as the code's own, and reports nanopb's
# encoder and a NULL check after a use where there is none.
#
# Needs gcc 10 or later (CC_ANALYZE names another one than gcc) and what
# these builds need: the setup folder's nRF Connect SDK for the stack's
# settings. What the analyzer gets wrong, and why: analyze_cc.sh.

cd "$(dirname "$0")/.." || exit 1
cc="$PWD/.github/analyze_cc.sh"
gcc=${CC_ANALYZE:-gcc}

if ! echo 'int x;' | "$gcc" -fanalyzer -x c -c -o /dev/null - 2>/dev/null; then
	echo "analyze: $gcc has no -fanalyzer (gcc 10 or later; CC_ANALYZE=<gcc> names one)"
	exit 1
fi
echo "analyze: $("$gcc" --version | head -n 1)"

make -s -C firmware/stack plain-check HOST_CC="$cc" || exit 1
make -s -C firmware/join plain-check HOST_CC="$cc" || exit 1
make -s -C simulator/engine plain-check CC="$cc" || exit 1
# Without the sanitizers: built in, they give the analyzer other paths to
# follow, and it reports a library's code (nanopb).
make -s -C firmware/gateway host-test CC="$cc" SAN=0 || exit 1
echo "analyze: ok"
