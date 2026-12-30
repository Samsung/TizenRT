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
#include <tinyara/mm/mm.h>

#include "mm_heap/mm.h"

#ifdef CONFIG_MM_KERNEL_HEAP

#ifndef INVALID_HEAP_IDX
#  define INVALID_HEAP_IDX (-1)
#endif

/************************************************************************
 * Name: kmm_get_baseheap
 *
 * Description:
 *   Returns the kernel heap structure.
 *
 ************************************************************************/

struct mm_heap_s *kmm_get_baseheap(void)
{
	return (struct mm_heap_s *)KRN_HEAP;
}

/************************************************************************
 * Name: kmm_get_heap
 *
 * Description:
 *   Returns the kernel heap that owns the address, or NULL if the
 *   address does not belong to the kernel heap.
 *
 ************************************************************************/

struct mm_heap_s *kmm_get_heap(FAR void *address)
{
	FAR struct mm_heap_s *heap = (FAR struct mm_heap_s *)KRN_HEAP;
	int region;

	if (heap == NULL || address == NULL) {
		return NULL;
	}

	for (region = 0; region < CONFIG_MM_REGIONS; region++) {
		if (address > (FAR void *)heap->mm_heapstart[region] &&
			address < (FAR void *)heap->mm_heapend[region]) {
			return (struct mm_heap_s *)heap;
		}
	}

	return NULL;
}

/************************************************************************
 * Name: kmm_get_heap_with_index
 *
 * Description:
 *   Returns the kernel heap matched with index.  The kernel has a
 *   single heap object, so only index 0 is valid.
 *
 ************************************************************************/

struct mm_heap_s *kmm_get_heap_with_index(int index)
{
	if (index == 0) {
		return (struct mm_heap_s *)KRN_HEAP;
	}

	mdbg("heap index is out of range.\n");
	return NULL;
}

/************************************************************************
 * Name: kmm_get_index_of_heap
 *
 * Description:
 *   Returns the kernel heap index of the memory, or INVALID_HEAP_IDX
 *   if the memory does not belong to the kernel heap.
 *
 ************************************************************************/

int kmm_get_index_of_heap(void *mem)
{
	if (kmm_get_heap(mem) != NULL) {
		return 0;
	}

	return INVALID_HEAP_IDX;
}

#endif /* CONFIG_MM_KERNEL_HEAP */
