/****************************************************************************
 *
 * Copyright 2016 Samsung Electronics All Rights Reserved.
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
 * drivers/i2c/i2c_uio.c
 *
 *   Copyright (C) 2016 Gregory Nutt. All rights reserved.
 *   Author: Gregory Nutt <gnutt@nuttx.org>
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in
 *    the documentation and/or other materials provided with the
 *    distribution.
 * 3. Neither the name NuttX nor the names of its contributors may be
 *    used to endorse or promote products derived from this software
 *    without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
 * FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
 * COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
 * BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS
 * OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED
 * AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN
 * ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 *
 ****************************************************************************/

/****************************************************************************
 * Included Files
 ****************************************************************************/

#include <tinyara/config.h>
#include <assert.h>
#include <errno.h>
#include <debug.h>
#include <tinyara/i2c.h>
#include <tinyara/fs/fs.h>
#include <tinyara/fs/ioctl.h>
#include <tinyara/kmalloc.h>

#include <semaphore.h>

/******************************************************************************
 * Private Types
 *****************************************************************************/
/* NuttX 12.13 carries the address/frequency in every struct i2c_msg_s
 * instead of keeping them in the bus handle, so the legacy
 * I2C_SLAVE / I2C_TENBIT / I2C_FREQUENCY ioctl state is buffered here
 * per registered bus (TD-BUILD-02). */

struct i2c_uio_dev_s {
	FAR struct i2c_master_s *master;	/* The underlying bus handle */
	uint32_t frequency;			/* Buffered I2C_FREQUENCY value */
	uint16_t addr;				/* Buffered I2C_SLAVE value */
	uint16_t nbits;				/* Buffered I2C_TENBIT value (7/10) */
};

#define I2C_UIO_NDEV 4

static struct i2c_uio_dev_s g_i2c_uio[I2C_UIO_NDEV];

/******************************************************************************
 * Private Functions
 *****************************************************************************/

static FAR struct i2c_uio_dev_s *i2c_uio_state(FAR struct inode *inode)
{
	FAR struct i2c_master_s *master = (FAR struct i2c_master_s *)inode->i_private;
	int i;

	for (i = 0; i < I2C_UIO_NDEV; i++) {
		if (g_i2c_uio[i].master == master) {
			return &g_i2c_uio[i];
		}
	}

	return NULL;
}

static int i2c_uio_transfer(FAR struct i2c_uio_dev_s *dev,
				FAR struct i2c_uio_msg_s *umsg, int count)
{
	FAR struct i2c_msg_s *kmsg;
	int ret;
	int i;

	kmsg = (FAR struct i2c_msg_s *)kmm_malloc(count * sizeof(*kmsg));
	if (kmsg == NULL) {
		return -ENOMEM;
	}

	for (i = 0; i < count; i++) {
		kmsg[i].frequency = dev->frequency;
		kmsg[i].addr = umsg[i].addr;
		kmsg[i].flags = umsg[i].flags;
		if (dev->nbits == 10) {
			kmsg[i].flags |= I2C_M_TEN;
		}
		kmsg[i].buffer = umsg[i].buffer;
		kmsg[i].length = umsg[i].length;
	}

	ret = I2C_TRANSFER(dev->master, kmsg, count);

	kmm_free(kmsg);
	return ret;
}

/******************************************************************************
 * Private Variables
 *****************************************************************************/
static int i2c_uio_open(FAR struct file *filep);
static int i2c_uio_close(FAR struct file *filep);
static int i2c_uioctrl(FAR struct file *filep, int cmd, unsigned long arg);
static ssize_t i2c_uioread(FAR struct file *filep, FAR char *buffer, size_t buflen);
static ssize_t i2c_uiowrite(FAR struct file *filep, FAR const char *buffer, size_t buflen);

static const struct file_operations g_i2cops = {
	i2c_uio_open,				/* open */
	i2c_uio_close,				/* close */
	i2c_uioread,				/* read */
	i2c_uiowrite,				/* write */
	NULL,						/* seek */
	i2c_uioctrl,				/* ioctl */
#ifndef CONFIG_DISABLE_POLL
	NULL						/* poll */
#endif
};

/****************************************************************************
 * Public Functions
 ****************************************************************************/

#if 1

/****************************************************************************
 * Name: i2cdrvr_open
 ****************************************************************************/

static int i2c_uio_open(FAR struct file *filep)
{
	FAR struct inode *inode;
	FAR struct i2c_dev_s *dev;
//  int ret;

	/* Get our private data structure */

	DEBUGASSERT(filep != NULL && filep->f_inode != NULL);
	inode = filep->f_inode;

	dev = (FAR struct i2c_dev_s *)inode->i_private;
	DEBUGASSERT(dev);
#if 0
	/* Get exclusive access to the I2C driver state structure */

	ret = sem_wait(&dev->exclsem);
	if (ret < 0) {
		int errcode = errno;
		DEBUGASSERT(errcode < 0);
		return -errcode;
	}

	/* Increment the count of open references on the RTC driver */

	dev->crefs++;
	DEBUGASSERT(dev->crefs > 0);

	sem_post(&dev->exclsem);
#endif
	return OK;
}

/****************************************************************************
 * Name: i2cdrvr_close
 ****************************************************************************/

