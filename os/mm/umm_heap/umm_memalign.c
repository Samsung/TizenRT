/****************************************************************************
 *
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
 * mm/umm_heap/umm_memalign.c
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Licensed to the Apache Software Foundation (ASF) under one or more
 * contributor license agreements.  See the NOTICE file distributed with
 * this work for additional information regarding copyright ownership.  The
 * ASF licenses this file to you under the Apache License, Version 2.0 (the
 * "License"); you may not use this file except in compliance with the
 * License.  You may obtain a copy of the License at
 *
 *   http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS, WITHOUT
 * WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.  See the
 * License for the specific language governing permissions and limitations
 * under the License.
 *
 ****************************************************************************/

/****************************************************************************
 * Included Files
 ****************************************************************************/

#include <tinyara/config.h>

#include <stdlib.h>
#include <unistd.h>
#include <errno.h>
#include <tinyara/mm/mm.h>

#include "umm_heap/umm_heap.h"

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: memalign
 *
 * Description:
 *   memalign requests more than enough space from malloc, finds a region
 *   within that chunk that meets the alignment request and then frees any
 *   leading or trailing space.
 *
 *   The alignment argument must be a power of two (not checked).  8-byte
 *   alignment is guaranteed by normal malloc calls.
 *
 ****************************************************************************/

#undef memalign
FAR void *memalign(size_t alignment, size_t size)
{
#if defined(CONFIG_ARCH_ADDRENV) && defined(CONFIG_BUILD_KERNEL)
	FAR void *brkaddr;
	FAR void *mem;

	/* Initialize the user heap if it wasn't yet */

	umm_try_initialize();

	/* Loop until we successfully allocate the memory or until an error
	 * occurs. If we fail to allocate memory on the first pass, then call
	 * sbrk to extend the heap by one page.  This may require several
	 * passes if more the size of the allocation is more than one page.
	 *
	 * An alternative would be to increase the size of the heap by the
	 * full requested allocation in sbrk().  Then the loop should never
	 * execute more than twice (but more memory than we need may be
	 * allocated).
	 */

	do {
#ifdef CONFIG_SCHED_BACKTRACE
		mem = mm_memalign(USR_HEAP, alignment, size);
#else
		mem = mm_memalign(USR_HEAP, alignment, size,
		                  (mmaddress_t)__builtin_return_address(0));
#endif
		if (!mem) {
			brkaddr = sbrk(size < 1 ? 1 : size);
			if (brkaddr == (FAR void *)-1) {
				return NULL;
			}
		}
	} while (mem == NULL);

	return mem;
#else
	FAR void *ret;
	FAR struct mm_heap_s *heap = (FAR struct mm_heap_s *)UMM_HEAP;

	if (heap == NULL) {
		set_errno(ENOMEM);
		return NULL;
	}

#ifdef CONFIG_SCHED_BACKTRACE
	ret = mm_memalign(heap, alignment, size);
#else
	ret = mm_memalign(heap, alignment, size,
	                  (mmaddress_t)__builtin_return_address(0));
#endif
	if (ret == NULL) {
#ifdef CONFIG_MM_MANAGE_ALLOCFAIL
		mm_manage_alloc_fail(heap, size, alignment, MM_HEAP_TYPE_USER, MM_ALLOCFAIL_CALLER);
#endif
		set_errno(ENOMEM);
	} else {
		mm_notify_pressure(mm_heapfree(heap),
		                   mm_heapfree_largest(heap));
	}

	return ret;
#endif
}
