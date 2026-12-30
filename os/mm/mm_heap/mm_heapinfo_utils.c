/****************************************************************************
 *
 * Copyright 2020 Samsung Electronics All Rights Reserved.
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
 * mm/mm_heap/mm_heapinfo_utils.c
 *
 *   Copyright (C) 2007, 2009, 2013-2014 Gregory Nutt. All rights reserved.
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
#include <unistd.h>
#include <stdint.h>
#include <sys/types.h>
#include <debug.h>
#include <tinyara/sched.h>
#include <tinyara/arch.h>
#include <tinyara/mm/mm.h>

#include "mm_heap/mm.h"

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/

/* pid recorded on allocations made in interrupt context
 * (kept in sync with mm_heapinfo_parse_heap.c)
 */

#define HEAPINFO_INT        INT16_MAX

/* Backtrace frames to skip when deriving the malloc caller address:
 * up_backtrace() internal frames + this helper + heapinfo_update_node()
 * + the mm_* allocator entry it is called from.  Mirrors the skip used
 * by MM_ADD_BACKTRACE() (which is called directly from mm_malloc), +1.
 */

//#ifdef CONFIG_MM_BACKTRACE_SKIP
#if defined(CONFIG_MM_BACKTRACE_SKIP)
#  define HEAPINFO_BT_SKIP  (CONFIG_MM_BACKTRACE_SKIP + 1)
#else
#  define HEAPINFO_BT_SKIP  7
#endif

/****************************************************************************
 * Name: heapinfo_add_size
 *
 * Description:
 * Add the allocated size in tcb
 ****************************************************************************/
void heapinfo_add_size(struct mm_heap_s *heap, pid_t pid, mmsize_t size)
{
	pid_t hash_pid;

	hash_pid = PIDHASH(pid);
	if (heap->alloc_list[hash_pid].pid == HEAPINFO_INIT_INFO || heap->alloc_list[hash_pid].pid == pid) {
		heap->alloc_list[hash_pid].pid = pid;
		heap->alloc_list[hash_pid].curr_alloc_size += size;
		if (heap->alloc_list[hash_pid].curr_alloc_size > heap->alloc_list[hash_pid].peak_alloc_size) {
			heap->alloc_list[hash_pid].peak_alloc_size = heap->alloc_list[hash_pid].curr_alloc_size;
		}
		heap->alloc_list[hash_pid].num_alloc_free++;
	}
}

/****************************************************************************
 * Name: heapinfo_subtract_size
 *
 * Description:
 * Subtract the allocated size in tcb
 ****************************************************************************/
void heapinfo_subtract_size(struct mm_heap_s *heap, pid_t pid, mmsize_t size)
{
	pid_t hash_pid;

	hash_pid = PIDHASH(pid);
	if (heap->alloc_list[hash_pid].pid == pid) {
			heap->alloc_list[hash_pid].curr_alloc_size -= size;
			heap->alloc_list[hash_pid].num_alloc_free--;
	}
}

/****************************************************************************
 * Name: heapinfo_update_total_size
 *
 * Description:
 * Calculate the total allocated size and update the peak allocated size for heap
 ****************************************************************************/
void heapinfo_update_total_size(struct mm_heap_s *heap, ssize_t size, pid_t pid)
{
	DEBUGASSERT(heap);

	if (size >= 0) {
		heap->total_alloc_size += (size_t)size;
	} else {
		heap->total_alloc_size -= (size_t)(-size);
	}

	if (heap->peak_alloc_size < heap->total_alloc_size) {
		heap->peak_alloc_size = heap->total_alloc_size;
	}
#ifdef CONFIG_HEAPINFO_USER_GROUP
	heapinfo_update_group((mmsize_t)size, pid);
#endif
}

