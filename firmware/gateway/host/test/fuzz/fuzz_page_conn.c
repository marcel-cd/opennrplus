// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/setup_page/page_conn.c with random input: connections to the
 * setup page that open, send slowly, close or never do, in any order. The
 * input: per step what happens (1), which socket (1), how much later (2,
 * in ms). */

#include <string.h>

#include "fuzz_common.h"
#include "modules/setup_page/page_conn.h"

#define FDS 6 /* more than there are places */

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct fuzz_in in = {data, size};
	page_conn_t p;
	/* What must be so, kept beside it. */
	bool open[FDS] = {false};
	int64_t first[FDS] = {0};
	int64_t now = 1000000;

	memset(&p, 0, sizeof(p));
	while (in.left > 0U) {
		uint8_t what = fuzz_u8(&in) % 3U;
		int fd = 50 + fuzz_u8(&in) % FDS, i = fd - 50;
		unsigned int n = 0;

		now += (int64_t)fuzz_u16(&in) * 1000;
		if (what == 0U) {
			open[i] = false; /* a number that is used again */
			for (int k = 0; k < FDS; k++) {
				n += open[k] ? 1U : 0U;
			}
			/* A place for it unless three others are open. */
			FUZZ_CHECK(page_conn_open(&p, fd) == (n < PAGE_CONN_MAX));
			open[i] = n < PAGE_CONN_MAX;
			first[i] = 0;
		} else if (what == 1U) {
			page_conn_close(&p, fd);
			open[i] = false;
		} else {
			bool may = page_conn_may(&p, fd, now);

			if (open[i] && first[i] == 0) {
				first[i] = now;
			}
			/* Its own, and within 30 s of its first octet: however
			 * slowly it sends, no longer. */
			FUZZ_CHECK(may == (open[i] && now - first[i] < PAGE_CONN_US));
		}
	}
	return 0;
}
