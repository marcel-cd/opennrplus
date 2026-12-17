// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ MAC — ETSI TS 103 636-4 V2.2.1 (Release 2). Umbrella include.
 *
 * The MAC PDU codec (cl. 6.3, 6.4) is bit-exact, pure C (no allocation,
 * no Zephyr dependency) and takes explicit buffer lengths everywhere:
 *
 *   onrp/mac/hdr.h    MAC Header Type + common headers (cl. 6.3.2, 6.3.3)
 *   onrp/mac/mux.h    MAC multiplexing header, IE types, IE iterator (cl. 6.3.4)
 *   onrp/mac/msg.h    MAC messages (cl. 6.4.2)
 *   onrp/mac/ie.h     MAC IEs (cl. 6.4.3) and the OpenNR+ proprietary IE (T2)
 *   onrp/mac/pdu.h    any message / IE, PDU builder (TX) and parser (RX)
 *   onrp/mac/codes.h  code ↔ value tables (beacon periods, timers, …)
 *   onrp/mac/sec.h    MAC security mode 1 (cl. 5.9.1, S1)
 *
 * Conventions (cl. 4.6, 6.1): octets go first octet first, bit 0 of an
 * octet is its MSB, multi-bit fields are MSB first. Structs hold the
 * field *codes* as they go on air (a period code, not ms); codes.h
 * converts.
 *
 * Validation (cl. 6.4.1):
 *  - TX: reserved bits are always written 0; a field out of range or a
 *    reserved code value is refused.
 *  - RX: reserved bits are ignored; a reserved code value makes the IE
 *    incorrect (the caller must not act on it); IEs of a reserved type
 *    are skipped by their length.
 *
 * Return values: encoders return the octets written, decoders the
 * octets the content occupies, or a negative errno:
 *   -EINVAL    TX: field out of range / reserved code / bad argument
 *   -ENOBUFS   TX: output buffer too small
 *   -EMSGSIZE  RX: input shorter than its fields require
 *   -EBADMSG   RX: reserved code value or inconsistent content
 *   -ENOTSUP   RX: valid but not handled (escape header type, IE type
 *              without a decoder, MAC_Ext 00 IE whose length cannot be
 *              derived)
 * An encoder called with buf == NULL returns the length it needs.
 *
 * Numerology: only μ ≤ 4 (8-bit Frame Offset and start subslot, cl.
 * 6.4.2.3, 6.4.3.3, 6.4.3.4); the nRF91 PHY runs μ = 1 (impl.).
 *
 * Typical use:
 *   TX: onrp_mac_pdu_begin() → onrp_mac_pdu_add*() → onrp_sec_seal() → PHY
 *   RX: PHY → onrp_sec_pdu_inspect() → onrp_sec_open() →
 *       onrp_mac_pdu_parse() → onrp_mac_ie_next() → onrp_mac_ie_parse()
 */

#ifndef ONRP_MAC_H_
#define ONRP_MAC_H_

#include <onrp/mac/hdr.h>
#include <onrp/mac/mux.h>
#include <onrp/mac/codes.h>
#include <onrp/mac/msg.h>
#include <onrp/mac/ie.h>
#include <onrp/mac/pdu.h>
#include <onrp/mac/sec.h>

#endif /* ONRP_MAC_H_ */
