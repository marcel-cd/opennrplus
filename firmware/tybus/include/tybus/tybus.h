// SPDX-FileCopyrightText: Copyright 2025-2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * tybus — small event bus + table-driven state machine.
 *
 * Used by the node firmware and the gateway host. The macros use the
 * short `TB_` prefix; runtime types/functions keep the `TyBus`/`tyBus`
 * names.
 *
 * Events are `const char []` string constants compared by pointer
 * equality. A subscriber is a state table — rows match on
 * (current_state, event) with optional condition/entry/exit actions and a
 * `stop` flag to halt fall-through.
 *
 * This header is OS-independent. The scheduler (one queue, one thread)
 * has one implementation per OS: src/scheduler_zephyr.c today, an ESP-IDF
 * one for the gateway host later.
 */

#ifndef TYBUS_TYBUS_H_
#define TYBUS_TYBUS_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Event/state identifiers as arrays of char (not pointers).
 *
 * Why arrays: an identifier of type `const char []` decays to `&array[0]`,
 * which is an *address-constant expression* in C — valid as a static
 * initializer even when the array is defined in another TU (the linker
 * resolves the address). A `const char *const` variable, by contrast, is a
 * runtime read of a global pointer; gcc rejects it as an initializer
 * across TUs ("initializer element is not constant"). Array storage is
 * what makes `TB_EVENT_GLOBAL` events usable in any module's static state
 * table without a patching idiom or a broker hub.
 *
 * Pointer-equality dispatch works either way: every reference to
 * `FOO_EVENT_BAR` across all TUs decays to the address of the single
 * linker-resolved storage. Don't switch these macros to pointer form. */
#define TB_EVENT_GLOBAL(tag, name) extern const char tag##_EVENT_##name[]
#define TB_EVENT_NAME(tag, name)   const char tag##_EVENT_##name[] = #tag "_" #name
#define TB_STATE_NAME(tag, name)   const char tag##_STATE_##name[] = #tag "_" #name

/* Build a TyBusEvent literal — useful for synchronous dispatch callers. */
#define TB_EVENT(event_, data_, len_) \
	((TyBusEvent){.event = (event_), .data = (data_), .dataLen = (len_)})

/* Subscriber initializer with sensible defaults. */
#define TB_SUBSCRIBER(module_, table_, row_count_, start_state_)                  \
	{.name = (module_), .table = (table_), .tableRowCount = (row_count_),      \
	 .currentState = (start_state_), .exitAction = NULL}

/* Row count for a static `TyBusStateTableRow` array. */
#define TB_ROW_COUNT(arr) (sizeof(arr) / sizeof((arr)[0]))

typedef struct TyBusEvent {
	const char *event;
	uint8_t data_type;
	void *data;
	size_t dataLen;
} TyBusEvent;

typedef void (*TyBusStateActionFn)(const TyBusEvent *aEvent);
typedef bool (*TyBusStateConditionFn)(void);

typedef struct TyBusStateTableRow {
	const char *state; /* NULL = match any state */
	const char *event;
	TyBusStateConditionFn conditionCheck;
	TyBusStateActionFn entryAction;
	const char *nextState; /* NULL = stay in current state */
	TyBusStateActionFn exitAction;
	bool stop; /* halt fall-through on match */
} TyBusStateTableRow;

typedef struct TyBusSubscriber {
	const char *const name;
	const TyBusStateTableRow *const table;
	const size_t tableRowCount;
	const char *currentState;
	TyBusStateActionFn exitAction;
} TyBusSubscriber;

/* Subscribe to the bus. First call lazily starts the scheduler thread.
 * Call from init code before the first publish that should reach it. */
int tyBusSubscribe(TyBusSubscriber *aSubscriber);

/* Publish a named event with optional payload. The bus copies the event
 * header into its queue but not the payload — keep payloads in static
 * storage or a ring buffer the consumer cannot outpace. Safe from ISRs. */
int tyBusPublish(const char *aEventName, void *aData, size_t aDataLen);

/* Current state of a subscriber (for diagnostics / shell output). */
static inline const char *tyBusState(const TyBusSubscriber *aSubscriber)
{
	return aSubscriber->currentState;
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* TYBUS_TYBUS_H_ */
