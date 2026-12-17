// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   framing/jp_relay_cbor.c
 * @brief  See framing/jp_relay_cbor.h.
 *
 * Hand-rolled CBOR for the JP-relay envelope. We accept and emit
 * exactly one wire shape — a 2-entry map with `uint`-typed keys and
 * `byte string`-typed values — so a generic CBOR library would carry
 * cost (build-time and code-size) that doesn't pay back here.
 *
 * Implements the relevant subset of RFC 8949 §3:
 *   - Major type 0 (unsigned integer):    keys
 *   - Major type 2 (byte string):         values
 *   - Major type 5 (map of count n):      outer container
 *   - Length forms (additional info):     immediate (0..23), uint8
 *                                         (24), uint16 (25), uint32
 *                                         (26)
 *
 * Indefinite-length items (additional info = 31), uint64 lengths
 * (additional info = 27), and any other major type are rejected on
 * decode. The encoder never produces them.
 *
 * The decoder tolerates unknown map keys for forward compatibility:
 * it skips their values if they're primitive (uint / negative int /
 * byte string / text string) and rejects the frame otherwise. Keys
 * 1 and 2 are mandatory and strictly typed.
 */
#include "framing/jp_relay_cbor.h"

#include <errno.h>
#include <stdbool.h>
#include <string.h>

#define CBOR_MT_UINT     0u  /* major type 0 — unsigned integer */
#define CBOR_MT_NINT     1u  /* major type 1 — negative integer */
#define CBOR_MT_BSTR     2u  /* major type 2 — byte string */
#define CBOR_MT_TSTR     3u  /* major type 3 — text string */
#define CBOR_MT_MAP      5u  /* major type 5 — map */

#define CBOR_AI_UINT8    24u
#define CBOR_AI_UINT16   25u
#define CBOR_AI_UINT32   26u
#define CBOR_AI_UINT64   27u
#define CBOR_AI_INDEF    31u

#define KEY_PLEDGE_EUI64 1u
#define KEY_OSCORE_BYTES 2u

/* ------------------------------------------------------------------ */
/* Encode                                                               */
/* ------------------------------------------------------------------ */

/* Number of bytes a CBOR head (initial byte + immediate length bytes)
 * occupies for a value/length of @p n. We never produce uint64-sized
 * encodings (length > 2^32-1) — caller's size check rejects oversized
 * inputs before we get here. */
static size_t head_size(uint32_t n)
{
    if (n <= 23)        return 1;
    if (n <= 0xFFu)     return 2;
    if (n <= 0xFFFFu)   return 3;
    return 5;
}

/* Write a CBOR head with major type @p mt and value/length @p n to
 * @p out. Returns the number of bytes written. Caller must have
 * already verified that head_size(n) bytes are available. */
static size_t write_head(uint8_t *out, uint8_t mt, uint32_t n)
{
    const uint8_t mt_bits = (uint8_t)(mt << 5);
    if (n <= 23) {
        out[0] = mt_bits | (uint8_t)n;
        return 1;
    }
    if (n <= 0xFFu) {
        out[0] = mt_bits | CBOR_AI_UINT8;
        out[1] = (uint8_t)n;
        return 2;
    }
    if (n <= 0xFFFFu) {
        out[0] = mt_bits | CBOR_AI_UINT16;
        out[1] = (uint8_t)(n >> 8);
        out[2] = (uint8_t)n;
        return 3;
    }
    out[0] = mt_bits | CBOR_AI_UINT32;
    out[1] = (uint8_t)(n >> 24);
    out[2] = (uint8_t)(n >> 16);
    out[3] = (uint8_t)(n >> 8);
    out[4] = (uint8_t)n;
    return 5;
}

int jp_relay_cbor_encode(uint8_t *out, size_t out_size,
                         const uint8_t pledge_eui64[JP_RELAY_EUI64_LEN],
                         const uint8_t *oscore_bytes, size_t oscore_len)
{
    if (out == NULL || pledge_eui64 == NULL ||
        (oscore_bytes == NULL && oscore_len > 0)) {
        return -EINVAL;
    }
    if (oscore_len > 0xFFFFFFFFu) {
        return -EINVAL;
    }

    /* The map has 2 entries, each with a uint key (≤23 → 1 B) and a
     * bstr value. Total = 1 (map head) + 2*(1 key + bstr head + bstr
     * data). */
    const size_t needed =
        1u                              /* map(2) head */
      + 1u + head_size(JP_RELAY_EUI64_LEN) + JP_RELAY_EUI64_LEN
      + 1u + head_size((uint32_t)oscore_len) + oscore_len;
    if (out_size < needed) {
        return -ENOMEM;
    }

    uint8_t *p = out;

    /* Map header: major 5, count 2. */
    *p++ = (uint8_t)((CBOR_MT_MAP << 5) | 2u);

    /* { 1: bstr(8) pledge_eui64 } */
    *p++ = (uint8_t)((CBOR_MT_UINT << 5) | KEY_PLEDGE_EUI64);
    p += write_head(p, CBOR_MT_BSTR, JP_RELAY_EUI64_LEN);
    memcpy(p, pledge_eui64, JP_RELAY_EUI64_LEN);
    p += JP_RELAY_EUI64_LEN;

    /* { 2: bstr(N) oscore_bytes } */
    *p++ = (uint8_t)((CBOR_MT_UINT << 5) | KEY_OSCORE_BYTES);
    p += write_head(p, CBOR_MT_BSTR, (uint32_t)oscore_len);
    if (oscore_len > 0) {
        memcpy(p, oscore_bytes, oscore_len);
        p += oscore_len;
    }

    return (int)(p - out);
}

