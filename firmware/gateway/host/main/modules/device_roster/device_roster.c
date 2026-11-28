// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * device_roster.c — see device_roster.h.
 *
 * Three storage forms for the same data, each chosen for the layer
 * it serves:
 *
 *   Protobuf (on the wire) — post-cutover (cloud `10e9385`)
 *     ───────────────────────────────────────────────────────────────
 *     tb/<gw>/devices/roster          DownlinkEnvelope.devices_roster
 *                                     QoS 1, retained
 *     tb/<gw>/devices/joined          DownlinkEnvelope.device_joined
 *                                     QoS 1, not retained (cache hint)
 *
 *     DevicesRoster { string tenant_id; repeated DeviceRosterEntry
 *                     devices; Timestamp generated_at; }
 *     DeviceRosterEntry { bytes eui64; string serial; }
 *     DeviceJoined { bytes eui64; string serial; Timestamp joined_at; }
 *
 *     The variable-length string/bytes/repeated fields decode via
 *     nanopb pb_callback_t — no max_size hints in the shared proto
 *     `.options` for these, so we install per-field decode callbacks
 *     that write straight into application buffers.
 *
 *   Binary blob (NVS — CFG_DEVICE_ROSTER)
 *     ───────────────────────────────────────────────────────────────
 *     [magic 4 B][version 1 B][reserved 3 B][generated_at_unix_s 8 B]
 *     [count 2 B][reserved 2 B]
 *     [entry × count]  where each entry =
 *         [eui64 8 B][hw_model 1 B][long_rd_id 4 B LE]
 *
 *     Header = 20 B fixed. 500 entries × 13 B = 6500 B, under the
 *     CFG_DEVICE_ROSTER cap.
 *
 *   RAM cache (this file's s_cache)
 *     ───────────────────────────────────────────────────────────────
 *     Same packed layout as the NVS blob. Built on boot from NVS,
 *     replaced wholesale on every retained `devices/roster` push,
 *     mutated single-entry by `devices/joined` hints (without NVS
 *     rewrite — the retained roster is the source of truth and will
 *     re-issue on the next broker reconnect).
 *
 * Every push is diffed against the cache first; the change listener
 * (slip_fleet) forwards added / changed / dropped entries to the radio,
 * whose fleet table must learn a new node's Long RD ID before the node
 * uses it (the cloud publishes the roster before the Join_Response).
 *
 * The on-air address is the 32-bit Long RD ID (TS 103 636-4 4.2.3.2).
 * It arrives in the roster entry's `short_addr` field (uint32 on the
 * wire; the proto is append-only, so the field keeps its name).
 */

#include "device_roster.h"

#include <stdatomic.h>
#include <string.h>

#include "esp_log.h"

#include "pb_decode.h"
#include "cloud-downlink_001.pb.h"

#include "bus/events.h"
#include "bus/tybus.h"
#include "cloud/identity.h"
#include "config/config.h"
#include "config/config_keys.h"
#include "modules/mqtt/mqtt.h"

static const char *TAG = "device_roster";

#define ROSTER_TOPIC          "devices/roster"  /* below tb/<gw>/ */
#define ROSTER_MAGIC          0x52535452u  /* "RSTR" (LE) */
/* Bump on every on-disk schema change. v6 widens the per-entry address
 * to the 32-bit Long RD ID. v5 added the per-entry 16-bit
 * short address. v4 dropped the per-entry `serial`
 * string (gateway no longer routes by deviceCode — MQTT topic axis is
 * the leaf's EUI-64 hex) and shrinks `hw_model` from a 16-char string
 * to a 1-byte hw-type code (see shared/entities/hw-models.ts). Caches
 * written under any older version are silently dropped by
 * load_from_nvs and re-populated from the next retained-roster push. */
#define ROSTER_VERSION        6u
/* Capacity lives in device_roster.h (DEVICE_ROSTER_MAX_ENTRIES) so
 * other per-leaf tables can size against it. */
#define ROSTER_MAX_ENTRIES    DEVICE_ROSTER_MAX_ENTRIES

