# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# t_store, t_store_back and t_store_both, for run.sh (which reads this file: its CC, its
# counts, skip() and the sanitizers of san.sh are used here):
# modules/join_server/join_store*.c on ESP-IDF's own NVS, built for the PC,
# and a flash in memory.

CXX=${CXX:-c++}
IDF=${IDF_PATH:-}/components

# ESP-IDF's headers in front of this folder's stand-ins; its NVS built the
# way its own tests on the PC build it (LINUX_TARGET).
NVS_INC="-I. -Istub/nvs -I$IDF/nvs_flash/include -I$IDF/nvs_flash/src"
NVS_INC="$NVS_INC -I$IDF/nvs_flash/private_include -I$IDF/esp_partition/include"
NVS_INC="$NVS_INC -I$IDF/esp_blockdev/include -I$IDF/esp_common/include -Istub -I../main"
NVS_SRC="api item_hash_list page pagemanager storage handle_simple handle_locked partition"
NVS_SRC="$NVS_SRC partition_lookup partition_manager types platform"

# The sanitizers (san.sh) here: where a program of $CC linked by $CXX, as
# these tests are, starts with them. ESP-IDF's own code gets
# AddressSanitizer only: a fault in its memory is most often ours (a wrong
# length, a handle used after its close) and fails the test; what its own
# arithmetic leaves undefined is ESP-IDF's to fix, and no failure of
# these tests.
STORE_SAN=$SAN_FLAGS
if [ -n "$STORE_SAN" ] && command -v "$CXX" >/dev/null 2>&1 && ! san_works "$CC" "$CXX"; then
	san_none "$CXX does not link $CC's" "t_store, t_store_back, t_store_both run"
	STORE_SAN=""
fi
NVS_SAN=${STORE_SAN:+-g -fno-omit-frame-pointer -fsanitize=address}

build_store() (
	set -e
	mkdir -p build/nvs
	for f in $NVS_SRC; do
		# shellcheck disable=SC2086
		$CXX -std=gnu++17 -fno-exceptions -fno-rtti -ffunction-sections -O1 -w \
			-DLINUX_TARGET=1 $NVS_SAN \
			-include stub/nvs/esp_err_flash.h $NVS_INC \
			-c "$IDF/nvs_flash/src/nvs_$f.cpp" -o "build/nvs/$f.o"
	done
	for f in t_store.c t_store_back.c t_store_both.c stored_050.c flash_sim.c \
		../main/modules/join_server/join_store.c \
		../main/modules/join_server/join_store_part.c \
		../main/modules/join_server/join_store_merge.c \
		../main/modules/join_server/join_store_both.c \
		../main/modules/join_server/join_store_move.c; do
		# shellcheck disable=SC2086
		$CC -std=gnu11 -Wall -Wextra -Werror -Wno-unused-parameter \
			-include stub/compat.h ${TEST_LOG:+-DTEST_LOG} $STORE_SAN $NVS_INC \
			-c "$f" -o "build/nvs/$(basename "$f" .c)_c.o"
	done
	# What is not used goes: the encryption, which it leaves out on a PC.
	mkdir -p build/nvs/main
	mv build/nvs/t_store_c.o build/nvs/t_store_back_c.o build/nvs/t_store_both_c.o build/nvs/main/
	for t in t_store t_store_back t_store_both; do
		# shellcheck disable=SC2086 # the flags are words
		$CXX $STORE_SAN -Wl,--gc-sections build/nvs/*.o "build/nvs/main/${t}_c.o" -o "build/$t"
	done
)

if [ ! -f "$IDF/nvs_flash/src/nvs_api.cpp" ]; then
	skip t_store "no ESP-IDF at IDF_PATH (make host-test sets it)"
	skip t_store_back "no ESP-IDF at IDF_PATH (make host-test sets it)"
	skip t_store_both "no ESP-IDF at IDF_PATH (make host-test sets it)"
elif ! command -v "$CXX" >/dev/null 2>&1; then
	skip t_store "no C++ compiler"
	skip t_store_back "no C++ compiler"
	skip t_store_both "no C++ compiler"
else
	run=$((run + 3))
	set +e
	build_store
	made=$?
	set -e
	if [ "$made" -ne 0 ]; then
		echo "t_store, t_store_back, t_store_both: do not build"
		failed=$((failed + 3))
	else
		(cd build && ./t_store) || failed=$((failed + 1))
		(cd build && ./t_store_back) || failed=$((failed + 1))
		(cd build && ./t_store_both) || failed=$((failed + 1))
	fi
fi
