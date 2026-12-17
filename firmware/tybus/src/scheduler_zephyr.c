// SPDX-FileCopyrightText: Copyright 2025-2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "scheduler.h"

LOG_MODULE_DECLARE(tybus, CONFIG_TYBUS_LOG_LEVEL);

K_MSGQ_DEFINE(mBacklogQueue, sizeof(TyBusEvent), CONFIG_TYBUS_MAX_BACKLOG, 4);

static struct k_thread mSchedulerThread;
K_THREAD_STACK_DEFINE(mSchedulerStack, CONFIG_TYBUS_SCHEDULER_STACK_SIZE);

static TyBusSchedulerNotifyFn mNotifyFn;

static void schedulerTask(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	TyBusEvent event;

	for (;;) {
		k_msgq_get(&mBacklogQueue, &event, K_FOREVER);
		if (mNotifyFn != NULL) {
			mNotifyFn(&event);
		}
	}
}

int tyBusSchedulerEventPush(const TyBusEvent *aEvent)
{
	if (k_msgq_put(&mBacklogQueue, aEvent, K_NO_WAIT) != 0) {
		LOG_WRN("queue full, dropping event '%s'",
			aEvent && aEvent->event ? aEvent->event : "(null)");
		return -ENOMEM;
	}
	return 0;
}

void tyBusOnSchedulerEvent(TyBusSchedulerNotifyFn aNotifyFn)
{
	mNotifyFn = aNotifyFn;
}

int tyBusSchedulerInit(void)
{
	k_tid_t id = k_thread_create(&mSchedulerThread, mSchedulerStack,
				     K_THREAD_STACK_SIZEOF(mSchedulerStack), schedulerTask, NULL,
				     NULL, NULL, K_LOWEST_APPLICATION_THREAD_PRIO, 0, K_NO_WAIT);

	k_thread_name_set(id, "tybus");
	return 0;
}
