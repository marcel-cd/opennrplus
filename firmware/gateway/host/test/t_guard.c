// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/setup_page/page_guard.c: which requests the setup page
 * answers. The hostile ones: a web site whose name points to the
 * gateway's address, a form on another site, a request without a Host. */

#include "check.h"
#include "modules/setup_page/page_guard.h"

#define IP   "192.168.1.59"
#define NAME "onrp-gw-1a2b3c"

static bool host(const char *h)
{
	return page_guard_host(h, IP, NAME);
}

int main(void)
{
	CASE("its address, its name, with .local, with the port, in any case: answered");
	CHECK(host(IP) && host(IP ":80"));
	CHECK(host(NAME) && host(NAME ":80") && host(NAME ".local") && host(NAME ".local:80"));
	CHECK(host("ONRP-GW-1A2B3C.Local") && host("Onrp-Gw-1a2b3c"));

	CASE("no Host, an empty one: refused");
	CHECK(!host(NULL) && !host("") && !host(":80") && !host(".local") && !host(".local:80"));

	CASE("a web site's name that points to the gateway's address: refused");
	CHECK(!host("evil.example") && !host("evil.example:80"));
	CASE("... that begins or ends like the gateway's: refused");
	CHECK(!host(IP ".evil.example") && !host("evil." IP));
	CHECK(!host(NAME ".evil.example") && !host(NAME ".local.evil.example"));
	CHECK(!host("evil" NAME) && !host("evil." NAME ".local") && !host("x." IP ":80"));
	CASE("... with something a URL parser may read in another way: refused");
	CHECK(!host(IP "@evil.example") && !host("evil.example#" IP) && !host(IP "/") &&
	      !host(" " IP) && !host(IP " ") && !host(NAME ".local."));

	CASE("another port, another device's address, a part of the own: refused");
	CHECK(!host(IP ":8080") && !host(IP ":") && !host(IP ":80:80") && !host(IP ".local"));
	CHECK(!host("192.168.1.5") && !host("192.168.1.590") && !host("localhost"));
	CHECK(!host("onrp-gw-1a2b3") && !host("onrp-gw-ffffff.local"));

	CASE("an IPv6 address in brackets");
	CHECK(page_guard_host("[fd00::1]", "[FD00::1]", NAME));
	CHECK(page_guard_host("[fd00::1]:80", "[FD00::1]", NAME));
	CHECK(!page_guard_host("fd00::1", "[FD00::1]", NAME));

	CASE("the own address or name not known yet: matches nothing, not even nothing");
	CHECK(!page_guard_host("", "", "") && !page_guard_host(".local", "", ""));
	CHECK(!page_guard_host(IP, "", NAME) && !page_guard_host(NAME, IP, ""));
	CHECK(!page_guard_host(IP, NULL, NULL));

	CASE("a form of this page: its Origin is the address the page was asked at");
	CHECK(page_guard_origin("http://" IP, IP) && page_guard_origin("http://" NAME, NAME));
	CASE("no Origin: no browser's form of another site");
	CHECK(page_guard_origin(NULL, IP));
	CASE("a form of another site, of a page without an address, of an https page: refused");
	CHECK(!page_guard_origin("http://evil.example", IP));
	CHECK(!page_guard_origin("http://" IP ".evil.example", IP));
	CHECK(!page_guard_origin("null", IP) && !page_guard_origin("", IP));
	CHECK(!page_guard_origin("https://" IP, IP) && !page_guard_origin(IP, IP));
	CHECK(!page_guard_origin("http://" IP ":8080", IP) && !page_guard_origin("http://", ""));
	CHECK(!page_guard_origin("http://" IP, NULL));

	return t_result("t_guard");
}