/* 8 + 1 + 4 = 13 bytes per entry (packed: the NVS blob is this array).
 * 500 entries × 13 B = 6500 B; fits under the CFG_DEVICE_ROSTER cap. */
struct __attribute__((packed)) roster_entry {
    uint8_t  eui64[8];
    uint8_t  hw_model;    /* 1..255 hw-type code, 0 = unknown */
    uint32_t long_rd_id;  /* 0x00000001..0xFFFFFFFD, 0 = none allocated */
};
_Static_assert(sizeof(struct roster_entry) == 13,
               "roster entry packing must stay 8 + 1 + 4 = 13 bytes");

/* Highest Long RD ID a device may have: 0xFFFFFFFE is the backend and
 * 0xFFFFFFFF the broadcast address (TS 103 636-4 table 4.2.3.2-1). */
#define ROSTER_LONG_RD_ID_MAX 0xFFFFFFFDu

/* Packed so the on-disk layout is 20 bytes regardless of compiler
 * tail-padding for uint64_t. Direct reads/writes are compiled to
 * byte-wise loads on alignment-1 packed members; no misaligned
 * accesses on xtensa. */
struct __attribute__((packed)) roster_blob_hdr {
    uint32_t magic;
    uint8_t  version;
    uint8_t  _rsv0[3];
    /* Unix-epoch seconds from the proto Timestamp `generated_at` on
     * the last applied roster push. Used to ignore stale retained
     * replays after a broker swap. */
    uint64_t generated_at_unix_s;
    uint16_t count;
    uint16_t _rsv1;
};
_Static_assert(sizeof(struct roster_blob_hdr) == 20,
               "roster header must stay 20 bytes (packed)");

/* Same packed shape as the on-disk blob. Used for both the live
 * cache and the apply_roster_proto scratch buffer so the swap is a
 * single memcpy with a matching type. */
struct roster_blob {
    struct roster_blob_hdr hdr;
    struct roster_entry    entries[ROSTER_MAX_ENTRIES];
};

static struct roster_blob s_cache;
static _Atomic uint16_t   s_cache_count;

static bool  s_subscribed;

static device_roster_change_fn s_change_cb;

/* ------------------------------------------------------------------ */
/* NVS load / store                                                     */
/* ------------------------------------------------------------------ */

static esp_err_t persist_to_nvs(void)
{
    size_t blob_len = sizeof(struct roster_blob_hdr)
                    + (size_t)s_cache.hdr.count * sizeof(struct roster_entry);
    return config_set_blob(CFG_DEVICE_ROSTER, &s_cache, blob_len);
}

static void load_from_nvs(void)
{
    size_t actual = 0;
    esp_err_t err = config_get_blob(CFG_DEVICE_ROSTER, &s_cache,
                                    sizeof(s_cache), &actual);
    if (err != ESP_OK || actual < sizeof(struct roster_blob_hdr)) {
        /* Treat a missing / short NVS blob as cold start. Zero the
         * whole cache so the stale-payload comparison in
         * apply_roster_proto doesn't see leftover bytes (the static's
         * zero-init covers first boot; this covers re-init paths). */
        memset(&s_cache, 0, sizeof(s_cache));
        atomic_store(&s_cache_count, 0);
        return;
    }
    if (s_cache.hdr.magic != ROSTER_MAGIC ||
        s_cache.hdr.version != ROSTER_VERSION) {
        ESP_LOGW(TAG, "ignoring NVS roster with bad header "
                      "(magic=0x%08x version=%u) — clearing",
                 (unsigned)s_cache.hdr.magic, s_cache.hdr.version);
        /* The blob came from a previous schema generation. We've
         * already memcpy'd its bytes into s_cache, so the stale
         * generated_at_* value is now sitting in RAM and the
         * stale-push comparison would reject every fresh roster
         * (1.7e9 < 2e13). Zero the cache so the next retained
         * push lands cleanly. */
        memset(&s_cache, 0, sizeof(s_cache));
        atomic_store(&s_cache_count, 0);
        return;
    }
    if (s_cache.hdr.count > ROSTER_MAX_ENTRIES) {
        ESP_LOGW(TAG, "NVS roster count %u > max %u — truncating",
                 s_cache.hdr.count, ROSTER_MAX_ENTRIES);
        s_cache.hdr.count = ROSTER_MAX_ENTRIES;
    }
    atomic_store(&s_cache_count, s_cache.hdr.count);
    ESP_LOGI(TAG, "loaded %u entries from NVS (generated_at_unix_s=%llu)",
             (unsigned)s_cache.hdr.count,
             (unsigned long long)s_cache.hdr.generated_at_unix_s);
}

