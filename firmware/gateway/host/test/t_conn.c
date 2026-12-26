// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/setup_page/page_conn.c: no connection keeps the setup page's
 * server for longer than PAGE_CONN_US. The hostile case: one that sends an
 * octet every few seconds. */

#include <string.h>

#include "check.h"
#include "modules/setup_page/page_conn.h"

#define S 1000000LL

static page_conn_t p;

int main(void)
{
	int64_t t;

	CASE("open for long and silent: its time begins with its first octet");
	CHECK(page_conn_open(&p, 54));
	CHECK(page_conn_may(&p, 54, 900 * S) && page_conn_may(&p, 54, 929 * S));

	CASE("an octet every four seconds: over after thirty");
	CHECK(page_conn_open(&p, 55));
	for (t = 100 * S; page_conn_may(&p, 55, t) && t < 1000 * S; t += 4 * S) {
	}
	CHECK(t == 132 * S && !page_conn_may(&p, 55, t + 1000 * S));

	CASE("a new connection with the same number starts anew");
	page_conn_close(&p, 55);
	CHECK(!page_conn_may(&p, 55, 200 * S));
	CHECK(page_conn_open(&p, 55) && page_conn_may(&p, 55, 200 * S));
	CHECK(page_conn_open(&p, 55) && page_conn_may(&p, 55, 300 * S));

	CASE("one too many has no place, and gets nothing");
	CHECK(page_conn_open(&p, 56) && !page_conn_open(&p, 57) && !page_conn_may(&p, 57, 300 * S));
	page_conn_close(&p, 54);
	CHECK(page_conn_open(&p, 57) && page_conn_may(&p, 57, 300 * S));

	return t_result("t_conn");
}
