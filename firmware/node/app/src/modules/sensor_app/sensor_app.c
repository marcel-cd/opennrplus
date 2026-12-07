// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The demo node's application — see sensor_app.h. One thread and a queue:
 * the report timer, the button, motion and data from the backend come in
 * as messages, so the sensors (the BME688's forced measurement takes
 * ~0.2 s) are read off the MAC's and the PHY's threads.
 *
 * A report is owed after the boot and after a join; it goes when the MAC
 * associates (the first one), else with the next tick. One that could
 * not be sent (no association yet) stays owed.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>

#include <pb_decode.h>
#include <pb_encode.h>

#include <onrp/cvg/ep.h>

#include "events.h"
#include "led.h"
#include "mesh-messages_001.pb.h"
#include "node_data.h"
#include "node_diag.h"
#include "node_mac.h"
#include "outbox.h"
#include "sensor_app.h"
#include "sensor_priv.h"

LOG_MODULE_REGISTER(sensor_app, CONFIG_APP_LOG_LEVEL);

/* No interval in the Join Response: the settings file's (plan 4.10). */
#define DEFAULT_INTERVAL_S ((uint32_t)CONFIG_ONRP_APP_REPORT_INTERVAL_S)
#define DATA_MAX           32U  /* a downlink Envelope (an OnrpLedSet is ~10) */
#define STACK_SIZE         2048
#define PRIO               10

enum {
	MSG_TICK,
	MSG_BUTTON,
	MSG_MOTION,
	MSG_DATA,
	MSG_LINK_UP,
	MSG_JOINED,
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
static bool owed = true; /* the app thread's only */
/* The last battery reading, for the diagnostics' thread. */
static struct k_spinlock bat_lock;
static uint32_t bat_mv;
static bool bat_has, bat_charging;

static void post(uint8_t kind)
{
	struct msg m = {.kind = kind};

	(void)k_msgq_put(&q, &m, K_NO_WAIT);
}

static void on_tick(struct k_timer *t)
{
	ARG_UNUSED(t);
	post(MSG_TICK);
}

K_TIMER_DEFINE(timer, on_tick, NULL);

static uint32_t interval_s(void)
{
	uint32_t s = node_mac_report_interval_s();

	return s != 0U ? s : DEFAULT_INTERVAL_S;
}

static void restart_timer(void)
{
	k_timer_start(&timer, K_SECONDS(interval_s()), K_SECONDS(interval_s()));
}

static int send(onrp_mesh_Envelope *env, const char *what)
{
	uint8_t buf[onrp_mesh_OnrpSensorReport_size + 16];
	pb_ostream_t out = pb_ostream_from_buffer(buf, sizeof(buf));
	int err = pb_encode(&out, onrp_mesh_Envelope_fields, env) ? 0 : -ENOBUFS;

	if (err == 0) {
		err = node_data_send(ONRP_CVG_EP_APP, ONRP_NODE_QOS_0, buf, out.bytes_written);
	}
	if (err < 0) {
		LOG_WRN("%s not sent (%d)", what, err);
	} else {
		LOG_INF("%s sent, %u octets", what, (unsigned int)out.bytes_written);
	}
	return err;
}

static void report(void)
{
	static onrp_mesh_Envelope env;
	onrp_mesh_OnrpSensorReport *r = &env.payload.onrp_sensor_report;
	struct sensor_values v;

	if (!node_mac_member()) {
		return;
	}
	sensor_read(&v);
	K_SPINLOCK(&bat_lock) {
		bat_has = v.has_battery;
		bat_mv = v.battery_mv;
		bat_charging = v.has_charging && v.charging;
	}
	memset(&env, 0, sizeof(env));
	env.which_payload = onrp_mesh_Envelope_onrp_sensor_report_tag;
	r->uptime_s = (uint32_t)(k_uptime_get() / 1000);
	r->has_temperature_cc = r->has_humidity_cpct = r->has_pressure_pa = v.has_env;
	r->temperature_cc = v.temperature_cc;
	r->humidity_cpct = v.humidity_cpct;
	r->pressure_pa = v.pressure_pa;
	r->has_battery_mv = v.has_battery;
	r->battery_mv = v.battery_mv;
	r->has_charging = v.has_charging;
	r->charging = v.charging;
	/* The events' outbox: what waits, what a full ring dropped. */
	r->has_outbox_pending = r->has_outbox_lost = true;
	outbox_counts(&r->outbox_pending, &r->outbox_lost);
	LOG_INF("%d.%02d °C, %u.%02u %%, %u Pa, %u mV%s", v.temperature_cc / 100,
		(v.temperature_cc < 0 ? -v.temperature_cc : v.temperature_cc) % 100,
		v.humidity_cpct / 100, v.humidity_cpct % 100, v.pressure_pa, v.battery_mv,
		v.charging ? ", charging" : "");
	owed = send(&env, "sensor report") < 0;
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

	if (last_motion_ms >= 0 && now - last_motion_ms < (int64_t)interval_s() * 1000) {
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
		case MSG_TICK:
			report();
			break;
		case MSG_BUTTON:
			event(onrp_mesh_OnrpNodeEvent_Kind_KIND_BUTTON);
			break;
		case MSG_MOTION:
			motion();
			break;
		case MSG_LINK_UP:
			if (owed) {
				report();
			}
			outbox_link_up();
			break;
		case MSG_OUTBOX:
			outbox_run();
			break;
		case MSG_SENT:
			outbox_sent((int)sys_get_le32(m.data), m.data[4] != 0U);
			break;
		case MSG_JOINED:
			owed = true; /* the new interval; a report once associated */
			restart_timer();
			break;
		default:
			sensor_downlink(m.data, m.len);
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

void sensor_app_on_data(const uint8_t *data, size_t len)
{
	struct msg m = {.kind = MSG_DATA};

	if (len > sizeof(m.data)) {
		LOG_WRN("downlink of %u octets: too long, dropped", (unsigned int)len);
		return;
	}
	m.len = (uint8_t)len;
	memcpy(m.data, data, len);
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

static void on_joined(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	post(MSG_JOINED);
}

/* Associated: a report owed (none since the boot or the join, or the last
 * not sent) goes now. */
static void on_link_up(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	post(MSG_LINK_UP);
}

static const TyBusStateTableRow table[] = {
	/* state, event, cond, entry, next, exit, stop */
	{NULL, APP_EVENT_BUTTON, NULL, on_button, NULL, NULL, false},
	{NULL, APP_EVENT_JOINED, NULL, on_joined, NULL, NULL, false},
	{NULL, APP_EVENT_LINK_UP, NULL, on_link_up, NULL, NULL, false},
};

static TyBusSubscriber sub = TB_SUBSCRIBER("sensor_app", table, TB_ROW_COUNT(table), NULL);

int sensor_app_init(void)
{
	sensor_read_init();
	sensor_motion_init();
	outbox_init();
	tyBusSubscribe(&sub);
	restart_timer();
	LOG_INF("reports every %u s while joined", (unsigned int)interval_s());
	return 0;
}
