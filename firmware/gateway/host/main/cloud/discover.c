// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   discover.c
 */
#include "discover.h"

#include <stdio.h>
#include <string.h>

#include "cloud_url.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "mdns.h"

static const char *TAG = "cloud.discover";

#define SERVICE     "_opennrplus"
#define PROTO       "_tcp"
/* How long one question waits for answers, and how many it keeps: one
 * cloud is expected; more are counted to tell the operator. */
#define QUERY_MS    3000
#define MAX_ANSWERS 4
#define ADDR_MS     1000
/* A host's IPv4 addresses that are looked at. */
#define MAX_ADDRS   8

static char s_hostname[sizeof("onrp-gw-xxxxxx")];
static bool s_failing; /* the last question could not be asked */

esp_err_t discover_init(void)
{
	uint8_t mac[6] = {0};
	esp_err_t err = esp_read_mac(mac, ESP_MAC_ETH);

	if (err == ESP_OK) {
		snprintf(s_hostname, sizeof(s_hostname), "onrp-gw-%02x%02x%02x", mac[3], mac[4],
		         mac[5]);
		err = mdns_init();
	}
	if (err == ESP_OK) {
		err = mdns_hostname_set(s_hostname);
	}
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "mDNS not started: %s", esp_err_to_name(err));
		return err;
	}
	ESP_LOGI(TAG, "this gateway's name in the LAN: %s.local", s_hostname);
	return ESP_OK;
}

const char *discover_hostname(void)
{
	return s_hostname;
}

/* One of the answer's IPv4 addresses. A host announces those of all its
 * interfaces — a container's bridge among them — and not every one is
 * reachable from here: the ones in the gateway's own network come
 * first, and `turn` picks among them (the next one after a hello that
 * found nobody). Without an address in the answer: asked for by the
 * host name of its SRV record. */
static bool ipv4_of(const mdns_result_t *r, unsigned int turn, esp_ip4_addr_t *ip)
{
	esp_netif_ip_info_t mine = {0};
	esp_ip4_addr_t list[MAX_ADDRS];
	unsigned int n = 0;

	if (r->esp_netif != NULL) {
		(void)esp_netif_get_ip_info(r->esp_netif, &mine);
	}
	for (int others = 0; others < 2; others++) {
		for (const mdns_ip_addr_t *a = r->addr; a != NULL && n < MAX_ADDRS; a = a->next) {
			const esp_ip4_addr_t *v4 = &a->addr.u_addr.ip4;

			if (a->addr.type == ESP_IPADDR_TYPE_V4 &&
			    (((v4->addr ^ mine.ip.addr) & mine.netmask.addr) != 0U) == (others != 0)) {
				list[n++] = *v4;
			}
		}
	}
	if (n > 0U) {
		*ip = list[turn % n];
		return true;
	}
	return r->hostname != NULL && mdns_query_a(r->hostname, ADDR_MS, ip) == ESP_OK;
}

/* The TXT entry `path` ("/api"); without one, the API's usual path. */
static const char *path_of(const mdns_result_t *r)
{
	for (size_t i = 0; i < r->txt_count; i++) {
		const mdns_txt_item_t *t = &r->txt[i];

		if (t->key != NULL && strcmp(t->key, "path") == 0 && t->value != NULL &&
		    t->value[0] == '/') {
			return t->value;
		}
	}
	return "/api";
}

esp_err_t discover_cloud(char *url, size_t cap, unsigned int turn)
{
	mdns_result_t *answers = NULL;
	esp_err_t err = mdns_query_ptr(SERVICE, PROTO, QUERY_MS, MAX_ANSWERS, &answers);
	unsigned int clouds = 0;

	if (err != ESP_OK) {
		if (!s_failing) { /* once, not at every try */
			ESP_LOGW(TAG, "asking the LAN for a cloud: %s", esp_err_to_name(err));
		}
		s_failing = true;
		return err;
	}
	s_failing = false;
	url[0] = '\0';
	for (const mdns_result_t *r = answers; r != NULL; r = r->next) {
		char typed[CLOUD_URL_MAX];
		esp_ip4_addr_t ip;

		/* An answer over IPv6 names the same cloud once more. */
		if (r->ip_protocol != MDNS_IP_PROTOCOL_V4 || r->port == 0 ||
		    !ipv4_of(r, turn, &ip)) {
			continue;
		}
		clouds++;
		if (url[0] != '\0') {
			continue; /* the first is taken, the others counted */
		}

		int n = snprintf(typed, sizeof(typed), "http://" IPSTR ":%u%s", IP2STR(&ip),
		                 (unsigned int)r->port, path_of(r));

		if (n < 0 || (size_t)n >= sizeof(typed) ||
		    cloud_url_normalise(typed, url, cap) != ESP_OK) {
			url[0] = '\0';
			ESP_LOGW(TAG, "a cloud at " IPSTR " announces a path this gateway cannot use",
			         IP2STR(&ip));
			clouds--;
		}
	}
	mdns_query_results_free(answers);
	if (url[0] == '\0') {
		return ESP_ERR_NOT_FOUND;
	}
	if (clouds > 1U) {
		ESP_LOGW(TAG, "%u clouds answered in this network: taking the first, %s", clouds,
		         url);
	}
	return ESP_OK;
}
