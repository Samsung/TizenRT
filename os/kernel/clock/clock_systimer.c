/****************************************************************************
 * kernel/clock/clock_systimer.c
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * TizenRT legacy API: NuttX 12.13 renamed clock_systimer() to
 * clock_systime_ticks(); keep the old symbol for the vendor drivers
 * and board code (TD-BUILD-02).
 *
 ****************************************************************************/

#include <tinyara/config.h>
#include <tinyara/clock.h>

#undef clock_systimer

clock_t clock_systimer(void)
{
	return clock_systime_ticks();
}
