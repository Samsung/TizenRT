/*
 * Copyright (c) 2024 Realtek Semiconductor Corp.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdio.h>
#include <pthread.h>
#include "ameba.h"
#include "os_wrapper.h"
#ifdef CONFIG_PM
#include <tinyara/pm/pm.h>
#endif

/* Static implementation only in FreeRTOS */
int rtos_mutex_create_static(rtos_mutex_t *pp_handle)
{
	return rtos_mutex_create(pp_handle);
}

int rtos_mutex_delete_static(rtos_mutex_t p_handle)
{
	return rtos_mutex_delete(p_handle);
}

int rtos_mutex_recursive_create_static(rtos_mutex_t *pp_handle)
{
	return rtos_mutex_recursive_create(pp_handle);
}

int rtos_mutex_recursive_delete_static(rtos_mutex_t p_handle)
{
	return rtos_mutex_recursive_delete(p_handle);
}

int rtos_mutex_create(rtos_mutex_t *pp_handle)
{
	sem_t *sem;

	if (up_interrupt_context()) {
		lldbg("cannot create mutex in interrupt context\n");
		return FAIL;
	}

	if (!pp_handle) {
		dbg("pp_handle is NULL\n");
		return FAIL;
	}

	sem = (sem_t *)kmm_zalloc(sizeof(sem_t));
	if (sem == NULL) {
		dbg("alloc sem_t fail\n");
		return FAIL;
	}

#ifdef CONFIG_DEBUG_MM_HEAPINFO
	DEBUG_SET_CALLER_ADDR(sem);
#endif

	if (sem_init(sem, 0, 1) != OK) {
		kmm_free((void *)sem);
		dbg("sem init fail\n");
		return FAIL;
	}

	sem->flags |= FLAGS_SEM_MUTEX;
	*pp_handle = sem;

	return SUCCESS;
}

int rtos_mutex_delete(rtos_mutex_t p_handle)
{
	if (up_interrupt_context()) {
		lldbg("cannot delete mutex in interrupt context\n");
		return FAIL;
	}

	if (!p_handle) {
		dbg("p_handle is NULL\n");
		return FAIL;
	}

	if (sem_destroy((sem_t *)p_handle) != OK) {
		dbg("sema destroy fail\n");
		return FAIL;
	}

	kmm_free((void *)p_handle);

	return SUCCESS;
}

int rtos_mutex_take(rtos_mutex_t p_handle, uint32_t wait_ms)
{
	if (up_interrupt_context()) {
		lldbg("cannot take mutex in interrupt context\n");
		return FAIL;
	}

	if (!p_handle) {
		dbg("p_handle is NULL\r\n");
		return FAIL;
	}

	sem_t *sem = (sem_t *)p_handle;

	if (wait_ms != MUTEX_WAIT_TIMEOUT) {
		struct timespec ts;
		if (clock_gettime(CLOCK_REALTIME, &ts) != 0) {
			dbg("clock_gettime failed errno=%d\r\n", get_errno());
			return FAIL;
		}

		ts.tv_sec += wait_ms / MSEC_PER_SEC;
		ts.tv_nsec += (wait_ms % MSEC_PER_SEC) * NSEC_PER_MSEC;
		if (ts.tv_nsec >= NSEC_PER_SEC) {
			ts.tv_sec += ts.tv_nsec / NSEC_PER_SEC;
			ts.tv_nsec %= NSEC_PER_SEC;
		}

		while (sem_timedwait(sem, &ts) != OK) {
			if (get_errno() != EINTR) {
				dbg("Sema timedwait 0x%x ms failed errno=%d\r\n", wait_ms, get_errno());
				return FAIL;
			}
		}
	} else {
		while (sem_wait(sem) != OK) {
			if (get_errno() != EINTR) {
				dbg("Sema wait failed errno=%d\r\n", get_errno());
				return FAIL;
			}
		}
	}

	return SUCCESS;
}

int rtos_mutex_give(rtos_mutex_t p_handle)
{
	if (up_interrupt_context()) {
		lldbg("cannot give mutex in interrupt context\n");
		return FAIL;
	}

	if (!p_handle) {
		dbg("pp_handle is NULL\n");
		return FAIL;
	}

	if (sem_post((sem_t *) p_handle) != OK) {
		dbg("sema post fail\n");
		return FAIL;
	}

	return SUCCESS;
}

