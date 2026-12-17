// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Internal to the MAC PDU codec: the payload coder of each message and
 * IE, dispatched by pdu.c. Encoders write into a struct mac_wr and
 * return 0 or -EINVAL; decoders read a struct mac_rd and return 0,
 * -EBADMSG or -ENOTSUP. The dispatcher checks truncation (rd_short)
 * before trusting a decoder's verdict. Not an API.
 */

#ifndef ONRP_MAC_PDU_CODEC_H_
#define ONRP_MAC_PDU_CODEC_H_

#include <stdbool.h>

#include <onrp/mac/ie.h>
#include <onrp/mac/msg.h>
#include <onrp/mac/mux.h>

#include "bits.h"

/* msg_beacon.c — cl. 6.4.2.2, 6.4.2.3 */
int mac_enc_network_beacon(const struct onrp_mac_network_beacon *x, struct mac_wr *w);
int mac_dec_network_beacon(struct mac_rd *r, struct onrp_mac_network_beacon *x);
int mac_enc_cluster_beacon(const struct onrp_mac_cluster_beacon *x, struct mac_wr *w);
int mac_dec_cluster_beacon(struct mac_rd *r, struct onrp_mac_cluster_beacon *x);

/* msg_assoc.c — cl. 6.4.2.4 … 6.4.2.8 */
int mac_enc_assoc_req(const struct onrp_mac_assoc_req *x, struct mac_wr *w);
int mac_dec_assoc_req(struct mac_rd *r, struct onrp_mac_assoc_req *x);
int mac_enc_assoc_resp(const struct onrp_mac_assoc_resp *x, struct mac_wr *w);
int mac_dec_assoc_resp(struct mac_rd *r, struct onrp_mac_assoc_resp *x);
int mac_enc_assoc_release(const struct onrp_mac_assoc_release *x, struct mac_wr *w);
int mac_dec_assoc_release(struct mac_rd *r, struct onrp_mac_assoc_release *x);
int mac_enc_reconfig(const struct onrp_mac_reconfig *x, bool response, struct mac_wr *w);
int mac_dec_reconfig(struct mac_rd *r, bool response, struct onrp_mac_reconfig *x);

/* sec_info.c — cl. 6.4.3.1 */
int mac_enc_sec_info(const struct onrp_mac_sec_info *x, struct mac_wr *w);
int mac_dec_sec_info(struct mac_rd *r, struct onrp_mac_sec_info *x);

/* ie_resource.c — cl. 6.4.3.3, 6.4.3.4 */
int mac_enc_res_alloc(const struct onrp_mac_res_alloc *x, struct mac_wr *w);
int mac_dec_res_alloc(struct mac_rd *r, struct onrp_mac_res_alloc *x);
int mac_enc_rach(const struct onrp_mac_rach *x, struct mac_wr *w);
int mac_dec_rach(struct mac_rd *r, struct onrp_mac_rach *x);

/* ie_capability.c — cl. 6.4.3.5, 6.4.3.15 */
int mac_enc_rd_cap(const struct onrp_mac_rd_cap *x, struct mac_wr *w);
int mac_dec_rd_cap(struct mac_rd *r, struct onrp_mac_rd_cap *x);
int mac_enc_rd_cap_short(const struct onrp_mac_rd_cap_short *x, struct mac_wr *w);
int mac_dec_rd_cap_short(struct mac_rd *r, struct onrp_mac_rd_cap_short *x);

/* ie_control.c — cl. 6.4.3.2, 6.4.3.13, 6.4.3.18, 6.4.3.19, proprietary (T2, airtime) */
int mac_enc_route_info(const struct onrp_mac_route_info *x, struct mac_wr *w);
int mac_dec_route_info(struct mac_rd *r, struct onrp_mac_route_info *x);
int mac_enc_source_routing(const struct onrp_mac_source_routing *x, struct mac_wr *w);
int mac_dec_source_routing(struct mac_rd *r, struct onrp_mac_source_routing *x);
int mac_enc_rd_status(const struct onrp_mac_rd_status *x, struct mac_wr *w);
int mac_dec_rd_status(struct mac_rd *r, struct onrp_mac_rd_status *x);
int mac_enc_assoc_ctrl(const struct onrp_mac_assoc_ctrl *x, struct mac_wr *w);
int mac_dec_assoc_ctrl(struct mac_rd *r, struct onrp_mac_assoc_ctrl *x);
int mac_enc_access_token(const struct onrp_mac_access_token *x, struct mac_wr *w);
int mac_dec_access_token(struct mac_rd *r, struct onrp_mac_access_token *x);
int mac_enc_joining_info(const struct onrp_mac_joining_info *x, struct mac_wr *w);
int mac_dec_joining_info(struct mac_rd *r, struct onrp_mac_joining_info *x);
int mac_enc_time_corr(const struct onrp_mac_time_corr *x, bool is_short, struct mac_wr *w);
int mac_dec_time_corr(struct mac_rd *r, bool is_short, struct onrp_mac_time_corr *x);
int mac_enc_airtime(const struct onrp_mac_airtime_ie *x, struct mac_wr *w);
int mac_enc_route(const struct onrp_mac_route_ie *x, struct mac_wr *w);
int mac_enc_ask(const struct onrp_mac_ask_ie *x, struct mac_wr *w);
/* ie_load.c — cl. 6.4.3.10 */
int mac_enc_load_info(const struct onrp_mac_load_info *x, struct mac_wr *w);
int mac_dec_load_info(struct mac_rd *r, struct onrp_mac_load_info *x);
/* The normal escape: the time correction or an OpenNR+ IE (v->prop). */
struct onrp_mac_ie_val;
int mac_dec_escape(struct mac_rd *r, struct onrp_mac_ie_val *v);

#endif /* ONRP_MAC_PDU_CODEC_H_ */
