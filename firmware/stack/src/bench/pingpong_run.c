// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * pingpong run control: PHY events go to the running role (the PHY
 * backend's event thread), scheduling failures are retried from the
 * system work queue.
 */

#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

#include <onrp/phy.h>

#include "pingpong.h"
#include "pingpong_priv.h"

static void resync_handler(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(resync_work, resync_handler);

void pp_retry_later(uint32_t ms)
{
	k_work_reschedule(&resync_work, K_MSEC(ms));
}

void pp_retry_cancel(void)
{
	(void)k_work_cancel_delayable(&resync_work);
}

/* ---- Retry (system work queue) ---------------------------------------------------- */

static void resync_handler(struct k_work *work)
{
	ARG_UNUSED(work);

	uint64_t now;

	k_mutex_lock(&pp_lock, K_FOREVER);
	if (onrp_phy_time_get(pp_phy, &now) == 0) {
		switch (atomic_get(&pp_role)) {
		case PINGPONG_PING:
			pp_ping_retry(now);
			break;
		case PINGPONG_PONG:
			pp_pong_retry(now);
			break;
		case PINGPONG_FT:
			pp_ft_retry(now);
			break;
		case PINGPONG_PT:
			pp_pt_retry(now);
			break;
		default:
			break;
		}
	} else if (atomic_get(&pp_role) != PINGPONG_IDLE) {
		pp_retry_later(1000);
	}
	k_mutex_unlock(&pp_lock);
}

/* ---- PHY events (PHY event thread) ------------------------------------------------ */

void pingpong_on_phy_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt, void *user)
{
	ARG_UNUSED(user);

	if (phy != pp_phy || atomic_get(&pp_role) == PINGPONG_IDLE) {
		return;
	}

	k_mutex_lock(&pp_lock, K_FOREVER);

	enum pingpong_role r = (enum pingpong_role)atomic_get(&pp_role);

	if (r == PINGPONG_IDLE || H_SESSION(evt->handle) != (pp_session & 0xF)) {
		goto out;
	}
	if (evt->type == ONRP_PHY_EVT_RX_ERR) {
		pp_stats.rx_err++;
		goto out;
	}

	switch (r) {
	case PINGPONG_PING:
		pp_ping_on_evt(evt);
		break;
	case PINGPONG_PONG:
		pp_pong_on_evt(evt);
		break;
	case PINGPONG_FT:
		pp_ft_on_evt(evt);
		break;
	case PINGPONG_PT:
		pp_pt_on_evt(evt);
		break;
	default:
		break;
	}
out:
	k_mutex_unlock(&pp_lock);
}
