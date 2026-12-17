// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief   Platform glue: event queue + dispatcher task.
 *
 * Implemented on FreeRTOS (ESP-IDF). Mirrors the smartcam/Zephyr port.
 */
#ifndef TB_SCHEDULER_H_
#define TB_SCHEDULER_H_

#include "tybus.h"

typedef void (*TyBusSchedulerNotifyFn)(const TyBusEvent *aEvent);

/* Queue an event (called from tyBusPublish). Drops the event if the queue
 * is full. */
void tyBusSchedulerEventPush(const TyBusEvent *aEvent);

/* Register the callback that the scheduler task invokes for each event. */
void tyBusOnSchedulerEvent(TyBusSchedulerNotifyFn aNotifyFn);

/* Spawn the scheduler task. */
int tyBusSchedulerInit(void);

#endif // TB_SCHEDULER_H_
