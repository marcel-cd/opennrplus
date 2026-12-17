// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   update.c
 * @brief  See update.h.
 */
#include "update.h"
#include "update_priv.h"

esp_err_t update_init(void)
{
	int err = update_store_init();

	update_ctl_init();
	update_link_init();
	if (err == 0) update_rx_init(); /* no partition: no files taken */
	return err == 0 ? ESP_OK : ESP_FAIL;
}
