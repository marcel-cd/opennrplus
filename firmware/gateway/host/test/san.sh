# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The compiler's sanitizers for the tests, for run.sh (which reads this
# file: its CC is used here). Every test is built with AddressSanitizer
# and UndefinedBehaviorSanitizer: memory read or written outside its
# bounds or after its time, memory never freed, and what C leaves
# undefined (a number that leaves its type, a shift too far, a misaligned
# pointer) end the test with a report, and it counts as failed.
#
# On where the compiler has them: one without their runtime builds the
# tests without, and one line says so. SAN=0: without, on purpose. SAN=1:
# no run without them (for a check that must not lose them unnoticed).

SAN_FLAGS="-g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all"

# san_works <compiler of C> <linker>: a program of theirs with the
# sanitizers builds and starts.
san_works() {
	echo 'int main(void) { return 0; }' > build/san.c
	# shellcheck disable=SC2086 # the flags are words
	$1 $SAN_FLAGS -c build/san.c -o build/san.o 2>/dev/null &&
		$2 $SAN_FLAGS build/san.o -o build/san 2>/dev/null && build/san
}

# san_none <who has none> <what runs without>: said in one line; with
# SAN=1 the run ends here.
san_none() {
	if [ "${SAN:-}" = 1 ]; then
		echo "sanitizers: $1, and SAN=1 asks for them"
		exit 1
	fi
	echo "sanitizers: $1: $2 without"
}

if [ "${SAN:-1}" = 0 ]; then
	SAN_FLAGS=""
elif ! san_works "$CC" "$CC"; then
	san_none "$CC has none here (it builds no program with them)" "the tests run"
	SAN_FLAGS=""
fi

# Beyond the sanitizers' defaults, unless the caller set its own: a
# pointer to a local variable used after its function returned is a report
# too (gcc: only when asked), a string function may read its whole
# argument, and undefined behaviour is shown with the calls that led there.
export ASAN_OPTIONS="${ASAN_OPTIONS:-detect_stack_use_after_return=1:strict_string_checks=1}"
export UBSAN_OPTIONS="${UBSAN_OPTIONS:-print_stacktrace=1}"
