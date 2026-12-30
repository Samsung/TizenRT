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
 * Included Files
 ****************************************************************************/

#include <tinyara/config.h>
#if defined(CONFIG_APP_BINARY_SEPARATION) && !defined(__KERNEL__)
#include <stdio.h>
#include <fcntl.h>
#include <tinyara/fs/ioctl.h>
#include <tinyara/mminfo.h>
#include <errno.h>
#endif
#include <debug.h>
#include <string.h>
#include <stdlib.h>
#include <tinyara/mm/mm.h>
#ifdef CONFIG_MM_ASSERT_ON_FAIL
#include <assert.h>
#ifdef CONFIG_SYSTEM_REBOOT_REASON
#include <tinyara/reboot_reason.h>
#endif
#endif
#ifdef CONFIG_SMP
extern void up_cpu_pause_all(void);
extern void up_cpu_resume_all(void);
#endif

#if defined(CONFIG_APP_BINARY_SEPARATION) && defined(__KERNEL__) && defined(CONFIG_DEBUG_MM_HEAPINFO)
#include "binary_manager/binary_manager_internal.h"
#include "sched/sched.h"
#include <tinyara/binfmt/binfmt.h>
#endif
#include "mm_heap/mm.h"
#include <stdint.h>
#include <debug.h>
#include <string.h>


#include <tinyara/security_level.h>

#define KERNEL_STR "kernel"
#define USER_STR   "user"

/****************************************************************************
 * Public Functions
 ****************************************************************************/
/************************************************************************
 * Name: mm_manage_alloc_fail
 *
 * Description:
 *   Manage the allocation failure case.
 *   If needed, write the reboot reason and show the heap status through heapinfo.
 *   And if CONFIG_MM_ASSERT_ON_FAIL is enabled, make assert.
 *
 * Return Value: None
 *
 ************************************************************************/
static size_t mm_largest_aligned_free(FAR struct mm_heap_s *heap, size_t align)
{
	size_t largest = 0;
	FAR struct mm_freenode_s *node;

	mm_lock(heap);

	/* This port (NuttX 12.13 mm redesign) keeps ONE size-ordered doubly
	 * linked free list threaded through the mm_nodelist[] bucket heads,
	 * NULL-terminated at both ends; the bucket heads sit on the chain as
	 * zero-sized nodes (see mm_get_largest_freesize_from_specific_heap()
	 * in mm_getsize.c).  The legacy per-bucket circular-sentinel walk
	 * would run off the end here. */

	for (node = heap->mm_nodelist[MM_NNODES - 1].blink; node != NULL;
	     node = node->blink) {
		size_t nodesize = MM_SIZEOF_NODE(node);

		if (nodesize == 0) {
			continue; /* bucket head on the chain */
		}

		uintptr_t start = (uintptr_t)node + MM_SIZEOF_ALLOCNODE;
		uintptr_t end   = (uintptr_t)node + nodesize;
		uintptr_t data  = (start + align - 1) & ~((uintptr_t)align - 1);

		if (end > data && (size_t)(end - data) > largest) {
			largest = (size_t)(end - data);
		}
	}

	mm_unlock(heap);

	return largest;
}


#if defined(CONFIG_APP_BINARY_SEPARATION) && !defined(__KERNEL__)
void mm_ioctl_alloc_fail(size_t size, size_t align, mmaddress_t caller)
{
	struct mm_alloc_fail_s arg = {size, align, caller};

	int mmfd = open(MMINFO_DRVPATH, O_RDWR);
	if (mmfd < 0) {
		mdbg("Fail to open %s, errno %d\n", MMINFO_DRVPATH, get_errno());
	} else {
		int res = ioctl(mmfd, MMINFOIOC_MNG_ALLOCFAIL, &arg);	/* might need ti handle passing of NULL*/
		if (res == ERROR) {
			mdbg("Fail to call mm_manage_allocfail, errno %d\n", get_errno());
		}
		close(mmfd);
	}
}

void mm_ioctl_garbagecollection(void)
{
	int mmfd = open(MMINFO_DRVPATH, O_RDWR);
	if (mmfd < 0) {
		mdbg("Fail to open %s, errno %d\n", MMINFO_DRVPATH, get_errno());
	} else {
		int res = ioctl(mmfd, MMINFOIOC_GC, NULL);
		if (res == ERROR) {
			mdbg("Fail to call sched_garbagecollection, errno %d\n", get_errno());
		}
		close(mmfd);
	}
}

#else