int rtos_mutex_recursive_create(rtos_mutex_t *pp_handle)
{
	pthread_mutex_t *mutex;
	pthread_mutexattr_t attr;
	int ret;

	if (up_interrupt_context()) {
		lldbg("cannot create recursive mutex in interrupt context\n");
		return FAIL;
	}

	if (!pp_handle) {
		dbg("pp_handle is NULL\n");
		return FAIL;
	}

	mutex = kmm_zalloc(sizeof(*mutex));
	if (!mutex) {
		dbg("alloc recursive mutex failed\n");
		return FAIL;
	}

#ifdef CONFIG_DEBUG_MM_HEAPINFO
	DEBUG_SET_CALLER_ADDR(mutex);
#endif

	ret = pthread_mutexattr_init(&attr);
	if (ret != OK) {
		dbg("recursive mutex attr init failed ret=%d\n", ret);
		kmm_free(mutex);
		return FAIL;
	}

	ret = pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
	if (ret == OK) {
		ret = pthread_mutex_init(mutex, &attr);
	}

	if (ret != OK) {
		dbg("recursive mutex init failed ret=%d\n", ret);
		if (pthread_mutexattr_destroy(&attr) != OK) {
			dbg("recursive mutex attr destroy failed\n");
		}
		kmm_free(mutex);
		return FAIL;
	}

	ret = pthread_mutexattr_destroy(&attr);
	if (ret != OK) {
		dbg("recursive mutex attr destroy failed ret=%d\n", ret);
	}

	*pp_handle = mutex;

	return SUCCESS;
}

int rtos_mutex_recursive_delete(rtos_mutex_t p_handle)
{
	int ret;

	if (up_interrupt_context()) {
		lldbg("cannot delete recursive mutex in interrupt context\n");
		return FAIL;
	}

	if (!p_handle) {
		dbg("p_handle is NULL\n");
		return FAIL;
	}

	ret = pthread_mutex_destroy(p_handle);
	if (ret != OK) {
		dbg("recursive mutex destroy failed ret=%d\n", ret);
		return FAIL;
	}

	kmm_free(p_handle);

	return SUCCESS;
}

int rtos_mutex_recursive_take(rtos_mutex_t p_handle, uint32_t wait_ms)
{
	int ret;

	if (up_interrupt_context()) {
		lldbg("cannot take recursive mutex in interrupt context\n");
		return FAIL;
	}

	if (!p_handle) {
		dbg("p_handle is NULL\n");
		return FAIL;
	}

	if (wait_ms == MUTEX_WAIT_TIMEOUT) {
		ret = pthread_mutex_lock(p_handle);
	} else if (wait_ms == RTOS_TIMEOUT_NONE) {
		ret = pthread_mutex_trylock(p_handle);
	} else {
#ifdef CONFIG_PM
		struct pm_domain_s *pm_domain = pm_domain_register("RTOS_MUTEX");
		if (pm_domain == NULL) {
			pmdbg("pm_domain_register fail errno=%d\n", get_errno());
			return FAIL;
		}
		if (pm_suspend(pm_domain) != OK) {
			pmdbg("pm_suspend fail errno=%d\n", get_errno());
			return FAIL;
		}
#endif //#ifdef CONFIG_PM
		/* TizenRT lacks pthread_mutex_timedlock(), so poll instead */
		uint32_t start = rtos_time_get_current_system_time_ms();
		do {
			ret = pthread_mutex_trylock(p_handle);
			if (ret != EBUSY) {
				break;
			}
			rtos_time_delay_ms(1);
		} while (RTOS_TIME_GET_PASSING_TIME_MS(start) < wait_ms);
#ifdef CONFIG_PM
		if (pm_resume(pm_domain) != OK) {
			pmdbg("pm_resume fail errno=%d\n", get_errno());
		}
#endif //#ifdef CONFIG_PM
	}

	if (ret != OK) {
		dbg("recursive mutex take 0x%x ms fail ret=%d\n", wait_ms, ret);
		return FAIL;
	}

	return SUCCESS;
}

int rtos_mutex_recursive_give(rtos_mutex_t p_handle)
{
	int ret;

	if (up_interrupt_context()) {
		lldbg("cannot give recursive mutex in interrupt context\n");
		return FAIL;
	}

	if (!p_handle) {
		dbg("p_handle is NULL\n");
		return FAIL;
	}

	ret = pthread_mutex_unlock(p_handle);
	if (ret != OK) {
		dbg("recursive mutex unlock failed ret=%d\n", ret);
		return FAIL;
	}

	return SUCCESS;
}
