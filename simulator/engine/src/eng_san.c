// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * What the checked program (build/onrp-sim-san, ../../san.mk) asks of the
 * compiler's sanitizers: their runtimes call these two when the program
 * starts. In the program and not in the environment, so that every run
 * has them: the tests', an app's `make sim SAN=1`, one by hand.
 *
 * - exitcode=99: a report ends the program with a code that is not one of
 *   its own (0, 1 a command or a limit failed, 2 a file not read).
 * - detect_stack_use_after_return: a pointer to a local variable used
 *   after its function returned is a report too (off unless asked for
 *   with gcc).
 * - strict_string_checks: a string function reads its whole argument, as
 *   C says it may.
 * - print_stacktrace: where undefined behaviour happened, not only the
 *   line.
 */

const char *__asan_default_options(void);
const char *__ubsan_default_options(void);

const char *__asan_default_options(void)
{
	return "exitcode=99:detect_stack_use_after_return=1:strict_string_checks=1";
}

const char *__ubsan_default_options(void)
{
	return "exitcode=99:print_stacktrace=1";
}