/* ------------------------------------------------------------------ */
/* DevicesRoster decode — repeated-entry callback                       */
/* ------------------------------------------------------------------ */

struct roster_decode_ctx {
    /* Scratch buffer the callback writes entries into. */
    struct roster_blob *next;
    uint16_t            count;
    bool                truncated;
};

/* Fires once per DeviceRosterEntry. nanopb populates `entry.eui64`
 * (fixed-length 8 B) and `entry.serial` (NUL-terminated, ≤31 chars
 * + NUL) directly from the static-sized fields declared in
 * cloud-downlink_001.options. */
static bool decode_devices_array(pb_istream_t *stream,
                                 const pb_field_t *field, void **arg)
{
    (void)field;
    struct roster_decode_ctx *ctx = *(struct roster_decode_ctx **)arg;

    onrp_cloud_DeviceRosterEntry entry = onrp_cloud_DeviceRosterEntry_init_zero;
    if (!pb_decode(stream, onrp_cloud_DeviceRosterEntry_fields, &entry)) {
        ESP_LOGW(TAG, "roster entry %u decode failed: %s",
                 ctx->count, PB_GET_ERROR(stream));
        return false;
    }

    if (ctx->count >= ROSTER_MAX_ENTRIES) {
        /* Logged once after the outer decode via the `truncated` flag. */
        ctx->truncated = true;
        return true;
    }

    /* eui64 is fixed-length 8 B per .options — copy verbatim.
     * hw_model is a uint32 on the wire (1..255 code, see
     * shared/entities/hw-models.ts) — we cache the low byte. The
     * proto's `serial` field is decoded (it has size hints) but the
     * gateway no longer stores or routes by deviceCode: MQTT topics
     * are eui64-hex-axed and the leaf sends its own serial via CoJP
     * direct to the cloud. */
    memcpy(ctx->next->entries[ctx->count].eui64, entry.eui64, 8);
    ctx->next->entries[ctx->count].hw_model = (uint8_t)entry.hw_model;
    if (entry.short_addr > ROSTER_LONG_RD_ID_MAX) {
        ESP_LOGW(TAG, "roster entry %u: Long RD ID 0x%08x reserved "
                      "— treated as none",
                 ctx->count, (unsigned)entry.short_addr);
        entry.short_addr = 0;
    }
    /* `short_addr` on the wire carries the Long RD ID (see top). */
    ctx->next->entries[ctx->count].long_rd_id = entry.short_addr;

    ctx->count++;
    return true;
}

/* Submsg-callback hook — fires once nanopb has selected the
 * devices_roster variant and zero-initialised its union storage,
 * before the variant's inner fields are decoded (see
 * pb_decode.c::decode_callback_field §SUBMSG_W_CB). Installs the
 * per-entry callback on the freshly-cleared DevicesRoster struct
 * AND threads the roster_decode_ctx pointer through (via `*arg`,
 * which receives the env.cb_payload.arg the caller pre-set). */
static bool roster_setup_cb(pb_istream_t *s,
                            const pb_field_t *field, void **arg)
{
    (void)s;
    if (field->tag != onrp_cloud_DownlinkEnvelope_devices_roster_tag) {
        return true;  /* not our variant — nanopb proceeds normally */
    }
    onrp_cloud_DevicesRoster *dr = field->pData;
    dr->devices.funcs.decode = decode_devices_array;
    dr->devices.arg          = *arg;
    return true;
}

static const struct roster_entry *
find_entry(const struct roster_blob *b, uint16_t count, const uint8_t eui64[8])
{
    for (uint16_t i = 0; i < count; i++) {
        if (memcmp(b->entries[i].eui64, eui64, 8) == 0) {
            return &b->entries[i];
        }
    }
    return NULL;
}

