// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * DLC routing header (TS 103 636-5 5.3.4, Figure 5.3.4-1, Tables 5.3.4-1
 * and 5.3.4-2). See <onrp/dlc.h>.
 *
 *   octet 0   Reserved (bits 0-3) | QoS (4-6) | Delay (7)
 *   octet 1   Hop-count/limit (0-1) | Dest_Add (2-4) | Routing type (5-7)
 *   then      Source Address (4) unless Dest_Add 011 / 100
 *             Destination Address (4) for Dest_Add 000 / 011
 *             Hop-count (1), Hop-limit (1) as Hop-count/limit says
 *             Delay (4) if the Delay bit is set
 *             Sequence number (1) with routing type 101
 */

#include <errno.h>

#include <onrp/dlc.h>

#define LONG_ID_NONE      0x00000000U /* TS 103 636-4 Table 4.2.3.2-1 */
#define LONG_ID_BACKEND   0xFFFFFFFEU
#define LONG_ID_BROADCAST 0xFFFFFFFFU

static bool has_src(uint8_t dest_add)
{
	return dest_add <= ONRP_DLC_ADDR_TO_BACKEND;
}

static bool has_dst(uint8_t dest_add)
{
	return dest_add == ONRP_DLC_ADDR_BOTH || dest_add == ONRP_DLC_ADDR_FROM_BACKEND;
}

static bool type_known(uint8_t t)
{
	return t == ONRP_DLC_ROUTE_UPLINK || t == ONRP_DLC_ROUTE_DL_FLOOD ||
	       t == ONRP_DLC_ROUTE_SOURCE || t == ONRP_DLC_ROUTE_LOCAL_FLOOD;
}

static bool qos_known(uint8_t q)
{
	return q == ONRP_DLC_QOS_LOW || q == ONRP_DLC_QOS_HIGH || q == ONRP_DLC_QOS_SIGNALLING;
}

static size_t len_of(const struct onrp_dlc_route *r)
{
	return 2U + (has_src(r->dest_add) ? 4U : 0U) + (has_dst(r->dest_add) ? 4U : 0U) +
	       (r->hops >= ONRP_DLC_HOPS_COUNT ? 1U : 0U) +
	       (r->hops == ONRP_DLC_HOPS_BOTH ? 1U : 0U) + (r->has_delay ? 4U : 0U) +
	       (r->type == ONRP_DLC_ROUTE_LOCAL_FLOOD ? 1U : 0U);
}

int onrp_dlc_route_len(const struct onrp_dlc_route *r)
{
	if (r == NULL || !qos_known(r->qos) || r->hops > ONRP_DLC_HOPS_BOTH ||
	    r->dest_add > ONRP_DLC_ADDR_BACKEND_BROADCAST || !type_known(r->type)) {
		return -EINVAL;
	}
	return (int)len_of(r);
}

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}

static uint32_t get32(const uint8_t *p)
{
	return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

int onrp_dlc_route_encode(const struct onrp_dlc_route *r, uint8_t *buf, size_t cap)
{
	int n = onrp_dlc_route_len(r);
	size_t i = 2;

	if (n < 0) {
		return n;
	}
	/* An address that travels is a unicast or multicast Long RD ID, never
	 * the reserved 0 (TS 103 636-4 4.2.3.2). */
	if ((has_src(r->dest_add) && r->src == LONG_ID_NONE) ||
	    (has_dst(r->dest_add) && r->dst == LONG_ID_NONE)) {
		return -EINVAL;
	}
	if (buf == NULL) {
		return n;
	}
	if (cap < (size_t)n) {
		return -ENOBUFS;
	}
	buf[0] = (uint8_t)((r->qos << 1) | (r->has_delay ? 1U : 0U));
	buf[1] = (uint8_t)((r->hops << 6) | (r->dest_add << 3) | r->type);
	if (has_src(r->dest_add)) {
		put32(&buf[i], r->src);
		i += 4;
	}
	if (has_dst(r->dest_add)) {
		put32(&buf[i], r->dst);
		i += 4;
	}
	if (r->hops >= ONRP_DLC_HOPS_COUNT) {
		buf[i++] = r->hop_count;
	}
	if (r->hops == ONRP_DLC_HOPS_BOTH) {
		buf[i++] = r->hop_limit;
	}
	if (r->has_delay) {
		put32(&buf[i], r->delay_us);
		i += 4;
	}
	if (r->type == ONRP_DLC_ROUTE_LOCAL_FLOOD) {
		buf[i++] = r->seq;
	}
	return (int)i;
}

int onrp_dlc_route_decode(const uint8_t *buf, size_t len, struct onrp_dlc_route *r)
{
	size_t i = 2;

	if (buf == NULL || r == NULL || len < 2) {
		return -EMSGSIZE;
	}
	/* The reserved bits 0-3 of octet 0 are ignored; a reserved QoS code
	 * is kept (it only ranks the packet). */
	*r = (struct onrp_dlc_route){
		.qos = (uint8_t)((buf[0] >> 1) & 0x7U),
		.has_delay = (buf[0] & 0x1U) != 0,
		.hops = (uint8_t)(buf[1] >> 6),
		.dest_add = (uint8_t)((buf[1] >> 3) & 0x7U),
		.type = (uint8_t)(buf[1] & 0x7U),
	};
	if (r->hops > ONRP_DLC_HOPS_BOTH || r->dest_add > ONRP_DLC_ADDR_BACKEND_BROADCAST ||
	    !type_known(r->type)) {
		return -EBADMSG;
	}
	if (len < len_of(r)) {
		return -EMSGSIZE;
	}
	/* Table 5.3.4-1: the omitted addresses are known. */
	r->src = LONG_ID_BACKEND;
	r->dst = r->dest_add == ONRP_DLC_ADDR_TO_BACKEND ? LONG_ID_BACKEND : LONG_ID_BROADCAST;
	if (has_src(r->dest_add)) {
		r->src = get32(&buf[i]);
		i += 4;
	}
	if (has_dst(r->dest_add)) {
		r->dst = get32(&buf[i]);
		i += 4;
	}
	if (r->src == LONG_ID_NONE || r->dst == LONG_ID_NONE) {
		return -EBADMSG;
	}
	if (r->hops >= ONRP_DLC_HOPS_COUNT) {
		r->hop_count = buf[i++];
	}
	if (r->hops == ONRP_DLC_HOPS_BOTH) {
		r->hop_limit = buf[i++];
	}
	if (r->has_delay) {
		r->delay_us = get32(&buf[i]);
		i += 4;
	}
	if (r->type == ONRP_DLC_ROUTE_LOCAL_FLOOD) {
		r->seq = buf[i++];
	}
	return (int)i;
}
