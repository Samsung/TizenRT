/*
 * Copyright (c) 2024 Realtek Semiconductor Corp.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "ameba.h"
#include "os_wrapper.h"

struct os_wrapper_timer_entry {
	struct list_head list;
	struct os_wrapper_timer_list *timer;
};

struct os_wrapper_timer_pend_func {
	struct work_s work;
	void (*p_func)(void *, uint32_t);
	void *pv_parameter1;
	uint32_t ul_parameter2;
};

static _list os_wrapper_timer_table;
static rtos_mutex_t _rtw_timer_mutex = NULL;

int rtos_timer_create_static(rtos_timer_t *pp_handle, const char *p_timer_name, uint32_t timer_id,
							uint32_t interval_ms, uint8_t reload, void (*p_timer_callback)(void *))
{
	return rtos_timer_create(pp_handle, p_timer_name, timer_id, interval_ms, reload, p_timer_callback);
}

int rtos_timer_delete_static(rtos_timer_t p_handle, uint32_t wait_ms)
{
	return rtos_timer_delete(p_handle, wait_ms);
}

void os_wrapper_timer_wrapper(void *timer)
{
	_list *plist;
	struct os_wrapper_timer_entry *timer_entry = NULL;
	struct os_wrapper_timer_list *timer_list = NULL;
	void (*function)(void *) = NULL;
	uint32_t reload = 0;
	uint32_t timeout = 0;
	uint8_t timer_state = TIMER_STATE_IDLE;
	struct work_s *work_hdl = NULL;

	rtos_mutex_take(_rtw_timer_mutex, 0xFFFFFFFF);
	plist = get_next(&os_wrapper_timer_table);
	while ((rtw_end_of_queue_search(&os_wrapper_timer_table, plist)) == FALSE) {
		timer_entry = LIST_CONTAINOR(plist, struct os_wrapper_timer_entry, list);
		if (timer_entry->timer == timer) {
			timer_list = timer_entry->timer;
			timer_state = timer_list->timer_state;
			if (!(timer_state & TIMER_STATE_DELAYED_DELETE)) {
				timer_list->timer_state |= TIMER_STATE_HDL_RUNNING;
				function = timer_list->function;
				reload = timer_list->reload;
				timeout = timer_list->timeout;
				work_hdl = timer_list->work_hdl;
			}
			break;
		}
		plist = get_next(plist);
	}
	rtos_mutex_give(_rtw_timer_mutex);

	if (plist == &os_wrapper_timer_table || timer_list == NULL) {
		dbg("find timer_entry fail\n");
		return;
	}

	if (timer_state & TIMER_STATE_DELAYED_DELETE) {
		vdbg("timer %p is pending delete\n", timer);
		return;
	}

	if (reload) {
		if (work_queue(LPWORK, work_hdl, os_wrapper_timer_wrapper, (void *)(timer_list), (timeout * TICK_PER_SEC / 1000L)) != OK) {
			dbg("work queue fail\n");
			timer_list->live = 0;
		}
	} else {
		timer_list->live = 0;
	}

	if (function) {
		function((void *)timer_list);
	}

	rtos_mutex_take(_rtw_timer_mutex, 0xFFFFFFFF);
	timer_list->timer_state &= ~TIMER_STATE_HDL_RUNNING;
	timer_state = timer_list->timer_state;
	rtos_mutex_give(_rtw_timer_mutex);

	if (timer_state & TIMER_STATE_DELAYED_DELETE) {
		rtos_timer_delete((rtos_timer_t)timer_list, RTOS_TIMER_MAX_DELAY);
	}
}

int rtos_timer_create(rtos_timer_t *pp_handle, const char *p_timer_name, uint32_t timer_id,
					  uint32_t interval_ms, uint8_t reload, void (*p_timer_callback)(void *))
{
	struct os_wrapper_timer_list *timer;
	struct os_wrapper_timer_entry *timer_entry;

	if (!pp_handle) {
		dbg("pp_handle is NULL\n");
		return FAIL;
	}

	if (*pp_handle) {
		dbg("timer already init\n");
		return FAIL;
	}

	timer = (struct os_wrapper_timer_list *)kmm_zalloc(sizeof(struct os_wrapper_timer_list));
	if (timer == NULL) {
		dbg("alloc os_wrapper_timer_list fail\n");
		return FAIL;
	}

#ifdef CONFIG_DEBUG_MM_HEAPINFO
	DEBUG_SET_CALLER_ADDR(timer);
#endif

	timer->work_hdl = (struct work_s *)kmm_zalloc(sizeof(struct work_s));
	if (timer->work_hdl == NULL) {
		dbg("alloc work_s fail\n");
		kmm_free(timer);
		return FAIL;
	}

#ifdef CONFIG_DEBUG_MM_HEAPINFO
	DEBUG_SET_CALLER_ADDR(timer->work_hdl);
#endif

	timer->timer_hdl = timer;
	strncpy((char *)timer->timer_name, p_timer_name, sizeof(timer->timer_name) - 1);
	timer->timer_id = timer_id;
	timer->timeout = interval_ms;
	timer->reload = reload;
	timer->live = 0;
	timer->timer_state = TIMER_STATE_IDLE;
	timer->function = p_timer_callback;

	if (_rtw_timer_mutex == NULL) {
		irqstate_t flags = enter_critical_section();
		if (_rtw_timer_mutex == NULL) {
			rtos_mutex_create(&_rtw_timer_mutex);
			INIT_LIST_HEAD(&os_wrapper_timer_table);
		}
		leave_critical_section(flags);
	}

	timer_entry = (struct os_wrapper_timer_entry *)kmm_zalloc(sizeof(struct os_wrapper_timer_entry));
	if (timer_entry == NULL) {
		dbg("alloc os_wrapper_timer_entry fail\n");
		kmm_free(timer->work_hdl);
		kmm_free(timer);
		return FAIL;
	}

#ifdef CONFIG_DEBUG_MM_HEAPINFO
	DEBUG_SET_CALLER_ADDR(timer_entry);
#endif

	timer_entry->timer = timer;

	rtos_mutex_take(_rtw_timer_mutex, 0xFFFFFFFF);
	rtw_list_insert_head(&(timer_entry->list), &os_wrapper_timer_table);
	rtos_mutex_give(_rtw_timer_mutex);

	*pp_handle = timer;

	return SUCCESS;
}

int rtos_timer_delete(rtos_timer_t p_handle, uint32_t wait_ms)
{
	(void)wait_ms;
	int ret;
	_list *plist;
	struct os_wrapper_timer_list *timer;
	struct os_wrapper_timer_entry *timer_entry;
	uint8_t timer_state = TIMER_STATE_IDLE;

	if (p_handle == NULL) {
		dbg("p_handle is NULL\n");
		return FAIL;
	}

	timer = (struct os_wrapper_timer_list *)p_handle;
	ret = work_cancel(LPWORK, timer->work_hdl);
	if (ret != OK && ret != -ENOENT) {
		dbg("work cancel fail\n");
		return FAIL;
	}
	rtos_mutex_take(_rtw_timer_mutex, 0xFFFFFFFF);
	plist = get_next(&os_wrapper_timer_table);
	while ((rtw_end_of_queue_search(&os_wrapper_timer_table, plist)) == FALSE) {
		timer_entry = LIST_CONTAINOR(plist, struct os_wrapper_timer_entry, list);
		if (timer_entry->timer == timer) {
			if (timer->timer_state & TIMER_STATE_HDL_RUNNING) {
				timer->timer_state |= TIMER_STATE_DELAYED_DELETE;
				timer->live = 0;
			} else {
				rtw_list_delete(plist);
				kmm_free(timer_entry);
			}
			timer_state = timer->timer_state;
			break;
		}
		plist = get_next(plist);
	}
	rtos_mutex_give(_rtw_timer_mutex);

	if (plist == &os_wrapper_timer_table) {
		dbg("find timer_entry fail\n");
		return FAIL;
	}

	if (timer_state & TIMER_STATE_HDL_RUNNING) {
		vdbg("timer %p is running, set delayed delete\n", timer->timer_hdl);
		return SUCCESS;
	}

	timer->data = NULL;
	timer->function = NULL;
	timer->live = 0;
	timer->timer_state = TIMER_STATE_IDLE;
	timer->reload = 0;
	timer->timeout = 0;
	timer->timer_id = 0;
	memset(timer->timer_name, 0, sizeof(timer->timer_name));
	kmm_free(timer->work_hdl);
	timer->work_hdl = NULL;
	kmm_free(timer);
	timer = NULL;

	return SUCCESS;
}

int rtos_timer_start(rtos_timer_t p_handle, uint32_t wait_ms)
{
	(void)wait_ms;
	int ret;
	struct os_wrapper_timer_list *timer;

	if (p_handle == NULL) {
		dbg("p_handle is NULL\n");
		return FAIL;
	}

	timer = (struct os_wrapper_timer_list *)p_handle;
	if (timer->timer_state & TIMER_STATE_DELAYED_DELETE) {
		vdbg("timer %p is pending delete\n", timer->timer_hdl);
		return FAIL;
	}

	ret = work_queue(LPWORK, timer->work_hdl, os_wrapper_timer_wrapper, (void *)timer, (timer->timeout * TICK_PER_SEC / 1000L));
	if (ret == -EALREADY) {
		ret = work_cancel(LPWORK, timer->work_hdl);
		if (ret != OK && ret != -ENOENT) {
			dbg("work cancel fail\n");
			return FAIL;
		}

		if (work_queue(LPWORK, timer->work_hdl, os_wrapper_timer_wrapper, (void *)timer, (timer->timeout * TICK_PER_SEC / 1000L)) != OK) {
			dbg("work queue fail\n");
			return FAIL;
		}
	} else if (ret != OK) {
		dbg("work queue fail\n");
		return FAIL;
	}

	timer->live = 1;

	return SUCCESS;
}

int rtos_timer_stop(rtos_timer_t p_handle, uint32_t wait_ms)
{
	(void)wait_ms;
	struct os_wrapper_timer_list *timer;

	if (p_handle == NULL) {
		dbg("p_handle is NULL\n");
		return FAIL;
	}

	timer = (struct os_wrapper_timer_list *)p_handle;
	if (timer->timer_state & TIMER_STATE_DELAYED_DELETE) {
		vdbg("timer %p is pending delete\n", timer->timer_hdl);
		return FAIL;
	}

	if (work_cancel(LPWORK, timer->work_hdl) != OK) {
		dbg("work cancel fail\n");
		return FAIL;
	}

	timer->live = 0;

	return SUCCESS;
}

int rtos_timer_change_period(rtos_timer_t p_handle, uint32_t interval_ms, uint32_t wait_ms)
{
	(void)wait_ms;
	int ret;
	struct os_wrapper_timer_list *timer;

	if (p_handle == NULL) {
		dbg("p_handle is NULL\n");
		return FAIL;
	}

	timer = (struct os_wrapper_timer_list *)p_handle;
	if (timer->timer_state & TIMER_STATE_DELAYED_DELETE) {
		vdbg("timer %p is pending delete\n", timer->timer_hdl);
		return FAIL;
	}

	ret = work_queue(LPWORK, timer->work_hdl, os_wrapper_timer_wrapper, (void *)timer, (interval_ms * TICK_PER_SEC / 1000L));
	if (ret == -EALREADY) {
		ret = work_cancel(LPWORK, timer->work_hdl);
		if (ret != OK && ret != -ENOENT) {
			dbg("work cancel fail\n");
			return FAIL;
		}

		if (work_queue(LPWORK, timer->work_hdl, os_wrapper_timer_wrapper, (void *)timer, (interval_ms * TICK_PER_SEC / 1000L)) != OK) {
			dbg("work queue fail\n");
			return FAIL;
		}
	} else if (ret != OK) {
		dbg("work queue fail\n");
		return FAIL;
	}

	timer->timeout = interval_ms;
	timer->live = 1;

	return SUCCESS;
}

uint32_t rtos_timer_is_timer_active(rtos_timer_t p_handle)
{
	struct os_wrapper_timer_list *timer;

	if (p_handle == NULL) {
		dbg("p_handle is NULL\n");
		return 0;
	}

	timer = (struct os_wrapper_timer_list *)p_handle;

	return timer->live;
}

uint32_t rtos_timer_get_id(rtos_timer_t p_handle)
{
	struct os_wrapper_timer_list *timer;

	if (p_handle == NULL) {
		dbg("p_handle is NULL\n");
		return 0;
	}

	timer = (struct os_wrapper_timer_list *)p_handle;

	return timer->timer_id;
}

static void os_wrapper_timer_pend_func_wrapper(void *arg)
{
	struct os_wrapper_timer_pend_func *pend = (struct os_wrapper_timer_pend_func *)arg;

	if (pend == NULL) {
		dbg("pend is NULL\n");
		return;
	}

	if (pend->p_func) {
		pend->p_func(pend->pv_parameter1, pend->ul_parameter2);
	}

	kmm_free(pend);
}

int rtos_timer_pend_function_call(void (*p_func)(void *, uint32_t),
								  void *pv_parameter1,
								  uint32_t ul_parameter2,
								  uint32_t wait_ms)
{
	(void)wait_ms;

	if (p_func == NULL) {
		dbg("p_func is NULL\n");
		return FAIL;
	}

	struct os_wrapper_timer_pend_func *pend = (struct os_wrapper_timer_pend_func *)kmm_zalloc(sizeof(struct os_wrapper_timer_pend_func));
	if (pend == NULL) {
		dbg("alloc os_wrapper_timer_pend_func fail\n");
		return FAIL;
	}

#ifdef CONFIG_DEBUG_MM_HEAPINFO
	DEBUG_SET_CALLER_ADDR(pend);
#endif

	pend->p_func = p_func;
	pend->pv_parameter1 = pv_parameter1;
	pend->ul_parameter2 = ul_parameter2;

	if (work_queue(LPWORK, &pend->work, os_wrapper_timer_pend_func_wrapper, (void *)pend, 0) != OK) {
		dbg("work queue fail\n");
		kmm_free(pend);
		return FAIL;
	}

	return SUCCESS;
}

