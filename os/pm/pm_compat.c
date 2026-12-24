/****************************************************************************
 *
 * Copyright 2026 Samsung Electronics All Rights Reserved.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing,
 * software distributed under the License is distributed on an
 * "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND,
 * either express or implied. See the License for the specific
 * language governing permissions and limitations under the License.
 *
 ****************************************************************************/

/****************************************************************************
 * Included Files
 ****************************************************************************/

#include <tinyara/config.h>

#include <debug.h>
#include <errno.h>

#include <tinyara/pm/pm.h>
#include "pm.h"

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: pm_activity
 *
 * Description:
 *   Notify PM that an activity has occurred (TizenRT 4.0 legacy API kept
 *   for boardctl(BOARDIOC_PM_ACTIVITY)).  The 12.13 PM governor has no
 *   per-domain activity accounting, so this is a no-op stub (TD-BUILD-02).
 ****************************************************************************/

void pm_activity(int domain, int priority)
{
	(void)domain;
	(void)priority;
}

/****************************************************************************
 * Name: pm_stay / pm_relax / pm_staycount
 *
 * Description:
 *   Prevent/allow the PM state machine from entering lower states
 *   (TizenRT 4.0 legacy API kept for boardctl(BOARDIOC_PM_STAY/_RELAX/
 *   _STAYCOUNT)).  The 12.13 PM governor has no stay counters, so these
 *   are no-op stubs (TD-BUILD-02).
 ****************************************************************************/

void pm_stay(int domain, enum pm_state_e state)
{
	(void)domain;
	(void)state;
}

void pm_relax(int domain, enum pm_state_e state)
{
	(void)domain;
	(void)state;
}

int pm_staycount(int domain, enum pm_state_e state)
{
	return 0;
}

/****************************************************************************
 * Name: pm_querystate
 *
 * Description:
 *   Return the current PM state (TizenRT 4.0 legacy API kept for
 *   boardctl(BOARDIOC_PM_QUERYSTATE)) (TD-BUILD-02).
 ****************************************************************************/

enum pm_state_e pm_querystate(int domain)
{
	return (enum pm_state_e)g_pmglobals.state;
}
