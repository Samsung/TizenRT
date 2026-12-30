/****************************************************************************
 *
 * Copyright 2021 Samsung Electronics All Rights Reserved.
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
 * mm/mm_heap/mm_check_heap_corruption.c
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
 * 3. Neither the name NuttX nor the names of the contributors may be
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
#include <tinyara/arch.h>
#include <tinyara/mm/mm.h>
#include <debug.h>
#include <stdbool.h>
#include <stdint.h>

#include "mm_heap/mm.h"

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/

/* NuttX node layout: 'preceding' holds the pure physical size of the
 * preceding chunk, while the allocation flags (MM_ALLOC_BIT |
 * MM_PREVFREE_BIT) are packed into 'size'.  Hence the old
 * "(preceding & ~MM_ALLOC_BIT)" idiom is simply ->preceding here, and
 * own sizes must always be read through MM_SIZEOF_NODE() to strip the
 * flag bits.
 */

#define MM_PREV_NODE_SIZE(x)		((x)->preceding)

#define MM_LAST_CORRUPT_SIZE		(1024)	/* Size of last node to dump in corruption scenario */

/****************************************************************************
 * Public data
 ****************************************************************************/

/* abort_mode is defined weakly in mm_heap_dbg.c (strongly by xtensa_assert.c
 * on xtensa); it suppresses lock taking while the system is already going
 * down.
 */

extern bool abort_mode;
/****************************************************************************
 * Private Data
 ****************************************************************************/

/****************************************************************************
 * Private Functions
 ****************************************************************************/

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: mm_check_heap_corruption
 *
 * Description:
 *   This function walk through heap and prints information about corrupt node.
 ****************************************************************************/

