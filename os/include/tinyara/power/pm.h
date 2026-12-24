/****************************************************************************
 * include/tinyara/power/pm.h
 *
 * Copyright 2024 Samsung Electronics All Rights Reserved.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 ****************************************************************************/

#ifndef __INCLUDE_TINYARA_POWER_PM_ALIAS_H
#define __INCLUDE_TINYARA_POWER_PM_ALIAS_H

/****************************************************************************
 * Included Files
 ****************************************************************************/

/* The NuttX 12.13.0 sync keeps the power management header at
 * <tinyara/pm/pm.h> while the ~45 kernel, driver and arch files that
 * include <tinyara/power/pm.h> under CONFIG_PM (its historical location,
 * as kept by its include guard) were left pointing at the old path.  With
 * CONFIG_PM off in every bring-up configuration the gap stayed silent; it
 * surfaces as soon as a PM board configuration builds (TD-BUILD-02).
 */

#include <tinyara/pm/pm.h>

#endif							/* __INCLUDE_TINYARA_POWER_PM_ALIAS_H */
