// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The flash partition "nodes" (partitions_4mb.csv). An update brings the
 * firmware's image only, so a gateway in the field keeps the partition
 * table it was made with: without the line for "nodes", but with nothing
 * in that place. There it is registered at run time; the flash and its
 * content are the same either way.
 */

#include <string.h>

#include "esp_log.h"
#include "esp_partition.h"
#include "nvs_flash.h"

#include "join_store.h"
#include "join_store_priv.h"

static const char *TAG = "join_store";

/* As in partitions_4mb.csv: from the end of phy_init up to ota_0. */
#define PLACE 0x12000U
#define SIZE  0xe000U

static bool there(void)
{
	esp_err_t err;

	if (esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS,
				     JOIN_STORE_NODES) != NULL) {
		return true;
	}
	/* Refused when a partition of the table lies there. */
	err = esp_partition_register_external(NULL, PLACE, SIZE, JOIN_STORE_NODES,
					      ESP_PARTITION_TYPE_DATA,
					      ESP_PARTITION_SUBTYPE_DATA_NVS, NULL);
	if (err != ESP_OK) {
		ESP_LOGW(TAG, "no place for the partition \"" JOIN_STORE_NODES "\": %s",
			 esp_err_to_name(err));
	}
	return err == ESP_OK;
}

/* Encrypted as "nvs" is (sdkconfig.defaults.release), with the same keys:
 * nvs_flash_init() made them at the gateway's first start. */
static esp_err_t init(void)
{
#ifdef CONFIG_NVS_ENCRYPTION
	nvs_sec_cfg_t cfg = {0};
	esp_err_t err = nvs_flash_read_security_cfg_v2(nvs_flash_get_default_security_scheme(),
						       &cfg);

	err = err == ESP_OK ? nvs_flash_secure_init_partition(JOIN_STORE_NODES, &cfg) : err;
	memset(&cfg, 0, sizeof(cfg));
	return err;
#else
	return nvs_flash_init_partition(JOIN_STORE_NODES);
#endif
}

esp_err_t join_store_part_open(void)
{
	return there() ? init() : ESP_ERR_NOT_SUPPORTED;
}

esp_err_t join_store_part_wipe(void)
{
	esp_err_t err = nvs_flash_erase_partition(JOIN_STORE_NODES);

	return err == ESP_OK ? init() : err;
}

void join_store_forget(void)
{
	if (there()) {
		esp_err_t err = nvs_flash_erase_partition(JOIN_STORE_NODES);

		ESP_LOGW(TAG, "the nodes are erased with the gateway's settings: %s",
			 esp_err_to_name(err));
	}
}
