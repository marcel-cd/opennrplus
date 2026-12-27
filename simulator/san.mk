# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The checked build of the simulator, and of an app in it: the same
# sources with the compiler's AddressSanitizer and
# UndefinedBehaviorSanitizer. Memory read or written outside its bounds
# or after its time, memory never freed, and what C leaves undefined (a
# number that leaves its type, a shift too far, a misaligned pointer) end
# the run with a report on standard error and exit code 99
# (engine/src/eng_san.c). Several times slower than the program
# developers use: for the tests (engine/Makefile: check, test; an app:
# make sim SAN=1).

SAN_FLAGS := -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all
