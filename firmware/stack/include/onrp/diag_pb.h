// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The stack's state as diagnostics messages
 * (proto/diagnostics_001.proto, doc/stack/diagnostics.org): one function
 * per section. A node's diagnostics are the stack's
 * (CONFIG_ONRP_NODE_DIAG, src/node/zephyr/diag/); the gateway's radio
 * compiles src/diag/diag_pb.c next to its nanopb-generated
 * diagnostics_001.pb.h.
 */

#ifndef ONRP_DIAG_PB_H_
#define ONRP_DIAG_PB_H_

#include <onrp/mac/core.h>
#include <onrp/net.h>

#include <pb_encode.h>

#include "diagnostics_001.pb.h"

#ifdef __cplusplus
extern "C" {
#endif

void onrp_diag_mac_state(onrp_diag_MacState *o, const struct onrp_mac_status *st);
void onrp_diag_mac_stats(onrp_diag_MacStats *o, const struct onrp_mac_stats *s);
void onrp_diag_data_stats(onrp_diag_DataStats *o, const struct onrp_mac_data_stats *s);
void onrp_diag_net_stats(onrp_diag_NetStats *o, const struct onrp_net_stats *s);
void onrp_diag_fmap(onrp_diag_FrameMap *o, const struct onrp_mac_fmap_info *f);
void onrp_diag_child(onrp_diag_Child *o, const struct onrp_mac_child_info *c);

/* A Report's section (nanopb FT_CALLBACK, diagnostics_001.options): its
 * message type and the message; onrp_diag_sec_set() makes the Report
 * field `cb` carry it, NULL sec leaves the field out. */
struct onrp_diag_sec {
	const pb_msgdesc_t *fields;
	const void *msg;
};
bool onrp_diag_sec_encode(pb_ostream_t *s, const pb_field_t *f, void *const *arg);

static inline void onrp_diag_sec_set(pb_callback_t *cb, const struct onrp_diag_sec *sec)
{
	cb->funcs.encode = sec != NULL ? onrp_diag_sec_encode : NULL;
	cb->arg = (void *)sec;
}

#ifdef __cplusplus
}
#endif

#endif /* ONRP_DIAG_PB_H_ */
