// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   mesh_frame_flags.h
 * @brief  mesh_frame flags-byte (offset 3) QoS bits — host mirror.
 *
 * The host (ESP-IDF) does not build the contiki-tsch module, so the QoS
 * wire constants are duplicated here. The CANONICAL source is
 * firmware/contiki-tsch/include/zephyr_tsch/onrp_qos_contract.h (shared by the
 * EFR coordinator and the leaf firmware). Keep these in lockstep with it.
 *
 * The host only ever SETS the qos_level on outbound downlinks; it never sees
 * or sends ACKs (QoS terminates on the EFR). See docs/wire-protocol.md.
 */
#ifndef ONRP_MESH_FRAME_FLAGS_H_
#define ONRP_MESH_FRAME_FLAGS_H_

/* flags byte [3], bit0 = qos_level. */
#define MESH_FRAME_QOS_MASK   0x01u
#define MESH_FRAME_QOS_0      0x00u   /* best-effort */
#define MESH_FRAME_QOS_1      0x01u   /* exactly-once (destination ACK + dedup) */

/* flags byte [3], bit1 = this frame is an ACK (EFR-internal; host never sets). */
#define MESH_FRAME_FLAG_ACK   0x02u

#endif /* ONRP_MESH_FRAME_FLAGS_H_ */
