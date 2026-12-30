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
 * mm/umm_heap/umm_zalloc.c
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
#include <string.h>
#include <errno.h>
#include <tinyara/mm/mm.h>

#include "umm_heap/umm_heap.h"

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: zalloc
 *
 * Description:
 *   Allocate and zero memory from the user heap.
 *
 * Input Parameters:
 *   size - Size (in bytes) of the memory region to be allocated.
 *
 * Returned Value:
 *   The address of the allocated memory (NULL on failure to allocate)
 *
 ****************************************************************************/

#undef zalloc
FAR void *zalloc(size_t size)
{
#ifdef CONFIG_ARCH_ADDRENV
	/* Use malloc() because it implements the sbrk() logic */

	FAR void *mem = malloc(size);
	if (mem) {
		memset(mem, 0, size);
	}

	return mem;
#else
	FAR void *ret;
	FAR struct mm_heap_s *heap = (FAR struct mm_heap_s *)UMM_HEAP;

	if (heap == NULL) {
		set_errno(ENOMEM);
		return NULL;
	}

	/* Use mm_zalloc() because it implements the clear */

#ifdef CONFIG_SCHED_BACKTRACE
	ret = mm_zalloc(heap, size);
#else
	ret = mm_zalloc(heap, size, (mmaddress_t)__builtin_return_address(0));
#endif
	if (ret == NULL) {
		set_errno(ENOMEM);
	} else {
		mm_notify_pressure(mm_heapfree(heap),
		                   mm_heapfree_largest(heap));
	}

	return ret;
#endif
}
