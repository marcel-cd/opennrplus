// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Power states (OFF -> DEACTIVATED -> ON and back) and the power
 * profile, which is the modem's radio mode (nrf91_radio_mode()): modem
 * library up/down, PHY init/configure/deinit, activate, deactivate,
 * radio config.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <modem/nrf_modem_lib.h>
#include <nrf_modem_dect_phy.h>

#include <onrp/phy.h>

#include "nrf91_priv.h"

LOG_MODULE_DECLARE(onrp_phy, CONFIG_ONRP_PHY_LOG_LEVEL);

/* HARQ soft buffer release time; the modem's maximum (µs). */
#define HARQ_RX_EXPIRY_US         5000000

/* Serialises power transitions (each one is several control calls). */
static K_MUTEX_DEFINE(power_lock);

/* ---- Power steps --------------------------------------------------------- */

/* OFF -> DEACTIVATED: modem library up, PHY initialised and configured. */
static int modem_up(void)
{
	int err = nrf_modem_lib_init();

	if (err < 0) {
		LOG_ERR("modem library init failed (%d)", err);
		return err;
	}
	if (err > 0) {
		LOG_WRN("modem library init: modem firmware update result %d", err);
	}

	err = nrf_modem_dect_phy_event_handler_set(nrf91_evt_handler);
	if (err) {
		LOG_ERR("event handler (%d)", err);
		return err;
	}

	nrf91_ctrl_begin(NRF_MODEM_DECT_PHY_EVT_INIT);
	err = nrf91_ctrl_end(nrf_modem_dect_phy_init(), "init");
	if (err) {
		LOG_ERR("is the DECT NR+ PHY modem firmware (mfw-nr+-phy) flashed?");
		return err;
	}

	const struct nrf_modem_dect_phy_config_params params = {
		.band_group_index = nrf91_phy.band_group,
		.harq_rx_process_count = CONFIG_ONRP_PHY_NRF91_HARQ_RX_PROCESSES,
		.harq_rx_expiry_time_us = HARQ_RX_EXPIRY_US,
	};

	nrf91_ctrl_begin(NRF_MODEM_DECT_PHY_EVT_CONFIGURE);
	err = nrf91_ctrl_end(nrf_modem_dect_phy_configure(&params), "configure");
	if (err) {
		return err;
	}

	/* Capabilities, bands and latency info: bands and latency are only
	 * served while deactivated, i.e. here, before activate. None is
	 * fatal: callers fall back to defaults and their own margins.
	 */
	nrf91_caps_read();
	nrf91_harq_delay_from_caps();
	nrf91_latency_read();
	return 0;
}

/* DEACTIVATED -> ON */
static int radio_activate(void)
{
	nrf91_ctrl_begin(NRF_MODEM_DECT_PHY_EVT_ACTIVATE);
	return nrf91_ctrl_end(
		nrf_modem_dect_phy_activate(nrf91_radio_mode(nrf91_phy.profile)),
		"activate");
}

/* ON -> DEACTIVATED. Cancels every operation. */
static int radio_deactivate(void)
{
	nrf91_ctrl_begin(NRF_MODEM_DECT_PHY_EVT_DEACTIVATE);
	return nrf91_ctrl_end(nrf_modem_dect_phy_deactivate(), "deactivate");
}

/* DEACTIVATED -> OFF */
static int modem_down(void)
{
	nrf91_ctrl_begin(NRF_MODEM_DECT_PHY_EVT_DEINIT);

	int err = nrf91_ctrl_end(nrf_modem_dect_phy_deinit(), "deinit");

	if (err) {
		return err;
	}
	err = nrf_modem_lib_shutdown();
	if (err) {
		LOG_ERR("modem library shutdown failed (%d)", err);
	}
	return err;
}

/* power_lock held */
static int power_step_to(enum onrp_phy_power target)
{
	struct nrf91_phy *phy = &nrf91_phy;

	while (phy->power != target) {
		enum onrp_phy_power next;
		int err;

		if (target < phy->power) {
			/* up */
			if (phy->power == ONRP_PHY_POWER_OFF) {
				err = modem_up();
				next = ONRP_PHY_POWER_DEACTIVATED;
			} else {
				err = radio_activate();
				next = ONRP_PHY_POWER_ON;
			}
		} else {
			/* down: refuse new operations first */
			phy->ready = false;
			if (phy->power == ONRP_PHY_POWER_ON) {
				err = radio_deactivate();
				next = ONRP_PHY_POWER_DEACTIVATED;
			} else {
				err = modem_down();
				next = ONRP_PHY_POWER_OFF;
			}
		}
		if (err) {
			phy->ready = phy->power == ONRP_PHY_POWER_ON;
			return err;
		}
		phy->power = next;
	}
	phy->ready = phy->power == ONRP_PHY_POWER_ON;
	return 0;
}

int nrf91_power_to(enum onrp_phy_power target)
{
	k_mutex_lock(&power_lock, K_FOREVER);

	int err = power_step_to(target);

	k_mutex_unlock(&power_lock);
	return err;
}

/* ---- Operations ------------------------------------------------------------- */

int nrf91_op_power_set(struct onrp_phy *inst, enum onrp_phy_power p)
{
	ARG_UNUSED(inst);
	if (!nrf91_phy.inited) {
		return -EAGAIN;
	}
	if (p > ONRP_PHY_POWER_OFF) {
		return -EINVAL;
	}

	k_mutex_lock(&power_lock, K_FOREVER);

	enum onrp_phy_power from = nrf91_phy.power;
	int err = power_step_to(p);

	k_mutex_unlock(&power_lock);

	if (err == 0 && from != p) {
		LOG_INF("DECT PHY %s -> %s", onrp_phy_power_str(from), onrp_phy_power_str(p));
	}
	return err;
}

enum onrp_phy_power nrf91_op_power(const struct onrp_phy *inst)
{
	ARG_UNUSED(inst);
	return nrf91_phy.power;
}

int nrf91_op_profile_set(struct onrp_phy *inst, enum onrp_phy_profile p)
{
	ARG_UNUSED(inst);
	if (!nrf91_phy.inited) {
		return -EAGAIN;
	}
	if (p >= ONRP_PHY_PROFILE_COUNT) {
		return -EINVAL;
	}

	int err = 0;

	k_mutex_lock(&power_lock, K_FOREVER);
	if (p != nrf91_phy.profile && nrf91_phy.power == ONRP_PHY_POWER_ON) {
		const struct nrf_modem_dect_phy_radio_config_params params = {
			.start_time = 0,
			.handle = NRF91_HANDLE_RADIO_CONFIG,
			.radio_mode = nrf91_radio_mode(p),
		};

		nrf91_ctrl_begin(NRF_MODEM_DECT_PHY_EVT_RADIO_CONFIG);
		err = nrf91_ctrl_end(nrf_modem_dect_phy_radio_config(&params), "radio config");
	}
	/* Radio off: takes effect at the next activation. */
	if (err == 0) {
		nrf91_phy.profile = p;
	}
	k_mutex_unlock(&power_lock);
	return err;
}
