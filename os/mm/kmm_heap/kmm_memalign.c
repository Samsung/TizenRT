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
 * mm/kmm_heap/kmm_memalign.c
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

#include <tinyara/mm/mm.h>

#ifdef CONFIG_MM_KERNEL_HEAP

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: kmm_memalign
 *
 * Description:
 *   Allocate aligned memory in the kernel heap.
 *
 * Input Parameters:
 *   alignment - Log2 byte alignment
 *   size - Size (in bytes) of the new memory region to be allocated.
 *
 * Returned Value:
 *   The address of the re-allocated memory (NULL on failure to allocate)
 *
 ****************************************************************************/

FAR void *kmm_memalign(size_t alignment, size_t size)
{
#ifdef CONFIG_SCHED_BACKTRACE
	FAR void *mem = mm_memalign(g_kmmheap, alignment, size);
#else
	FAR void *mem = mm_memalign(g_kmmheap, alignment, size,
	                            (mmaddress_t)__builtin_return_address(0));
#endif

#ifdef CONFIG_MM_MANAGE_ALLOCFAIL
	if (mem == NULL) {
		mm_manage_alloc_fail((FAR struct mm_heap_s *)KRN_HEAP, size, alignment, MM_HEAP_TYPE_KERNEL, MM_ALLOCFAIL_CALLER);
	}
#endif

	return mem;
}

#endif /* CONFIG_MM_KERNEL_HEAP */
