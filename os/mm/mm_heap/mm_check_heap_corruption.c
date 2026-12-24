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
#if defined(CONFIG_DEBUG_MM_HEAPINFO)  && (CONFIG_TASK_NAME_SIZE > 0)
#include <sys/prctl.h>
#endif
#include <debug.h>

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/
#define MM_PREV_NODE_SIZE(x)		((x)->preceding & ~MM_ALLOC_BIT)
#define IS_ALLOCATED_NODE(x)		(((x)->preceding & MM_ALLOC_BIT) != 0)
#define IS_FREE_NODE(x)			(!IS_ALLOCATED_NODE(x))

#define MM_LAST_CORRUPT_SIZE		(1024)	/* Size of last node to dump in corruption scenario */
/****************************************************************************
 * Public data
 ****************************************************************************/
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
int mm_check_heap_corruption(struct mm_heap_s *heap)
{
	struct mm_allocnode_s *node = NULL;
	struct mm_allocnode_s *prev = NULL;
#ifdef CONFIG_DEBUG_MM_HEAPINFO
	struct mm_allocnode_s *prevtoprev = NULL;
#endif

#if CONFIG_KMM_REGIONS > 1
	int region;
#else
#define region 0
#endif
	struct mm_allocnode_s *corrupt_node_beg = NULL;
	struct mm_allocnode_s *corrupt_node_end = NULL;
	uint32_t dump_addr_start = 0;
	uint32_t dump_addr_end = 0;
	bool iscorrupt_f = false;
	bool iscorrupt_r = false;
	mmsize_t prev_size = 0;		/* Cached prev->size to prevent re-reading from corrupted heap */
	mmsize_t prev_node_size = 0;	/* Cached MM_PREV_NODE_SIZE(prev) */
	mmsize_t node_size = 0;			/* Cached node->size to prevent re-reading from corrupted heap */
	uint32_t heap_start = 0;	/* Heap start address for bounds validation */
	uint32_t heap_end = 0;		/* Heap end address for bounds validation */

	/* Early-boot diagnostic: buffered dbg() output is invisible before the
	 * logtask runs; print this marker directly to the UART instead. */
	lowsyslog("<HC>heap=%08x start=%08x end=%08x\n",
		  (unsigned)(uintptr_t)heap,
		  (unsigned)(uintptr_t)heap->mm_heapstart[0],
		  (unsigned)(uintptr_t)heap->mm_heapend[0] + SIZEOF_MM_ALLOCNODE);
#ifdef CONFIG_DEBUG_MM_HEAPINFO
	pid_t prev_pid = 0;		/* Cached prev->pid */
	bool has_prevtoprev = false;	/* Cached prevtoprev != NULL check */
	mmsize_t prevtoprev_size = 0;	/* Cached prevtoprev->size */
#endif

	DEBUGASSERT(heap);

	/* Visit each region */

#if CONFIG_KMM_REGIONS > 1
	for (region = 0; region < heap->mm_nregions; region++)
#endif
	{
		/* Visit each node in the region
		 * Retake the semaphore for each region to reduce latencies
		 */

#if defined(CONFIG_BUILD_FLAT) || defined(__KERNEL__)
		if (!abort_mode && !up_interrupt_context()) 
#endif
		{
			DEBUGASSERT(mm_takesemaphore(heap));
		}

		mfdbg("Heap start = 0x%08x end = 0x%08x\n", heap->mm_heapstart[region], heap->mm_heapend[region]);

		if (((struct mm_allocnode_s *)(heap->mm_heapstart[region]))->size != SIZEOF_MM_ALLOCNODE) {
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
			for (prev = heap->mm_heapstart[region], node = (struct mm_allocnode_s *)((char *)prev + prev->size);
					node <= heap->mm_heapend[region];
#ifdef CONFIG_DEBUG_MM_HEAPINFO
					prevtoprev = prev,
#endif
					prev = node, node = (struct mm_allocnode_s *)((char *)node + node->size)) {
				if ((prev->size != MM_PREV_NODE_SIZE(node)) || (node->size < SIZEOF_MM_ALLOCNODE)) {
					/* Cache struct fields before mm_dump_node calls to prevent
					 * re-reading from corrupted heap memory. The compiler may
					 * re-read these fields after mm_dump_node() calls, which
					 * can trigger further heap corruption via the logging
					 * subsystem, overwriting the values we depend on.
					 */
					prev_size = prev->size;
					corrupt_node_beg = prev;
#ifdef CONFIG_DEBUG_MM_HEAPINFO
					prev_pid = prev->pid;
					has_prevtoprev = prevtoprev != NULL;
					prevtoprev_size = has_prevtoprev ? prevtoprev->size : 0;
					if(has_prevtoprev && prev_pid < 0) {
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
					if (prev_pid < 0) {	//-ve value means prev is stack allocated node, therefore we will print prev to prev node.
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
				mm_dump_node((struct mm_allocnode_s *)((char *)prev - prev_node_size), "PREV NODE");
				mm_dump_node(prev, "CORRUPT NODE");
				iscorrupt_f = true;
				dump_addr_start = (uint32_t)prev - (prev_node_size <= MM_LAST_CORRUPT_SIZE ? prev_node_size : MM_LAST_CORRUPT_SIZE);
				mfdbg("=========================================================================================\n");
			}
		}

		if (((struct mm_allocnode_s *)(heap->mm_heapend[region]))->size != SIZEOF_MM_ALLOCNODE) {
			mfdbg("ERROR: Heap corruption detected in mm_heapend node.\n");
			mfdbg("ERROR: Check for overflow from PREV node in forward traversal of heap\n");
			mfdbg("=========================================================================================\n");
			corrupt_node_end = heap->mm_heapend[region];
			mm_dump_node(heap->mm_heapend[region], "HEAP END NODE");
			iscorrupt_r = true;
			dump_addr_end = (uint32_t)(heap->mm_heapend[region]) + SIZEOF_MM_ALLOCNODE;
			mfdbg("#########################################################################################\n");
		} else {
			/* Backward traversal of heap */
			for (prev = heap->mm_heapend[region], node = (struct mm_allocnode_s *)((char *)prev - MM_PREV_NODE_SIZE(prev));
					prev > heap->mm_heapstart[region];
					prev = node, node = (struct mm_allocnode_s *)((char *)node - MM_PREV_NODE_SIZE(node))) {
				if ((MM_PREV_NODE_SIZE(prev) != node->size) || 
						((MM_PREV_NODE_SIZE(node) < SIZEOF_MM_ALLOCNODE) &&(node != heap->mm_heapstart[region]))) {
					/* Cache prev->size before mm_dump_node calls */
					prev_size = prev->size;
					node_size = node->size;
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
			}

			if (!iscorrupt_r && prev != heap->mm_heapstart[region]) {
				/* Cache prev->size and node->size before mm_dump_node calls */
				prev_size = prev->size;
				node = (struct mm_allocnode_s *)((char *)prev + prev_size);
				node_size = node->size;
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
			mm_givesemaphore(heap);
		}

		if (iscorrupt_f || iscorrupt_r) {
#if defined(CONFIG_MM_DUMP_CORRPUTED_HEAP)
			mfdbg("CONFIG_MM_DUMP_CORRPUTED_HEAP enabled. Dumping full heap!!\n");
			mm_dump_heap_region(heap->mm_heapstart[region], (uint32_t)(heap->mm_heapend[region]) + SIZEOF_MM_ALLOCNODE);
#else
			heap_start = (uint32_t)heap->mm_heapstart[region];
			heap_end = (uint32_t)heap->mm_heapend[region] + SIZEOF_MM_ALLOCNODE;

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
			/* Full hex dump walks the corrupt node chain and can itself
			 * fault before the logtask is up; print the range only. */
			lowsyslog("<HC>corrupt dump suppressed, range=%08x..%08x node=%08x\n",
				  dump_addr_start, dump_addr_end, (unsigned)(uintptr_t)node);
#endif
			return -1;
		}
	}
	mfdbg("No heap corruption detected\n");
	return 0;
}
