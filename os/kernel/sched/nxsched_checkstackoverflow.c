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
 * sched/sched/nxsched_checkstackoverflow.c
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Licensed to the Apache Software Foundation (ASF) under one or more
 * contributor license agreements.  See the NOTICE file distributed with
 * this work for additional information regarding copyright ownership.  The
 * ASF licenses this file to you under the Apache License, Version 2.0 (the
 * "License"); you may not use this file except in compliance with the
 * License.  You may obtain a copy of the License at
 *
 *   http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS, WITHOUT
 * WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.  See the
 * License for the specific language governing permissions and limitations
 * under the License.
 *
 ****************************************************************************/

/****************************************************************************
 * Included Files
 ****************************************************************************/

#include <tinyara/config.h>

#include <time.h>
#include <assert.h>
#include <debug.h>

#include <tinyara/arch.h>
#include <tinyara/sched.h>
#include <tinyara/sched_note.h>

#include "sched/sched.h"

#if CONFIG_STACKCHECK_MARGIN > 0
/* The margin-window verdict walks the window in whole scan words, and a
 * window of a single word (margin 4) never reports an overflow.  Keep the
 * exact-match verdict reachable by pinning the Kconfig value at compile
 * time: greater than 4 and a multiple of the 4-byte scan word.
 */

static_assert(CONFIG_STACKCHECK_MARGIN > 4 &&
              (CONFIG_STACKCHECK_MARGIN % 4) == 0,
              "CONFIG_STACKCHECK_MARGIN must be greater than 4 and a multiple of the 4-byte scan word");
#endif

/****************************************************************************
 * Private Functions
 ****************************************************************************/

/****************************************************************************
 * Name: nxsched_reportstackoverflow
 *
 * Description:
 *   Name the offending task before the verdict, mirroring the legacy
 *   checker's banner, then panic.  Never returns.  lldbg_noarg()
 *   bypasses the syslog locking: the check runs in the context-switch
 *   path with scheduling locked.
 *
 * Input Parameters:
 *   tcb - Pointer to the TCB of the thread that overflowed its stack.
 *
 ****************************************************************************/

static void nxsched_reportstackoverflow(FAR struct tcb_s *tcb)
{
	lldbg_noarg("\n###############    STACK OVERFLOW at pid %d ", tcb->pid);
#if CONFIG_TASK_NAME_SIZE > 0
	lldbg_noarg("(%s) ", tcb->name);
#endif
	lldbg_noarg("###################\n");

	PANIC();
}

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: nxsched_checkstackoverflow
 *
 * Description:
 *   Verify that the specified thread has not overflowed its stack.
 *
 *   Behavior depends on CONFIG_STACKCHECK_MARGIN:
 *
 *   - CONFIG_STACKCHECK_MARGIN == 0:
 *       Perform a strict boundary check.  The current stack pointer must
 *       remain within the allocated stack region [base, top].
 *
 *   - CONFIG_STACKCHECK_MARGIN > 0:
 *       Perform a margin check.  The coloration scan is bounded to the
 *       CONFIG_STACKCHECK_MARGIN bytes at the very bottom of the stack,
 *       and reports the bytes used inside that margin.  The stack has
 *       overflowed only when the bottom guard word itself is destroyed
 *       (the whole margin consumed); deep usage into the margin is
 *       tolerated.
 *
 *   - CONFIG_STACKCHECK_MARGIN < 0:
 *       Stack checking is disabled at build time.  In this case, calls to
 *       nxsched_checkstackoverflow() are replaced with a no-op macro.
 *
 * Input Parameters:
 *   tcb - Pointer to the TCB of the thread to be checked.
 *
 * Returned Value:
 *   None.  The function panics if a stack overflow condition is
 *   detected; the verdict (board reset or task abort) follows the
 *   CONFIG_BOARD_RESET_ON_ASSERT policy.
 *
 ****************************************************************************/

void nxsched_checkstackoverflow(FAR struct tcb_s *tcb)
{
#if (CONFIG_STACKCHECK_MARGIN == 0)
	/* Strict stack pointer check:
	 * SP must remain within the allocated stack boundaries.
	 */

	if (tcb->xcp.regs != NULL) {
		uintptr_t sp = up_getusrsp(tcb->xcp.regs);
		uintptr_t top = (uintptr_t)tcb->stack_base_ptr + tcb->adj_stack_size;
		uintptr_t bot = (uintptr_t)tcb->stack_base_ptr;

		if (sp <= bot || sp > top) {
			nxsched_reportstackoverflow(tcb);
		}
	}

#elif defined(CONFIG_STACK_COLORATION) && (CONFIG_STACKCHECK_MARGIN > 0)
	/* Margin-based stack check:
	 *
	 * Scan only the CONFIG_STACKCHECK_MARGIN bytes at the very bottom of
	 * the stack.  The coloration watermark reports the bytes used inside
	 * that margin:
	 *
	 *   0                  margin untouched (bottom guard intact)
	 *   0 < used < MARGIN  deep usage into the margin (reserved band)
	 *   used == MARGIN     the bottom guard word itself is destroyed
	 *
	 * MARGIN is word-granular: the scan reads whole 32-bit words, a
	 * margin of 4 never reports, and a margin that is not a multiple
	 * of 4 can never report overflow - all enforced at compile time by
	 * the static_assert above.  The armed configurations use 8.
	 *
	 * Deep-but-legal usage leaves the bottom word intact and is not
	 * reported.
	 */

	if (up_check_tcbstack(tcb, CONFIG_STACKCHECK_MARGIN) ==
	    (size_t)CONFIG_STACKCHECK_MARGIN) {
		nxsched_reportstackoverflow(tcb);
	}
#endif
}
