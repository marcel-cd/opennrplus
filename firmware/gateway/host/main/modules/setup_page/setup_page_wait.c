// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   setup_page_wait.c
 * @brief  What a form of the setup page asks for waits for short presses
 *         of the gateway's button (the rule: page_confirm.h), at most one
 *         at a time. Here: the action itself, the button, the end of its
 *         time, its result. What a browser sees of it: setup_page_ask.c.
 *
 * The server's one task is never held up: each request gets its answer at
 * once, and the press puts the action into the server's queue
 * (setup_page.c). s_lock guards s_confirm, s_action and s_note; it is
 * never held while an action runs. While it runs, s_action is the
 * server's task's alone (page_confirm_over() is false then).
 */
#include "setup_page.h"
#include "setup_page_priv.h"

#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "bus/tybus.h"
#include "page_confirm.h"

static const char *TAG = "setup_page";

TB_EVENT_NAME(SETUP, PRESSES);

static SemaphoreHandle_t s_lock;
static esp_timer_handle_t s_timer; /* the end of the action's time */
static esp_timer_handle_t s_gap;   /* no more presses came */
static page_confirm_t s_confirm;
static setup_page_action_t *s_action;
static char s_note[SETUP_PAGE_NOTE_MAX]; /* its result */
static char s_from[SETUP_PAGE_ADDR_MAX]; /* who sent the form */

static void lock(void)
{
	xSemaphoreTake(s_lock, portMAX_DELAY);
}

static void unlock(void)
{
	xSemaphoreGive(s_lock);
}

setup_page_action_t *setup_page_action_new(void (*run)(setup_page_action_t *, char *, size_t),
					   const char *name)
{
	setup_page_action_t *a = calloc(1, sizeof(*a));

	if (a != NULL) {
		a->run = run;
		a->name = name;
	}
	return a;
}

void setup_page_action_free(setup_page_action_t *a)
{
	if (a != NULL) {
		if (a->file != NULL) {
			memset(a->file, 0, a->file_len);
			free(a->file);
		}
		memset(a, 0, sizeof(*a));
		free(a);
	}
}

/* Under the lock: the timer to the end of the time that runs now. */
static void arm(void)
{
	int64_t left = s_confirm.until_us - esp_timer_get_time();

	(void)esp_timer_stop(s_timer); /* not running: an error to ignore */
	if (s_confirm.state != PAGE_NONE) {
		(void)esp_timer_start_once(s_timer, left > 0 ? (uint64_t)left + 1000U : 1000000U);
	}
}

/* The time is over: nothing of the action stays in RAM. */
static void on_timer(void *arg)
{
	setup_page_action_t *gone = NULL;
	bool waited;

	(void)arg;
	lock();
	waited = s_confirm.state == PAGE_WAITING;
	if (page_confirm_over(&s_confirm, esp_timer_get_time())) {
		gone = s_action;
		s_action = NULL;
	} else {
		waited = false;
		arm();
	}
	unlock();
	if (waited && gone != NULL) {
		ESP_LOGW(TAG, "%s: not confirmed with the button, nothing happened", gone->name);
	}
	setup_page_action_free(gone);
}

void setup_page_wait_close(void)
{
	lock();
	setup_page_action_t *gone = s_action;

	s_action = NULL;
	memset(&s_confirm, 0, sizeof(s_confirm));
	arm();
	unlock();
	setup_page_action_free(gone);
}

static void on_gap(void *arg)
{
	(void)arg;
	tyBusPublish(SETUP_EVENT_PRESSES, NULL, 0); /* setup_page.c, on the bus task */
}

esp_err_t setup_page_wait_init(void)
{
	const esp_timer_create_args_t args = {.callback = &on_timer, .name = "setup_wait"};
	const esp_timer_create_args_t gap = {.callback = &on_gap, .name = "setup_gap"};
	esp_err_t err = esp_timer_create(&args, &s_timer);

	err = err == ESP_OK ? esp_timer_create(&gap, &s_gap) : err;
	if (err == ESP_OK) {
		s_lock = xSemaphoreCreateMutex(); /* last: from here on the button may ask */
	}
	return err == ESP_OK && s_lock == NULL ? ESP_ERR_NO_MEM : err;
}