/****************************************************************************
 * Name: heapinfo_get_caller_addr
 *
 * Description:
 * Derive the caller's return address with the arch backtracer
 * (sched_backtrace() -> up_backtrace(), the same facility that
 * MM_ADD_BACKTRACE() uses).  Returns 0 when unavailable.
 ****************************************************************************/

mmaddress_t heapinfo_get_caller_addr(void)
{
#ifdef CONFIG_SCHED_BACKTRACE
	FAR void *buffer[1];

#if defined(CONFIG_BUILD_FLAT) || defined(__KERNEL__)
	if (up_interrupt_context()) {
		return 0;
	}

	if (sched_backtrace(_SCHED_GETTID(), buffer, 1, HEAPINFO_BT_SKIP) == 1) {
		return (mmaddress_t)buffer[0];
	}
#else
	/* User-binary copy (EL0): sched_backtrace() is kernel-internal and
	 * not linkable here; heapinfo_update_node() falls back to the
	 * caller_retaddr handed down by the allocator wrappers.
	 */
#endif
	UNUSED(buffer);

	return 0;
#else
	/* No backtracer: the caller address must be supplied explicitly
	 * through the trailing caller_retaddr parameter of the allocator
	 * API (old TizenRT style).
	 */

	return 0;
#endif
}

/****************************************************************************
 * Name: heapinfo_update_node
 *
 * Description:
 * Adds pid and malloc caller return address to mem chunk.
 * With CONFIG_SCHED_BACKTRACE the allocator API keeps the 2-argument
 * NuttX signatures and caller_retaddr is 0, so the caller address is
 * derived from the call stack via up_backtrace().  Without it the
 * allocator API carries the old TizenRT trailing 'caller_retaddr'
 * argument (captured with __builtin_return_address(0) in
 * malloc()/kmm_malloc()/... and passed down through
 * mm_malloc()/mm_memalign()/...), which is recorded here directly.
 ****************************************************************************/
void heapinfo_update_node(FAR struct mm_allocnode_s *node, mmaddress_t caller_retaddr)
{
	DEBUGASSERT(node);

	node->backtrace[0] = caller_retaddr != 0 ? caller_retaddr :
	                        heapinfo_get_caller_addr();
	node->memory_state = MM_MEMORY_STATE_UNUSED;

#if defined(CONFIG_BUILD_FLAT) || defined(__KERNEL__)
	/* up_interrupt_context() reads privileged TPIDRPRW and is undefined at
	 * EL0 (user-binary copy of this library); a user task is never in
	 * interrupt context, so it is omitted from the user build.
	 */
	if (up_interrupt_context()) {
		node->pid = HEAPINFO_INT;
	} else
#endif
	{
		node->pid = _SCHED_GETTID();
	}
}
/****************************************************************************
 * Name: heapinfo_set_pid
 *
 * Description:
 * Set PID of the task to mem chunk
 * This is useful when kernel modules allocate memory on behalf of other tasks
 * and want to attribute the allocation to themselves.
 * This function also updates per-PID and group accounting to maintain consistency.
 ****************************************************************************/
void heapinfo_set_pid(void *address, pid_t pid)
{
	struct mm_allocnode_s *node;
	struct mm_heap_s *heap;
	pid_t old_pid;

	heap = mm_get_heap(address);
	if (heap) {
		node = (struct mm_allocnode_s *)((char *)address - MM_SIZEOF_ALLOCNODE);
		if (mm_lock(heap) < 0) {
			mdbg("Failed to lock heap for pid. addr:%p\n", address);
			return;
		}

		old_pid = node->pid;
		if (old_pid != pid) {
			/* Subtract from old PID's accounting */
			heapinfo_subtract_size(heap, old_pid, MM_SIZEOF_NODE(node));
			heapinfo_update_total_size(heap, -(ssize_t)MM_SIZEOF_NODE(node),
			                           old_pid);

			/* Update node PID */
			node->pid = pid;

			/* Add to new PID's accounting */
			heapinfo_add_size(heap, pid, MM_SIZEOF_NODE(node));
			heapinfo_update_total_size(heap, (ssize_t)MM_SIZEOF_NODE(node),
			                           pid);
		}

		mm_unlock(heap);
	} else {
		mdbg("Failed to set pid, heap not found. addr:%p\n", address);
	}
}

