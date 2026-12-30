/****************************************************************************
 *
 * Copyright 2022 Samsung Electronics All Rights Reserved.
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

/************************************************************************
 * Included Files
 ************************************************************************/

#include <tinyara/config.h>
#include <tinyara/mm/mm.h>

#ifdef CONFIG_MM_KERNEL_HEAP

/************************************************************************
 * Public Functions
 ************************************************************************/
/****************************************************************************
 * Name: kmm_get_largest_freenode_size
 *
 * Description:
 *   Returns the largest free node size of kernel heap.
 ****************************************************************************/

size_t kmm_get_largest_freenode_size(void)
{
	/* Query the *kernel* heap (g_kmmheap), not the user heap: this function
	 * sizes kernel-side kmm_malloc() buffers (e.g. binary_manager_verify CRC
	 * buffering, log_dump) which run before the user heap is initialized.
	 * The kernel heap is live from kmm_initialize() (nx_start.c) onward.
	 * mm_get_largest_freenode_size_of() is NULL-safe, returning 0 when the
	 * heap is not set up yet instead of walking a zeroed free list.
	 */
	return mm_get_largest_freenode_size_of((FAR struct mm_heap_s *)KRN_HEAP);
}

/************************************************************************
 * Name: kmm_get_heap_free_size
 *
 * Description:
 *   Returns the available free size of kernel heap.
 *
 ************************************************************************/
#ifdef CONFIG_DEBUG_MM_HEAPINFO
size_t kmm_get_heap_free_size(void)
{
	return mm_get_heap_free_size_of((FAR struct mm_heap_s *)KRN_HEAP);
}
#endif /* CONFIG_DEBUG_MM_HEAPINFO */

#endif							/* CONFIG_MM_KERNEL_HEAP */
