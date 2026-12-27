// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* CoAP message codec (coap.h; RFC 7252 3, 3.1). */

#include <errno.h>
#include <string.h>

#include <onrp/join/coap.h>

int onrp_coap_add(struct onrp_coap *m, uint16_t num, const uint8_t *val, uint16_t len)
{
	if (m->n_opt >= ONRP_COAP_OPT_MAX || (m->n_opt > 0U && num < m->opt[m->n_opt - 1U].num)) {
		return -ENOBUFS;
	}
	m->opt[m->n_opt++] = (struct onrp_coap_opt){.num = num, .len = len, .val = val};
	return 0;
}

const struct onrp_coap_opt *onrp_coap_find(const struct onrp_coap *m, uint16_t num)
{
	for (uint8_t i = 0; i < m->n_opt; i++) {
		if (m->opt[i].num == num) {
			return &m->opt[i];
		}
	}
	return NULL;
}

/* A 4-bit delta / length nibble and its extension octets. */
static size_t nibble(uint32_t v, uint8_t *nib, uint8_t ext[2])
{
	if (v < 13U) {
		*nib = (uint8_t)v;
		return 0;
	}
	if (v < 269U) {
		*nib = 13;
		ext[0] = (uint8_t)(v - 13U);
		return 1;
	}
	*nib = 14;
	ext[0] = (uint8_t)((v - 269U) >> 8);
	ext[1] = (uint8_t)(v - 269U);
	return 2;
}

int onrp_coap_encode_body(const struct onrp_coap *m, uint8_t *out, size_t cap)
{
	size_t n = 0;
	uint16_t prev = 0;

	for (uint8_t i = 0; i < m->n_opt; i++) {
		const struct onrp_coap_opt *o = &m->opt[i];
		uint8_t dn, ln, de[2], le[2];
		size_t dx = nibble((uint32_t)(o->num - prev), &dn, de);
		size_t lx = nibble(o->len, &ln, le);

		if (1U + dx + lx + o->len > cap - n) {
			return -ENOBUFS;
		}
		out[n++] = (uint8_t)((dn << 4) | ln);
		memcpy(&out[n], de, dx);
		n += dx;
		memcpy(&out[n], le, lx);
		n += lx;
		if (o->len > 0U) {
			memcpy(&out[n], o->val, o->len);
		}
		n += o->len;
		prev = o->num;
	}
	if (m->payload != NULL && m->payload_len > 0U) {
		if (1U + m->payload_len > cap - n) {
			return -ENOBUFS;
		}
		out[n++] = 0xFF;
		memcpy(&out[n], m->payload, m->payload_len);
		n += m->payload_len;
	}
	return (int)n;
}

/* The value of a nibble with its extension at in[*pos]. */
static int unnibble(uint8_t nib, const uint8_t *in, size_t len, size_t *pos, uint32_t *v)
{
	if (nib < 13U) {
		*v = nib;
	} else if (nib == 13U && *pos < len) {
		*v = 13U + in[(*pos)++];
	} else if (nib == 14U && *pos + 1U < len) {
		*v = 269U + (((uint32_t)in[*pos] << 8) | in[*pos + 1U]);
		*pos += 2U;
	} else {
		return -EBADMSG;
	}
	return 0;
}

int onrp_coap_decode_body(struct onrp_coap *m, const uint8_t *in, size_t len)
{
	size_t pos = 0;
	uint32_t num = 0;

	m->n_opt = 0;
	m->payload = NULL;
	m->payload_len = 0;
	while (pos < len) {
		uint8_t b = in[pos++];
		uint32_t delta, olen;

		if (b == 0xFFU) {
			if (pos == len) {
				return -EBADMSG; /* a marker without a payload */
			}
			m->payload = &in[pos];
			m->payload_len = len - pos;
			return 0;
		}
		/* a length of 269 + 0xFFFF fits the nibble form but not an option here */
		if (unnibble(b >> 4, in, len, &pos, &delta) != 0 ||
		    unnibble(b & 0x0FU, in, len, &pos, &olen) != 0 || olen > len - pos ||
		    olen > 0xFFFFU || num + delta > 0xFFFFU || m->n_opt >= ONRP_COAP_OPT_MAX) {
			return -EBADMSG;
		}
		num += delta;
		m->opt[m->n_opt++] = (struct onrp_coap_opt){
			.num = (uint16_t)num, .len = (uint16_t)olen, .val = &in[pos]};
		pos += olen;
	}
	return 0;
}

int onrp_coap_encode(const struct onrp_coap *m, uint8_t *out, size_t cap)
{
	size_t head = 4U + m->tkl;

	if (m->tkl > ONRP_COAP_TOKEN_MAX || cap < head) {
		return -ENOBUFS;
	}
	out[0] = (uint8_t)(0x40U | (m->type << 4) | m->tkl); /* version 1 */
	out[1] = m->code;
	out[2] = (uint8_t)(m->mid >> 8);
	out[3] = (uint8_t)m->mid;
	memcpy(&out[4], m->token, m->tkl);

	int n = onrp_coap_encode_body(m, &out[head], cap - head);

	return n < 0 ? n : (int)head + n;
}

int onrp_coap_decode(struct onrp_coap *m, const uint8_t *in, size_t len)
{
	if (len < 4U || (in[0] >> 6) != 1U || (in[0] & 0x0FU) > ONRP_COAP_TOKEN_MAX ||
	    4U + (in[0] & 0x0FU) > len) {
		return -EBADMSG;
	}
	m->type = (in[0] >> 4) & 0x03U;
	m->tkl = in[0] & 0x0FU;
	m->code = in[1];
	m->mid = (uint16_t)((in[2] << 8) | in[3]);
	memcpy(m->token, &in[4], m->tkl);
	return onrp_coap_decode_body(m, &in[4U + m->tkl], len - 4U - m->tkl);
}
