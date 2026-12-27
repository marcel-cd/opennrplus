// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The CBOR reader (cbor.h): definite lengths, majors 0-5 only. */

#include <errno.h>

#include <onrp/join/cbor.h>

#define DEPTH_MAX 4

void onrp_cbor_r_init(struct onrp_cbor_r *r, const uint8_t *p, size_t len)
{
	r->p = p;
	r->len = len;
	r->pos = 0;
}

bool onrp_cbor_r_end(const struct onrp_cbor_r *r)
{
	return r->pos >= r->len;
}

int onrp_cbor_peek(const struct onrp_cbor_r *r)
{
	return onrp_cbor_r_end(r) ? -EBADMSG : (int)(r->p[r->pos] >> 5);
}

/* The head at *pos: major type and argument; *pos past it. */
static int head(const struct onrp_cbor_r *r, size_t *pos, uint8_t *major, uint64_t *arg)
{
	if (*pos >= r->len) {
		return -EBADMSG;
	}

	uint8_t ib = r->p[*pos];
	uint8_t ai = ib & 0x1FU;
	size_t n = ai < 24U ? 0U : ai == 24U ? 1U : ai == 25U ? 2U : ai == 26U ? 4U : ai == 27U ? 8U : 99U;

	*major = ib >> 5;
	if (n == 99U || *major > ONRP_CBOR_MAP || n > r->len - *pos - 1U) {
		return -EBADMSG;
	}
	*arg = ai < 24U ? ai : 0U;
	for (size_t i = 0; i < n; i++) {
		*arg = (*arg << 8) | r->p[*pos + 1U + i];
	}
	*pos += 1U + n;
	return 0;
}

static int get(struct onrp_cbor_r *r, uint8_t want, uint64_t *arg)
{
	size_t pos = r->pos;
	uint8_t major;
	int err = head(r, &pos, &major, arg);

	if (err || major != want) {
		return -EBADMSG;
	}
	r->pos = pos;
	return 0;
}

int onrp_cbor_get_uint(struct onrp_cbor_r *r, uint64_t *v)
{
	return get(r, ONRP_CBOR_UINT, v);
}

int onrp_cbor_get_int(struct onrp_cbor_r *r, int64_t *v)
{
	size_t pos = r->pos;
	uint8_t major;
	uint64_t arg;

	if (head(r, &pos, &major, &arg) != 0 || major > ONRP_CBOR_NINT || arg > (uint64_t)INT64_MAX) {
		return -EBADMSG;
	}
	*v = major == ONRP_CBOR_UINT ? (int64_t)arg : -1 - (int64_t)arg;
	r->pos = pos;
	return 0;
}

static int get_str(struct onrp_cbor_r *r, uint8_t want, const uint8_t **p, size_t *n)
{
	size_t pos = r->pos;
	uint8_t major;
	uint64_t arg;

	if (head(r, &pos, &major, &arg) != 0 || major != want || arg > r->len - pos) {
		return -EBADMSG;
	}
	*p = &r->p[pos];
	*n = (size_t)arg;
	r->pos = pos + (size_t)arg;
	return 0;
}

int onrp_cbor_get_bstr(struct onrp_cbor_r *r, const uint8_t **p, size_t *n)
{
	return get_str(r, ONRP_CBOR_BSTR, p, n);
}

int onrp_cbor_get_tstr(struct onrp_cbor_r *r, const char **s, size_t *n)
{
	return get_str(r, ONRP_CBOR_TSTR, (const uint8_t **)s, n);
}

static int get_count(struct onrp_cbor_r *r, uint8_t want, size_t *n)
{
	size_t pos = r->pos;
	uint8_t major;
	uint64_t arg;

	/* every element takes at least one octet */
	if (head(r, &pos, &major, &arg) != 0 || major != want || arg > r->len) {
		return -EBADMSG;
	}
	*n = (size_t)arg;
	r->pos = pos;
	return 0;
}

int onrp_cbor_get_array(struct onrp_cbor_r *r, size_t *n)
{
	return get_count(r, ONRP_CBOR_ARRAY, n);
}

int onrp_cbor_get_map(struct onrp_cbor_r *r, size_t *n)
{
	return get_count(r, ONRP_CBOR_MAP, n);
}

static int skip(const struct onrp_cbor_r *r, size_t *pos, int depth)
{
	uint8_t major;
	uint64_t arg;

	if (depth > DEPTH_MAX || head(r, pos, &major, &arg) != 0) {
		return -EBADMSG;
	}
	if (major == ONRP_CBOR_BSTR || major == ONRP_CBOR_TSTR) {
		if (arg > r->len - *pos) {
			return -EBADMSG;
		}
		*pos += (size_t)arg;
	} else if (major == ONRP_CBOR_ARRAY || major == ONRP_CBOR_MAP) {
		uint64_t items = major == ONRP_CBOR_MAP ? 2U * arg : arg;

		if (arg > r->len) {
			return -EBADMSG;
		}
		for (uint64_t i = 0; i < items; i++) {
			if (skip(r, pos, depth + 1) != 0) {
				return -EBADMSG;
			}
		}
	}
	return 0;
}

int onrp_cbor_get_item(struct onrp_cbor_r *r, const uint8_t **p, size_t *n)
{
	size_t pos = r->pos;

	if (skip(r, &pos, 0) != 0) {
		return -EBADMSG;
	}
	*p = &r->p[r->pos];
	*n = pos - r->pos;
	r->pos = pos;
	return 0;
}
