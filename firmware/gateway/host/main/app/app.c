// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   app.c
 * @brief  Composition root — wires up the bus + modules.
 */
#include "app.h"

#include "bus/tybus.h"
#include "config/config.h"
#include "dev_shell.h"
#include "hosts_override/hosts_override.h"
#include "time_sync/time_sync.h"
#include "cloud/hello.h"
#include "cloud/standing.h"
#include "modules/net/net.h"
#include "modules/mqtt/mqtt.h"
#include "modules/boot_event/boot_event.h"
#include "modules/gw_diag/gw_diag.h"
#include "modules/update/update.h"
#include "modules/gw_settings/gw_settings.h"
#include "modules/gw_status/gw_status.h"
#include "modules/slip_bridge/slip_bridge.h"
#include "modules/mesh_relay/mesh_relay.h"
#include "modules/device_roster/device_roster.h"
#include "modules/join_server/join_server.h"
#include "modules/net_config/net_config.h"
#include "modules/setup_page/setup_page.h"
#include "modules/slip_fleet/slip_fleet.h"

#include "esp_err.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "nvs_flash.h"

static const char *TAG = "app";

static esp_err_t net_stack_init(void)
{
	esp_err_t err = nvs_flash_init();
	if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
		ESP_ERROR_CHECK(nvs_flash_erase());
		err = nvs_flash_init();
	}
	ESP_ERROR_CHECK(err);

	ESP_ERROR_CHECK(esp_netif_init());
	ESP_ERROR_CHECK(esp_event_loop_create_default());
	return ESP_OK;
}

esp_err_t app_init(void)
{
	ESP_LOGI(TAG, "OpenNR+ gateway host booting");

	/* Shared platform init: NVS, lwIP netif, default event loop. */
	ESP_ERROR_CHECK(net_stack_init());

	/* Static hostname → IP overrides (lwIP hosts list). Needs lwIP up
	 * but no connectivity. */
	ESP_ERROR_CHECK(hosts_override_init());

	/* Event bus + scheduler task. */
	if (tyBusInit() != 0) {
		ESP_LOGE(TAG, "tyBusInit failed");
		return ESP_FAIL;
	}

	/* Config registry — before any module that reads persisted settings. */
	ESP_ERROR_CHECK(config_init());

	/* Modules — each subscribes to the bus with its own state table.
	 * Runtime coupling happens via events:
	 *   net       publishes NET_UP/DOWN
	 *   mqtt      subscribes to NET_*, publishes BROKER_CONNECTED/DISCONNECTED/
 *             CONNECT_FAILED
	 *   gw_status subscribes to BROKER_*, publishes GatewayStatusUplink */
	ESP_ERROR_CHECK(mqtt_init());
	ESP_ERROR_CHECK(gw_status_init());
	ESP_ERROR_CHECK(gw_diag_init()); /* plan 6.2 */
	(void)update_init(); /* plan 7.1c: without its partition it logs and serves no files */
	ESP_ERROR_CHECK(gw_settings_init()); /* plan 4.10b */
	ESP_ERROR_CHECK(boot_event_init());
	ESP_ERROR_CHECK(time_sync_init());

	/* The gateway's key and fingerprint, mDNS, and — without a
	 * certificate — the hello task: it finds a cloud and asks to be
	 * added there. Subscribes to NET_UP before net_init() fires it. */
	ESP_ERROR_CHECK(hello_init());

	/* An added gateway asks its cloud where it stands: when the broker
	 * keeps failing, a minute after the start and once a day. */
	ESP_ERROR_CHECK(standing_init());

	/* Host ↔ radio SLIP transport on UART2, independent of the IP
	 * transports. Up before net_init() so the boot-time `?M` reply lands
	 * before broker-side modules gate on NET_UP. */
	ESP_ERROR_CHECK(slip_bridge_init());

	/* device_roster caches the cloud's EUI-64 → device_code mapping
	 * (retained MQTT push on tb/<gw>/devices/roster). Must init BEFORE
	 * mesh_relay, which looks it up on every forwarded frame. */
	ESP_ERROR_CHECK(device_roster_init());

	/* Mesh-payload relay: SLIP tag 'M' → cloud-uplink GatewayDeviceFrame. */
	ESP_ERROR_CHECK(mesh_relay_init());

	/* slip_fleet ('F' tag) keeps the radio's fleet table (Long RD ID ↔
	 * EUI-64) in step with device_roster. */
	ESP_ERROR_CHECK(slip_fleet_init());

	/* net_config: the cloud's NetworkConfig (tb/<gw>/network) in NVS, to
	 * the radio as `!F` (Network ID, our Long RD ID, MAC keys, channel)
	 * and `!C` (the whole MAC configuration: the host's starting values
	 * with the cloud's changes on top, rule C2) on SLIP_LINK_ALIVE, `?F`
	 * and every change. The dev shell `radio-net set` sets the network
	 * part by hand. */
	ESP_ERROR_CHECK(net_config_init());

	/* The join server (plan 2.5): pledges on the CoJP endpoint, without
	 * the cloud. After slip_bridge, device_roster and net_config. */
	ESP_ERROR_CHECK(join_server_init());

	/* The setup page: opened by the gateway's button, held (the join
	 * server's BUTTON_EVENT_HELD). */
	ESP_ERROR_CHECK(setup_page_init());

	ESP_ERROR_CHECK(net_init());   /* last: starts transport(s); fires events. */

	/* dev_shell — no-op unless CONFIG_ONRP_DEV_SHELL is set. */
	ESP_ERROR_CHECK(dev_shell_init());

	ESP_LOGI(TAG, "app_init complete");
	return ESP_OK;
}
