// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * report — see report.h. The timer and the link start a report on the
 * system work queue; an app with a reader reads and sends on its own
 * thread (the BME688 takes ~0.2 s), else the uptime goes from here.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#include <pb_encode.h>

#include <onrp/cvg/ep.h>

#include "events.h"
#include "node_data.h"
#include "node_mac.h"
#include "report.h"

LOG_MODULE_REGISTER(report, CONFIG_APP_LOG_LEVEL);

/* No interval in the Join Response: the settings file's (plan 4.10). */
#define DEFAULT_INTERVAL_S ((uint32_t)CONFIG_ONRP_APP_REPORT_INTERVAL_S)

static void (*reader)(void);
/* A report owed: none since the boot or the join, or the last not sent. */
static atomic_t owed = ATOMIC_INIT(1);

uint32_t report_interval_s(void)
{
	uint32_t s = node_mac_report_interval_s();

	return s != 0U ? s : DEFAULT_INTERVAL_S;
}

static void due(struct k_work *w)
{
	onrp_mesh_OnrpSensorReport r = onrp_mesh_OnrpSensorReport_init_zero;

	ARG_UNUSED(w);
	if (!node_mac_member()) {
		return;
	}
	if (reader != NULL) {
		reader();
	} else {
		(void)report_send(&r);
	}
}

static K_WORK_DEFINE(due_work, due);

static void on_tick(struct k_timer *t)
{
	ARG_UNUSED(t);
	(void)k_work_submit(&due_work);
}

K_TIMER_DEFINE(report_timer, on_tick, NULL);

static void restart_timer(void)
{
	k_timer_start(&report_timer, K_SECONDS(report_interval_s()),
		      K_SECONDS(report_interval_s()));
}

int report_send(onrp_mesh_OnrpSensorReport *r)
{
	static onrp_mesh_Envelope env;
	uint8_t buf[onrp_mesh_OnrpSensorReport_size + 16];
	pb_ostream_t out = pb_ostream_from_buffer(buf, sizeof(buf));
	int err;

	memset(&env, 0, sizeof(env));
	env.which_payload = onrp_mesh_Envelope_onrp_sensor_report_tag;
	r->uptime_s = (uint32_t)(k_uptime_get() / 1000);
	env.payload.onrp_sensor_report = *r;
	err = pb_encode(&out, onrp_mesh_Envelope_fields, &env) ? 0 : -ENOBUFS;
	if (err == 0) {
		err = node_data_send(ONRP_CVG_EP_ENVELOPE, ONRP_NODE_QOS_0, buf, out.bytes_written);
	}
	if (err < 0) {
		LOG_WRN("report not sent (%d)", err);
	} else {
		LOG_INF("report sent, %u octets", (unsigned int)out.bytes_written);
	}
	atomic_set(&owed, err < 0 ? 1 : 0);
	return err;
}

/* Joined: the new interval, and a report once associated. */
static void on_joined(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	atomic_set(&owed, 1);
	restart_timer();
}

/* Associated: a report owed goes now. */
static void on_link_up(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	if (atomic_get(&owed) != 0) {
		(void)k_work_submit(&due_work);
	}
}

static const TyBusStateTableRow table[] = {
	/* state, event, cond, entry, next, exit, stop */
	{NULL, APP_EVENT_JOINED, NULL, on_joined, NULL, NULL, false},
	{NULL, APP_EVENT_LINK_UP, NULL, on_link_up, NULL, NULL, false},
};

static TyBusSubscriber sub = TB_SUBSCRIBER("report", table, TB_ROW_COUNT(table), NULL);

void report_reader_set(void (*fn)(void))
{
	reader = fn;
}

int report_init(void)
{
	tyBusSubscribe(&sub);
	restart_timer();
	LOG_INF("reports every %u s while joined", (unsigned int)report_interval_s());
	return 0;
}
