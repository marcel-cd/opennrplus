// SPDX-FileCopyrightText: Copyright 2025-2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include <stdbool.h>
#include <stdint.h>

#include <zephyr/logging/log.h>

#include <tybus/tybus.h>

#include "scheduler.h"

LOG_MODULE_REGISTER(tybus, CONFIG_TYBUS_LOG_LEVEL);

static size_t mSubscriberCount;
static TyBusSubscriber *mSubscriber[CONFIG_TYBUS_MAX_SUBSCRIBERS];
static volatile bool mInitialized;

static bool handleEvent(TyBusSubscriber *aSubscriber, const TyBusEvent *aEvent)
{
	bool eventHandled = false;

	for (size_t i = 0; i < aSubscriber->tableRowCount; i++) {
		const TyBusStateTableRow *row = &aSubscriber->table[i];

		if (aEvent->event != row->event) {
			continue;
		}
		if (row->state != NULL && aSubscriber->currentState != row->state) {
			continue;
		}
		if (row->conditionCheck != NULL && !row->conditionCheck()) {
			continue;
		}

		/* Run the exit action of the previous state — only when the
		 * row actually causes a transition (nextState != NULL). */
		if (aSubscriber->exitAction != NULL && row->nextState != NULL) {
			aSubscriber->exitAction(aEvent);
		}

		if (row->entryAction != NULL) {
			row->entryAction(aEvent);
		}

		if (row->nextState != NULL) {
			aSubscriber->currentState = row->nextState;
		}

		if (row->exitAction != NULL) {
			aSubscriber->exitAction = row->exitAction;
		}

		eventHandled = true;
		if (row->stop) {
			break;
		}
	}

	return eventHandled;
}

static void onSchedulerNotify(const TyBusEvent *aEvent)
{
	if (aEvent == NULL || aEvent->event == NULL) {
		LOG_WRN("event is NULL");
		return;
	}

	LOG_DBG("dispatch '%s'", aEvent->event);

	bool eventHandled = false;

	for (size_t i = 0; i < mSubscriberCount; i++) {
		if (handleEvent(mSubscriber[i], aEvent)) {
			eventHandled = true;
		}
	}

	if (!eventHandled) {
		LOG_DBG("no match for event '%s'", aEvent->event);
	}
}

static void init(void)
{
	mSubscriberCount = 0;
	tyBusSchedulerInit();
	tyBusOnSchedulerEvent(onSchedulerNotify);
	mInitialized = true;
}

int tyBusPublish(const char *aEventName, void *aData, size_t aDataLen)
{
	/* The queue copies the TyBusEvent header. The payload pointer is
	 * shared — the caller keeps it alive until the dispatcher has run. */
	TyBusEvent event = {.event = aEventName, .data = aData, .dataLen = aDataLen};

	return tyBusSchedulerEventPush(&event);
}

int tyBusSubscribe(TyBusSubscriber *aSubscriber)
{
	if (!mInitialized) {
		init();
	}
	if (aSubscriber == NULL || aSubscriber->tableRowCount == 0) {
		LOG_WRN("subscriber NULL or empty table");
		return -EINVAL;
	}
	if (mSubscriberCount >= CONFIG_TYBUS_MAX_SUBSCRIBERS) {
		LOG_WRN("max subscriber count reached (%d)", CONFIG_TYBUS_MAX_SUBSCRIBERS);
		return -ENOMEM;
	}
	mSubscriber[mSubscriberCount] = aSubscriber;
	mSubscriber[mSubscriberCount]->exitAction = NULL;
	mSubscriberCount++;
	return 0;
}
