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
 * fs/inode/fs_files.c
 *
 *   Copyright (C) 2007-2009, 2011-2013 Gregory Nutt. All rights reserved.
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

#include <sys/types.h>
#include <string.h>
#include <semaphore.h>
#include <assert.h>
#include <sched.h>
#include <errno.h>

#include <tinyara/fs/fs.h>
#include <tinyara/kmalloc.h>

#include "inode/inode.h"

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/

/****************************************************************************
 * Private Types
 ****************************************************************************/

/****************************************************************************
 * Private Variables
 ****************************************************************************/

/****************************************************************************
 * Private Variables
 ****************************************************************************/

/****************************************************************************
 * Private Functions
 ****************************************************************************/

/****************************************************************************
 * Name: _files_semtake
 ****************************************************************************/

static void _files_semtake(FAR struct filelist *list)
{
	int cancelstate;

	/* A thread that is killed while holding the file list semaphore leaves
	 * every file descriptor operation of the group deadlocked.  Defer any
	 * cancellation until _files_semgive() releases the semaphore.
	 */

	(void)task_setcancelstate(TASK_CANCEL_DISABLE, &cancelstate);

	/* Take the semaphore (perhaps waiting) */

	while (sem_wait(&list->fl_sem) != 0) {
		/* The only case that an error should occr here is if
		 * the wait was awakened by a signal.
		 */

		ASSERT(get_errno() == EINTR);
	}

	list->fl_cancelstate = cancelstate;
}

/****************************************************************************
 * Name: _files_semgive
 ****************************************************************************/

static void _files_semgive(FAR struct filelist *list)
{
	int cancelstate;

	/* Restore the cancel state saved by _files_semtake().  A cancellation
	 * deferred while the semaphore was held is acted upon here, after the
	 * semaphore has been released.
	 */

	cancelstate = list->fl_cancelstate;
	sem_post(&list->fl_sem);
	(void)task_setcancelstate(cancelstate, NULL);
}

/****************************************************************************
 * Name: _files_close
 *
 * Description:
 *   Close an inode (if open)
 *
 * Assumuptions:
 *   Caller holds the list semaphore because the file descriptor will be freed.
 *
 ****************************************************************************/

static int _files_close(FAR struct file *filep)
{
	struct inode *inode = filep->f_inode;
	int ret = OK;

	/* Check if the struct file is open (i.e., assigned an inode) */

	if (inode) {
		/* Close the file, driver, or mountpoint. */

		if (inode->u.i_ops && inode->u.i_ops->close) {
			/* Perform the close operation */

			ret = inode->u.i_ops->close(filep);
		}

		/* And release the inode */

		inode_release(inode);

		/* Release the file descriptor */

		filep->f_oflags = 0;
		filep->f_pos = 0;
		filep->f_inode = NULL;
		filep->f_priv = NULL;
	}

	return ret;
}

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: files_initialize
 *
 * Description:
 *   This is called from the FS initialization logic to configure the files.
 *
 ****************************************************************************/

void files_initialize(void)
{
}

/****************************************************************************
 * Name: files_initlist
 *
 * Description: Initializes the list of files for a new task
 *
 ****************************************************************************/

void files_initlist(FAR struct filelist *list)
{
	DEBUGASSERT(list);

	/* Initialize the list access mutex */

	(void)sem_init(&list->fl_sem, 0, 1);
}

/****************************************************************************
 * Name: files_releaselist
 *
 * Description:
 *   Release a reference to the file list
 *
 ****************************************************************************/

void files_releaselist(FAR struct filelist *list)
{
	int i;

	DEBUGASSERT(list);

	/* Close each file descriptor .. Normally, you would need take the list
	 * semaphore, but it is safe to ignore the semaphore in this context because
	 * there should not be any references in this context.
	 */

	for (i = 0; i < CONFIG_NFILE_DESCRIPTORS; i++) {
		(void)_files_close(&list->fl_files[i]);
	}

	/* Destroy the semaphore */

	(void)sem_destroy(&list->fl_sem);
}

/****************************************************************************
 * Name: file_dup
 *
 * Description:
 *   Equivalent to the non-standard fs_dupfd() function except that it
 *   accepts a struct file instance instead of a file descriptor. Returns a
 *   file descriptor on success or a negated errno value on failure.
 *
 ****************************************************************************/

int file_dup(FAR struct file *filep, int minfd)
{
	int fd2;
	struct file *filep2;
	int ret;

	/* Verify that fd is a valid, open file descriptor */
	if (!filep || !filep->f_inode) {
		return -EBADF;
	}

	/* Increment the reference count on the contained inode */

	inode_addref(filep->f_inode);

	/* Then allocate a new file descriptor for the inode */

	fd2 = files_allocate(filep->f_inode, filep->f_oflags, filep->f_pos, minfd);
	if (fd2 < 0) {
		ret = fd2;
		goto errout_with_inode;
	}

	ret = fs_getfilep(fd2, &filep2);
	if (ret < 0) {
		goto errout_with_inode;
	}

	DEBUGASSERT(filep->f_inode == filep2->f_inode);

	if (filep->f_inode->u.i_ops && filep->f_inode->u.i_ops->open) {
#ifndef CONFIG_DISABLE_MOUNTPOINT
		if (INODE_IS_MOUNTPT(filep->f_inode)) {
			/* Dup the open file on the in the new file structure */
			ret = filep->f_inode->u.i_mops->dup(filep, filep2);
		} else
#endif
		{
			ret = filep->f_inode->u.i_ops->open(filep2);
		}

		/* Handle open failures */
		if (ret < 0) {
			goto errout_with_fd;
		}
	}
	return fd2;

errout_with_fd:
	files_release(fd2);

errout_with_inode:
	inode_release(filep->f_inode);
	return ret;
}

