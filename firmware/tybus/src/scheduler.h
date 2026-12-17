// SPDX-FileCopyrightText: Copyright 2025-2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Scheduler — the OS-specific part behind tybus: one queue, one thread,
 * one notify callback. tybus.c calls tyBusSchedulerEventPush() from any
 * context and tyBusOnSchedulerEvent() once at init.
 */

#ifndef TYBUS_SCHEDULER_H_
#define TYBUS_SCHEDULER_H_

#include <tybus/tybus.h>

typedef void (*TyBusSchedulerNotifyFn)(const TyBusEvent *aEvent);

int tyBusSchedulerEventPush(const TyBusEvent *aEvent);
void tyBusOnSchedulerEvent(TyBusSchedulerNotifyFn aNotifyFn);
int tyBusSchedulerInit(void);

#endif /* TYBUS_SCHEDULER_H_ */
