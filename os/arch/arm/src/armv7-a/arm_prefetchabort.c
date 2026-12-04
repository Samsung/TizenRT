/****************************************************************************
 *
 * Copyright 2023 Samsung Electronics All Rights Reserved.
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
 * arch/arm/src/armv7-a/arm_prefetchabort.c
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

#include <stdint.h>
#include <assert.h>
#include <debug.h>

#include <tinyara/irq.h>
#include <tinyara/security_level.h>
#ifdef CONFIG_LEGACY_PAGING
#  include <tinyara/page.h>
#endif
#ifdef CONFIG_SYSTEM_REBOOT_REASON
#  include <arch/reboot_reason.h>
#endif

#include "mmu.h"
#include "sched/sched.h"
#include "arm_internal.h"

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: arm_prefetchabort
 *
 * Description:
 *   This is the prefetch abort exception handler. The ARM prefetch abort
 *   exception occurs when a memory fault is detected during an an
 *   instruction fetch.
 *
 ****************************************************************************/

#ifdef CONFIG_LEGACY_PAGING

uint32_t *arm_prefetchabort(uint32_t *regs, uint32_t ifar, uint32_t ifsr)
{
	struct tcb_s *tcb = this_task();
	uint32_t *saveregs;
	bool savestate;

	savestate = up_interrupt_context();
	saveregs = tcb->xcp.regs;
	tcb->xcp.regs = regs;
	up_set_interrupt_context(true);

	/* Get the (virtual) address of instruction that caused the prefetch
	 * abort. When the exception occurred, this address was provided in the
	 * lr register and this value was saved in the context save area as the
	 * PC at the REG_R15 index.
	 *
	 * Check to see if this miss address is within the configured range of
	 * virtual addresses.
	 */

	pginfo("VADDR: %08x VBASE: %08x VEND: %08x\n",
	       regs[REG_PC], PG_PAGED_VBASE, PG_PAGED_VEND);

	if (FSR_FAULT(ifsr) == FSR_FAULT_DEBUG) {
		arm_dbgmonitor(0, (void *)regs[REG_PC], regs);
	} else if (regs[REG_R15] >= PG_PAGED_VBASE && regs[REG_R15] < PG_PAGED_VEND) {
		/* Save the offending PC as the fault address in the TCB of the
		 * currently executing task.  This value is, of course, already known
		 * in regs[REG_R15], but saving it in this location will allow common
		 * paging logic for both prefetch and data aborts.
		 */

		struct tcb_s *tcb = this_task();
		tcb->xcp.far  = regs[REG_R15];

		/* Call pg_miss() to schedule the page fill.  A consequences of this
		 * call are:
		 *
		 * (1) The currently executing task will be blocked and saved on
		 *     on the g_waitingforfill task list.
		 * (2) An interrupt-level context switch will occur so that when
		 *     this function returns, it will return to a different task,
		 *     most likely the page fill worker thread.
		 * (3) The page fill worker task has been signalled and should
		 *     execute immediately when we return from this exception.
		 */

		pg_miss();
	} else {
		/* Do not print the abort detail if the security level is
		 * high. */

		if (!IS_SECURE_STATE()) {
			_alert("Prefetch abort. PC: %08" PRIx32 " IFAR: %08" PRIx32
			       " IFSR: %08" PRIx32 "\n", regs[REG_PC], ifar, ifsr);
		}

#ifdef CONFIG_SYSTEM_REBOOT_REASON
		up_reboot_reason_write_by_addr(regs[REG_PC], REBOOT_SYSTEM_PREFETCHABORT);
#endif

		PANIC_WITH_REGS("panic", regs);
	}

	/* Restore the previous value of saveregs. */

	up_set_interrupt_context(savestate);
	tcb->xcp.regs = saveregs;

	return regs;
}

#else /* CONFIG_LEGACY_PAGING */

uint32_t *arm_prefetchabort(uint32_t *regs, uint32_t ifar, uint32_t ifsr)
{
	struct tcb_s *tcb = this_task();

	tcb->xcp.regs = regs;
	up_set_interrupt_context(true);

	/* Crash -- possibly showing diagnostic debug information, but not
	 * if the security level is high. */

	if (!IS_SECURE_STATE()) {
		lowsyslog("<PA>pc=%08x ifar=%08x ifsr=%08x lr=%08x sp=%08x\n",
			  (unsigned)regs[REG_PC], (unsigned)ifar, (unsigned)ifsr,
			  (unsigned)regs[REG_LR], (unsigned)regs[REG_SP]);
		lowsyslog("<PA>r0=%08x r1=%08x r2=%08x r3=%08x r12=%08x\n",
			  (unsigned)regs[REG_R0], (unsigned)regs[REG_R1],
			  (unsigned)regs[REG_R2], (unsigned)regs[REG_R3],
			  (unsigned)regs[REG_R12]);

#ifdef CONFIG_APP_BINARY_SEPARATION
		{
			FAR uint32_t *l1;
			uint32_t ttbr0;
			uint32_t l1e;
			uint32_t l1idx = (regs[REG_PC] >> 20) & 0xfff;
			uint32_t l2idx = (regs[REG_PC] & 0x000ff000) >> 12;

			__asm__ __volatile__("mrc p15, 0, %0, c2, c0, 0" : "=r"(ttbr0));

			lowsyslog("<PA>cpu=%d pgtbl=%08x ttbr0=%08x\n",
				  (int)this_cpu(), (unsigned)(uintptr_t)tcb->pgtbl, ttbr0);

			/* L1/L2 entries for the faulting address in the table in use */

			l1 = (FAR uint32_t *)(ttbr0 & ~0x3fff);
			l1e = l1[l1idx];
			lowsyslog("<PA>use L1[%03x]=%08x", l1idx, l1e);
			if ((l1e & PMD_TYPE_MASK) == PMD_TYPE_PTE) {
				lowsyslog(" L2[%03x]=%08x\n", l2idx,
					  ((FAR uint32_t *)(l1e & PMD_PTE_PADDR_MASK))[l2idx]);
			} else {
				lowsyslog(" (section/unmapped)\n");
			}

			/* Same entries in the OS L1 page table */

			l1 = (FAR uint32_t *)PGTABLE_BASE_VADDR;
			l1e = l1[l1idx];
			lowsyslog("<PA>os  L1[%03x]=%08x", l1idx, l1e);
			if ((l1e & PMD_TYPE_MASK) == PMD_TYPE_PTE) {
				lowsyslog(" L2[%03x]=%08x\n", l2idx,
					  ((FAR uint32_t *)(l1e & PMD_PTE_PADDR_MASK))[l2idx]);
			} else {
				lowsyslog(" (section/unmapped)\n");
			}
		}
#endif

		_alert("Prefetch abort. PC: %08" PRIx32 " IFAR: %08" PRIx32 " IFSR: %08"
		       PRIx32 "\n", regs[REG_PC], ifar, ifsr);
	}


	if (FSR_FAULT(ifsr) == FSR_FAULT_DEBUG) {
		arm_dbgmonitor(0, (void *)regs[REG_PC], regs);
	} else {
#ifdef CONFIG_SYSTEM_REBOOT_REASON
		up_reboot_reason_write_by_addr(regs[REG_PC], REBOOT_SYSTEM_PREFETCHABORT);
#endif

		PANIC_WITH_REGS("panic", regs);
	}

	up_set_interrupt_context(false);
	return regs; /* To keep the compiler happy */
}

#endif /* CONFIG_LEGACY_PAGING */
