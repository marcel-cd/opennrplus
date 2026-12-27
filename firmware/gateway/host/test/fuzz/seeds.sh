#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The seed inputs of the robustness tests with random input written anew
# into corpus/<target>/seed-* (README.org): after a format changed. Needs a
# C compiler and the PC's mbedtls (the backup file is sealed here).

set -eu

cd "$(dirname "$0")/.."
mkdir -p build

CC=${CC:-cc}
. ./find_mbedtls.sh
if ! find_mbedtls; then
	echo "seeds: no mbedtls 3.6 or later on this PC (pkg-config mbedcrypto, or its usual places)"
	exit 1
fi
M=../main/modules
# shellcheck disable=SC2086 # the flags are words
$CC -std=gnu11 -Wall -Wextra -Werror -include stub/compat.h $MBED_CFLAGS -Ifuzz -I../main \
	fuzz/seeds.c fuzz/seeds_msgs.c $M/backup/backup_codec.c $M/backup/backup_crypt.c \
	$M/radio_image/smp_frame.c $M/radio_image/smp_cbor.c $M/update/update_file.c \
	$MBED_LIBS -o build/seeds
(cd fuzz && ../build/seeds)
echo "seeds: $(find fuzz/corpus -name 'seed-*' | wc -l | tr -d ' ') files in host/test/fuzz/corpus"
