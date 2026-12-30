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
 * Included Files
 ****************************************************************************/
#include <tinyara/config.h>
#include <unistd.h>
#include <stdint.h>
#include <sys/types.h>
#include <syslog.h>
#include <tinyara/sched.h>
#include <tinyara/mm/mm.h>
#include <tinyara/security_level.h>
#include "mm_heap/mm.h"

/* Old TizenRT defined abort_mode strongly in each arch assert file
 * (e.g. armv7-m/up_assert.c).  This NuttX port has no arch-level
 * definition, so provide it weakly here (see the comment in
 * mm_check_heap_corruption.c); os/kernel/misc/assert.c sets it on entry.
 */
__attribute__((weak)) bool abort_mode = false;

/************************************************************************
 * Name: heap_dbg
 *
 * Description: Dump heap info debug logs without adding function name to start of log.
 ************************************************************************/
int heap_dbg(FAR const char *fmt, ...)
{
	va_list ap;

	if (IS_SECURE_STATE()) {
		return 0;
	}

	va_start(ap, fmt);
#if defined(CONFIG_BUILD_FLAT) || defined(__KERNEL__)
	extern bool abort_mode;

	/* NuttX vsyslog()/lowvsyslog() return void (unlike the C99/Linux
	 * int return the old TizenRT heap_dbg() expected).
	 */

	if (abort_mode) {
		lowvsyslog(LOG_ERR, fmt, ap);
	} else {
		vsyslog(LOG_ERR, fmt, ap);
	}
#else
	vsyslog(LOG_ERR, fmt, ap);
#endif
	va_end(ap);

	return 0;
}

/************************************************************************
 * Name: mm_dump_heap_region
 *
 * Description: Print the hex value contents of heap from start to end address.
 ************************************************************************/
void mm_dump_heap_region(uint32_t start, uint32_t end)
{
	heap_dbg("#########################################################################################\n");
	heap_dbg("Dump heap: 0x%08x - 0x%08x\n", start, end);
	heap_dbg("#########################################################################################\n");
	for (; start < end; start += 32) {
		uint32_t *ptr = (uint32_t *)start;
		heap_dbg("%08x: %08x %08x %08x %08x %08x %08x %08x %08x\n",
			   start, ptr[0], ptr[1], ptr[2], ptr[3], ptr[4], ptr[5], ptr[6], ptr[7]);
	}
	heap_dbg("#########################################################################################\n");
}

/************************************************************************
 * Name: mm_dump_heap_free_node_list
 *
 * Description: Print the hex value contents of heap free nodes.
 ************************************************************************/
void mm_dump_heap_free_node_list(struct mm_heap_s *heap)
{
	struct mm_freenode_s *node;
	heap_dbg("#########################################################################################\n");
	heap_dbg("Dump heap free node list\n");
	heap_dbg("[ndx], [HEAD]: [FREE NODES(SIZE)]\n");
	heap_dbg("#########################################################################################\n");
	for (uint8_t ndx = 0; ndx < MM_NNODES; ndx++) {
		heap_dbg("%3d, %08x:", ndx, &heap->mm_nodelist[ndx]);
		for (node = heap->mm_nodelist[ndx].flink; node; node = node->flink) {
			heap_dbg(" %08x(%d)", node, node->size);
		}
		heap_dbg("\n");

		if (heap->mm_nodelist[ndx].size != 0) {
			mfdbg("    Corrupted HEAD of free node link %08x\n", &heap->mm_nodelist[ndx]);
		}
	}
	heap_dbg("#########################################################################################\n");
}

/************************************************************************
 * Name: mm_dump_node
 *
 * Description: Print the information of heap node.
 ************************************************************************/
void mm_dump_node(struct mm_allocnode_s *node, char *node_type)
{
#ifdef CONFIG_DEBUG_MM_HEAPINFO
	char is_stack[9] = "'s stack";
#endif

	if (!node) {
		mfdbg("Unable to dump NULL node\n");
		return;
	}

	mfdbg("%s: addr = 0x%08x, type = %c, size = %u, preceding size = %u\n", node_type, node, node->size & MM_ALLOC_BIT ? 'A' : 'F', (unsigned int)MM_SIZEOF_NODE(node), (unsigned int)node->preceding);

#ifdef CONFIG_DEBUG_MM_HEAPINFO
	pid_t pid = node->pid;
	if (pid < 0) {
		/* For stack allocated node, pid is negative value.
		 * To use the pid, change it to original positive value.
		 */
		pid = (-1) * pid;
	} else {
		is_stack[0] = '\0';
	}
#if CONFIG_TASK_NAME_SIZE > 0
//	if (prctl(PR_GET_NAME_BYPID, myname, pid) == OK) {
//		mfdbg("%s owner pid = %d (%s%s), allocated by code at addr = 0x%08x\n", node_type, node->pid, myname, is_stack, (unsigned int)(uintptr_t)node->backtrace[0]);
//	} else {
		mfdbg("%s owner pid = %d (Exited Task%s), allocated by code at addr = 0x%08x\n", node_type, node->pid, is_stack, (unsigned int)(uintptr_t)node->backtrace[0]);
//	}
#else
	mfdbg("%s owner pid = %d%s, allocated by code at addr = 0x%08x\n", node_type, node->pid, is_stack, (unsigned int)(uintptr_t)node->backtrace[0]);
#endif
#endif
}
