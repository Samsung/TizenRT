/****************************************************************************
 * include/tinyara/i2c.h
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

#ifndef __INCLUDE_TINYARA_I2C_H
#define __INCLUDE_TINYARA_I2C_H

/****************************************************************************
 * Included Files
 ****************************************************************************/

/* The NuttX 12.13.0 sync removed the pre-sync I2C bus header
 * (struct i2c_dev_s / struct i2c_config_s world).  The consumers kept from
 * the TizenRT side (arch bus drivers, audio and input device drivers)
 * still include <tinyara/i2c.h>; the 12.13 bus layer lives in the
 * tinyara/i2c/ sub-headers, so this file is their umbrella.
 */

#include <tinyara/i2c/i2c_master.h>
#include <tinyara/i2c/i2c_slave.h>

#endif							/* __INCLUDE_TINYARA_I2C_H */
