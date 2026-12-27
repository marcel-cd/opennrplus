# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The PC's mbedtls for the tests that need one (t_pin, t_enrol, t_backup
# and the robustness tests with random input of the same files), for
# run.sh and fuzz/run.sh (which read this file in host/test/: their CC is
# used here, build/ is there).

# An mbedtls with these flags: there, 3 or later, and it links and starts.
# Its files carry this run's number: two runs at a time do not share them.
probe() {
	cat > "build/probe$$.c" <<'C'
#include <mbedtls/build_info.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>
#if MBEDTLS_VERSION_NUMBER < 0x03060000
#error "older than 3.6"
#endif
int main(void)
{
	mbedtls_x509_crt crt;

	mbedtls_x509_crt_init(&crt);
	return psa_crypto_init() == PSA_SUCCESS ? 0 : 1;
}
C
	# shellcheck disable=SC2086
	$CC $MBED_CFLAGS "build/probe$$.c" $MBED_LIBS -o "build/probe$$" 2>/dev/null &&
		"build/probe$$"
	found=$?
	rm -f "build/probe$$.c" "build/probe$$"
	return $found
}

# The PC's mbedtls 3.6 or later into MBED_CFLAGS and MBED_LIBS: by pkg-config, else
# where distributions and Homebrew put it (its crypto library is
# mbedcrypto in mbedtls 3, tfpsacrypto in 4). 1: none.
find_mbedtls() {
	for crypto in mbedcrypto tfpsacrypto; do
		if command -v pkg-config >/dev/null 2>&1 && pkg-config --exists mbedx509 "$crypto"; then
			MBED_CFLAGS=$(pkg-config --cflags mbedx509 "$crypto")
			MBED_LIBS=$(pkg-config --libs mbedx509 "$crypto")
			if probe; then
				return 0
			fi
		fi
	done
	for at in : /usr/include/mbedtls3:/usr/lib/mbedtls3 /usr/local/include:/usr/local/lib \
		/opt/homebrew/include:/opt/homebrew/lib /opt/local/include:/opt/local/lib; do
		inc=${at%%:*}
		lib=${at#*:}
		for crypto in mbedcrypto tfpsacrypto; do
			MBED_CFLAGS=${inc:+-I$inc}
			MBED_LIBS="${lib:+-L$lib -Wl,-rpath,$lib }-lmbedx509 -l$crypto"
			if probe; then
				return 0
			fi
		done
	done
	return 1
}
