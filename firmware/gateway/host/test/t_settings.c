// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/net_config/net_config_settings.c: a gateway that runs its own
 * network counts its settings' version itself (doc/architecture.org J3,
 * C2) — new settings from the cloud are the stored version + 1, the same
 * ones change nothing, whatever version the cloud put in them. */

#include <string.h>

#include "check.h"

#include "modules/net_config/net_config.h"
#include "modules/net_config/net_config_priv.h"

/* ---- The world around the tested file ---------------------------------- */

void net_config_lock(void)
{
}

void net_config_unlock(void)
{
}

/* ---- The tests ---------------------------------------------------------- */

/* A MacConfig as it came: field 1 (the version) and a varint field 2. */
static void mac_of(net_config_mac_t *m, int version, int other)
{
	memset(m, 0, sizeof(*m));
	if (version >= 0) {
		m->pb[m->len++] = 0x08;
		m->pb[m->len++] = (uint8_t)version;
	}
	if (other >= 0) {
		m->pb[m->len++] = 0x10;
		m->pb[m->len++] = (uint8_t)other;
	}
}

int main(void)
{
	net_config_mac_t stored, mac;

	CASE("none stored and none from the cloud: nothing changes");
	memset(&stored, 0, sizeof(stored));
	mac_of(&mac, -1, -1);
	CHECK(net_config_settings_count(&stored, &mac) == 0);
	CHECK(mac.version == 0 && mac.len == 0);

	CASE("the first settings: version 1, the cloud's version replaced");
	mac_of(&mac, 5, 7);
	CHECK(net_config_settings_count(&stored, &mac) == 1);
	CHECK(mac.version == 1);
	CHECK(mac.len == 4 && memcmp(mac.pb, "\x08\x01\x10\x07", 4) == 0);
	CHECK(net_config_mac_version(&mac) == 1);
	stored = mac;

	CASE("the same settings with another version from the cloud: nothing changes");
	mac_of(&mac, 9, 7);
	CHECK(net_config_settings_count(&stored, &mac) == 0);
	CHECK(mac.version == 1 && memcmp(&mac, &stored, sizeof(mac)) == 0);

	CASE("changed settings without a version: the stored one + 1");
	mac_of(&mac, -1, 8);
	CHECK(net_config_settings_count(&stored, &mac) == 1);
	CHECK(mac.version == 2);
	CHECK(mac.len == 4 && memcmp(mac.pb, "\x08\x02\x10\x08", 4) == 0);

	CASE("octets that do not decode: refused");
	memset(&mac, 0, sizeof(mac));
	mac.pb[0] = 0x12; /* field 2, length-delimited */
	mac.pb[1] = 0x7F; /* longer than what follows */
	mac.len = 2;
	CHECK(net_config_settings_count(&stored, &mac) == -1);

	return t_result("t_settings");
}
