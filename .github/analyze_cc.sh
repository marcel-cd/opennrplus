#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# gcc with its static analyzer (-fanalyzer), as the compiler of the builds
# that analyze.sh runs: called like a compiler, with a compiler's
# arguments. CC_ANALYZE: the gcc to run (default gcc).
#
# The analyzer's reports differ from one gcc to the next. Below, the ones
# that are wrong, each read in the code: one file, one kind of report, the
# versions that make it. A new one is read the same way before it gets a
# line here; a real one is fixed in the code.

gcc=${CC_ANALYZE:-gcc}
major=$("$gcc" -dumpversion | cut -d. -f1)
quiet=

for arg in "$@"; do
	case "$arg" in
	# onrp_sec_crypto_cmac(): after the loop over the whole blocks, len is
	# 16 at most, so xor_into() stops at x[15]. gcc 16 loses that over
	# the loop and reports x[16] (gcc 13 does not; 14 and 15 not tried).
	*mac/sec/crypto.c)
		[ "$major" -gt 13 ] && quiet="$quiet -Wno-analyzer-out-of-bounds"
		;;
	# head() writes h[0] and the n - 1 octets after it, then put() copies
	# those n; onrp_coap_encode_body() copies as many octets of de and le
	# as nibble() wrote, which may be none. gcc 13 calls both
	# uninitialized (gcc 16 does not).
	*src/cbor/cbor_w.c | *src/coap/coap.c)
		[ "$major" -eq 13 ] && quiet="$quiet -Wno-analyzer-use-of-uninitialized-value"
		;;
	esac
done

# shellcheck disable=SC2086 # the flags are words
exec "$gcc" -fanalyzer $quiet "$@"
