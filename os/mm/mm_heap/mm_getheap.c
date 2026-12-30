/****************************************************************************
 *
 * Copyright 2018 Samsung Electronics All Rights Reserved.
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
#include <string.h>
#include <tinyara/mm/mm.h>
#include "mm_heap/mm.h"
#ifdef CONFIG_MM_KERNEL_HEAP
#include <tinyara/sched.h>
#endif
#ifdef CONFIG_APP_BINARY_SEPARATION
#include <tinyara/binary_manager.h>
#endif

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/

/* Index returned when an address does not lie in any known heap */

#ifndef INVALID_HEAP_IDX
#  define INVALID_HEAP_IDX  (-1)
#endif

/****************************************************************************
 * Public Variables
 ****************************************************************************/
#if defined(CONFIG_APP_BINARY_SEPARATION) && defined(__KERNEL__)
#include <tinyara/queue.h>

typedef struct app_heap_s {
	struct app_heap_s *flink;
	struct app_heap_s *blink;
	char app_name[BIN_NAME_MAX];
	struct mm_heap_s *heap;
	bool is_active;
} app_heap_s;

static dq_queue_t app_heap_q;

#endif

/****************************************************************************
 * Public Functions
 ****************************************************************************/
#if defined(CONFIG_APP_BINARY_SEPARATION) && defined(__KERNEL__)
void mm_initialize_app_heap_q()
{
	dq_init(&app_heap_q);
}

void mm_add_app_heap_list(struct mm_heap_s *heap, char *app_name)
{
	app_heap_s *node = (app_heap_s *)dq_peek(&app_heap_q);

	/* Search the heap node in the list */
	while (node) {
		if (node->heap == heap) {
			/* Remove and free the matching node */
			node->is_active = true;
			return;
		}

		node = dq_next(node);
	}

	node = (app_heap_s *)kmm_malloc(sizeof(app_heap_s));
	if (!node) {
		mdbg("Error allocating heap node\n");
		return;
	}

	node->is_active = true;
	node->heap = heap;

	strncpy(node->app_name, app_name, BIN_NAME_MAX - 1);
	node->app_name[BIN_NAME_MAX - 1] = '\0';

	/* Add the new heap node to the head of the list*/
	dq_addfirst((dq_entry_t *)node, &app_heap_q);
}

void mm_remove_app_heap_list(struct mm_heap_s *heap)
{
	app_heap_s *node = (app_heap_s *)dq_peek(&app_heap_q);

	/* Search the heap node in the list */
	while (node) {
		if (node->heap == heap) {
			/* Remove and free the matching node */
			dq_rem((dq_entry_t *)node, &app_heap_q);
			kmm_free(node);
			return;
		}

		node = dq_next(node);
	}
}

void mm_disable_app_heap_list(struct mm_heap_s *heap)
{
	app_heap_s *node = (app_heap_s *)dq_peek(&app_heap_q);

	/* Search the heap node in the list */
	while (node) {
		if (node->heap == heap) {
			/* Disable the matching node */
			node->is_active = false;
			return;
		}

		node = dq_next(node);
	}
}

static app_heap_s *mm_get_app_heap_node(void *address)
{
	/* First, search the address in list of app heaps */
	app_heap_s *node = (app_heap_s *)dq_peek(&app_heap_q);

	while (node) {
		if ((address > (void *)node->heap->mm_heapstart[0]) && (address < (void *)node->heap->mm_heapend[0])) {
			return node;
		}
		node = dq_next(node);
	}

	return NULL;
}

struct mm_heap_s *mm_get_app_heap_with_name(char *app_name)
{
	app_heap_s *node = (app_heap_s *)dq_peek(&app_heap_q);

	/* Search the heap */
	while (node && node->is_active) {
		if (strncmp(node->app_name, app_name, BIN_NAME_MAX) == 0) {
			return node->heap;
		}

		node = dq_next(node);
	}

	/* There is no app which matched with app_name. */
	mdbg("No app heap found for app_name: %s\n", app_name);
	return NULL;
}

char *mm_get_app_heap_name(void *address)
{
	/* First, search the address in list of app heaps */
	app_heap_s *node = (app_heap_s *)dq_peek(&app_heap_q);

	while (node && node->is_active) {
		if ((address > (void *)node->heap->mm_heapstart[0]) && (address < (void *)node->heap->mm_heapend[0])) {
			return node->app_name;
		}
		node = dq_next(node);
	}

	mdbg("address 0x%x is not in any app heap region.\n", address);
	return NULL;
}
#endif

#if defined(CONFIG_APP_BINARY_SEPARATION) && defined(CONFIG_BUILD_PROTECTED) && \
	defined(__KERNEL__)
