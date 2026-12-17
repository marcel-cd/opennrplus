// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   hosts_override.c
 */
#include "hosts_override.h"

#include <string.h>

#include "esp_log.h"
#include "lwip/dns.h"
#include "lwip/ip_addr.h"
#include "lwip/tcpip.h"
#include "sdkconfig.h"

static const char *TAG = "hosts";

esp_err_t hosts_override_init(void)
{
	const char *host = CONFIG_ONRP_HOSTS_OVERRIDE_HOST;
	const char *ip   = CONFIG_ONRP_HOSTS_OVERRIDE_IP;
	if (strlen(host) == 0) {
		return ESP_OK;  /* feature disabled */
	}
	if (strlen(ip) == 0) {
		ESP_LOGW(TAG,
		         "ONRP_HOSTS_OVERRIDE_HOST=\"%s\" set but IP empty — ignored",
		         host);
		return ESP_OK;
	}

	ip_addr_t addr;
	if (!ipaddr_aton(ip, &addr)) {
		ESP_LOGW(TAG, "invalid IP \"%s\" — ignored", ip);
		return ESP_OK;
	}

	/* lwIP DNS APIs need the tcpip-core lock when called from a task
	 * other than the lwip thread. */
	LOCK_TCPIP_CORE();
	err_t rc = dns_local_addhost(host, &addr);
	UNLOCK_TCPIP_CORE();

	if (rc == ERR_OK) {
		ESP_LOGI(TAG, "registered static host: %s -> %s", host, ip);
	} else {
		ESP_LOGE(TAG, "dns_local_addhost(%s) -> %d", host, (int)rc);
	}
	return ESP_OK;
}
