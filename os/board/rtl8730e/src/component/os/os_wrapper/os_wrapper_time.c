/*
 * Copyright (c) 2024 Realtek Semiconductor Corp.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "ameba.h"
#include "os_wrapper.h"

void rtos_time_delay_ms(uint32_t ms)
{
	if (up_interrupt_context()) {
		up_mdelay(ms);
	} else {
		usleep(ms * 1000);
	}
}

void rtos_time_delay_us(uint32_t us)
{
	up_udelay(us);
}

uint32_t rtos_time_get_current_system_time_ms(void)
{
	return (uint32_t)TICK2MSEC(clock());
}

uint32_t rtos_time_get_current_system_time_us(void)
{
	/* TIZEN_RT_NOT_REQUIRED */
	dbg("%s not implemented\n", __FUNCTION__);
	return 0;
}

uint64_t rtos_time_get_current_system_time_ns(void)
{
	/* TIZEN_RT_NOT_REQUIRED */
	dbg("%s not implemented\n", __FUNCTION__);
	return 0;
}
