// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * CDD: the Configuration Data Content and its PDUs (TS 103 636-5 V2.2.1
 * C.1, C.3; <onrp/cdd.h>). Reserved bits are written 0 and ignored when
 * read; a reserved Type is refused (-EBADMSG).
 */

#include <errno.h>
#include <string.h>

#include <onrp/cdd.h>

#define TYPE_MASK 0x1FU /* the 5 low bits: Reserved (bits 0-2) | Type (bits 3-7) */

void onrp_cdc_clear(struct onrp_cdc *c)
{
	memset(c, 0, sizeof(*c));
}

static int find(const struct onrp_cdc *c, uint16_t ep)
{
	for (int i = 0; i < c->n; i++) {
		if (c->item[i].ep == ep) {
			return i;
		}
	}
	return -1;
}

/* Item i out: the ones after it move down, data[] stays packed. */
static void drop(struct onrp_cdc *c, int i)
{
	struct onrp_cdc_item it = c->item[i];

	memmove(&c->data[it.off], &c->data[it.off + it.len], c->used - (it.off + it.len));
	c->used = (uint16_t)(c->used - it.len);
	for (int k = i; k + 1 < c->n; k++) {
		c->item[k] = c->item[k + 1];
		c->item[k].off = (uint16_t)(c->item[k].off - it.len);
	}
	c->n--;
}

int onrp_cdc_item_set(struct onrp_cdc *c, uint16_t ep, const uint8_t *data, size_t len)
{
	int i = find(c, ep);
	size_t room;

	if (len > UINT8_MAX || (data == NULL && len != 0)) {
		return -EINVAL;
	}
	room = ONRP_CDD_DATA_MAX - c->used + (i >= 0 ? c->item[i].len : 0U);
	if (len > room || (i < 0 && len != 0 && c->n >= ONRP_CDD_ITEMS_MAX)) {
		return -ENOSPC;
	}
	if (i >= 0) {
		drop(c, i);
	}
	if (len == 0) {
		return 0;
	}
	c->item[c->n] = (struct onrp_cdc_item){.ep = ep, .len = (uint8_t)len, .off = c->used};
	memcpy(&c->data[c->used], data, len);
	c->used = (uint16_t)(c->used + len);
	c->n++;
	return 0;
}

const uint8_t *onrp_cdc_item_get(const struct onrp_cdc *c, uint16_t ep, size_t *len)
{
	int i = c->valid ? find(c, ep) : -1;

	*len = i >= 0 ? c->item[i].len : 0U;
	return i >= 0 ? &c->data[c->item[i].off] : NULL;
}

bool onrp_cdc_item_same(const struct onrp_cdc *a, const struct onrp_cdc *b, uint16_t ep)
{
	size_t la, lb;
	const uint8_t *pa = onrp_cdc_item_get(a, ep, &la);
	const uint8_t *pb = onrp_cdc_item_get(b, ep, &lb);

	return la == lb && (la == 0 || memcmp(pa, pb, la) == 0);
}

int onrp_cdd_req_encode(uint8_t type, uint8_t *buf, size_t cap)
{
	if (cap < 1U) {
		return -ENOBUFS;
	}
	buf[0] = type & TYPE_MASK; /* Figure C.3.1-1: reserved bits 0 */
	return 1;
}

int onrp_cdd_req_decode(const uint8_t *buf, size_t len, uint8_t *type)
{
	if (len < 1U) {
		return -EMSGSIZE;
	}
	*type = buf[0] & TYPE_MASK;
	return 0;
}

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}

int onrp_cdd_content_encode(const struct onrp_cdc *c, uint8_t *buf, size_t cap)
{
	size_t k = ONRP_CDD_META_LEN;

	if (cap < k + (size_t)c->n * ONRP_CDD_ITEM_HDR + c->used) {
		return -ENOBUFS;
	}
	buf[0] = ONRP_CDD_CONTENT_FULL; /* Table C.3.2-2 */
	put32(&buf[1], c->sink);
	buf[5] = c->seq;
	buf[6] = c->n;
	for (int i = 0; i < c->n; i++) {
		const struct onrp_cdc_item *it = &c->item[i];

		/* Figure C.3.2-2: EP address (2), Length (1), Payload. */
		buf[k] = (uint8_t)(it->ep >> 8);
		buf[k + 1U] = (uint8_t)it->ep;
		buf[k + 2U] = it->len;
		memcpy(&buf[k + ONRP_CDD_ITEM_HDR], &c->data[it->off], it->len);
		k += ONRP_CDD_ITEM_HDR + it->len;
	}
	return (int)k;
}

int onrp_cdd_content_decode(const uint8_t *buf, size_t len, struct onrp_cdc *c)
{
	size_t k = ONRP_CDD_META_LEN;
	uint8_t count;

	if (len < ONRP_CDD_META_LEN) {
		return -EMSGSIZE;
	}
	if ((buf[0] & TYPE_MASK) != ONRP_CDD_CONTENT_FULL) {
		return -EBADMSG;
	}
	onrp_cdc_clear(c);
	c->sink = (uint32_t)buf[1] << 24 | (uint32_t)buf[2] << 16 | (uint32_t)buf[3] << 8 | buf[4];
	c->seq = buf[5];
	count = buf[6];
	for (uint8_t i = 0; i < count; i++) {
		uint16_t ep;
		uint8_t n;
		int err;

		if (k + ONRP_CDD_ITEM_HDR > len) {
			return -EMSGSIZE;
		}
		ep = (uint16_t)(buf[k] << 8 | buf[k + 1U]);
		n = buf[k + 2U];
		if (n == 0 || k + ONRP_CDD_ITEM_HDR + n > len) {
			return -EMSGSIZE; /* C.3.2: a payload of 1 to N octets */
		}
		err = onrp_cdc_item_set(c, ep, &buf[k + ONRP_CDD_ITEM_HDR], n);
		if (err) {
			return err;
		}
		k += ONRP_CDD_ITEM_HDR + n;
	}
	c->valid = true;
	return 0;
}
