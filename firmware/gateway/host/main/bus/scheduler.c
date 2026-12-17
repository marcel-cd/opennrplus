// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
#include "scheduler.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "sdkconfig.h"

static const char *TAG = "bus_sched";

static QueueHandle_t           mBacklogQueue;
static TyBusSchedulerNotifyFn  mNotifyFn;

static void schedulerTask(void *arg)
{
	TyBusEvent event;
	for (;;) {
		if (xQueueReceive(mBacklogQueue, &event, portMAX_DELAY) == pdTRUE) {
			ESP_LOGD(TAG, "event received: %s", event.event);
			if (mNotifyFn) {
				mNotifyFn(&event);
			}
		}
	}
}

void tyBusSchedulerEventPush(const TyBusEvent *aEvent)
{
	if (!mBacklogQueue) {
		ESP_LOGW(TAG, "publish before init; dropping %s",
		         aEvent ? aEvent->event : "NULL");
		return;
	}
	if (xQueueSend(mBacklogQueue, aEvent, 0) != pdTRUE) {
		ESP_LOGW(TAG, "queue full; dropping event '%s'",
		         aEvent->event ? aEvent->event : "NULL");
	}
}

void tyBusOnSchedulerEvent(TyBusSchedulerNotifyFn aNotifyFn)
{
	mNotifyFn = aNotifyFn;
}

int tyBusSchedulerInit(void)
{
	if (mBacklogQueue) {
		return 0; /* idempotent */
	}
	mBacklogQueue = xQueueCreate(CONFIG_TB_MAX_BACKLOG, sizeof(TyBusEvent));
	if (!mBacklogQueue) {
		ESP_LOGE(TAG, "queue alloc failed");
		return -1;
	}
	BaseType_t ok = xTaskCreate(schedulerTask, "ty_sched",
	                            CONFIG_TB_SCHED_STACK, NULL,
	                            CONFIG_TB_SCHED_PRIO, NULL);
	if (ok != pdPASS) {
		ESP_LOGE(TAG, "task spawn failed");
		return -1;
	}
	return 0;
}
