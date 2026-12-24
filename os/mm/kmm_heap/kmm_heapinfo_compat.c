/****************************************************************************
 * mm/kmm_heap/kmm_heapinfo_compat.c
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * TizenRT heap-accounting compat layer for the kernel heap.  The legacy
 * mm_getsize.c / mm_heapinfo_utils.c depended on the pre-sync mm
 * internals (total_alloc_size, BASE_HEAP, ...); NuttX 12.13 keeps the
 * free/allocated counters in struct mallinfo and the free nodes in
 * mm_nodelist, so the APIs are re-implemented on top of those
 * (TD-BUILD-02).
 *
 ****************************************************************************/

#include <tinyara/config.h>
#include <sys/types.h>
#include <tinyara/mm/mm.h>
#include "../mm_heap/mm.h"

#ifdef CONFIG_MM_KERNEL_HEAP

#include <tinyara/kmalloc.h>

/* NOTE: heapinfo_set_pid()/heapinfo_set_caller_addr() live in
 * mm_heap/mm_heapinfo_compat.c only; the mm build compiles every mm_heap
 * object into libkmm as well, so defining them here too would cause a
 * multiple-definition link error (TD-BUILD-02). */

/****************************************************************************
 * Name: mm_get_heap_free_size
 *
 * Description:
 *   Returns the available free size of the kernel heap.
 *
 ****************************************************************************/

size_t mm_get_heap_free_size(void)
{
	struct mallinfo mi;

	mi = kmm_mallinfo();
	return (size_t)mi.fordblks;
}

/****************************************************************************
 * Name: mm_get_largest_freenode_size
 *
 * Description:
 *   Returns the largest free node size of the kernel heap.
 *
 ****************************************************************************/

size_t mm_get_largest_freenode_size(void)
{
	size_t largest_size = 0;
	int bucket;

	for (bucket = 0; bucket < MM_NNODES; bucket++) {
		FAR struct mm_freenode_s *fnode = g_kmmheap->mm_nodelist[bucket].flink;

		while (fnode != NULL) {
			if (fnode->size > largest_size) {
				largest_size = fnode->size;
			}

			fnode = fnode->flink;
		}
	}

	return largest_size;
}

#endif /* CONFIG_MM_KERNEL_HEAP */
