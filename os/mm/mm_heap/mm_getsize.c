/****************************************************************************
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
 * Included Files
 ****************************************************************************/

#include <tinyara/config.h>
#include <debug.h>
#include <sys/types.h>
#include <tinyara/mm/mm.h>

#include "mm_heap/mm.h"

/****************************************************************************
 * Private Functions
 ****************************************************************************/

/****************************************************************************
 * Name: mm_get_largest_freesize_from_specific_heap
 *
 * Description:
 *   Returns the largest free node size in the given heap.  Walks all the
 *   free lists under the heap lock so the result is consistent.
 *
 ****************************************************************************/

static size_t mm_get_largest_freesize_from_specific_heap(FAR struct mm_heap_s *heap)
{
	FAR struct mm_freenode_s *node;
	size_t largest_size = 0;

	if (heap == NULL) {
		return 0;
	}

	mm_lock(heap);

	/* This mm port (NuttX 12.13 redesign) keeps ONE size-ordered doubly
	 * linked free list threaded through the mm_nodelist[] bucket heads and
	 * NULL terminated at both ends; the bucket heads themselves appear on
	 * the chain as zero-sized nodes (see mm_malloc.c's forward search and
	 * mm_heapfree_largest() in mm_mallinfo.c).  Walk backwards from the
	 * largest bucket head: the first non-zero sized node is the largest
	 * free chunk.  (The legacy TizenRT walk assumed per-bucket CIRCULAR
	 * lists with the head as sentinel; with the NULL-terminated chain that
	 * walk ran off the end and dereferenced [NULL + 4].)
	 */

	for (node = heap->mm_nodelist[MM_NNODES - 1].blink; node != NULL;
	     node = node->blink) {
		size_t nodesize = MM_SIZEOF_NODE(node);

		if (nodesize != 0) {
			largest_size = nodesize;
			break;
		}
	}

	mm_unlock(heap);

	return largest_size;
}

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: mm_get_largest_freenode_size_of
 *
 * Description:
 *   Returns the largest free node size of the given heap.
 *   NOTE : The available size to allocate is smaller than
 *         the return of this API, because of the size of alloc node.
 *         available size = largest free size - MM_SIZEOF_ALLOCNODE
 *
 ****************************************************************************/

size_t mm_get_largest_freenode_size_of(FAR struct mm_heap_s *heap)
{
	return mm_get_largest_freesize_from_specific_heap(heap);
}

/****************************************************************************
 * Name: mm_get_largest_freenode_size
 *
 * Description:
 *   Returns the largest free node size in the user heap.
 *
 ****************************************************************************/

size_t mm_get_largest_freenode_size(void)
{
	return mm_get_largest_freesize_from_specific_heap((FAR struct mm_heap_s *)USR_HEAP);
}

#ifdef CONFIG_DEBUG_MM_HEAPINFO

/****************************************************************************
 * Name: mm_get_heap_free_size_of
 *
 * Description:
 *   Returns free size in the given heap.
 *
 ****************************************************************************/

size_t mm_get_heap_free_size_of(FAR struct mm_heap_s *heap)
{
	if (heap == NULL) {
		return 0;
	}

	return heap->mm_heapsize - heap->total_alloc_size;
}

/****************************************************************************
 * Name: mm_get_heap_free_size
 *
 * Description:
 *   Returns free size in the user heap.
 *
 ****************************************************************************/

size_t mm_get_heap_free_size(void)
{
	return mm_get_heap_free_size_of((FAR struct mm_heap_s *)USR_HEAP);
}

#endif /* CONFIG_DEBUG_MM_HEAPINFO */