/* Report every entry @p next adds, changes or drops relative to the
 * cache. O(n²) memcmp over ≤ 500 entries — a few ms, and only on a
 * roster push. */
static void diff_against_cache(const struct roster_blob *next)
{
    device_roster_change_fn cb = s_change_cb;
    if (cb == NULL) return;

    uint16_t old_n = atomic_load(&s_cache_count);
    unsigned changed = 0, removed = 0;
    for (uint16_t i = 0; i < next->hdr.count; i++) {
        const struct roster_entry *e = &next->entries[i];
        const struct roster_entry *o = find_entry(&s_cache, old_n, e->eui64);
        if (o != NULL && o->hw_model == e->hw_model &&
            o->long_rd_id == e->long_rd_id) {
            continue;
        }
        cb(e->eui64, e->hw_model, e->long_rd_id, false);
        changed++;
    }
    for (uint16_t i = 0; i < old_n; i++) {
        const struct roster_entry *o = &s_cache.entries[i];
        if (find_entry(next, next->hdr.count, o->eui64) == NULL) {
            cb(o->eui64, o->hw_model, o->long_rd_id, true);
            removed++;
        }
    }
    if (changed || removed) {
        ESP_LOGI(TAG, "roster diff: %u added/changed, %u removed",
                 changed, removed);
    }
}

/* Convert proto Timestamp to a uint64 monotonic-comparable form.
 * Seconds-since-epoch fits in uint64_t with absurd headroom; we drop
 * nanos to keep the apples-to-apples comparison against cached value.
 * Returns 0 if has_generated_at is false. */
static uint64_t ts_to_cmp(bool has, const google_protobuf_Timestamp *ts)
{
    if (!has) return 0;
    if (ts->seconds < 0) return 0;
    return (uint64_t)ts->seconds;
}

static void apply_roster_proto(const uint8_t *body, size_t body_len)
{
    onrp_cloud_DownlinkEnvelope env = onrp_cloud_DownlinkEnvelope_init_zero;

    /* Scratch buffer for the new roster, built up by the entries
     * callback. Atomically swapped into s_cache on success. */
    static struct roster_blob next;
    memset(&next, 0, sizeof(next));
    next.hdr.magic   = ROSTER_MAGIC;
    next.hdr.version = ROSTER_VERSION;

    struct roster_decode_ctx ctx = {
        .next      = &next,
        .count     = 0,
        .truncated = false,
    };

    /* Install decode_devices_array via the submsg_callback hook
     * (cb_payload on DownlinkEnvelope, generated because
     * devices_roster has submsg_callback:true in
     * cloud-downlink_001.options). Setting it directly on the union
     * variant doesn't work — nanopb's oneof dispatch zero-inits the
     * variant before the inner-field decode loop runs, wiping any
     * pre-installed callback. The hook fires AFTER the zero-init
     * and lets us reattach the callback on the fresh variant
     * struct.
     *
     * The ctx pointer rides through `cb_payload.arg`; setup_cb
     * threads it into `dr->devices.arg` so decode_devices_array
     * receives it via its own `arg` parameter. */
    env.cb_payload.funcs.decode = roster_setup_cb;
    env.cb_payload.arg          = &ctx;

    pb_istream_t stream = pb_istream_from_buffer(body, body_len);
    if (!pb_decode(&stream, onrp_cloud_DownlinkEnvelope_fields, &env)) {
        ESP_LOGW(TAG, "DownlinkEnvelope decode failed: %s",
                 PB_GET_ERROR(&stream));
        return;
    }
    if (env.which_payload != onrp_cloud_DownlinkEnvelope_devices_roster_tag) {
        ESP_LOGW(TAG, "unexpected variant tag=%u on devices/roster",
                 (unsigned)env.which_payload);
        return;
    }
    if (ctx.truncated) {
        ESP_LOGW(TAG, "roster had > %u entries — accepted first %u",
                 ROSTER_MAX_ENTRIES, ctx.count);
    }

    uint64_t generated_at_cmp = ts_to_cmp(
        env.payload.devices_roster.has_generated_at,
        &env.payload.devices_roster.generated_at);

    /* Stale-payload check: cloud bumps generated_at on every commit,
     * so a value < cached means we just got a stale retained replay
     * after a broker rollback. Use < (not <=) so a same-ts replay
     * re-installs (covers cloud restore-from-backup that emits an
     * identical roster). */
    if (generated_at_cmp != 0 &&
        generated_at_cmp < s_cache.hdr.generated_at_unix_s) {
        ESP_LOGW(TAG, "roster generated_at %llu < cached %llu — "
                      "ignoring stale push",
                 (unsigned long long)generated_at_cmp,
                 (unsigned long long)s_cache.hdr.generated_at_unix_s);
        return;
    }

    next.hdr.generated_at_unix_s = generated_at_cmp;
    next.hdr.count = ctx.count;

    diff_against_cache(&next);

    /* Atomic swap: copy → publish new count. Lookup sees either the
     * full old table or the full new one, never a half-overwrite. */
    memcpy(&s_cache, &next, sizeof(next));
    atomic_store(&s_cache_count, next.hdr.count);

    esp_err_t err = persist_to_nvs();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "NVS persist failed: %s — RAM cache still active",
                 esp_err_to_name(err));
    }

    ESP_LOGI(TAG, "roster updated: %u entries (generated_at=%llu)",
             (unsigned)next.hdr.count,
             (unsigned long long)generated_at_cmp);
}

