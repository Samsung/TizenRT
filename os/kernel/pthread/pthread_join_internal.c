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
 * pthread_join.c
 *
 *   Copyright (C) 2007, 2008, 2011, 2013 Gregory Nutt. All rights reserved.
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
#include <stdbool.h>
#include <unistd.h>
#include <pthread.h>
#include <errno.h>
#include <debug.h>

#include <tinyara/cancelpt.h>

#include "sched/sched.h"
#include "group/group.h"
#include "pthread/pthread.h"

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/

/****************************************************************************
 * Private Type Declarations
 ****************************************************************************/

/****************************************************************************
 * Global Variables
 ****************************************************************************/

/****************************************************************************
 * Private Variables
 ****************************************************************************/

/****************************************************************************
 * Private Functions
 ****************************************************************************/

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: pthread_join_internal
 *
 * Description:
 *    A thread can await termination of another thread and retrieve the
 *    return value of the thread.
 *
 *    The caller's task/thread must belong to the same "task group" as the
 *    pthread is (or was) a member of.  The thread may or may not still
 *    be running.
 *
 * Parameters:
 *   thread
 *   pexit_value
 *   blocking
 *
 * Return Value:
 *   0 if successful.  Otherwise, one of the following error codes:
 *
 *   EINVAL  The value specified by thread does not refer to joinable
 *           thread.
 *   ESRCH   No thread could be found corresponding to that specified by the
 *           given thread ID.
 *   EDEADLK A deadlock was detected or the value of thread specifies the
 *           calling thread.
 *   EBUSY   Thread is still alive even non-blocking is given.
 *
 * Assumptions:
 *
 ****************************************************************************/

int pthread_join_internal(pthread_t thread, FAR pthread_addr_t *pexit_value, bool blocking)
{
	FAR struct tcb_s *rtcb = this_task();
	FAR struct task_group_s *group = rtcb->group;
	FAR struct task_join_s *join;
	FAR struct tcb_s *tcb;
	int ret = OK;

	sinfo("thread=%d blocking=%d\n", thread, blocking);

	if (blocking) {
		/* pthread_join() is a cancellation point */

		enter_cancellation_point();
	}

	nxrmutex_lock(&group->tg_mutex);

	tcb = nxsched_get_tcb((pid_t)thread);
	if (tcb == NULL || (tcb->flags & TCB_FLAG_JOIN_COMPLETED) != 0) {
		ret = pthread_findjoininfo(group, (pid_t)thread, &join, false);
		if (ret == OK) {
			/* Destroy the join information after obtain the exit value */

			if (pexit_value != NULL) {
				*pexit_value = join->exit_value;
			}

			pthread_destroyjoin(group, join);
		} else {
			ret = ESRCH;
		}

		goto errout;
	}

	/* First make sure that this is not an attempt to join to
	 * ourself.
	 */

	if (tcb == rtcb) {
		ret = EDEADLK;
		goto errout;
	}

	/* Task was detached or not a pthread, return EINVAL */

	if ((tcb->group != group) ||
	    (tcb->flags & TCB_FLAG_DETACHED) != 0) {
		ret = EINVAL;
		goto errout;
	}

	/* The thread is still running.  A non-blocking join does not wait
	 * for the thread exit; it reports the condition with EBUSY instead.
	 */

	if (!blocking) {
		ret = EBUSY;
		goto errout;
	}

	/* Relinquish the data set semaphore.  Since pre-emption is
	 * disabled, we can be certain that no task has the
	 * opportunity to run between the time we relinquish the
	 * join semaphore and the time that we wait on the thread exit
	 * semaphore.
	 */

	sq_addfirst(&rtcb->join_entry, &tcb->join_queue);

	nxrmutex_unlock(&group->tg_mutex);

	/* Take the thread's thread exit semaphore.  We will sleep here
	 * until the thread exits.  We need to exercise caution because
	 * there could be multiple threads waiting here for the same
	 * pthread to exit.
	 */

	nxsem_wait_uninterruptible(&rtcb->join_sem);

	nxrmutex_lock(&group->tg_mutex);

	/* The thread has exited! Get the thread exit value */

	if (pexit_value != NULL) {
		*pexit_value = rtcb->join_val;
	}

errout:
	nxrmutex_unlock(&group->tg_mutex);

	if (blocking) {
		leave_cancellation_point();
	}

	if (pexit_value) {
		sinfo("Returning %d, exit_value %p\n", ret, *pexit_value);
	} else {
		sinfo("Returning %d\n", ret);
	}

	return ret;
}
