// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * @brief   tybus — tiny in-process pub/sub + state-machine dispatcher
 *
 * Ported from avisec/smartcam-fw-zephyr/src/tybus/. Same API; Zephyr
 * k_msgq / K_THREAD replaced with FreeRTOS queue + xTaskCreate in
 * scheduler.c. All event and state names are const char *, compared by
 * pointer equality — made safe by TB_EVENT_GLOBAL / TB_EVENT_NAME
 * macros that put each symbol in one translation unit and extern-declare
 * it in headers.
 */
#ifndef TB_TYBUS_H
#define TB_TYBUS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Macros for generating event / state identifiers.
 *
 * Events cross module boundaries; states do not.
 *
 *   Cross-module event:
 *     Header:   TB_EVENT_GLOBAL(NET, UP);    // extern char[] declaration
 *     Source:   TB_EVENT_NAME  (NET, UP);    // defining storage
 *     Use:      tyBusPublish(NET_EVENT_UP, NULL, 0);
 *
 *   Module-private event (only ever referenced inside one .c):
 *     Source:   TB_EVENT_NAME(MQTT, CLIENT_CONNECTED);  // no _GLOBAL needed
 *
 *   State (always file-local — module's own state, never published):
 *     Source:   TB_STATE_NAME(MQTT, CONNECTED);
 *
 * There is intentionally no TB_STATE_GLOBAL: a state belonging to
 * one module's FSM has no business being mentioned in another module.
 * If you need to react to a state change, publish an event for it.
 *
 * Declared as `char[]` (not `char *`) so the identifier's *address* is
 * an address-constant expression — usable in file-scope static
 * initializers for state tables. Pointer equality still works because
 * all references across translation units resolve to the single
 * definition via the linker.
 */
#define TB_EVENT_GLOBAL(tag, name) extern const char tag##_EVENT_##name[]
#define TB_EVENT_NAME(tag, name)   const char tag##_EVENT_##name[] = #tag "_" #name
#define TB_STATE_NAME(tag, name)   const char tag##_STATE_##name[] = #tag "_" #name

/* Row literal; useful when building a static const table. */
#define TB_EVENT(event, data, len) ((TyBusEvent){event, 0, data, len})

#define TB_SUBSCRIBER(name, table, row_count, start_state) \
	{ (name), (table), (row_count), (start_state), NULL }

/* sizeof() only — don't pass pointers. */
#define TB_TABLE_ROW_COUNT(x) (sizeof(x) / sizeof((x)[0]))

typedef struct TyBusEvent
{
	const char *event;      /* pointer-compared against TB_EVENT_NAME symbols */
	uint8_t     data_type;  /* user-defined payload tag, optional */
	void       *data;       /* optional payload; ownership varies per event */
	size_t      dataLen;
} TyBusEvent;

typedef void (*TyBusStateActionFn)(const TyBusEvent *aEvent);

/* Optional per-row guard. Return true to take the transition. */
typedef bool (*TyBusStateConditionFn)(void);

typedef struct TyBusStateTableRow
{
	const char           *state;          /* NULL = match any state */
	const char           *event;
	TyBusStateConditionFn conditionCheck; /* NULL = no guard */
	TyBusStateActionFn    entryAction;    /* run on match */
	const char           *nextState;      /* NULL = no transition */
	TyBusStateActionFn    exitAction;     /* saved, run on next transition */
	bool                  stop;           /* true = don't check further rows */
} TyBusStateTableRow;

typedef struct TyBusSubscriber
{
	const char *const               name;
	const TyBusStateTableRow *const table;
	const size_t                    tableRowCount;
	const char                      *currentState;
	TyBusStateActionFn              exitAction;
} TyBusSubscriber;

/* Initialize the bus (spawns the scheduler task). Safe to call once. */
int tyBusInit(void);

/* Register a subscriber. Stores a pointer — caller owns the struct and
 * must keep it alive for the lifetime of the process (static storage is
 * usual). */
int tyBusSubscribe(TyBusSubscriber *aSubscriber);

/* Queue an event. Data is not copied; caller must keep it alive until the
 * scheduler has dispatched (usually means static storage or NULL). */
int tyBusPublish(const char *aEventName, void *aData, size_t aDataLen);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // TB_TYBUS_H
