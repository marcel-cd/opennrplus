# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The sanitizers of the PC unit tests (firmware/stack, firmware/join),
# with SAN=1: AddressSanitizer with its leak check and
# UndefinedBehaviorSanitizer, which Zephyr builds into a native_sim program
# (CONFIG_ASAN, CONFIG_UBSAN) when twister is told so. A report ends the
# test program at once, so its suite fails. Not on by itself: the tests
# take about three times as long.
#
# Needs the compiler's 32-bit sanitizer libraries (native_sim is a 32-bit
# program): Debian / Ubuntu have them with gcc-multilib (lib32asan8,
# lib32ubsan1), Arch in lib32-gcc-libs.
#
# A Makefile includes this, starts twister with $(SAN_ENV) in front and
# $(SAN_TWISTER) among its arguments, and `|| $(call san-fail,<outdir>)`
# behind it.

SAN ?= 0

ifeq ($(SAN),1)
# Every report of undefined behaviour with the calls that led to it.
# Twister sets the rest: stop at the first report, AddressSanitizer's
# reports into the test's log.
SAN_ENV     := UBSAN_OPTIONS=print_stacktrace=1
# The time limits of the suites times 8: the checked code runs up to five
# times slower, and a build server is slower than a PC.
SAN_TWISTER := --enable-asan --enable-lsan --enable-ubsan --timeout-multiplier 8
else
SAN_ENV     :=
SAN_TWISTER :=
endif

# $(call san-fail,<outdir>): what a recipe does after a failed twister
# run. Undefined behaviour is reported on the test program's stderr, which
# twister keeps in a file beside the test's log and does not show: print
# those files, then fail.
san-fail = { grep -rl --include=handler_stderr.log 'runtime error' $(1) 2>/dev/null | \
	while read -r f; do echo "--- $$f"; cat "$$f"; done; exit 1; }