int mm_check_heap_corruption(FAR struct mm_heap_s *heap)
{
	FAR struct mm_allocnode_s *node = NULL;
	FAR struct mm_allocnode_s *prev = NULL;
#ifdef CONFIG_DEBUG_MM_HEAPINFO
	FAR struct mm_allocnode_s *prevtoprev = NULL;
#endif

#if CONFIG_MM_REGIONS > 1
	int region;
#else
#define region 0
#endif
	FAR struct mm_allocnode_s *corrupt_node_beg = NULL;
	FAR struct mm_allocnode_s *corrupt_node_end = NULL;
	uint32_t dump_addr_start = 0;
	uint32_t dump_addr_end = 0;
	bool iscorrupt_f = false;
	bool iscorrupt_r = false;
	mmsize_t prev_size = 0;		/* Cached MM_SIZEOF_NODE(prev) to prevent re-reading from corrupted heap */
	mmsize_t prev_node_size = 0;	/* Cached MM_PREV_NODE_SIZE(prev) */
	mmsize_t node_size = 0;			/* Cached node->size to prevent re-reading from corrupted heap */

	/* Early-boot diagnostic: buffered dbg() output is invisible before the
	 * logtask runs; print this marker directly to the UART instead. */
	lowsyslog("<HC>heap=%08x start=%08x end=%08x\n",
		  (unsigned)(uintptr_t)heap,
		  (unsigned)(uintptr_t)heap->mm_heapstart[0],
		  (unsigned)(uintptr_t)heap->mm_heapend[0] + MM_SIZEOF_ALLOCNODE);
#ifdef CONFIG_DEBUG_MM_HEAPINFO
	pid_t prev_pid = 0;			/* Cached prev->pid */
	bool has_prevtoprev = false;	/* Cached prevtoprev != NULL check */
	mmsize_t prevtoprev_size = 0;	/* Cached MM_SIZEOF_NODE(prevtoprev) */
#endif

	DEBUGASSERT(heap);

	/* Visit each region */

#if CONFIG_MM_REGIONS > 1
	for (region = 0; region < heap->mm_nregions; region++)
#endif
	{
		/* Visit each node in the region
		 * Retake the lock for each region to reduce latencies
		 */

#if defined(CONFIG_BUILD_FLAT) || defined(__KERNEL__)
		if (!abort_mode && !up_interrupt_context())
#endif
		{
			if (mm_lock(heap) < 0) {
				mfdbg("ERROR: Failed to lock heap for corruption check\n");
				return -1;
			}
		}

		mfdbg("Heap start = 0x%08x end = 0x%08x\n",
		      (unsigned)(uintptr_t)heap->mm_heapstart[region],
		      (unsigned)(uintptr_t)heap->mm_heapend[region]);

		if (MM_SIZEOF_NODE(heap->mm_heapstart[region]) != MM_SIZEOF_ALLOCNODE) {
			mfdbg("#########################################################################################\n");
			mfdbg("ERROR: Heap corruption detected in mm_heapstart node.\n");
			mfdbg("ERROR: Check for overflow during backward traversal of heap\n");
			mfdbg("=========================================================================================\n");
			corrupt_node_beg = heap->mm_heapstart[region];
			mm_dump_node(heap->mm_heapstart[region], "HEAP START NODE");
			iscorrupt_f = true;
			dump_addr_start = (uint32_t)(heap->mm_heapstart[region]);
			mfdbg("=========================================================================================\n");
		} else {
			/* Forward traversal of heap */

			for (prev = heap->mm_heapstart[region],
				 node = (FAR struct mm_allocnode_s *)((FAR char *)prev + MM_SIZEOF_NODE(prev));
				 node <= heap->mm_heapend[region];
#ifdef CONFIG_DEBUG_MM_HEAPINFO
				 prevtoprev = prev,
#endif
				 prev = node,
				 node = (FAR struct mm_allocnode_s *)((FAR char *)node + MM_SIZEOF_NODE(node))) {
				/* This allocator maintains node->preceding only while the
				 * MM_PREVFREE_BIT is set in node->size (see the split/merge
				 * paths in mm_malloc()/mm_free()); for all other nodes the
				 * field is stale by design (e.g. mm_malloc()'s split path
				 * never writes remainder->preceding).  Validate exactly the
				 * invariants that are maintained: every node size must be
				 * at least the header size, and every back-link for which
				 * the PREVFREE flag declares it valid must match.  A size
				 * corrupted any other way makes the physical chain fail to
				 * land on the heapend guard, caught by the follow-up check
				 * below.  (No alignment check: the guard nodes carry the
				 * 20-byte MM_SIZEOF_ALLOCNODE, not a multiple of
				 * MM_ALIGN.)
				 */

				if (MM_SIZEOF_NODE(node) < MM_SIZEOF_ALLOCNODE ||
					((node->size & MM_PREVFREE_BIT) != 0 &&
					 MM_PREV_NODE_SIZE(node) != MM_SIZEOF_NODE(prev))) {
					/* Cache struct fields before mm_dump_node calls to prevent
					 * re-reading from corrupted heap memory. The compiler may
					 * re-read these fields after mm_dump_node() calls, which
					 * can trigger further heap corruption via the logging
					 * subsystem, overwriting the values we depend on.
					 */

					prev_size = MM_SIZEOF_NODE(prev);
#ifdef CONFIG_DEBUG_MM_HEAPINFO
					prev_pid = prev->pid;
					has_prevtoprev = prevtoprev != NULL;
					prevtoprev_size = has_prevtoprev ? MM_SIZEOF_NODE(prevtoprev) : 0;
					if (has_prevtoprev && prev_pid < 0) {
						corrupt_node_beg = prevtoprev;
					} else {
						corrupt_node_beg = prev;
					}
#endif

					mfdbg("#########################################################################################\n");
					mfdbg("ERROR: Heap corruption detected. Check below nodes for possible corruption.\n");
					mfdbg("ERROR: Forward traversal of heap\n");
					mfdbg("=========================================================================================\n");
#ifdef CONFIG_DEBUG_MM_HEAPINFO
					if (prev_pid < 0) {	/* -ve value means prev is stack allocated node, therefore we will print prev to prev node. */
						mm_dump_node(prevtoprev, "PREV TO PREV NODE");
					}
#endif
					mm_dump_node(prev, "PREV NODE");
					mm_dump_node(node, "CORRUPT NODE");
					iscorrupt_f = true;
#ifdef CONFIG_DEBUG_MM_HEAPINFO
					if (has_prevtoprev && prev_pid < 0) {
						if (prevtoprev_size <= MM_LAST_CORRUPT_SIZE) {
							dump_addr_start = (uint32_t)prevtoprev;
						} else {
							dump_addr_start = (uint32_t)prevtoprev + prevtoprev_size - MM_LAST_CORRUPT_SIZE;
						}
					} else if (prev_size <= MM_LAST_CORRUPT_SIZE) {
#else
					if (prev_size <= MM_LAST_CORRUPT_SIZE) {
#endif
						dump_addr_start = (uint32_t)prev;
					} else {
						dump_addr_start = (uint32_t)prev + prev_size - MM_LAST_CORRUPT_SIZE;
					}
					mfdbg("=========================================================================================\n");
					break;
				}
			}

			if (!iscorrupt_f && prev != heap->mm_heapend[region]) {
				/* Cache MM_PREV_NODE_SIZE before mm_dump_node calls */

				prev_node_size = MM_PREV_NODE_SIZE(prev);
				corrupt_node_beg = prev;
				mfdbg("#########################################################################################\n");
				mfdbg("ERROR: Heap corruption detected. Check below nodes for possible corruption.\n");
				mfdbg("ERROR: Forward traversal of heap without reaching heapend\n");
				mfdbg("=========================================================================================\n");
				mm_dump_node((FAR struct mm_allocnode_s *)((FAR char *)prev - prev_node_size), "PREV NODE");
				mm_dump_node(prev, "CORRUPT NODE");
				iscorrupt_f = true;
				dump_addr_start = (uint32_t)prev - (prev_node_size <= MM_LAST_CORRUPT_SIZE ? prev_node_size : MM_LAST_CORRUPT_SIZE);
				mfdbg("=========================================================================================\n");
			}
		}

		if (MM_SIZEOF_NODE(heap->mm_heapend[region]) != MM_SIZEOF_ALLOCNODE) {
			mfdbg("ERROR: Heap corruption detected in mm_heapend node.\n");
			mfdbg("ERROR: Check for overflow from PREV node in forward traversal of heap\n");
			mfdbg("=========================================================================================\n");
			corrupt_node_end = heap->mm_heapend[region];
			mm_dump_node(heap->mm_heapend[region], "HEAP END NODE");
			iscorrupt_r = true;
			dump_addr_end = (uint32_t)(heap->mm_heapend[region]) + MM_SIZEOF_ALLOCNODE;
			mfdbg("#########################################################################################\n");
		} else {
			/* Backward traversal of heap.
			 *
			 * NOTE: the preceding size of each node is validated BEFORE it
			 * is used to jump backwards.  Without this check, a corrupted
			 * preceding field makes the traversal leave the heap and
			 * dereference wild addresses, crashing the system while it is
			 * trying to report corruption.
			 */

			prev = heap->mm_heapend[region];

			/* Walk backwards only as long as the back-link of the current
			 * node is declared valid by its MM_PREVFREE_BIT.  For nodes
			 * without that flag the preceding field is stale by design,
			 * so the walk simply stops there; the forward traversal has
			 * already validated everything that the allocator maintains.
			 */

			while (prev > heap->mm_heapstart[region] &&
				 (prev->size & MM_PREVFREE_BIT) != 0) {
				node_size = MM_PREV_NODE_SIZE(prev);

				if (node_size < MM_SIZEOF_ALLOCNODE ||
					node_size > heap->mm_heapsize ||
					(FAR char *)prev - node_size < (FAR char *)heap->mm_heapstart[region]) {
					corrupt_node_end = prev;
					mfdbg("ERROR: Backward traversal of heap\n");
					mfdbg("ERROR: Invalid preceding size %u at node 0x%08x\n", (unsigned int)node_size, (unsigned int)(uintptr_t)prev);
					mfdbg("=========================================================================================\n");
					mm_dump_node(prev, "CORRUPT NODE");
					iscorrupt_r = true;
					dump_addr_end = (uint32_t)prev + MM_SIZEOF_ALLOCNODE;
					mfdbg("#########################################################################################\n");
					break;
				}

				node = (FAR struct mm_allocnode_s *)((FAR char *)prev - node_size);

				if (MM_PREV_NODE_SIZE(prev) != MM_SIZEOF_NODE(node) ||
					((node->size & MM_PREVFREE_BIT) != 0 &&
					 MM_PREV_NODE_SIZE(node) < MM_SIZEOF_ALLOCNODE &&
					 node != heap->mm_heapstart[region])) {
					/* Cache prev->size and node->size before mm_dump_node calls */

					prev_size = MM_SIZEOF_NODE(prev);
					node_size = MM_SIZEOF_NODE(node);
					corrupt_node_end = prev;
					mfdbg("ERROR: Backward traversal of heap\n");
					mfdbg("=========================================================================================\n");
					mm_dump_node(node, "CORRUPT NODE");
					mm_dump_node(prev, "PREV NODE");
					iscorrupt_r = true;
					dump_addr_end = (uint32_t)prev + (prev_size <= MM_LAST_CORRUPT_SIZE ? prev_size : MM_LAST_CORRUPT_SIZE);
					mfdbg("#########################################################################################\n");
					break;
				}

				prev = node;
			}

			if (!iscorrupt_r && prev > heap->mm_heapstart[region] &&
				(prev->size & MM_PREVFREE_BIT) != 0) {
				/* Cache prev->size and node->size before mm_dump_node calls */

				prev_size = MM_SIZEOF_NODE(prev);
				node = (FAR struct mm_allocnode_s *)((FAR char *)prev + prev_size);
				node_size = MM_SIZEOF_NODE(node);
				corrupt_node_end = node;
				mfdbg("ERROR: Backward traversal of heap without reaching heapstart\n");
				mfdbg("=========================================================================================\n");
				mm_dump_node(prev, "CORRUPT NODE");
				mm_dump_node(node, "PREV NODE");
				iscorrupt_r = true;
				dump_addr_end = (uint32_t)node + (node_size <= MM_LAST_CORRUPT_SIZE ? node_size : MM_LAST_CORRUPT_SIZE);
				mfdbg("#########################################################################################\n");
			}
		}

#if defined(CONFIG_BUILD_FLAT) || defined(__KERNEL__)
		if (!abort_mode && !up_interrupt_context())
#endif
		{
			mm_unlock(heap);
		}

		if (iscorrupt_f || iscorrupt_r) {
#ifdef CONFIG_MM_DUMP_CORRPUTED_HEAP
			mfdbg("CONFIG_MM_DUMP_CORRPUTED_HEAP enabled. Dumping full heap!!\n");
			mm_dump_heap_region((uint32_t)heap->mm_heapstart[region], (uint32_t)(heap->mm_heapend[region]) + MM_SIZEOF_ALLOCNODE);
#else
			heap_start = (uint32_t)heap->mm_heapstart[region];
			heap_end = (uint32_t)heap->mm_heapend[region] + MM_SIZEOF_ALLOCNODE;

			mfdbg("Original start: 0x%08x, Original end: 0x%08x\n", dump_addr_start, dump_addr_end);

			if (dump_addr_start >= dump_addr_end) {
				/* Fallback: use prev and node addresses which are known
				 * to be valid from the traversal that detected corruption.
				 * If prev/node are NULL (corruption detected in heapstart/
				 * heapend paths without entering traversal loops), dump
				 * the full heap region instead.
				 */

				if (corrupt_node_beg && corrupt_node_end) {
					dump_addr_start = (uint32_t)corrupt_node_beg;
					if (dump_addr_start < heap_start) {
						dump_addr_start = heap_start;
					}
					dump_addr_end = (uint32_t)corrupt_node_end + MM_LAST_CORRUPT_SIZE;
					if (dump_addr_end > heap_end) {
						dump_addr_end = heap_end;
					}
				} else {
					dump_addr_start = heap_start;
					dump_addr_end = heap_end;
				}
			}

			/* Validate dump_addr_start and dump_addr_end against heap bounds.
			 * If the computed range is invalid (outside heap),
			 * clamp to heap bounds.
			 */

			if (dump_addr_start < heap_start) {
				dump_addr_start = heap_start;
			}
			if (dump_addr_end > heap_end) {
				dump_addr_end = heap_end;
			}

			mfdbg("Dumping start: 0x%08x, Dumping end: 0x%08x\n", dump_addr_start, dump_addr_end);
			mfdbg("Dumping the corrupted heap area\n");
			mm_dump_heap_region(dump_addr_start, dump_addr_end);
#endif
			return -1;
		}
	}

	mfdbg("No heap corruption detected\n");
	return 0;
}
