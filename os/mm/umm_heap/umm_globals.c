/****************************************************************************
 *
 * Copyright 2026 Samsung Electronics All Rights Reserved.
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
 * mm/umm_heap/umm_globals.c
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

#include <tinyara/mm/mm.h>

#include "umm_heap/umm_heap.h"

/****************************************************************************
 * Public Data
 ****************************************************************************/

#if defined(CONFIG_ARCH_ADDRENV) && defined(CONFIG_BUILD_KERNEL)
/* In the kernel build, there a multiple user heaps; one for each task
 * group.  In this build configuration, the user heap structure lies
 * in a reserved region at the beginning of the .bss/.data address
 * space (CONFIG_ARCH_DATA_VBASE).  The size of that region is given by
 * ARCH_DATA_RESERVE_SIZE
 */

#elif defined(CONFIG_BUILD_PROTECTED) && defined(__KERNEL__) && \
      defined(CONFIG_NUTTX_USERSPACE) && (CONFIG_NUTTX_USERSPACE) != 0
/* In the protected mode with a real userspace image, the user heap
 * structure lies in the user space (with a reference in the userspace
 * interface).
 */

#else
/* Otherwise — including the TizenRT binary-separation build, which has no
 * userspace image (CONFIG_NUTTX_USERSPACE is 0, as in the legacy TizenRT) —
 * the user heap data structures are in common .bss */
/* In a user binary (compiled without __KERNEL__), place g_mmheap in the
 * .us_heap input section.  The generated userspace linker scripts put
 * *(.us_heap) at the very start of .data, which is where the binfmt loader
 * writes the pointer to the binary's mm_heap_s (the legacy TizenRT contract:
 * "the first 4 bytes of the data section of the application must contain a
 * pointer to the application's mm_heap object").  Without this the user
 * libc's malloc() dereferences a NULL g_mmheap. */

#if defined(CONFIG_BUILD_PROTECTED) && !defined(__KERNEL__)
FAR struct mm_heap_s *g_mmheap
  __attribute__((section(".us_heap"), used));
#else
FAR struct mm_heap_s *g_mmheap;
#endif
#endif

/****************************************************************************
 * Public Functions
 ****************************************************************************/