static void mm_manage_alloc_fail_dump(FAR struct mm_heap_s *heap, size_t size, size_t align, int heap_type, mmaddress_t caller)
{
#ifdef CONFIG_SMP
	/* If SMP is enabled then we need to pause all the other cpu's immediately.
	 * If we don't pause the other CPUs, it might mix up the logs with other
	 * core's printing log.
	 */
	up_cpu_pause_all();
#endif
	extern bool abort_mode;
#ifdef CONFIG_MM_ASSERT_ON_FAIL
	abort_mode = true;
#endif

	/* Early-boot diagnostic: direct UART output, see mm_check_heap_corruption.
	 * User-side compile (this file is built into libmm for the user
	 * binaries as well) must not reference lowsyslog()/up_lowputc — kernel-only.
	 */
#ifdef __KERNEL__
	lowsyslog("<AF>heap=%08x type=%s size=%u align=%u\n",
		  (unsigned)(uintptr_t)heap,
		  (heap_type == MM_HEAP_TYPE_KERNEL) ? "K" : "U", (unsigned)size, (unsigned)align);
#endif

	mfdbg("Allocation failed from %s heap.\n", (heap_type == MM_HEAP_TYPE_KERNEL) ? KERNEL_STR : USER_STR);
	mfdbg(" - requested size %u\n", size);
	if (align) {
		mfdbg(" - requested alignment %u\n", (unsigned int)align);
	}
#ifdef CONFIG_DEBUG_MM_HEAPINFO
	mfdbg(" - caller address = 0x%08x\n", (unsigned long)caller);
#endif
	struct mallinfo info = mm_mallinfo(heap);

	mfdbg(" - largest free size : %d\n", info.mxordblk);
	if (align > 1 && (align & (align - 1)) == 0) {
		mfdbg(" - largest aligned free size : %u\n", (unsigned int)mm_largest_aligned_free(heap, align));
	}
	mfdbg(" - total free size   : %d\n", info.fordblks);

#ifdef CONFIG_DEBUG_MM_HEAPINFO
#ifdef CONFIG_APP_BINARY_SEPARATION
	/* This port carries no tcb->app_id and no per-binary heap arrays:
	 * every binary owns exactly ONE DDR heap (binp->uheap, registered
	 * at load time).  Identify the binary a failing heap belongs to by
	 * pointer comparison, and tolerate a still-NULL binp (allocation
	 * failures can happen while a binary is loading). */

	int cur_app_idx = 0;

	for (int index = 1; index <= CONFIG_NUM_APPS; index++) {
		FAR struct binary_s *abin = BIN_LOADINFO(index);

		if (abin != NULL && abin->uheap == heap) {
			cur_app_idx = index;
			break;
		}
	}

	if (heap_type != MM_HEAP_TYPE_KERNEL) {
		mfdbg("*************************************************************************************\n");
		mfdbg("             Summary of current app (app%d) heap memory usage                        \n", cur_app_idx);
		mfdbg("*************************************************************************************\n\n");
	} else {
		mfdbg("*************************************************************************************\n");
		mfdbg("                          Summary of Kernel heap memory usage                        \n");
		mfdbg("*************************************************************************************\n\n");
	}
#endif

	mfdbg("*************************************************************************************\n");
	mfdbg("                Summary of %s heap memory usage\n", (heap_type == MM_HEAP_TYPE_KERNEL) ? KERNEL_STR : USER_STR);
	mfdbg("*************************************************************************************\n\n");

#ifdef CONFIG_APP_BINARY_SEPARATION
	for (int index = 1; index <= CONFIG_NUM_APPS; index++) {
		FAR struct binary_s *abin;

		if (index == cur_app_idx) {
			continue;
		}

		mfdbg("*************************************************************************************\n");
		mfdbg("                      Summary of app%d heap memory usage                             \n", index);
		mfdbg("*************************************************************************************\n\n");

		abin = BIN_LOADINFO(index);
		if (abin != NULL && abin->uheap != NULL) {
			heapinfo_parse_heap(abin->uheap, HEAPINFO_SIMPLE, HEAPINFO_PID_ALL);
		}
	}

	if (heap_type != MM_HEAP_TYPE_KERNEL) {
		mfdbg("*************************************************************************************\n");
		mfdbg("                          Summary of Kernel heap memory usage                        \n");
		mfdbg("*************************************************************************************\n\n");
		heapinfo_parse_heap(kmm_get_baseheap(), HEAPINFO_SIMPLE, HEAPINFO_PID_ALL);
	}
#endif /* CONFIG_APP_BINARY_SEPARATION */
	heapinfo_parse_heap(heap, HEAPINFO_DETAIL_ALL, HEAPINFO_PID_ALL);
#endif /* CONFIG_DEBUG_MM_HEAPINFO */

#ifdef CONFIG_SMP
	/* If SMP is enabled then we need to resume all the other cpu's
	 * which we paused earlier.
	 */
	up_cpu_resume_all();
#endif
}

void mm_manage_alloc_fail_range(struct mm_heap_s *heap, int startidx, int endidx, size_t size, size_t align, int heap_type, mmaddress_t caller)
{
	irqstate_t flags = enter_critical_section();

#ifdef CONFIG_MM_ASSERT_ON_FAIL
#ifdef CONFIG_SYSTEM_REBOOT_REASON
	WRITE_REBOOT_REASON(REBOOT_SYSTEM_MEMORYALLOCFAIL);
#endif
#endif /* CONFIG_MM_ASSERT_ON_FAIL */

	/* If secure state, do not print memory usage and address infomation */
	if (!IS_SECURE_STATE()) {
	mm_manage_alloc_fail_dump(heap, size, align, heap_type, caller);
	}

#ifdef CONFIG_MM_ASSERT_ON_FAIL
	PANIC();
#endif

	leave_critical_section(flags);
}

/****************************************************************************
 * Name: mm_manage_alloc_fail
 *
 * Description:
 *   5-argument entry point matching the <tinyara/mm/mm.h> prototype used by
 *   the malloc/realloc failure paths (umm_malloc.c, kmm_malloc.c, ...).
 *   The legacy TizenRT implementation indexed an ARRAY of heaps per address
 *   space (startidx..endidx); this port keeps a single heap per address
 *   space, so the range collapses to heap[0].  (TD-BUILD: keep the two
 *   prototypes in sync — the 5-arg callers would otherwise silently bind to
 *   the 7-param mm_manage_alloc_fail_range, corrupting every argument.)
 *
 ****************************************************************************/

#ifdef CONFIG_MM_MANAGE_ALLOCFAIL
void mm_manage_alloc_fail(FAR struct mm_heap_s *heap, size_t size, size_t align, int heap_type, mmaddress_t caller)
{
	mm_manage_alloc_fail_range(heap, 0, 0, size, align, heap_type, caller);
}
#endif
#endif
