// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   mqtt_priv.h
 * @brief  Internals shared by the mqtt module's files (not an API):
 *         mqtt.c (client, state machine), mqtt_sub.c (subscriptions,
 *         reassembly), mqtt_pub.c (publishing).
 */
#ifndef MOD_MQTT_PRIV_H
#define MOD_MQTT_PRIV_H

/* sdkconfig.h pins CONFIG_MQTT_PROTOCOL_5 before the esp-mqtt headers,
 * which #ifdef on it at file scope; only mqtt_client.h (it pulls in the
 * v5 extensions itself). */
#include "sdkconfig.h"

#include "mqtt_client.h"

#include <stdbool.h>

/* The publish queue and its task (mqtt_pub.c), from mqtt_init(). */
esp_err_t mqtt_pub_init(void);

/* The live client, NULL before enrolment (mqtt.c). */
esp_mqtt_client_handle_t mqtt_priv_client(void);

/* The gateway's ID, the `tb/<id>/` prefix (mqtt_cfg.c). */
const char *mqtt_priv_client_id(void);
/* The `cert-fingerprint` user property for publishes, or NULL. */
mqtt5_user_property_handle_t mqtt_priv_props(void);
/* Reload URI, credentials, ID and mTLS material; true if any changed. */
bool mqtt_cfg_load(void);
/* A client for the loaded configuration; NULL before enrolment (or a
 * plain mqtt:// URI in a release build). */
esp_mqtt_client_handle_t mqtt_cfg_build_client(void);
const char *mqtt_cfg_uri(void);
/* The cert fingerprint, "(none)" before enrolment (for the log). */
const char *mqtt_cfg_fp(void);
bool mqtt_cfg_mtls_ready(void);

/* (Re-)subscribe every registered topic under the current ID, on each
 * connect (mqtt_sub.c). */
void mqtt_sub_resubscribe_all(void);
/* MQTT_EVENT_DATA: one piece of a message; the topic's handler gets the
 * whole message (mqtt_sub.c, the esp-mqtt task). */
void mqtt_sub_on_data(esp_mqtt_event_handle_t evt);

#endif /* MOD_MQTT_PRIV_H */