/* ------------------------------------------------------------------ */
/* Decode                                                               */
/* ------------------------------------------------------------------ */

/* Read a CBOR head starting at &cbor[*off]. On success advances *off
 * past the head, writes major type to *mt and the head's argument
 * (the immediate value for uint/nint, the byte count for bstr/tstr,
 * the entry count for map) to *arg, and returns 0. Returns -EINVAL on
 * truncation or on a head that uses uint64 / indefinite-length. */
static int read_head(const uint8_t *cbor, size_t cbor_len, size_t *off,
                     uint8_t *mt, uint32_t *arg)
{
    if (*off >= cbor_len) return -EINVAL;
    const uint8_t initial = cbor[(*off)++];
    *mt = (uint8_t)(initial >> 5);
    const uint8_t info = initial & 0x1Fu;

    if (info <= 23u) {
        *arg = info;
        return 0;
    }
    if (info == CBOR_AI_UINT8) {
        if (*off + 1u > cbor_len) return -EINVAL;
        *arg = cbor[(*off)++];
        return 0;
    }
    if (info == CBOR_AI_UINT16) {
        if (*off + 2u > cbor_len) return -EINVAL;
        *arg = ((uint32_t)cbor[*off] << 8) | (uint32_t)cbor[*off + 1u];
        *off += 2u;
        return 0;
    }
    if (info == CBOR_AI_UINT32) {
        if (*off + 4u > cbor_len) return -EINVAL;
        *arg = ((uint32_t)cbor[*off]       << 24)
             | ((uint32_t)cbor[*off + 1u]  << 16)
             | ((uint32_t)cbor[*off + 2u]  <<  8)
             | ((uint32_t)cbor[*off + 3u]);
        *off += 4u;
        return 0;
    }
    /* uint64 lengths or indefinite-length (info 27 or 31) — not in
     * our spec. */
    return -EINVAL;
}

/* Skip a CBOR value sitting at &cbor[*off]. Only primitive values
 * (uint, negative int, byte string, text string) are skippable —
 * arrays, maps, tags, simple/floats are rejected. Forward-compat policy,
 * the same on the node-side decoder: tolerate future scalar/blob keys,
 * reject anything structurally complex. */
static int skip_value(const uint8_t *cbor, size_t cbor_len, size_t *off)
{
    uint8_t mt;
    uint32_t arg;
    int rc = read_head(cbor, cbor_len, off, &mt, &arg);
    if (rc != 0) return rc;

    switch (mt) {
    case CBOR_MT_UINT:
    case CBOR_MT_NINT:
        return 0;
    case CBOR_MT_BSTR:
    case CBOR_MT_TSTR:
        if (*off + arg > cbor_len) return -EINVAL;
        *off += arg;
        return 0;
    default:
        return -EINVAL;
    }
}

int jp_relay_cbor_decode(const uint8_t *cbor, size_t cbor_len,
                         uint8_t pledge_eui64_out[JP_RELAY_EUI64_LEN],
                         const uint8_t **oscore_out,
                         size_t *oscore_len_out)
{
    if (cbor == NULL || pledge_eui64_out == NULL ||
        oscore_out == NULL || oscore_len_out == NULL) {
        return -EINVAL;
    }

    size_t off = 0;

    /* Outer container: definite-length map. */
    uint8_t mt;
    uint32_t map_count;
    if (read_head(cbor, cbor_len, &off, &mt, &map_count) != 0) {
        return -EINVAL;
    }
    if (mt != CBOR_MT_MAP) {
        return -EINVAL;
    }

    bool got_eui = false;
    bool got_oscore = false;

    for (uint32_t i = 0; i < map_count; i++) {
        /* Key: must be a uint. */
        uint8_t key_mt;
        uint32_t key;
        if (read_head(cbor, cbor_len, &off, &key_mt, &key) != 0) {
            return -EINVAL;
        }
        if (key_mt != CBOR_MT_UINT) {
            return -EINVAL;
        }

        if (key == KEY_PLEDGE_EUI64) {
            /* Value: bstr of exactly 8 bytes. */
            uint8_t val_mt;
            uint32_t val_len;
            if (read_head(cbor, cbor_len, &off, &val_mt, &val_len) != 0) {
                return -EINVAL;
            }
            if (val_mt != CBOR_MT_BSTR || val_len != JP_RELAY_EUI64_LEN) {
                return -EINVAL;
            }
            if (off + val_len > cbor_len) {
                return -EINVAL;
            }
            memcpy(pledge_eui64_out, &cbor[off], JP_RELAY_EUI64_LEN);
            off += val_len;
            got_eui = true;

        } else if (key == KEY_OSCORE_BYTES) {
            /* Value: bstr of any size (aliased into @p cbor). */
            uint8_t val_mt;
            uint32_t val_len;
            if (read_head(cbor, cbor_len, &off, &val_mt, &val_len) != 0) {
                return -EINVAL;
            }
            if (val_mt != CBOR_MT_BSTR) {
                return -EINVAL;
            }
            if (off + val_len > cbor_len) {
                return -EINVAL;
            }
            *oscore_out = &cbor[off];
            *oscore_len_out = val_len;
            off += val_len;
            got_oscore = true;

        } else {
            /* Unknown key — skip its value, leave decoder state intact. */
            if (skip_value(cbor, cbor_len, &off) != 0) {
                return -EINVAL;
            }
        }
    }

    if (!got_eui || !got_oscore) {
        return -EINVAL;
    }
    /* Trailing bytes after the map indicate a malformed frame. */
    if (off != cbor_len) {
        return -EINVAL;
    }
    return 0;
}
