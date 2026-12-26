// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* stored_050 — see stored_050.h. */

#include "stored_050.h"

#include <stdio.h>
#include <string.h>

#include "nvs.h"
#include "nvs_flash.h"

#define OK(e) ((e) == ESP_OK)

static size_t content(unsigned int i, uint32_t gen, uint8_t first, size_t len, uint8_t *out)
{
	out[0] = first; /* the record's version */
	for (size_t k = 1; k < len; k++) {
		out[k] = (uint8_t)(i * 31U + gen * 7U + k * (first + 2U));
	}
	return len;
}

size_t stored_registry(unsigned int i, uint32_t gen, char key[8], uint8_t *out)
{
	const uint8_t eui64[8] = {0x12, 0x85, 0, 0, 0, 0, (uint8_t)(i >> 8), (uint8_t)i};
	const uint32_t long_rd_id = i + 1U;

	(void)snprintf(key, 8, "n%03u", i % 1000U);
	(void)content(i, gen, 1, 80, out);
	memcpy(&out[1], eui64, 8); /* the same node in every gen */
	memcpy(&out[73], &long_rd_id, 4);
	return 80;
}

size_t stored_record(unsigned int i, uint32_t gen, char key[8], uint8_t *out)
{
	(void)snprintf(key, 8, "o%04x", (i + 1U) & 0xFFFFU);
	return content(i, gen, 3, 90, out);
}

static bool put(const char *ns, const char *key, size_t len)
{
	static uint8_t b[12000];
	nvs_handle_t h;
	bool ok = OK(nvs_open(ns, NVS_READWRITE, &h));

	b[0]++; /* another content each time: NVS skips an equal one */
	ok = ok && OK(nvs_set_blob(h, key, b, len)) && OK(nvs_commit(h));
	nvs_close(h);
	return ok;
}

/* What shares the namespace "join" with the nodes. */
static const uint8_t LOG[516] = {1, 2, 3}, SK[32] = {4, 5, 6};

static bool settings(void)
{
	nvs_handle_t h;
	bool ok = OK(nvs_open("join", NVS_READWRITE, &h)) &&
		  OK(nvs_set_blob(h, "log", LOG, sizeof(LOG))) &&
		  OK(nvs_set_blob(h, "sk", SK, sizeof(SK))) && OK(nvs_set_u32(h, "chg", 77));

	nvs_close(h);
	ok = ok && OK(nvs_open("cfg", NVS_READWRITE, &h)) &&
	     OK(nvs_set_str(h, "wifi_ssid", "a network")) &&
	     OK(nvs_set_str(h, "wifi_psk", "not a passphrase"));
	nvs_close(h);
	return ok && put("radio", "mac", 392) && put("radio", "net", 42) && put("radio", "keys", 34);
}

static void fill(void)
{
	nvs_handle_t h;
	char key[8];

	(void)nvs_open("fill", NVS_READWRITE, &h);
	for (unsigned int i = 0; i < 630U; i++) {
		(void)snprintf(key, sizeof(key), "f%u", i);
		if (nvs_set_u8(h, key, 1) != ESP_OK) {
			break;
		}
	}
	nvs_close(h);
}

int stored_050(unsigned int nodes, uint32_t gen)
{
	nvs_handle_t reg, rec;
	uint8_t b[128];
	char key[8];
	bool ok = OK(nvs_flash_init()) && settings() &&
		  OK(nvs_open("join", NVS_READWRITE, &reg)) &&
		  OK(nvs_open("joinosc", NVS_READWRITE, &rec));

	for (unsigned int i = 0; ok && i < nodes; i++) {
		size_t n = stored_registry(i, gen, key, b);

		ok = OK(nvs_set_blob(reg, key, b, n)) && OK(nvs_set_u32(reg, "next", i + 2U));
		n = stored_record(i, gen, key, b);
		ok = ok && OK(nvs_set_blob(rec, key, b, n));
	}
	if (nodes == STORED_050_FULL) {
		fill();
	}
	return ok ? 0 : 1;
}

unsigned int stored_left(void)
{
	unsigned int reg = 0, rec = 0;
	nvs_handle_t h;
	uint32_t next;
	size_t len;
	char key[8];
	uint8_t b[128];
	bool has_next = false;

	if (nvs_open("join", NVS_READONLY, &h) == ESP_OK) {
		has_next = nvs_get_u32(h, "next", &next) == ESP_OK;
		for (unsigned int i = 0; i < 1000U; i++) {
			(void)stored_registry(i, 1, key, b);
			reg += nvs_get_blob(h, key, NULL, &len) == ESP_OK ? 1U : 0U;
		}
		nvs_close(h);
	}
	if (nvs_open("joinosc", NVS_READONLY, &h) == ESP_OK) {
		for (unsigned int i = 0; i < 1000U; i++) {
			(void)stored_record(i, 1, key, b);
			rec += nvs_get_blob(h, key, NULL, &len) == ESP_OK ? 1U : 0U;
		}
		nvs_close(h);
	}
	return reg == rec && has_next == (reg > 0U) ? reg : 999U;
}