/****************************************************************************
 * Name: heapinfo_set_caller_addr
 *
 * Description:
 * Set caller address of malloc API to mem chunk
 * It is only called in DEBUG_SET_CALLER_ADDR macro
 ****************************************************************************/
void heapinfo_set_caller_addr(void *address, mmaddress_t caller_retaddr)
{
	struct mm_allocnode_s *node;
	struct mm_heap_s *heap;

	heap = mm_get_heap(address);
	if (heap) {
		node = (struct mm_allocnode_s *)((char *)address - MM_SIZEOF_ALLOCNODE);
		if (mm_lock(heap) < 0) {
			mdbg("Failed to lock heap for caller addr. addr:%p\n", address);
			return;
		}

		heapinfo_update_node(node, caller_retaddr);
		mm_unlock(heap);
	} else {
		mdbg("Failed to set caller address, heap not found. addr:%p\n", address);
	}

}
/****************************************************************************
 * Name: heapinfo_set_stack_node
 *
 * Description:
 * This function sets a heap node as a stack node by setting negative value in the pid value.
 * This function requires allocated stack pointer and assigned pid value.
 ****************************************************************************/
void heapinfo_set_stack_node(void *stack_ptr, pid_t pid)
{
	struct mm_allocnode_s *node;

	node = (struct mm_allocnode_s *)((FAR char *)stack_ptr - MM_SIZEOF_ALLOCNODE);

	DEBUGASSERT(node && pid > 0);
	node->pid = (-1) * (pid);
}

/****************************************************************************
 * Name: heapinfo_exclude_stacksize
 *
 * Description:
 * when create a stack, subtract the stacksize from parent
 ****************************************************************************/
void heapinfo_exclude_stacksize(void *stack_ptr)
{
	struct mm_allocnode_s *node;
	pid_t hash_pid;
	struct mm_heap_s *heap = mm_get_heap(stack_ptr);
	if (heap == NULL) {
		return;
	}
	node = (struct mm_allocnode_s *)((FAR char *)stack_ptr - MM_SIZEOF_ALLOCNODE);

	DEBUGASSERT(node);
	hash_pid = PIDHASH(node->pid);
	heap->alloc_list[hash_pid].curr_alloc_size -= MM_SIZEOF_NODE(node);
#ifdef CONFIG_HEAPINFO_USER_GROUP
	int check_idx;
	int group_num;

	for (check_idx = 0; check_idx <= heapinfo_max_group; check_idx++) {
		if (node->pid == group_info[check_idx].pid) {
			group_num = group_info[check_idx].group;
			heapinfo_group[group_num].curr_size -= MM_SIZEOF_NODE(node);
			break;
		}
	}
#endif
}

/****************************************************************************
 * Name: heapinfo_peak_init
 *
 * Description:
 * initialize the peak allocation size in heap
 ****************************************************************************/
void heapinfo_peak_init(struct mm_heap_s *heap)
{
	int tcb_idx;

	DEBUGASSERT(heap);

	/* NuttX keeps a single user heap and a single kernel heap; this runs
	 * once per heap, there is no CONFIG_KMM_NHEAPS array to walk.
	 */

	for (tcb_idx = 0; tcb_idx < CONFIG_MAX_TASKS; tcb_idx++) {
		heap->alloc_list[tcb_idx].peak_alloc_size = 0;
	}
}

/************************************************************************
 * Name: heapinfo_reset_peak
 *
 * Description:
 *   Reset the heap-wide and per-pid peak allocation counters to zero.
 *   This is the HEAPINFO_INIT_PEAK service used by the mminfo driver;
 *   the heap internals must not be poked directly from driver code.
 ************************************************************************/

