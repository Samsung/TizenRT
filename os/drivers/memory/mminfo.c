/****************************************************************************
 *
 * Copyright 2019 Samsung Electronics All Rights Reserved.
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
#include <stdlib.h>

#include <tinyara/kmalloc.h>
#include <tinyara/mminfo.h>
#include <tinyara/mm/mm.h>
#include <tinyara/fs/fs.h>
#include <tinyara/fs/ioctl.h>

/****************************************************************************
 * Private Function Prototypes
 ****************************************************************************/

static int mminfo_ioctl(FAR struct file *filep, int cmd, unsigned long arg);
static ssize_t mminfo_read(FAR struct file *filep, FAR char *buffer, size_t len);
static ssize_t mminfo_write(FAR struct file *filep, FAR const char *buffer, size_t len);

/****************************************************************************
 * Private Data
 ****************************************************************************/
static const struct file_operations mminfo_fops = {
	0,                          /* open */
	0,                          /* close */
	mminfo_read,               /* read */
	mminfo_write,              /* write */
	0,                          /* seek */
	mminfo_ioctl               /* ioctl */
#ifndef CONFIG_DISABLE_POLL
	, 0                         /* poll */
#endif
};
/****************************************************************************
 * Private Functions
 ****************************************************************************/
static ssize_t mminfo_read(FAR struct file *filep, FAR char *buffer, size_t len)
{
	return 0;
}

static ssize_t mminfo_write(FAR struct file *filep, FAR const char *buffer, size_t len)
{
	return 0;
}

/************************************************************************************
 * Name: mminfo_ioctl
 *
 * Description: The ioctl method for mminfo.
 *
 ************************************************************************************/
static int mminfo_ioctl(FAR struct file *filep, int cmd, unsigned long arg)
{
	int ret = OK;
	struct mallinfo mem;
	struct mallinfo *retmem;

	/* Handle built-in ioctl commands */

	switch (cmd) {
	case MMINFOIOC_HEAP:
		retmem = (struct mallinfo *)arg;
#ifdef CONFIG_MM_KERNEL_HEAP
		mem = kmm_mallinfo();
#else
		mem = kumm_mallinfo();
#endif
		*retmem = mem;
		break;

	case MMINFOIOC_PARSE:
		/* The heapinfo parse helpers (heapinfo_parse_heap(),
		 * heapinfo_dump_heap() and friends) are not built in the
		 * NuttX 12.13.0 based kernel; the heapinfo/debug memory
		 * reporting is provided through procfs instead.
		 */
		ret = -ENOSYS;
		break;

#ifdef CONFIG_APP_BINARY_SEPARATION
	case MMINFOIOC_MNG_ALLOCFAIL:
		/* The kernel-side allocation-failure dump helper is not built
		 * in the NuttX 12.13.0 based kernel.
		 */
		ret = -ENOSYS;
		break;

	case MMINFOIOC_GC:
		/* sched_garbagecollection() is not provided by the
		 * NuttX 12.13.0 based kernel.
		 */
		ret = -ENOSYS;
		break;
#endif
	default:
		mdbg("Not supported\n");
		ret = -ENOSYS;
		break;
	}
	return ret;
}

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: mminfo_register
 *
 * Description:
 *   Register mminfo driver path, MMINFO_DRVPATH
 *
 ****************************************************************************/

void mminfo_register(void)
{
	(void)register_driver(MMINFO_DRVPATH, &mminfo_fops, 0666, NULL);
}
