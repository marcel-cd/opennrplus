// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The MAC core's environment on Zephyr (struct onrp_mac_env): clock,
 * timer, randomness, logs and indications. Called by the core with
 * p->lock held.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/printk.h>

#if defined(CONFIG_ENTROPY_DEVICE_RANDOM_GENERATOR) || defined(CONFIG_TIMER_RANDOM_GENERATOR) ||    \
	defined(CONFIG_XOSHIRO_RANDOM_GENERATOR)
#include <zephyr/random/random.h>
#define ENV_SYS_RAND 1
#elif defined(CONFIG_PSA_CRYPTO_CLIENT) || defined(CONFIG_MBEDTLS_PSA_CRYPTO_C)
#include <psa/crypto.h>
#define ENV_PSA_RAND 1
#else
#error "CONFIG_ONRP_MAC_ZEPHYR needs randomness: an entropy driver or PSA Crypto"
#endif

#include <onrp/mac/zephyr.h>

#include "mac_zephyr_priv.h"

LOG_MODULE_REGISTER(onrp_mac, CONFIG_ONRP_MAC_LOG_LEVEL);

/* How late an input may run after the time it stands for: PHY events
 * pass the backend's thread, timers the work queue (impl.; the same
 * margin the ping-pong tool's default lead leaves). It also covers the
 * error of now() (mac_zephyr_clock.c). */
#define ENV_MARGIN_TICKS ((uint32_t)ONRP_PHY_US_TO_TICKS(2000))

static uint64_t env_now(void *ctx)
{
	return mac_zephyr_now(ctx);
}

static void env_timer_start(void *ctx, uint64_t at)
{
	struct onrp_mac_zephyr_port *p = ctx;
	uint64_t now = env_now(ctx);
	uint64_t d = at > now ? at - now : 0;

	p->timer_armed = true;
	(void)k_work_reschedule_for_queue(p->wq, &p->timer, K_USEC(ONRP_PHY_TICKS_TO_US(d)));
}

static void env_timer_stop(void *ctx)
{
	struct onrp_mac_zephyr_port *p = ctx;

	p->timer_armed = false;
	(void)k_work_cancel_delayable(&p->timer);
}

static uint32_t env_random(void *ctx)
{
	uint32_t v = 0;

	ARG_UNUSED(ctx);
#if defined(ENV_SYS_RAND)
	sys_rand_get(&v, sizeof(v));
#else
	if (psa_generate_random((uint8_t *)&v, sizeof(v)) != PSA_SUCCESS) {
		/* Not fatal for a Short RD ID: a collision is detected and
		 * the ID regenerated (TS 103 636-4 4.2.3.3). */
		v = k_cycle_get_32();
	}
#endif
	return v;
}

static void env_log(void *ctx, enum onrp_mac_log_level lvl, const char *fmt, va_list ap)
{
	ARG_UNUSED(ctx);

	if (!IS_ENABLED(CONFIG_LOG)) {
		return;
	}

	char line[128];

	vsnprintk(line, sizeof(line), fmt, ap);
	switch (lvl) {
	case ONRP_MAC_LOG_ERR:
		LOG_ERR("%s", line);
		break;
	case ONRP_MAC_LOG_WRN:
		LOG_WRN("%s", line);
		break;
	case ONRP_MAC_LOG_INF:
		LOG_INF("%s", line);
		break;
	default:
		LOG_DBG("%s", line);
		break;
	}
}

static void env_indicate(void *ctx, const struct onrp_mac_ind *ind)
{
	struct onrp_mac_zephyr_port *p = ctx;

	if (p->indicate != NULL) {
		p->indicate(p, ind, p->user);
	}
}

void mac_zephyr_env_fill(struct onrp_mac_zephyr_port *p, struct onrp_phy *phy)
{
	p->env = (struct onrp_mac_env){
		.phy = phy,
		.ctx = p,
		.now = env_now,
		.timer_start = env_timer_start,
		.timer_stop = env_timer_stop,
		.random = env_random,
		.log = env_log,
		.indicate = env_indicate,
		.margin = ENV_MARGIN_TICKS,
		/* The settings file's (plan 4.10), checked when building
		 * (src/conf/conf_check.c). */
		.fixed = {
			.mcs = CONFIG_ONRP_NET_MCS,
			.part_len = CONFIG_ONRP_NET_PART_LEN,
			.door = CONFIG_ONRP_NET_DOOR,
			.security = CONFIG_ONRP_NET_SECURITY,
		},
	};
}