bool stored_nodes_are(unsigned int nodes, uint32_t gen)
{
	nvs_handle_t reg, rec;
	bool ok = stored_left() == nodes;

	if (nodes == 0U || !ok) {
		return ok;
	}
	ok = OK(nvs_open("join", NVS_READONLY, &reg)) && OK(nvs_open("joinosc", NVS_READONLY, &rec));
	for (unsigned int i = 0; ok && i < nodes; i++) {
		uint8_t b[128], w[128];
		char key[8];
		size_t len = sizeof(b), n = stored_registry(i, gen, key, w);

		ok = OK(nvs_get_blob(reg, key, b, &len)) && len == n && memcmp(b, w, n) == 0;
		len = sizeof(b);
		n = stored_record(i, gen, key, w);
		ok = ok && OK(nvs_get_blob(rec, key, b, &len)) && len == n && memcmp(b, w, n) == 0;
	}
	return ok;
}

bool stored_settings_there(void)
{
	uint8_t b[516];
	size_t len = sizeof(b);
	uint32_t chg = 0;
	nvs_handle_t h;
	bool ok = OK(nvs_open("join", NVS_READONLY, &h)) && OK(nvs_get_blob(h, "log", b, &len)) &&
		  len == sizeof(LOG) && memcmp(b, LOG, len) == 0;

	len = sizeof(b);
	ok = ok && OK(nvs_get_blob(h, "sk", b, &len)) && len == sizeof(SK) &&
	     memcmp(b, SK, len) == 0 && OK(nvs_get_u32(h, "chg", &chg)) && chg == 77U;
	nvs_close(h);
	len = sizeof(b);
	ok = ok && OK(nvs_open("radio", NVS_READONLY, &h)) && OK(nvs_get_blob(h, "mac", b, &len)) &&
	     len == 392U;
	nvs_close(h);
	return ok;
}

bool stored_cloud(unsigned int n)
{
	/* The largest of each (config/config_table.c), a string as a blob of
	 * its size; the certificates (ECDSA P-256, about 600 octets each in
	 * PEM) with room for three times that. The roster: 20 octets and 13
	 * per joined node. */
	const struct {
		const char *ns, *key;
		size_t len;
	} all[] = {
		{"cloud", "cert_pem", 2048}, {"cloud", "chain_pem", 2048},
		{"cloud", "priv_key_pem", 512}, {"cloud", "broker_host", 65},
		{"cloud", "broker_port", 4}, {"cloud", "cert_fp", 65}, {"cloud", "cert_until", 32},
		{"cloud", "url", 128}, {"cloud", "gw_code", 17}, {"cfg", "gw_region", 33},
		{"cfg", "wifi_ssid", 33}, {"cfg", "wifi_psk", 65}, {"cfg", "mqtt_uri", 129},
		{"cfg", "mqtt_user", 65}, {"cfg", "mqtt_pass", 65}, {"radio", "net", 42},
		{"radio", "mac", 392}, {"radio", "join", 45}, {"radio", "keys", 34},
		{"radio", "phase", 76}, {"radio", "img", 32}, {"gw", "ota_why", 16},
		{"join", "log", 516}, {"update", "slots", 16}, {"update", "ctl", 12},
		{"phy", "cal_data", 1904}, {"phy", "cal_mac", 6},
		{"nvs.net80211", "sta.apinfo", 700}, {"nvs.net80211", "sta.pswd", 65},
		{"nvs.net80211", "ap.pswd", 65}, {"nvs.net80211", "sta.ssid", 36},
		{"nvs.net80211", "ap.ssid", 36}, {"fleet", "roster_dec", 1666},
		{"fleet", "dev_roster", 20 + 13 * n},
	};
	nvs_handle_t h;
	char key[8];

	if (!OK(nvs_open("nvs.net80211", NVS_READWRITE, &h))) {
		return false;
	}
	for (unsigned int i = 0; i < 40U; i++) { /* its small ones */
		(void)snprintf(key, sizeof(key), "w%u", i);
		if (nvs_set_u8(h, key, 1) != ESP_OK) {
			return false;
		}
	}
	nvs_close(h);
	for (int twice = 0; twice < 2; twice++) {
		for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++) {
			if (!put(all[i].ns, all[i].key, all[i].len)) {
				nvs_stats_t st;

				(void)nvs_get_stats("nvs", &st);
				printf("    no room for %s (%u octets), round %d: %u entries used\n",
				       all[i].key, (unsigned int)all[i].len, twice + 1,
				       (unsigned int)st.used_entries);
				return false;
			}
		}
	}
	return true;
}
