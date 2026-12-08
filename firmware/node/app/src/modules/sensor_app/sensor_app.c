// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The demo node's application — see sensor_app.h. One thread and a queue:
 * a report due (report.h: when, and its sending), the button, motion and
 * data from the backend come in as messages, so the sensors (the BME688's
 * forced measurement takes ~0.2 s) are read off the MAC's and the PHY's
 * threads.
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>

#include "events.h"
#include "led.h"
#include "mesh-messages_001.pb.h"
#include "node_diag.h"
#include "node_mac.h"
#include "outbox.h"
#include "report.h"
#include "sensor_app.h"
#include "sensor_priv.h"

LOG_MODULE_REGISTER(sensor_app, CONFIG_APP_LOG_LEVEL);

#define DATA_MAX           8U   /* the largest: an event ack (8) */
#define STACK_SIZE         2048
#define PRIO               10

enum {
	MSG_REPORT, /* a report due (report.h) */
	MSG_BUTTON,
	MSG_MOTION,
	MSG_ACK,    /* the backend's OnrpEventAck: epoch (4), seq (4) in data */
	MSG_LINK_UP,
	MSG_OUTBOX, /* the outbox's timer */
	MSG_SENT,   /* the node's sent hook: handle (4), delivered (1) in data */
};

struct msg {
	uint8_t kind;
	uint8_t len;
	uint8_t data[DATA_MAX];
};

K_MSGQ_DEFINE(q, sizeof(struct msg), 8, 4);

static int64_t last_motion_ms = -1;
/* The last battery reading, for the diagnostics' thread. */
static struct k_spinlock bat_lock;
static uint32_t bat_mv;
static bool bat_has, bat_charging;

static void post(uint8_t kind)
{
	struct msg m = {.kind = kind};

	(void)k_msgq_put(&q, &m, K_NO_WAIT);
}

/* A report due (report.h, the system work queue): read on this thread. */
static void report_due(void)
{
	post(MSG_REPORT);
}

/* The readings into the report; report.c sends it. */
static void report(void)
{
	onrp_mesh_OnrpSensorReport r = onrp_mesh_OnrpSensorReport_init_zero;
	struct sensor_values v;

	sensor_read(&v);
	K_SPINLOCK(&bat_lock) {
		bat_has = v.has_battery;
		bat_mv = v.battery_mv;
		bat_charging = v.has_charging && v.charging;
	}
	r.has_temperature_cc = r.has_humidity_cpct = r.has_pressure_pa = v.has_env;
	r.temperature_cc = v.temperature_cc;
	r.humidity_cpct = v.humidity_cpct;
	r.pressure_pa = v.pressure_pa;
	r.has_battery_mv = v.has_battery;
	r.battery_mv = v.battery_mv;
	r.has_charging = v.has_charging;
	r.charging = v.charging;
	/* The events' outbox: what waits, what a full ring dropped. */
	r.has_outbox_pending = r.has_outbox_lost = true;
	outbox_counts(&r.outbox_pending, &r.outbox_lost);
	LOG_INF("%d.%02d °C, %u.%02u %%, %u Pa, %u mV%s", v.temperature_cc / 100,
		(v.temperature_cc < 0 ? -v.temperature_cc : v.temperature_cc) % 100,
		v.humidity_cpct / 100, v.humidity_cpct % 100, v.pressure_pa, v.battery_mv,
		v.charging ? ", charging" : "");
	(void)report_send(&r);
}

/* A button press, motion: through the outbox — kept in flash, sent with
 * QoS 1, repeated until the backend confirmed it (plan 4.5f, rule Q1). */
static void event(onrp_mesh_OnrpNodeEvent_Kind kind)
{
	if (node_mac_member()) {
		outbox_put((uint8_t)kind);
	}
}

/* At most one motion event per report interval. */
static void motion(void)
{
	int64_t now = k_uptime_get();

	if (last_motion_ms >= 0 && now - last_motion_ms < (int64_t)report_interval_s() * 1000) {
		return;
	}
	last_motion_ms = now;
	event(onrp_mesh_OnrpNodeEvent_Kind_KIND_MOTION);
}

static void run(void *a, void *b, void *c)
{
	struct msg m;

	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);
	for (;;) {
		(void)k_msgq_get(&q, &m, K_FOREVER);
		switch (m.kind) {
		case MSG_REPORT:
			report();
			break;
		case MSG_BUTTON:
			event(onrp_mesh_OnrpNodeEvent_Kind_KIND_BUTTON);
			break;
		case MSG_MOTION:
			motion();
			break;
		case MSG_LINK_UP:
			outbox_link_up();
			break;
		case MSG_OUTBOX:
			outbox_run();
			break;
		case MSG_SENT:
			outbox_sent((int)sys_get_le32(m.data), m.data[4] != 0U);
			break;
		case MSG_ACK:
			outbox_ack(sys_get_le32(m.data), sys_get_le32(&m.data[4]));
			break;
		default:
			break;
		}
	}
}

K_THREAD_DEFINE(sensor_app_tid, STACK_SIZE, run, NULL, NULL, NULL, PRIO, 0, 0);

bool sensor_app_battery(uint32_t *mv, bool *charging)
{
	bool has = false;

	K_SPINLOCK(&bat_lock) {
		has = bat_has;
		*mv = bat_mv;
		*charging = bat_charging;
	}
	return has;
}

void sensor_app_motion(void)
{
	post(MSG_MOTION);
}

void sensor_app_event_ack(uint32_t epoch, uint32_t seq)
{
	struct msg m = {.kind = MSG_ACK, .len = 8};

	sys_put_le32(epoch, m.data);
	sys_put_le32(seq, &m.data[4]);
	(void)k_msgq_put(&q, &m, K_NO_WAIT);
}

void sensor_app_outbox_tick(void)
{
	post(MSG_OUTBOX);
}

void sensor_app_on_sent(int handle, bool delivered)
{
	struct msg m = {.kind = MSG_SENT, .len = 5};

	sys_put_le32((uint32_t)handle, m.data);
	m.data[4] = delivered ? 1U : 0U;
	(void)k_msgq_put(&q, &m, K_NO_WAIT);
}

static void on_button(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	post(MSG_BUTTON);
}

/* Associated: the outbox sends what waits (a report owed: report.c). */
static void on_link_up(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	post(MSG_LINK_UP);
}

static const TyBusStateTableRow table[] = {
	/* state, event, cond, entry, next, exit, stop */
	{NULL, APP_EVENT_BUTTON, NULL, on_button, NULL, NULL, false},
	{NULL, APP_EVENT_LINK_UP, NULL, on_link_up, NULL, NULL, false},
};

static TyBusSubscriber sub = TB_SUBSCRIBER("sensor_app", table, TB_ROW_COUNT(table), NULL);

int sensor_app_init(void)
{
	sensor_read_init();
	sensor_motion_init();
	outbox_init();
	tyBusSubscribe(&sub);
	report_reader_set(report_due);
	return 0;
}
