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
 * mm/umm_heap/umm_calloc.c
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

#include <errno.h>
#include <stdlib.h>

#include <tinyara/mm/mm.h>

#include "umm_heap/umm_heap.h"

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: calloc
 *
 * Description:
 *   calloc is a thin wrapper for mm_calloc()
 *
 ****************************************************************************/

#undef calloc
FAR void *calloc(size_t n, size_t elem_size)
{
#if defined(CONFIG_ARCH_ADDRENV) && defined(CONFIG_BUILD_KERNEL)
	/* Use zalloc() because it implements the sbrk() logic */

	FAR void *mem = NULL;
	/* Verify input parameters
	 *
	 * elem_size or n is zero treats as valid input.
	 *
	 * Assure that the following multiplication cannot overflow the size_t
	 * type, i.e., that:  SIZE_MAX >= n * elem_size
	 *
	 * Refer to SEI CERT C Coding Standard.
	 */

	if (elem_size == 0 || n <= (SIZE_MAX / elem_size)) {
		/* Use zalloc() because it implements the sbrk() logic */

		mem = zalloc(n * elem_size);
	}

	return mem;
#else
	/* Use mm_calloc() because it implements the clear */

	FAR struct mm_heap_s *heap = (FAR struct mm_heap_s *)UMM_HEAP;
	FAR void *mem;

	if (heap == NULL) {
		set_errno(ENOMEM);
		return NULL;
	}

#ifdef CONFIG_SCHED_BACKTRACE
	mem = mm_calloc(heap, n, elem_size);
#else
	mem = mm_calloc(heap, n, elem_size,
	                (mmaddress_t)__builtin_return_address(0));
#endif

	if (mem == NULL) {
		set_errno(ENOMEM);
	} else {
		mm_notify_pressure(mm_heapfree(heap),
		                   mm_heapfree_largest(heap));
	}

	return mem;
#endif
}
