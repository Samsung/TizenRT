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

/* TizenRT user-mode I2C (i2c_uio) ioctl interface, restored from the
 * pre-sync header (TD-BUILD-02). */

#ifdef CONFIG_I2C_USERIO

/* TizenRT user-mode I2C (i2c_uio) interface, restored from the pre-sync
 * header (TD-BUILD-02).  NuttX 12.13 renamed the bus handle
 * struct i2c_dev_s to struct i2c_master_s (identical layout: the ops
 * vtable pointer), so the legacy tag is kept as a mirror. */

#define I2C_SLAVE            0x0703	/* Use this slave address */
#define I2C_SLAVE_FORCE      0x0706	/* Use this slave address, even if it
					 * is already in use by a driver! */
#define I2C_TENBIT           0x0704	/* 0 for 7 bit addrs, != 0 for 10 bit */
#define I2C_RDWR             0x0707	/* Combined R/W transfer (one STOP only) */

#define I2C_FREQUENCY        0x0801	/* Set the transfer frequency */

struct i2c_dev_s {
	FAR const struct i2c_ops_s *ops;
};

/* Pre-sync struct i2c_msg_s layout (CONFIG_I2C_USERIO), as built by the
 * user of the RDWR ioctl.  i2c_uio translates it to the 12.13
 * struct i2c_msg_s (which carries the frequency per message). */

struct i2c_uio_msg_s {
	uint16_t addr;				/* Slave address */
	uint16_t flags;				/* See I2C_M_* definitions */
	uint16_t length;
	uint8_t *buffer;
};

/* I2C transaction data. Used in RDWR ioctl */

struct i2c_rdwr_ioctl_data_s {
	struct i2c_uio_msg_s *msgs;
	uint32_t nmsgs;
};

#endif /* CONFIG_I2C_USERIO */

#endif							/* __INCLUDE_TINYARA_I2C_H */