/****************************************************************************
 * Name: mm_task_heap
 *
 * Description:
 *   Resolve the heap that kernel-side user allocations (kumm_* / the libc
 *   malloc family, EL0 task stacks) must target: the per-binary heap that
 *   the loader stamped into the current task's tcb (tcb->uheap).  Kernel
 *   tasks and pre-loader context have no binary heap and fall back to the
 *   kernel heap.  Legacy TizenRT equivalent: the BASE_HEAP macro expanding
 *   to sched_self()->uheap.
 *
 ****************************************************************************/

#include "sched/sched.h"

FAR struct mm_heap_s *mm_task_heap(void)
{
	FAR struct tcb_s *tcb = this_task();

	if (tcb != NULL && tcb->uheap != NULL) {
		return (FAR struct mm_heap_s *)tcb->uheap;
	}

	return (FAR struct mm_heap_s *)KRN_HEAP;
}
#endif

/****************************************************************************
 * Name: mm_get_heap
 *
 * Description:
 *   returns a heap which type is matched with ttype
 *
 ****************************************************************************/
struct mm_heap_s *mm_get_heap(void *address)
{
#if defined(CONFIG_APP_BINARY_SEPARATION)
#if defined(__KERNEL__)
	/* Try to find the app heap from kernel. */
	app_heap_s *node =  mm_get_app_heap_node(address);
	if (node) {
		if (node->is_active) {
			return node->heap;
		} else {
			mdbg("App heap for address %p is not active\n", address);
			return NULL;
		}
	}
#else
	/* User can only have single heap. */
	return (struct mm_heap_s *)USR_HEAP;
#endif
#endif

/* NuttX holds a single user heap (g_mmheap) and, when the kernel heap
 * is enabled, a single kernel heap (g_kmmheap); both are reached through
 * the USR_HEAP / KRN_HEAP macros.  Search each heap's regions in turn.
 */

	FAR struct mm_heap_s *heap;
	int region;

	heap = (FAR struct mm_heap_s *)USR_HEAP;
	if (heap != NULL) {
		for (region = 0; region < CONFIG_MM_REGIONS; region++) {
			if (address >= (FAR void *)heap->mm_heapstart[region] &&
			    address < (FAR void *)heap->mm_heapend[region]) {
				return heap;
			}
		}
	}

#ifdef CONFIG_MM_KERNEL_HEAP
	heap = (FAR struct mm_heap_s *)KRN_HEAP;
	if (heap != NULL) {
		for (region = 0; region < CONFIG_MM_REGIONS; region++) {
			if (address >= (FAR void *)heap->mm_heapstart[region] &&
			    address < (FAR void *)heap->mm_heapend[region]) {
				return heap;
			}
		}
	}
#endif

	mdbg("No heap found for address %p\n", address);
	return NULL;
}

/****************************************************************************
 * Name: mm_get_heap_with_index
 ****************************************************************************/
struct mm_heap_s *mm_get_heap_with_index(int index)
{
	if (index == 0) {
		return (struct mm_heap_s *)USR_HEAP;
	}

#ifdef CONFIG_MM_KERNEL_HEAP
	if (index == 1) {
		return (struct mm_heap_s *)KRN_HEAP;
	}
#endif

	mdbg("heap index is out of range.\n");
	return NULL;
}

/****************************************************************************
 * Name: mm_get_index_of_heap
 ****************************************************************************/

int mm_get_index_of_heap(void *mem)
{
	FAR struct mm_heap_s *heap;
	int region;

	if (mem == NULL) {
		return INVALID_HEAP_IDX;
	}

	heap = (FAR struct mm_heap_s *)USR_HEAP;
	if (heap != NULL) {
		for (region = 0; region < CONFIG_MM_REGIONS; region++) {
			/* A valid address from this region would have to lie
			 * between the region's two guard nodes.
			 */

			if (mem > (FAR void *)heap->mm_heapstart[region] &&
			    mem < (FAR void *)heap->mm_heapend[region]) {
				return 0;
			}
		}
	}

#ifdef CONFIG_MM_KERNEL_HEAP
	heap = (FAR struct mm_heap_s *)KRN_HEAP;
	if (heap != NULL) {
		for (region = 0; region < CONFIG_MM_REGIONS; region++) {
			if (mem > (FAR void *)heap->mm_heapstart[region] &&
			    mem < (FAR void *)heap->mm_heapend[region]) {
				return 1;
			}
		}
	}
#endif

	/* The address does not lie in any known heap */

	return INVALID_HEAP_IDX;
}
