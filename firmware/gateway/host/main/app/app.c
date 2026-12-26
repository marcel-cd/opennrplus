// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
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
#include "modules/app_msgs/app_msgs.h"
#include "modules/net/net.h"
#include "modules/mqtt/mqtt.h"
#include "modules/boot_event/boot_event.h"
#include "modules/gw_diag/gw_diag.h"
#include "modules/update/update.h"
#include "modules/gw_settings/gw_settings.h"
#include "modules/gw_image/gw_image.h"
#include "modules/gw_status/gw_status.h"
#include "modules/radio_image/radio_image.h"
#include "modules/slip_bridge/slip_bridge.h"
#include "modules/mesh_relay/mesh_relay.h"
#include "modules/device_roster/device_roster.h"
#include "modules/join_server/join_server.h"
#include "modules/join_server/join_store.h"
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
		join_store_forget(); /* first: a power loss in between comes back here */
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
	ESP_ERROR_CHECK(gw_diag_init());
	(void)update_init(); /* without its partition it logs and serves no files */
	ESP_ERROR_CHECK(gw_settings_init());
	ESP_ERROR_CHECK(boot_event_init());
	ESP_ERROR_CHECK(time_sync_init());

	/* The gateway's key and fingerprint, mDNS, and — without a
	 * certificate — the hello task: it finds a cloud and asks to be
	 * added there. Subscribes to NET_UP before net_init() fires it. */
	ESP_ERROR_CHECK(hello_init());

	/* An added gateway asks its cloud where it stands: when the broker
	 * keeps failing, a minute after the start and once a day. */
	ESP_ERROR_CHECK(standing_init());

	/* The radio at the image this host carries (rule U1): at a cold start
	 * and after the host's image changed, MCUboot's serial recovery on
	 * UART2 — before the host link takes it. Blocks about 1.5 s, an
	 * upload about 20 s more. Whatever it found, the start goes on: a new
	 * host image's trial reads the outcome. */
	(void)radio_image_check();

	/* Host ↔ radio SLIP transport on UART2, independent of the IP
	 * transports. Up before net_init() so the boot-time `?M` reply lands
	 * before broker-side modules gate on NET_UP. */
	ESP_ERROR_CHECK(slip_bridge_init());

	/* The host's own update (rule U1): images from tb/<gw>/gw/image into
	 * the other OTA slot; a new image's trial (its radio check, the host
	 * link, the broker) or the report of one that went back. Logs what it
	 * could not start; the gateway runs on without. */
	(void)gw_image_init();

	/* device_roster caches the cloud's EUI-64 → device_code mapping
	 * (retained MQTT push on tb/<gw>/devices/roster). Must init BEFORE
	 * mesh_relay, which looks it up on every forwarded frame. */
	ESP_ERROR_CHECK(device_roster_init());

	/* The nodes' app messages kept for the setup page (PSRAM), fed by
	 * mesh_relay: before it. */
	ESP_ERROR_CHECK(app_msgs_init());

	/* Mesh-payload relay: SLIP tag 'M' → cloud-uplink GatewayDeviceFrame. */
	ESP_ERROR_CHECK(mesh_relay_init());

	/* slip_fleet ('F' tag) keeps the radio's fleet table (Long RD ID ↔
	 * EUI-64) in step with device_roster. */
	ESP_ERROR_CHECK(slip_fleet_init());

	/* net_config: the network the gateway runs (J3) — made at its first
	 * start, kept in NVS; what it takes of the cloud's NetworkConfig
	 * (tb/<gw>/network) goes by its role; its key changes (K2); its
	 * state to the cloud (tb/<gw>/network/state). To the radio as `!F`
	 * (Network ID, our Long RD ID, MAC keys, channel), `!K` and `!C` (the
	 * whole MAC configuration: the host's starting values with the
	 * cloud's changes on top, rule C2) on SLIP_LINK_ALIVE, `?F` and every
	 * change. Before the join server: a new network takes its own join
	 * key. */
	ESP_ERROR_CHECK(net_config_init());

	/* The join server: pledges on the CoJP endpoint, without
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
