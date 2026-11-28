// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Control calls to the modem (init, configure, activate, deactivate,
 * deinit, radio config, time, capability, bands, latency): one at a
 * time, the caller blocks until the modem's answer event arrives.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <nrf_modem_dect_phy.h>

#include <onrp/phy.h>

#include "nrf91_priv.h"

LOG_MODULE_DECLARE(onrp_phy, CONFIG_ONRP_PHY_LOG_LEVEL);

#define CTRL_TIMEOUT              K_SECONDS(5)

static K_MUTEX_DEFINE(ctrl_lock);
static K_SEM_DEFINE(ctrl_sem, 0, 1);
static volatile int ctrl_wait_id = -1;
static volatile int ctrl_err;
static volatile uint64_t ctrl_time;

void nrf91_ctrl_begin(enum nrf_modem_dect_phy_event_id id)
{
	k_mutex_lock(&ctrl_lock, K_FOREVER);
	k_sem_reset(&ctrl_sem);
	ctrl_err = 0;
	ctrl_wait_id = id;
}

/* call_ret: return value of the nrf_modem_dect_phy_* call. */
int nrf91_ctrl_end(int call_ret, const char *what)
{
	int ret = call_ret;

	if (ret != 0) {
		LOG_ERR("%s: request failed (%d)", what, ret);
	} else if (k_sem_take(&ctrl_sem, CTRL_TIMEOUT) != 0) {
		LOG_ERR("%s: no answer from the modem", what);
		ret = -ETIMEDOUT;
	} else if (ctrl_err != 0) {
		LOG_ERR("%s: %s (0x%x)", what, onrp_phy_err_str(ctrl_err), ctrl_err);
		ret = -EIO;
	}
	ctrl_wait_id = -1;
	k_mutex_unlock(&ctrl_lock);
	return ret;
}

/* ISR context. */
void nrf91_ctrl_done(enum nrf_modem_dect_phy_event_id id, int err, uint64_t time)
{
	if (ctrl_wait_id == (int)id) {
		ctrl_err = err;
		ctrl_time = time;
		k_sem_give(&ctrl_sem);
	}
}

uint64_t nrf91_ctrl_time(void)
{
	return ctrl_time;
}
