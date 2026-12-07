// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * node_report — `mac report` (node_data.h): one onrp.mesh.Envelope with
 * an OnrpStatusReport (proto/mesh-messages_001.proto, nanopb generated
 * at build time, app/CMakeLists.txt) on the application endpoint. What
 * fit one uplink at MCS2 (28 octets of payload, 4.3c): uptime, the RSSI-2 of the
 * FT's last beacon, depth 1 (a direct child of the gateway). No battery
 * voltage (the Thingy's nPM1300 fuel gauge is not wired up in this
 * firmware; 0 = unknown), no firmware string (7+ octets).
 */

#include <errno.h>

#include <zephyr/kernel.h>

#include <pb_encode.h>

#include "mesh-messages_001.pb.h"
#include "node_data.h"
#include "node_mac.h"

int node_report_send(size_t *len)
{
	onrp_mesh_Envelope env = onrp_mesh_Envelope_init_zero;
	onrp_mesh_OnrpStatusReport *r = &env.payload.onrp_status_report;
	struct onrp_mac_status st;
	uint8_t buf[onrp_mesh_OnrpStatusReport_size + 8];
	pb_ostream_t out = pb_ostream_from_buffer(buf, sizeof(buf));

	*len = 0;
	if (node_mac_status(&st) != 0) {
		return -EAGAIN;
	}
	/* request_id 0: a notification (proto header). */
	env.which_payload = onrp_mesh_Envelope_onrp_status_report_tag;
	r->uptime_s = (uint32_t)(k_uptime_get() / 1000);
	r->rssi_dbm = st.rssi_2 / 2; /* RSSI-2 in 0.5 dBm */
	r->mesh_depth = 1;
	if (!pb_encode(&out, onrp_mesh_Envelope_fields, &env)) {
		return -ENOBUFS;
	}
	*len = out.bytes_written;
	return node_data_send(ONRP_CVG_EP_APP, ONRP_NODE_QOS_0, buf, out.bytes_written);
}