void heapinfo_reset_peak(struct mm_heap_s *heap)
{
	DEBUGASSERT(heap);

	if (mm_lock(heap) == 0) {
		heapinfo_peak_init(heap);
		heap->peak_alloc_size = 0;
		mm_unlock(heap);
	}
}

/************************************************************************
 * Name: heapinfo_dealloc_tcbinfo
 *
 * Description:  Free the tcb info from heapinfo for a requested tcb.
 ************************************************************************/
void heapinfo_dealloc_tcbinfo(void *address, pid_t pid)
{
	pid_t hash_pid;
	struct mm_heap_s *heap = mm_get_heap(address);
	hash_pid = PIDHASH(pid);
	if (heap && heap->alloc_list[hash_pid].pid == pid) {
		heap->alloc_list[hash_pid].pid = HEAPINFO_INIT_INFO;
		heap->alloc_list[hash_pid].curr_alloc_size = 0;
		heap->alloc_list[hash_pid].peak_alloc_size = 0;
		heap->alloc_list[hash_pid].num_alloc_free = 0;
	}
}

/************************************************************************
 * Name: mm_get_task_heap_usage
 *
 * Description:
 *   Sum the per-pid allocation accounting of a task across the internal
 *   heaps.  In the flat build the task's malloc() memory is accounted in
 *   the user heap (USR_HEAP) while its stack and kernel-side allocations
 *   are accounted in the kernel heap (KRN_HEAP); procfs 'stat' uses this
 *   to feed the heapinfo "by Alive Threads" table.
 *   Returns 0 when at least one heap holds a live record for pid,
 *   -1 otherwise.
 ************************************************************************/
int mm_get_task_heap_usage(pid_t pid, FAR size_t *curr, FAR size_t *peak)
{
	FAR struct mm_heap_s *heap;
	pid_t hash_pid;
	bool found = false;

	*curr = 0;
	*peak = 0;

	hash_pid = PIDHASH(pid);

	heap = (FAR struct mm_heap_s *)USR_HEAP;
	if (heap != NULL && heap->alloc_list[hash_pid].pid == pid) {
		*curr += heap->alloc_list[hash_pid].curr_alloc_size;
		*peak += heap->alloc_list[hash_pid].peak_alloc_size;
		found = true;
	}

#ifdef CONFIG_MM_KERNEL_HEAP
	heap = (FAR struct mm_heap_s *)KRN_HEAP;
	if (heap != NULL && heap->alloc_list[hash_pid].pid == pid) {
		*curr += heap->alloc_list[hash_pid].curr_alloc_size;
		*peak += heap->alloc_list[hash_pid].peak_alloc_size;
		found = true;
	}
#endif

	return found ? 0 : -1;
}

/************************************************************************
 * Name: heapinfo_dump_heap
 *
 * Description: Print the hex value contents of heap.
 ************************************************************************/
void heapinfo_dump_heap(struct mm_heap_s *heap)
{
#if CONFIG_MM_REGIONS > 1
	int region;
#else
#define region 0
#endif
#if CONFIG_MM_REGIONS > 1
	for (region = 0; region < heap->mm_nregions; region++)
#endif
	{
		bool locked = false;
		bool dump = true;

#if defined(CONFIG_BUILD_FLAT) || defined(__KERNEL__)
		if (!up_interrupt_context())
#endif
		{
			if (mm_lock(heap) < 0) {
				mdbg("Failed to lock heap for dump\n");
				dump = false;
			} else {
				locked = true;
			}
		}

		if (dump) {
			mm_dump_heap_region((uint32_t)(heap->mm_heapstart[region]), (uint32_t)(heap->mm_heapend[region]) + MM_SIZEOF_ALLOCNODE);
		}

		if (locked) {
			mm_unlock(heap);
		}
	}
}
