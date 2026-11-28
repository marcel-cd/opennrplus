// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * mesh_chunk.c — see mesh_chunk.h.
 */

#include "mesh_chunk.h"

#include <stdatomic.h>
#include <string.h>

#include "esp_log.h"

#include "framing/tinyframe.h"
#include "modules/slip_bridge/slip_bridge.h"

static const char *TAG = "mesh_chunk";

/* Wire-format constants — MUST match leaf-side mesh_chunk.c. */
#define CHUNK_HDR_SIZE       9
#define CHUNK_FLAG_FIRST     (1u << 0)
#define CHUNK_FLAG_LAST      (1u << 1)

/* mesh_frame v1 wrap (same shape cojp_relay / assignment_relay use). */
#define MESH_FRAME_HDR_SIZE         8
#define MESH_FRAME_VERSION          0x01u
#define MESH_FRAME_TYPE_TINYFRAME   16u
#define MESH_FRAME_GROUP_UNICAST    0x00u

/* SLIP downlink tag — secured K2 path on the EFR. */
#define CHUNK_SLIP_TAG  'D'

/* Slice size budget per chunk. Bounded by the leaf's
 * MESH_FRAME_MAX_PAYLOAD (184 B at last check) minus TF overhead
 * (8 B) minus chunk header (9 B) = 167 B. Use 160 to leave a small
 * margin in case the leaf's MESH_FRAME_MAX_PAYLOAD shrinks (e.g. on
 * a future TSCH config bump). */
#define CHUNK_MAX_SLICE      160u

/* Concurrency contract: multiple tasks call this module (MQTT
 * callbacks, device_ota_relay's worker, leaf_data_cache's send
 * worker), but each chunked TF TYPE has exactly ONE sending task —
 * that is what keeps a leaf's per-type reassembly free of interleaved
 * message_ids. Frame-level interleaving across types is safe
 * (slip_bridge_send serialises per frame; the leaf reassembles per
 * type), so the only cross-task state here is the two id counters —
 * atomic, no lock needed. Neither id carries meaning beyond
 * uniqueness-in-flight (the leaf keys chunk reassembly on message_id
 * + offset, and doesn't rely on seq). */
static atomic_uint_fast16_t s_tf_id;
static atomic_uint_fast16_t s_mesh_frame_seq;

esp_err_t
mesh_chunk_send_peer(const uint8_t target_eui64[8],
                     uint8_t tf_type, uint32_t message_id,
                     const uint8_t *payload, size_t len)
{
    if (target_eui64 == NULL || (payload == NULL && len != 0)) {
        return ESP_ERR_INVALID_ARG;
    }

    /* SLIP frame layout per chunk:
     *   1 (tag) + 8 (eui64) + 8 (mesh_frame v1) + 8 (TF hdr)
     *   + CHUNK_HDR_SIZE (9) + CHUNK_MAX_SLICE (160) = 194 B
     * Stack OK on host (S3) — the task stack carries this comfortably. */
    uint8_t buf[1 + 8 + MESH_FRAME_HDR_SIZE + 8 + CHUNK_HDR_SIZE + CHUNK_MAX_SLICE];
    const size_t mf_off = 1 + 8;
    const size_t tf_off = mf_off + MESH_FRAME_HDR_SIZE;

    /* Special-case empty payload as a single FIRST|LAST chunk with
     * zero slice. Lets `mesh_chunk_send_peer(eui, type, id, NULL, 0)`
     * round-trip without surprise. */
    size_t total_chunks = (len == 0) ? 1
                                     : (len + CHUNK_MAX_SLICE - 1) / CHUNK_MAX_SLICE;
    size_t offset = 0;

    for (size_t i = 0; i < total_chunks; i++) {
        size_t slice_len = (len == 0) ? 0
                                      : (len - offset < CHUNK_MAX_SLICE
                                          ? (len - offset)
                                          : CHUNK_MAX_SLICE);
        uint8_t flags = 0;
        if (i == 0)                  flags |= CHUNK_FLAG_FIRST;
        if (i == total_chunks - 1)   flags |= CHUNK_FLAG_LAST;

        /* Build the TF body = [chunk_hdr][slice]. */
        uint8_t tf_body[CHUNK_HDR_SIZE + CHUNK_MAX_SLICE];
        tf_body[0] = flags;
        tf_body[1] = (uint8_t)(message_id        & 0xFF);
        tf_body[2] = (uint8_t)((message_id >>  8) & 0xFF);
        tf_body[3] = (uint8_t)((message_id >> 16) & 0xFF);
        tf_body[4] = (uint8_t)((message_id >> 24) & 0xFF);
        tf_body[5] = (uint8_t)((uint32_t)offset        & 0xFF);
        tf_body[6] = (uint8_t)(((uint32_t)offset >>  8) & 0xFF);
        tf_body[7] = (uint8_t)(((uint32_t)offset >> 16) & 0xFF);
        tf_body[8] = (uint8_t)(((uint32_t)offset >> 24) & 0xFF);
        if (slice_len > 0) {
            memcpy(&tf_body[CHUNK_HDR_SIZE], &payload[offset], slice_len);
        }

        uint16_t tf_id = (uint16_t)atomic_fetch_add(&s_tf_id, 1) + 1;
        int tf_n = tf_encode(tf_type, tf_id,
                             tf_body, CHUNK_HDR_SIZE + slice_len,
                             &buf[tf_off], sizeof(buf) - tf_off);
        if (tf_n < 0) {
            ESP_LOGW(TAG, "tf_encode failed: %d (chunk %u/%u)",
                     tf_n, (unsigned)i, (unsigned)total_chunks);
            return ESP_FAIL;
        }

        buf[0] = CHUNK_SLIP_TAG;
        memcpy(&buf[1], target_eui64, 8);

        /* mesh_frame v1 — same byte order as the cojp_relay /
         * assignment_relay senders. seq is monotonic across chunks; the
         * leaf doesn't rely on it for chunk reassembly (message_id +
         * offset are the keys) but it's part of the wire format. */
        uint16_t seq = (uint16_t)atomic_fetch_add(&s_mesh_frame_seq, 1) + 1;
        buf[mf_off + 0] = MESH_FRAME_VERSION;
        buf[mf_off + 1] = MESH_FRAME_TYPE_TINYFRAME;
        buf[mf_off + 2] = MESH_FRAME_GROUP_UNICAST;
        buf[mf_off + 3] = 0x00u;
        buf[mf_off + 4] = (uint8_t)(seq & 0xFF);
        buf[mf_off + 5] = (uint8_t)((seq >> 8) & 0xFF);
        buf[mf_off + 6] = (uint8_t)((unsigned)tf_n & 0xFF);
        buf[mf_off + 7] = (uint8_t)(((unsigned)tf_n >> 8) & 0xFF);

        size_t total_b = tf_off + (size_t)tf_n;
        esp_err_t err = slip_bridge_send(buf, total_b);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "slip_bridge_send failed at chunk %u/%u: %s",
                     (unsigned)i, (unsigned)total_chunks,
                     esp_err_to_name(err));
            return ESP_FAIL;
        }
        offset += slice_len;
    }

    ESP_LOGI(TAG, "→ EFR '%c' eui=%02x%02x…%02x%02x  TF(0x%02x) chunks=%u "
                  "msg_id=%u total=%u B",
             CHUNK_SLIP_TAG,
             target_eui64[0], target_eui64[1],
             target_eui64[6], target_eui64[7],
             tf_type, (unsigned)total_chunks,
             (unsigned)message_id, (unsigned)len);
    return ESP_OK;
}