/* ---- the button --------------------------------------------------------- */

bool setup_page_claims_press(void)
{
	if (s_lock == NULL) {
		return false; /* not up yet */
	}
	lock();
	bool counts = page_confirm_down(&s_confirm, esp_timer_get_time());

	unlock();
	return counts;
}

void setup_page_wait_button_up(void)
{
	lock();
	if (page_confirm_up(&s_confirm)) {
		(void)esp_timer_stop(s_gap); /* not running: an error to ignore */
		(void)esp_timer_start_once(s_gap, PAGE_GAP_US);
	}
	unlock();
}

page_count_t setup_page_wait_count(void)
{
	lock();
	page_count_t what = page_confirm_count(&s_confirm, esp_timer_get_time());

	if (what == PAGE_COUNT_CONFIRMED) {
		arm();
		ESP_LOGI(TAG, "%s: confirmed with the button", s_action->name);
	}
	unlock();
	return what;
}

void setup_page_wait_button_held(void)
{
	lock();
	page_confirm_held(&s_confirm);
	unlock();
}

void setup_page_wait_run(void *unused)
{
	char note[SETUP_PAGE_NOTE_MAX] = "";

	(void)unused;
	lock();
	bool now = page_confirm_take(&s_confirm, esp_timer_get_time());

	unlock();
	if (!now) {
		return;
	}
	s_action->run(s_action, note, sizeof(note));
	memset(s_action->secret, 0, sizeof(s_action->secret));
	lock();
	memcpy(s_note, note, sizeof(s_note));
	page_confirm_done(&s_confirm, s_action->file != NULL, esp_timer_get_time());
	arm();
	unlock();
}

/* ---- for the pages (setup_page_ask.c) ----------------------------------- */

bool setup_page_wait_begin(setup_page_action_t *a, const char *from, char token[PAGE_TOKEN_HEX],
			   unsigned int *presses)
{
	uint8_t t[PAGE_TOKEN_LEN + 1U]; /* and the octet that draws the presses */
	setup_page_action_t *old = a; /* not taken: dropped */

	esp_fill_random(t, sizeof(t));
	page_confirm_text(t, token);
	lock();
	bool waits = page_confirm_begin(&s_confirm, t, t[PAGE_TOKEN_LEN], esp_timer_get_time());

	*presses = waits ? s_confirm.want : 0U;
	if (waits) {
		old = s_action; /* one that is over: its result can go */
		s_action = a;
		strlcpy(s_from, from, sizeof(s_from));
		arm();
		ESP_LOGW(TAG, "%s: asked for on the page by %s, waiting for the button", a->name, from);
	}
	unlock();
	setup_page_action_free(old);
	return waits;
}

page_state_t setup_page_wait_look(const char *token, char *text, size_t cap,
				  unsigned int *presses)
{
	lock();
	page_state_t st = page_confirm_look(&s_confirm, token, esp_timer_get_time());

	*presses = st == PAGE_WAITING ? s_confirm.want : 0U;
	strlcpy(text, st == PAGE_NONE      ? ""
		      : st == PAGE_WAITING ? s_action->what
					   : s_note, cap);
	unlock();
	return st;
}

char *setup_page_wait_file(const char *token, size_t *len)
{
	char *file = NULL;

	lock();
	if (page_confirm_fetch(&s_confirm, token, esp_timer_get_time())) {
		file = s_action->file;
		*len = s_action->file_len;
		s_action->file = NULL;
		strlcpy(s_note, "The backup was handed out, once.", sizeof(s_note));
		arm();
	}
	unlock();
	return file;
}

unsigned int setup_page_wait_left_s(char *what, size_t cap, char *from, size_t from_cap)
{
	lock();
	unsigned int left_s = page_confirm_left_s(&s_confirm, esp_timer_get_time());

	strlcpy(what, left_s > 0U ? s_action->what : "", cap);
	strlcpy(from, left_s > 0U ? s_from : "", from_cap);
	unlock();
	return left_s;
}