static int i2c_uio_close(FAR struct file *filep)
{
	FAR struct inode *inode;
	FAR struct i2c_dev_s *dev;
//  int ret;

	/* Get our private data structure */

	DEBUGASSERT(filep != NULL && filep->f_inode != NULL);
	inode = filep->f_inode;

	dev = (FAR struct i2c_dev_s *)inode->i_private;
	DEBUGASSERT(dev);
#if 0
	/* Get exclusive access to the I2C driver state structure */

	ret = sem_wait(&dev->exclsem);
	if (ret < 0) {
		int errcode = errno;
		DEBUGASSERT(errcode < 0);
		return -errcode;
	}

	/* Decrement the count of open references on the RTC driver */

	DEBUGASSERT(dev->crefs > 0);
	dev->crefs--;

	/* If the count has decremented to zero and the driver has been unlinked,
	 * then commit Hara-Kiri now.
	 */

	if (dev->crefs <= 0 && dev->unlinked) {
		sem_destroy(&dev->exclsem);
		kmm_free(dev);
		return OK;
	}

	sem_post(&dev->exclsem);
#endif
	return OK;
}

#endif

/****************************************************************************
 * Name: i2c_uioread
 *
 * Description:
 *   Read I2C Data. This function is automatically called when you're doing
 *   read() API on userspace.
 *
 ****************************************************************************/

static ssize_t i2c_uioread(FAR struct file *filep, FAR char *buffer, size_t buflen)
{
	FAR struct inode *inode = filep->f_inode;
	FAR struct i2c_uio_dev_s *dev = i2c_uio_state(inode);
	struct i2c_msg_s msg;

	if (dev == NULL) {
		return -ENODEV;
	}

	memset(&msg, 0, sizeof(msg));
	msg.frequency = dev->frequency;
	msg.addr = dev->addr;
	msg.flags = I2C_M_READ | (dev->nbits == 10 ? I2C_M_TEN : 0);
	msg.buffer = (FAR uint8_t *)buffer;
	msg.length = buflen;

	return I2C_TRANSFER(dev->master, &msg, 1);
}

/****************************************************************************
 * Name: i2c_uiowrite
 *
 * Description:
 *   Write I2C Data. This function is automatically called when you're doing
 *   write() API on userspace.
 *
 ****************************************************************************/

static ssize_t i2c_uiowrite(FAR struct file *filep, FAR const char *buffer, size_t buflen)
{
	FAR struct inode *inode = filep->f_inode;
	FAR struct i2c_uio_dev_s *dev = i2c_uio_state(inode);
	struct i2c_msg_s msg;

	if (dev == NULL) {
		return -ENODEV;
	}

	memset(&msg, 0, sizeof(msg));
	msg.frequency = dev->frequency;
	msg.addr = dev->addr;
	msg.flags = (dev->nbits == 10 ? I2C_M_TEN : 0);
	msg.buffer = (FAR uint8_t *)buffer;
	msg.length = buflen;

	return I2C_TRANSFER(dev->master, &msg, 1);
}

/****************************************************************************
 * Name: i2c_uioctrl
 *
 * Description:
 *   Control I2C Data. This function is automatically called when you're doing
 *   ctrl() API on userspace.
 *
 ****************************************************************************/

static int i2c_uioctrl(FAR struct file *filep, int cmd, unsigned long arg)
{
	int32_t ret;
	FAR struct inode *inode = filep->f_inode;
	FAR struct i2c_uio_dev_s *dev = i2c_uio_state(inode);
#ifdef CONFIG_I2C_TRANSFER
	FAR struct i2c_rdwr_ioctl_data_s *rdwr;
#endif

	if (dev == NULL) {
		return -ENODEV;
	}

	switch (cmd) {
	case I2C_SLAVE:
	case I2C_SLAVE_FORCE:
		dev->addr = (uint16_t)(*((int *)arg));
		ret = OK;
		break;
	case I2C_TENBIT:
		/* 0 for 7 bit addrs, != 0 for 10 bit */
		dev->nbits = (arg == 0) ? 7 : 10;
		ret = OK;
		break;
#ifdef CONFIG_I2C_TRANSFER
	case I2C_RDWR:
		rdwr = (struct i2c_rdwr_ioctl_data_s *)(arg);
		ret = i2c_uio_transfer(dev, rdwr->msgs, (int)rdwr->nmsgs);
		break;
#endif
	case I2C_FREQUENCY:
		dev->frequency = *((uint32_t *)arg);
		ret = OK;
		break;

	default:
		dbg("Unknown cmd(%x)\n", cmd);
		ret = -EINVAL;
		break;
	}

	return ret;
}

/****************************************************************************
 * Name: i2c_uioregister
 *
 * Description:
 *   register device.
 *
 ****************************************************************************/
int i2c_uioregister(FAR const char *path, FAR struct i2c_dev_s *dev)
{
	int i;

	dbg("Registering %s\n", path);

	/* Bind a state slot to this bus handle (the legacy struct
	 * i2c_dev_s is layout-identical to struct i2c_master_s) */

	for (i = 0; i < I2C_UIO_NDEV; i++) {
		if (g_i2c_uio[i].master == NULL) {
			g_i2c_uio[i].master = (FAR struct i2c_master_s *)dev;
			g_i2c_uio[i].frequency = 100000;
			g_i2c_uio[i].addr = 0;
			g_i2c_uio[i].nbits = 7;
			break;
		}
	}

	if (i >= I2C_UIO_NDEV) {
		return -ENOSPC;
	}

	return register_driver(path, &g_i2cops, 0666, dev);
}
