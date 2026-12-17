// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief   tybus — dispatcher. Platform glue lives in scheduler.c.
 */
#include "tybus.h"
#include "scheduler.h"

#include <string.h>
#include "esp_log.h"
#include "sdkconfig.h"

static const char *TAG = "bus";

static size_t           mSubscriberCount;
static TyBusSubscriber *mSubscriber[CONFIG_TB_MAX_SUBSCRIBERS];
static volatile bool    mInitialized;

/* Walk the subscriber's transition table and fire any row that matches
 * the current state + event + guard. Returns true if at least one row
 * matched. */
static bool handleEvent(TyBusSubscriber *aSubscriber, const TyBusEvent *aEvent)
{
	bool handled = false;

	for (size_t i = 0; i < aSubscriber->tableRowCount; i++) {
		const TyBusStateTableRow *row = &aSubscriber->table[i];

		bool state_match = (aSubscriber->currentState == row->state) || (row->state == NULL);
		bool event_match = (aEvent->event == row->event);
		bool guard_ok    = (row->conditionCheck == NULL) || row->conditionCheck();

		if (!(state_match && event_match && guard_ok)) {
			continue;
		}

		/* Fire exit action from the previous state only if we're about
		 * to transition. Matches smartcam semantics. */
		if (aSubscriber->exitAction && row->nextState) {
			aSubscriber->exitAction(aEvent);
		}

		if (row->entryAction) {
			row->entryAction(aEvent);
		}

		if (row->nextState) {
			aSubscriber->currentState = row->nextState;
		}

		if (row->exitAction) {
			aSubscriber->exitAction = row->exitAction;
		}

		handled = true;
		if (row->stop) {
			break;
		}
	}
	return handled;
}

static void onSchedulerNotify(const TyBusEvent *aEvent)
{
	if (!aEvent || !aEvent->event) {
		ESP_LOGW(TAG, "dispatch: NULL event");
		return;
	}
	bool any_handled = false;
	ESP_LOGD(TAG, "dispatch '%s'", aEvent->event);
	for (size_t i = 0; i < mSubscriberCount; i++) {
		any_handled |= handleEvent(mSubscriber[i], aEvent);
	}
	if (!any_handled) {
		ESP_LOGD(TAG, "no subscriber for '%s'", aEvent->event);
	}
}

int tyBusInit(void)
{
	if (mInitialized) {
		return 0;
	}
	mSubscriberCount = 0;
	memset(mSubscriber, 0, sizeof(mSubscriber));
	if (tyBusSchedulerInit() != 0) {
		return -1;
	}
	tyBusOnSchedulerEvent(onSchedulerNotify);
	mInitialized = true;
	ESP_LOGI(TAG, "tybus initialized");
	return 0;
}

int tyBusSubscribe(TyBusSubscriber *aSubscriber)
{
	if (!aSubscriber) {
		return -1;
	}
	if (mSubscriberCount >= CONFIG_TB_MAX_SUBSCRIBERS) {
		ESP_LOGE(TAG, "subscriber limit reached (%d); bump CONFIG_TB_MAX_SUBSCRIBERS",
		         CONFIG_TB_MAX_SUBSCRIBERS);
		return -1;
	}
	mSubscriber[mSubscriberCount++] = aSubscriber;
	ESP_LOGI(TAG, "subscriber '%s' registered (initial state '%s')",
	         aSubscriber->name,
	         aSubscriber->currentState ? aSubscriber->currentState : "(none)");
	return 0;
}

int tyBusPublish(const char *aEventName, void *aData, size_t aDataLen)
{
	if (!aEventName) {
		return -1;
	}
	TyBusEvent evt = {
		.event     = aEventName,
		.data_type = 0,
		.data      = aData,
		.dataLen   = aDataLen,
	};
	tyBusSchedulerEventPush(&evt);
	return 0;
}
