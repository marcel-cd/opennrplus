// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   mqtt.h
 * @brief  MQTT client module.
 *
 * Subscribes: NET_EVENT_UP, NET_EVENT_DOWN
 * Publishes:  BROKER_EVENT_CONNECTED, BROKER_EVENT_DISCONNECTED (a
 *             session ended), BROKER_EVENT_CONNECT_FAILED (an attempt
 *             failed without a session, once per attempt)
 *
 * The client starts only when NET_UP fires; retries on drop. Broker URI,
 * credentials, and gateway code come from Kconfig.
 */
#ifndef MOD_MQTT_H
#define MOD_MQTT_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

esp_err_t mqtt_init(void);
bool      mqtt_is_connected(void);

/**
 * Publish JSON to "tb/{gw}/<suffix>" where {gw} is the gateway's code
 * (the one its cloud gave it, identity.h).
 * Copied and queued, never waiting on the network (mqtt_pub.c): 0, or -1
 * if not connected, too long or the queue is full. QoS 1, retain=0, no
 * ACK awaited.
 *
 * `len = 0` means strlen(json_payload).
 *
 * MQTT v5 content-type = "application/json" so the cloud's
 * MqttIngressService routes to the legacy Zod path. New code should
 * prefer mqtt_publish_tb_proto() (cloud-uplink_001.proto, "Format
 * selection").
 */
int mqtt_publish_tb(const char *suffix, const char *json_payload, size_t len);

/**
 * Publish a nanopb-encoded onrp.cloud.UplinkEnvelope payload to
 * "tb/{gw}/<suffix>" with MQTT v5 content-type
 * "application/x-protobuf". The cloud uses this to route to the
 * protobuf decoder. Same QoS/retain/return contract as
 * mqtt_publish_tb().
 *
 * `len` is the encoded byte count (not 0-terminated; required).
 */
int mqtt_publish_tb_proto(const char *suffix, const void *buf, size_t len);

/**
 * @brief Everything published went: nothing waits in the queue, and
 *        esp-mqtt's outbox is empty (a QoS 1 message stays there until
 *        the broker's PUBACK). Before a restart that must not lose a
 *        message, such as the gateway's own update (gw_image_rx.c).
 *        May wait for the client's lock: not from the mqtt task.
 */
bool mqtt_all_sent(void);
/* The same, retained: the broker keeps the last one for the cloud (the
 * settings). */
int mqtt_publish_tb_proto_retained(const char *suffix, const void *buf, size_t len);

/**
 * A node's message: as mqtt_publish_tb_proto(), but kept when it cannot go
 * at once (no connection to the broker, the queue full) and sent, in
 * order, when the connection is there. The list holds 256 KiB; full, its
 * oldest message goes for the new one. Not kept over a restart.
 * @return 0 handed over or kept, -1 refused (too long for a kept record,
 *         no memory for the list)
 */
int mqtt_publish_tb_proto_kept(const char *suffix, const void *buf, size_t len);

/** For the diagnostics: nodes' messages kept now, and those that went for
 *  newer ones since the start. */
void mqtt_hold_counts(uint32_t *held, uint32_t *dropped);

/* Publishes enqueued and refused since boot (the diagnostics). */
void mqtt_counts(uint32_t *ok, uint32_t *failed);

/**
 * Publish an opaque payload (e.g. OSCORE-wrapped CBOR for the CoJP
 * provisioning flow) to "tb/{gw}/<suffix>" with MQTT v5
 * content-type "application/octet-stream". Cloud's MqttIngressService
 * routes this to the OSCORE/raw handler. Same QoS/retain/return
 * contract as the other helpers.
 */
int mqtt_publish_tb_raw(const char *suffix, const void *buf, size_t len);

/**
 * Callback for incoming PUBLISH on a subscribed topic.
 *
 * `topic` is *not* NUL-terminated; use `topic_len`. `data` is the raw
 * payload bytes (also not NUL-terminated). Both pointers are owned by
 * esp-mqtt's event-loop frame and become invalid on return — copy out
 * anything you need to keep.
 *
 * Called on the esp-mqtt task. Keep work small or hand off via tybus
 * publish; do NOT block on broker round-trips from inside the handler.
 */
typedef void (*mqtt_data_handler_t)(const char   *topic,
                                    size_t        topic_len,
                                    const void   *data,
                                    size_t        data_len,
                                    void         *user);

/**
 * Register interest in `tb/<gateway>/<suffix>` (e.g. suffix
 * "dev/+/cmd"). The mqtt module fills in the gateway's code — the
 * same one publishes use — and (re-)issues the SUBSCRIBE every time
 * the broker session connects, so callers know nothing about
 * reconnects or a new cloud (a new code applies on the next connect).
 *
 * Static, no unsubscribe path. The `suffix` and `user` pointers must
 * remain valid for the lifetime of the program (typically a string
 * literal in the caller).
 *
 * Returns ESP_OK or ESP_ERR_NO_MEM if the static slot table is full.
 */
esp_err_t mqtt_subscribe_tb(const char         *suffix,
                            int                 qos,
                            mqtt_data_handler_t handler,
                            void               *user);

/**
 * A downlink taken piece by piece as esp-mqtt hands it over, never joined
 * in RAM (a node update file, up to the update partition's
 * slot). @p off where the piece starts in the message (0: the first),
 * @p total the message's length; pieces come in order on the esp-mqtt
 * task, one message at a time. A message that breaks off is followed by
 * the next one's piece at 0.
 */
typedef void (*mqtt_piece_handler_t)(size_t off, size_t total, const uint8_t *data,
                                     size_t len, void *user);

/** As mqtt_subscribe_tb(), with pieces instead of a whole message. */
esp_err_t mqtt_subscribe_tb_pieces(const char *suffix, int qos, mqtt_piece_handler_t handler,
                                   void *user);

#endif /* MOD_MQTT_H */
