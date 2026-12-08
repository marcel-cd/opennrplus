// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * report — every member reports in (plan 01 5.3, doc/node/sensor-app.org):
 * an OnrpSensorReport (proto/mesh-messages_001.proto) to the backend on
 * the application endpoint every report interval — the Join Response's
 * (C1), else the settings file's — and one as soon as the link is up
 * after a boot or a join, or after one that could not be sent. It
 * carries the node's uptime; an app adds what it measures (the sensor
 * app, report_reader_set()). A node without one sends nothing it cannot
 * measure: an absent field is absent at the cloud. Only with
 * CONFIG_ONRP_NODE_JOIN (a member); a stub otherwise.
 */

#ifndef REPORT_H_
#define REPORT_H_

#include <stdint.h>

#include "mesh-messages_001.pb.h"

#if defined(CONFIG_ONRP_NODE_JOIN)

int report_init(void);
/* An app that measures: due() is called when a report is due (the system
 * work queue); the app reads on its own thread and sends with
 * report_send(). Without one the uptime goes alone. */
void report_reader_set(void (*due)(void));
/* r to the backend in an onrp.mesh.Envelope, its uptime filled in here:
 * node_data_send()'s result; one not sent stays owed. One thread at a
 * time: the reader's, or the system work queue without one. */
int report_send(onrp_mesh_OnrpSensorReport *r);
/* The report interval: the Join Response's, else the settings file's
 * (CONFIG_ONRP_APP_REPORT_INTERVAL_S). */
uint32_t report_interval_s(void);

#else

static inline int report_init(void)
{
	return 0;
}

#endif

#endif /* REPORT_H_ */
