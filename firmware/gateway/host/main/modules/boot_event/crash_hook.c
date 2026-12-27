// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   crash_hook.c
 * @brief  A note of every crash, for the start after it.
 *
 * ESP-IDF's panic handler prints what happened on the console and
 * restarts; a gateway in the field has nobody at its console. The linker
 * puts this file's handler before it (--wrap=esp_panic_handler,
 * main/CMakeLists.txt): it writes where the crash happened, in which task
 * and who called into RTC memory, which a restart does not clear, and
 * hands on to ESP-IDF's. The start after it sends the note with its boot
 * event (boot_event.c). A reset without a panic (the RTC watchdog, a
 * brown-out) leaves no note: the boot event's reset cause tells those.
 *
 * The handler runs when anything may be broken. It writes the plain facts
 * and seals the note first, and only then walks the stack, each step only
 * from a stack pointer that is sane (as ESP-IDF's own walk checks): a
 * fault in here would be a second panic, and the place of the first lost.
 * A second panic on the way out (ESP-IDF's handler failing) keeps the
 * first one's note. The start after takes a note only when the chip says
 * it restarted for a panic: one an older image left without clearing it
 * would else be told as this start's.
 */
#include "crash_hook.h"

#include <string.h>

#include "crash_note.h"
#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_cpu_utils.h"
#include "esp_debug_helpers.h"
#include "esp_memory_utils.h"
#include "esp_private/panic_internal.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

static RTC_NOINIT_ATTR struct crash_note s_note;
static bool s_noted; /* this run's panic has its note */

void __real_esp_panic_handler(panic_info_t *info);

/* src up to its NUL into dst[cap], NUL-padded. */
static void copy(char *dst, size_t cap, const char *src)
{
	size_t i = 0;

	for (; src != NULL && i + 1 < cap && src[i] != '\0'; i++) dst[i] = src[i];
	for (; i < cap; i++) dst[i] = '\0';
}

/* ESP-IDF's word for abort() ends " at PC 0x... on core N": the caller is
 * among the note's callers, so the word ends before it. */
static void cut_abort(char *what)
{
	char *at = strstr(what, " at PC 0x");

	if (at != NULL && strncmp(what, "abort()", 7) == 0) *at = '\0';
}

#if CONFIG_IDF_TARGET_ARCH_XTENSA
/* The callers of the frame the crash happened in, as ESP-IDF's backtrace
 * walks them. */
static void callers(struct crash_note *n, const void *frame)
{
	const XtExcFrame *x = frame;
	esp_backtrace_frame_t f = {.pc = x->pc, .sp = x->a1, .next_pc = x->a0, .exc_frame = x};

	for (int i = 0; i < CRASH_NOTE_BT && f.next_pc != 0; i++) {
		/* The next frame is read from below this stack pointer. */
		if (!esp_stack_ptr_is_sane(f.sp) || !esp_backtrace_get_next_frame(&f)) break;
		n->bt[i] = esp_cpu_process_stack_pc(f.pc);
	}
}
#endif

void __wrap_esp_panic_handler(panic_info_t *info)
{
	struct crash_note *n = &s_note;

	if (!s_noted) {
		s_noted = true;
		memset(n, 0, sizeof(*n));
		n->pc = (uint32_t)(uintptr_t)info->addr;
		/* abort() and a failed assert say more than "abort". */
		copy(n->what, sizeof(n->what),
		     g_panic_abort && g_panic_abort_details != NULL ? g_panic_abort_details
								    : info->reason);
		cut_abort(n->what);
		copy(n->ver, sizeof(n->ver), esp_app_get_description()->version);
		if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) {
			copy(n->task, sizeof(n->task), pcTaskGetName(NULL));
		}
		crash_note_seal(n); /* the facts are safe before the walk */
#if CONFIG_IDF_TARGET_ARCH_XTENSA
		if (info->frame != NULL) {
			callers(n, info->frame);
			crash_note_seal(n);
		}
#endif
	}
	__real_esp_panic_handler(info);
}

/* This start follows a panic: an exception, abort(), or a watchdog that
 * goes through the panic handler. */
static bool after_panic(void)
{
	switch (esp_reset_reason()) {
	case ESP_RST_PANIC:
	case ESP_RST_INT_WDT:
	case ESP_RST_TASK_WDT:
		return true;
	default:
		return false;
	}
}

bool crash_hook_take(struct crash_note *out)
{
	bool got;

	*out = s_note;
	got = after_panic() && crash_note_valid(out);
	if (!got) out->magic = 0;
	s_note.magic = 0;
	return got;
}