/****************************************************************************
 * Name: file_dup2
 *
 * Description:
 *   Assign an inode to a specific files structure.  This is the heart of
 *   dup2.
 *
 ****************************************************************************/

int file_dup2(FAR struct file *filep1, FAR struct file *filep2)
{
	FAR struct filelist *list;
	FAR struct inode *inode;
	int err;
	int ret;

	if (!filep1 || !filep1->f_inode || !filep2) {
		err = EBADF;
		goto errout;
	}

	list = sched_getfiles();
	DEBUGASSERT(list);

	_files_semtake(list);

	/* If there is already an inode contained in the new file structure,
	 * close the file and release the inode.
	 */

	ret = _files_close(filep2);
	if (ret < 0) {
		/* An error occurred while closing the driver */

		goto errout_with_ret;
	}

	/* Ensure f_priv is cleared even if _files_close didn't clear it
	 * (e.g., when filep2->f_inode was NULL)
	 */
	filep2->f_priv = NULL;

	/* Increment the reference count on the contained inode */

	inode = filep1->f_inode;
	inode_addref(inode);

	/* Then clone the file structure */

	filep2->f_oflags = filep1->f_oflags;
	filep2->f_pos = filep1->f_pos;
	filep2->f_inode = inode;

	/* Call the open method on the file, driver, mountpoint so that it
	 * can maintain the correct open counts.
	 */

	if (inode->u.i_ops && inode->u.i_ops->open) {
#ifndef CONFIG_DISABLE_MOUNTPOINT
		if (INODE_IS_MOUNTPT(inode)) {
			/* Dup the open file on the in the new file structure */

			ret = inode->u.i_mops->dup(filep1, filep2);
		} else
#endif
		{
			/* (Re-)open the pseudo file or device driver */

			ret = inode->u.i_ops->open(filep2);
		}

		/* Handle open failures */

		if (ret < 0) {
			goto errout_with_inode;
		}
	}

	_files_semgive(list);
	return OK;

	/* Handler various error conditions */

errout_with_inode:
	inode_release(filep2->f_inode);
	filep2->f_oflags = 0;
	filep2->f_pos = 0;
	filep2->f_inode = NULL;

errout_with_ret:
	err = -ret;
	_files_semgive(list);

errout:
	set_errno(err);
	return ERROR;
}

/****************************************************************************
 * Name: files_allocate
 *
 * Description:
 *   Allocate a struct files instance and associate it with an inode instance.
 *   Returns the file descriptor on success or a negated errno value on failure.
 *
 ****************************************************************************/

int files_allocate(FAR struct inode *inode, int oflags, off_t pos, int minfd)
{
	FAR struct filelist *list;
	int i;

	if (minfd < 0 || minfd >= CONFIG_NFILE_DESCRIPTORS) {
		return -EINVAL;
	}

	list = sched_getfiles();
	DEBUGASSERT(list);

	_files_semtake(list);
	for (i = minfd; i < CONFIG_NFILE_DESCRIPTORS; i++) {
		if (!list->fl_files[i].f_inode) {
			list->fl_files[i].f_oflags = oflags;
			list->fl_files[i].f_pos = pos;
			list->fl_files[i].f_inode = inode;
			list->fl_files[i].f_priv = NULL;
			_files_semgive(list);
			return i;
		}
	}

	_files_semgive(list);
	return -EMFILE;
}

/****************************************************************************
 * Name: files_close
 *
 * Description:
 *   Close an inode (if open)
 *
 * Assumuptions:
 *   Caller holds the list semaphore because the file descriptor will be freed.
 *
 ****************************************************************************/

int files_close(int fd)
{
	FAR struct filelist *list;
	int ret;

	/* Get the thread-specific file list */

	list = sched_getfiles();
	DEBUGASSERT(list);

	/* If the file was properly opened, there should be an inode assigned */

	if (fd < 0 || fd >= CONFIG_NFILE_DESCRIPTORS || !list->fl_files[fd].f_inode) {
		return -EBADF;
	}

	/* Perform the protected close operation */

	_files_semtake(list);
	ret = _files_close(&list->fl_files[fd]);
	_files_semgive(list);
	return ret;
}

/****************************************************************************
 * Name: files_release
 *
 * Assumuptions:
 *   Similar to files_close().  Called only from open() logic on error
 *   conditions.
 *
 ****************************************************************************/

void files_release(int fd)
{
	FAR struct filelist *list;

	list = sched_getfiles();
	DEBUGASSERT(list);

	if (fd >= 0 && fd < CONFIG_NFILE_DESCRIPTORS) {
		_files_semtake(list);
		list->fl_files[fd].f_oflags = 0;
		list->fl_files[fd].f_pos = 0;
		list->fl_files[fd].f_inode = NULL;
		list->fl_files[fd].f_priv = NULL;
		_files_semgive(list);
	}
}