/* ------------------------------------------------------------------ */
/* Public lookups                                                       */
/* ------------------------------------------------------------------ */

esp_err_t device_roster_lookup_hw_model(const uint8_t eui64[8],
                                        uint8_t *out_hw_model)
{
    if (eui64 == NULL || out_hw_model == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    uint16_t count = atomic_load(&s_cache_count);
    for (uint16_t i = 0; i < count; i++) {
        if (memcmp(s_cache.entries[i].eui64, eui64, 8) == 0) {
            *out_hw_model = s_cache.entries[i].hw_model;
            return ESP_OK;
        }
    }
    return ESP_ERR_NOT_FOUND;
}

void device_roster_iter(device_roster_visit_fn visitor, void *user)
{
    if (visitor == NULL) return;
    uint16_t count = atomic_load(&s_cache_count);
    for (uint16_t i = 0; i < count; i++) {
        if (!visitor(s_cache.entries[i].eui64,
                     s_cache.entries[i].hw_model,
                     s_cache.entries[i].long_rd_id, user)) {
            return;
        }
    }
}

void device_roster_set_change_cb(device_roster_change_fn cb)
{
    s_change_cb = cb;
}

/* ------------------------------------------------------------------ */
/* MQTT subscribe                                                       */
/* ------------------------------------------------------------------ */

static void on_roster(const char *topic, size_t topic_len,
                      const void *data, size_t data_len, void *user)
{
    (void)user; (void)topic; (void)topic_len;
    apply_roster_proto((const uint8_t *)data, data_len);
}

static esp_err_t register_subscriptions(void)
{
    if (s_subscribed) return ESP_OK;
    /* mqtt fills in tb/<serial>/ on every connect, so a re-enrol under
     * a new serial needs nothing here. */
    esp_err_t err = mqtt_subscribe_tb(ROSTER_TOPIC, /*qos=*/1, on_roster, NULL);
    if (err != ESP_OK) return err;
    s_subscribed = true;
    return ESP_OK;
}

static void on_enrolled(const TyBusEvent *e)
{
    (void)e;
    (void)register_subscriptions();
}

static const TyBusStateTableRow kTable[] = {
    { NULL, CLOUD_EVENT_ENROLLED, NULL, on_enrolled, NULL, NULL, false },
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER(
    "device_roster", kTable, TB_TABLE_ROW_COUNT(kTable), NULL);

esp_err_t device_roster_init(void)
{
    load_from_nvs();
    tyBusSubscribe(&s_sub);

    if (identity_is_enrolled()) {
        (void)register_subscriptions();
    }
    ESP_LOGI(TAG, "armed (cache: %u entries; will subscribe to "
                  "tb/<gw>/devices/roster when enrolled)",
             (unsigned)atomic_load(&s_cache_count));
    return ESP_OK;
}
