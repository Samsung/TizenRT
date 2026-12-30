/****************************************************************************
 *
 * Copyright 2016-2017 Samsung Electronics All Rights Reserved.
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
 * include/nuttx/mm/mm.h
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

#ifndef __INCLUDE_NUTTX_MM_MM_H
#define __INCLUDE_NUTTX_MM_MM_H

/****************************************************************************
 * Included Files
 ****************************************************************************/

#include <tinyara/config.h>
#include <tinyara/userspace.h>

#include <sys/types.h>
#include <stdbool.h>
#include <stdint.h>
#include <errno.h>
#include <signal.h>
#include <malloc.h>

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/

/* Configuration ************************************************************/

/* Address type used to record the caller address of an allocation.
 * (TizenRT heapinfo compatibility; NuttX has no equivalent typedef.)
 */

typedef uintptr_t mmaddress_t;

#ifdef CONFIG_DEBUG_MM_HEAPINFO

/* Heapinfo dump modes (heapinfo_parse_heap()) */

#  define HEAPINFO_SIMPLE                1
#  define HEAPINFO_DETAIL_ALL            2
#  define HEAPINFO_DETAIL_PID            3
#  define HEAPINFO_DETAIL_FREE           4
#  define HEAPINFO_DETAIL_SPECIFIC_HEAP  5
#  define HEAPINFO_INIT_PEAK             6
#  define HEAPINFO_DUMP_HEAP             7
#  define HEAPINFO_PID_ALL              -1

/* alloc_list[] slot states */

#  define HEAPINFO_INIT_INFO            -1
#  define HEAPINFO_ADD_INFO              1
#  define HEAPINFO_DEL_INFO              2

#  define HEAPINFO_INVALID_GROUPID      -1
#  define HEAPINFO_HEAP_TYPE_KERNEL      1
#  define HEAPINFO_HEAP_TYPE_BINARY      2

/* Flat builds route every malloc()/free() of the (non-protected) tasks to
 * the single user heap (USR_HEAP / g_mmheap), while the kernel internals
 * use KRN_HEAP (g_kmmheap).  The old TizenRT flat build allocated from
 * the kernel heap (BASE_HEAP == g_kmmheap), so heapinfo only ever walked
 * the kernel heap.  With the NuttX allocator a user task leak lives in
 * the user heap; this type lets heapinfo dump / reset it as well.
 */

#  define HEAPINFO_HEAP_TYPE_USER        3

/* Per-node memory state used for leak detection */

#  define MM_MEMORY_STATE_UNUSED         0  /* Initial state */
#  define MM_MEMORY_STATE_USED           1  /* Memory is referenced */
#  define MM_MEMORY_STATE_LEAK           2  /* Potential memory leak */
#  define MM_MEMORY_STATE_BROKEN         3  /* Heap corruption detected */

#endif /* CONFIG_DEBUG_MM_HEAPINFO */

#if CONFIG_MM_HEAP_MEMPOOL_THRESHOLD >= 0
#  define CONFIG_MM_HEAP_MEMPOOL
#endif

/* If the MCU has a small (16-bit) address capability, then we will use
 * a smaller chunk header that contains 16-bit size/offset information.
 * We will also use the smaller header on MCUs with wider addresses if
 * CONFIG_MM_SMALL is selected.  This configuration is common with MCUs
 * that have a large FLASH space, but only a tiny internal SRAM.
 */

#ifdef CONFIG_SMALL_MEMORY
/* If the MCU has a small addressing capability, then force the smaller
 * chunk header.
 */

#  undef  CONFIG_MM_SMALL
#  define CONFIG_MM_SMALL 1
#endif

/* Terminology:
 *
 * - Flat Build: In the flat build (CONFIG_BUILD_FLAT=y), there is only a
 *   single heap access with the standard allocations (malloc/free).  This
 *   heap is referred to as the user heap.  The kernel logic must
 *   initialize this single heap at boot time.
 * - Protected build: In the protected build (CONFIG_BUILD_PROTECTED=y)
 *   where an MPU is used to protect a region of otherwise flat memory,
 *   there will be two allocators:  One that allocates protected (kernel)
 *   memory and one that allocates unprotected (user) memory.  These are
 *   referred to as the kernel and user heaps, respectively.  Both must be
 *   initialized by the kernel logic at boot time.
 * - Kernel Build: If the architecture has an MMU, then it may support the
 *   kernel build (CONFIG_BUILD_KERNEL=y).  In this configuration, there
 *   is one kernel heap but multiple user heaps:  One per task group.
 *   However, in this case, the kernel need only be concerned about
 *   initializing the single kernel heap here.  User heaps will be created
 *   as tasks are created.
 *
 * These special definitions are provided:
 *
 *   MM_KERNEL_USRHEAP_INIT
 *     Special kernel interfaces to the kernel user-heap are required
 *     for heap initialization.
 *   CONFIG_MM_KERNEL_HEAP
 *     The configuration requires a kernel heap that must initialized
 *     at boot-up.
 */

#undef MM_KERNEL_USRHEAP_INIT
#if !defined(CONFIG_BUILD_KERNEL) && defined(__KERNEL__) && \
	!defined(CONFIG_APP_BINARY_SEPARATION)
#  define MM_KERNEL_USRHEAP_INIT 1
#endif

/* When building the Userspace image under CONFIG_BUILD_KERNEL or
 * CONFIG_BUILD_PROTECTED (i.e. !defined(__KERNEL__)), CONFIG_MM_KERNEL_HEAP
 * must be undefined to ensure the kernel heap is never accessible from user
 * code.
 */

#if defined(CONFIG_BUILD_KERNEL) || defined(CONFIG_BUILD_PROTECTED)
#  ifndef __KERNEL__
#    undef CONFIG_MM_KERNEL_HEAP
#  endif
#endif

#define mm_memdump_s malltask

#if defined(CONFIG_ARCH_ADDRENV) && defined(CONFIG_BUILD_KERNEL)
/* In the kernel build, there are multiple user heaps; one for each task
 * group.  In this build configuration, the user heap structure lies
 * in a reserved region at the beginning of the .bss/.data address
 * space (CONFIG_ARCH_DATA_VBASE).  The size of that region is given by
 * ARCH_DATA_RESERVE_SIZE
 */

#  define USR_HEAP (ARCH_DATA_RESERVE->ar_usrheap)

#elif defined(CONFIG_BUILD_PROTECTED) && defined(__KERNEL__)
/* In the protected mode, there are two heaps:  A kernel heap and a single
 * user heap.  Kernel code must obtain the address of the user heap data
 * structure from the userspace interface.
 */

#  define USR_HEAP (*USERSPACE->us_data->us_heap)

#else
/* Otherwise, the user heap data structures are in common .bss */

#  define USR_HEAP g_mmheap
#endif

#if defined(CONFIG_APP_BINARY_SEPARATION) && defined(CONFIG_BUILD_PROTECTED) && \
    defined(__KERNEL__)
/* Legacy TizenRT binary-separation heap model (legacy mm.h: "BASE_HEAP
 * ((struct mm_heap_s *)((struct tcb_s *)sched_self())->uheap)"):
 * there is no boot-time base user heap.  Kernel-side user allocations
 * (the kumm_ / libc malloc family, EL0 task stacks) target the heap of
 * the binary the current task belongs to, stamped into tcb_s.uheap by
 * the loader (exec_module / nxtask_init / pthread_create).  Kernel
 * tasks (uheap == NULL) fall back to the kernel heap.
 */

FAR struct mm_heap_s *mm_task_heap(void);
#  define BASE_HEAP mm_task_heap()
#endif

#ifdef CONFIG_MM_KERNEL_HEAP
#  define KRN_HEAP               g_kmmheap
#  define MM_INTERNAL_HEAP(heap) ((heap) == USR_HEAP || (heap) == g_kmmheap)
#else
#  define KRN_HEAP               USR_HEAP
#  define MM_INTERNAL_HEAP(heap) ((heap) == USR_HEAP)
#endif

#if CONFIG_MM_BACKTRACE >= 0
#  define MM_DUMP_ALLOC(dump, node) \
    ((node) != NULL && (dump)->pid == PID_MM_ALLOC && \
     (node)->pid != PID_MM_MEMPOOL)
#  ifdef CONFIG_MM_BACKTRACE_SEQNO
#    define MM_DUMP_SEQNO(dump, node) \
    ((node)->seqno >= (dump)->seqmin && (node)->seqno <= (dump)->seqmax)
#  else
#    define MM_DUMP_SEQNO(dump,node)  (true)
#  endif
#  define MM_DUMP_ASSIGN(dump, node) \
    ((node) != NULL && (dump)->pid == (node)->pid)
#  if defined(CONFIG_BUILD_FLAT) || defined(__KERNEL__)
#    define MM_DUMP_LEAK(dump, node) \
    ((node) != NULL && (dump)->pid == PID_MM_LEAK && (node)->pid >= 0 && \
     nxsched_get_tcb((node)->pid) == NULL)
#  else
   /* User-binary copy of the mm library (EL0): nxsched_get_tcb() is
    * kernel-internal and not linked here.  Use the POSIX liveness probe
    * kill(pid, 0) -> -ESRCH to decide the owning task is gone.  pid 0
    * (idle) is never "gone", matching the kernel-side tcb check.
    */
#    define MM_DUMP_LEAK(dump, node) \
    ((node) != NULL && (dump)->pid == PID_MM_LEAK && (node)->pid > 0 && \
     kill((node)->pid, 0) == -ESRCH)
#  endif
#else
#  define MM_DUMP_ALLOC(dump,node)  ((dump)->pid == PID_MM_ALLOC)
#  define MM_DUMP_SEQNO(dump,node)  (true)
#  define MM_DUMP_ASSIGN(dump,node) (false)
#  define MM_DUMP_LEAK(dump,pid)    (false)
#endif

#if CONFIG_MM_DEFAULT_ALIGNMENT == 0
#  define MM_ALIGN       sizeof(uintptr_t)
#else
#  define MM_ALIGN       CONFIG_MM_DEFAULT_ALIGNMENT
#endif

#define MM_INIT_MAGIC    0xcc
#define MM_ALLOC_MAGIC   0xaa
#define MM_FREE_MAGIC    0x55

#ifdef CONFIG_MM_BACKTRACE_SEQNO
#  define MM_INCSEQNO(p) ((p)->seqno = g_mm_seqno++)
#else
#  define MM_INCSEQNO(p)
#endif

/****************************************************************************
 * Public Types
 ****************************************************************************/

struct mm_heap_s; /* Forward reference */

#ifdef CONFIG_DEBUG_MM_HEAPINFO
/* Per-pid allocation accounting record, indexed by PIDHASH(pid) in
 * struct mm_heap_s.alloc_list[] (see mm_heapinfo_utils.c).
 */

struct heapinfo_tcb_info_s {
	int pid;
	int curr_alloc_size;
	int peak_alloc_size;
	int num_alloc_free;
};

typedef struct heapinfo_tcb_info_s heapinfo_tcb_info_t;

#ifdef CONFIG_HEAPINFO_USER_GROUP
struct heapinfo_group_info_s {
	int pid;
	int group;
	int stack_size;
};

struct heapinfo_group_s {
	int curr_size;
	int peak_size;
	int stack_size;
	int heap_size;
};
#endif
#endif

struct mm_heap_config_s {
	/* If heap == NULL, means use the heap memory ([start, start + size])
	 * to construct the heap struct.
	 * If heap != NULL, means malloc struct mm_heap_s from this heap.
	 */

	FAR struct mm_heap_s *heap;
	FAR const char       *name;
	FAR void             *start;
	size_t                size;
	bool                  nokasan;
};

struct mempool_init_s {
	FAR const size_t *poolsize;
	size_t            npools;
	size_t            threshold;
	size_t            chunksize;
	size_t            expandsize;
	size_t            dict_expendsize;
};

/****************************************************************************
 * Public Data
 ****************************************************************************/

#undef EXTERN
#if defined(__cplusplus)
#define EXTERN extern "C"
extern "C"
{
#else
#define EXTERN extern
#endif

#ifdef CONFIG_MM_BACKTRACE_SEQNO
extern unsigned long g_mm_seqno;
#endif

/* User heap structure:
 *
 * - Flat build:  In the FLAT build, the user heap structure is a globally
 *   accessible variable.
 * - Protected build:  The user heap structure is directly available only
 *   in user space.
 * - Kernel build: There are multiple heaps, one per process.  The heap
 *   structure is associated with the address environment and there is
 *   no global user heap structure.
 */

/* In the kernel build, there a multiple user heaps; one for each task
 * group.  In this build configuration, the user heap structure lies
 * in a reserved region at the beginning of the .bss/.data address
 * space (CONFIG_ARCH_DATA_VBASE).  The size of that region is given by
 * ARCH_DATA_RESERVE_SIZE
 */

/* In the protected mode, there are two heaps:  A kernel heap and a single
 * user heap.  In that case the user heap structure lies in the user space
 * (with a reference in the userspace interface).
 */

#if defined(CONFIG_BUILD_FLAT) || !defined(__KERNEL__)
/* Otherwise, the user heap data structures are in common .bss */

EXTERN FAR struct mm_heap_s *g_mmheap;
#endif

#ifdef CONFIG_MM_KERNEL_HEAP
/* This is the kernel heap */

EXTERN FAR struct mm_heap_s *g_kmmheap;
#endif

/****************************************************************************
 * Public Function Prototypes
 ****************************************************************************/

/* Functions contained in mm_initialize.c ***********************************/

FAR struct mm_heap_s *
mm_initialize_heap(FAR const struct mm_heap_config_s *config);

static inline_function FAR struct mm_heap_s *
mm_initialize(FAR const char *name, FAR void *heapstart, size_t heapsize)
{
	struct mm_heap_config_s config;

	memset(&config, 0, sizeof(config));
	config.name  = name;
	config.start = heapstart;
	config.size  = heapsize;

	return mm_initialize_heap(&config);
}

#ifdef CONFIG_MM_HEAP_MEMPOOL
FAR struct mm_heap_s *
mm_initialize_pool(FAR const struct mm_heap_config_s *config,
                   FAR const struct mempool_init_s *init);

#else
#  define mm_initialize_pool(config, init) mm_initialize_heap(config)
#endif

void mm_addregion(FAR struct mm_heap_s *heap, FAR void *heapstart,
                  size_t heapsize);
void mm_uninitialize(FAR struct mm_heap_s *heap);

/* Functions contained in umm_initialize.c **********************************/

void umm_initialize(FAR void *heap_start, size_t heap_size);

/* Functions contained in kmm_initialize.c **********************************/

#ifdef CONFIG_MM_KERNEL_HEAP
void kmm_initialize(FAR void *heap_start, size_t heap_size);
#endif

/* Functions contained in umm_addregion.c ***********************************/

void umm_addregion(FAR void *heapstart, size_t heapsize);

/* Functions contained in kmm_addregion.c ***********************************/

#ifdef CONFIG_MM_KERNEL_HEAP
void kmm_addregion(FAR void *heapstart, size_t heapsize);
#endif

/* Functions contained in mm_malloc.c ***************************************/

#ifdef CONFIG_SCHED_BACKTRACE
FAR void *mm_malloc(FAR struct mm_heap_s *heap, size_t size) malloc_like1(2);
#else
FAR void *mm_malloc(FAR struct mm_heap_s *heap, size_t size,
                    mmaddress_t caller_retaddr) malloc_like1(2);
#endif

/* Functions contained in kmm_malloc.c **************************************/

#ifdef CONFIG_MM_KERNEL_HEAP
FAR void *kmm_malloc(size_t size) malloc_like1(1);
#endif

/* Functions contained in mm_malloc_size.c **********************************/

size_t mm_malloc_size(FAR struct mm_heap_s *heap, FAR void *mem);

/* Functions contained in kmm_malloc_size.c *********************************/

#ifdef CONFIG_MM_KERNEL_HEAP
size_t kmm_malloc_size(FAR void *mem);
#endif

/* Functions contained in mm_free.c *****************************************/

void mm_free(FAR struct mm_heap_s *heap, FAR void *mem);

/* Functions contained in kmm_free.c ****************************************/

#ifdef CONFIG_MM_KERNEL_HEAP
void kmm_free(FAR void *mem);
#endif

/* Functions contained in mm_realloc.c **************************************/

#ifdef CONFIG_SCHED_BACKTRACE
FAR void *mm_realloc(FAR struct mm_heap_s *heap, FAR void *oldmem,
                     size_t size) realloc_like(3);
#else
FAR void *mm_realloc(FAR struct mm_heap_s *heap, FAR void *oldmem,
                     size_t size, mmaddress_t caller_retaddr) realloc_like(3);
#endif

/* Functions contained in kmm_realloc.c *************************************/

#ifdef CONFIG_MM_KERNEL_HEAP
FAR void *kmm_realloc(FAR void *oldmem, size_t newsize) realloc_like(2);
#endif

/* Functions contained in mm_calloc.c ***************************************/

#ifdef CONFIG_SCHED_BACKTRACE
FAR void *mm_calloc(FAR struct mm_heap_s *heap, size_t n,
                    size_t elem_size) malloc_like2(2, 3);
#else
FAR void *mm_calloc(FAR struct mm_heap_s *heap, size_t n,
                    size_t elem_size,
                    mmaddress_t caller_retaddr) malloc_like2(2, 3);
#endif

/* Functions contained in kmm_calloc.c **************************************/

#ifdef CONFIG_MM_KERNEL_HEAP
FAR void *kmm_calloc(size_t n, size_t elem_size) malloc_like2(1, 2);
#endif

/* Functions contained in mm_zalloc.c ***************************************/

#ifdef CONFIG_SCHED_BACKTRACE
FAR void *mm_zalloc(FAR struct mm_heap_s *heap, size_t size) malloc_like1(2);
#else
FAR void *mm_zalloc(FAR struct mm_heap_s *heap, size_t size,
                    mmaddress_t caller_retaddr) malloc_like1(2);
#endif

/* Functions contained in kmm_zalloc.c **************************************/

#ifdef CONFIG_MM_KERNEL_HEAP
FAR void *kmm_zalloc(size_t size) malloc_like1(1);
#endif

/* Functions contained in kmm_memdump.c *************************************/

#ifdef CONFIG_MM_KERNEL_HEAP
void kmm_memdump(FAR const struct mm_memdump_s *dump);
#endif

/* Functions contained in mm_memalign.c *************************************/

#ifdef CONFIG_SCHED_BACKTRACE
FAR void *mm_memalign(FAR struct mm_heap_s *heap, size_t alignment,
                      size_t size) malloc_like1(3);
#else
FAR void *mm_memalign(FAR struct mm_heap_s *heap, size_t alignment,
                      size_t size,
                      mmaddress_t caller_retaddr) malloc_like1(3);
#endif

/* Functions contained in kmm_memalign.c ************************************/

#ifdef CONFIG_MM_KERNEL_HEAP
FAR void *kmm_memalign(size_t alignment, size_t size) malloc_like1(2);
#endif

/* Functions contained in mm_heapmember.c ***********************************/

bool mm_heapmember(FAR struct mm_heap_s *heap, FAR void *mem);

/* Functions contained in mm_uheapmember.c **********************************/

bool umm_heapmember(FAR void *mem);

/* Functions contained in kmm_heapmember.c **********************************/

#ifdef CONFIG_MM_KERNEL_HEAP
bool kmm_heapmember(FAR void *mem);
#endif

/* Functions contained in mm_brkaddr.c **************************************/

FAR void *mm_brkaddr(FAR struct mm_heap_s *heap, int region);

/* Functions contained in umm_brkaddr.c *************************************/

FAR void *umm_brkaddr(int region);

/* Functions contained in kmm_brkaddr.c *************************************/

#ifdef CONFIG_MM_KERNEL_HEAP
FAR void *kmm_brkaddr(int region);
#endif

/* Functions contained in mm_extend.c ***************************************/

void mm_extend(FAR struct mm_heap_s *heap, FAR void *mem, size_t size,
               int region);

/* Functions contained in umm_extend.c **************************************/

void umm_extend(FAR void *mem, size_t size, int region);

/* Functions contained in kmm_extend.c **************************************/

#ifdef CONFIG_MM_KERNEL_HEAP
void kmm_extend(FAR void *mem, size_t size, int region);
#endif

/* Functions contained in mm_mallinfo.c *************************************/

struct mallinfo mm_mallinfo(FAR struct mm_heap_s *heap);
struct mallinfo_task mm_mallinfo_task(FAR struct mm_heap_s *heap,
                                      FAR const struct malltask *task);

size_t mm_heapfree(FAR struct mm_heap_s *heap);
size_t mm_heapfree_largest(FAR struct mm_heap_s *heap);

/* Functions contained in kmm_mallinfo.c ************************************/

#ifdef CONFIG_MM_KERNEL_HEAP
struct mallinfo kmm_mallinfo(void);
#  if CONFIG_MM_BACKTRACE >= 0
struct mallinfo_task kmm_mallinfo_task(FAR const struct malltask *task);
#  endif
#endif

/* Functions contained in mm_lock.c ******************************************/

bool kmm_is_locked(void);

/* TizenRT driver-compatibility macros.  Board code (rtl8730e os_dep,
 * bluetooth osif, log_dump, ...) calls these under CONFIG_DEBUG_MM_HEAPINFO
 * to attribute an allocation to its real owner.  With the heapinfo port
 * enabled (struct mm_allocnode_s records the caller in backtrace[0] and
 * mm_heapinfo_utils.c is built) these map onto the real heapinfo helpers;
 * without it they stay no-ops so the call sites keep compiling and linking.
 */

#ifdef CONFIG_DEBUG_MM_HEAPINFO
#  define DEBUG_SET_CALLER_ADDR(mem) \
      heapinfo_set_caller_addr((mem), (mmaddress_t)__builtin_return_address(0))
#  define DEBUG_SET_PID(mem, pid) \
      heapinfo_set_pid((mem), (pid))
#else
#  define DEBUG_SET_CALLER_ADDR(mem)
#  define DEBUG_SET_PID(mem, pid)
#  define DEBUG_SET_CALLER_ADDR(mem)
#endif

#ifdef CONFIG_APP_BINARY_SEPARATION
FAR struct mm_heap_s *mm_get_app_heap_with_name(FAR char *app_name);

/* App-heap registry (mm_getheap.c, kernel copy).  binfmt registers each
 * loaded user binary's private heap here so that heapinfo, the memory
 * leak checker and the allocation-failure manager can resolve a heap by
 * binary name (legacy TizenRT binary-separation contract, dropped by the
 * NuttX 12.13.0 binfmt sync).
 */

void mm_initialize_app_heap_q(void);
void mm_add_app_heap_list(FAR struct mm_heap_s *heap, FAR char *app_name);
void mm_remove_app_heap_list(FAR struct mm_heap_s *heap);
void mm_disable_app_heap_list(FAR struct mm_heap_s *heap);
#endif

/* Functions contained in mm_memdump.c **************************************/

void mm_memdump(FAR struct mm_heap_s *heap,
                FAR const struct mm_memdump_s *dump);

/* Functions contained in umm_memdump.c *************************************/

void umm_memdump(FAR const struct mm_memdump_s *dump);

#ifdef CONFIG_DEBUG_MM
/* Functions contained in mm_checkcorruption.c ******************************/

void mm_checkcorruption(FAR struct mm_heap_s *heap);

/* Functions contained in umm_checkcorruption.c *****************************/

void umm_checkcorruption(void);

/* Functions contained in kmm_checkcorruption.c *****************************/

#ifdef CONFIG_MM_KERNEL_HEAP
void kmm_checkcorruption(void);
#else
#define kmm_checkcorruption()  umm_checkcorruption()
#endif

#else /* CONFIG_DEBUG_MM */

#define mm_checkcorruption(h)
#define umm_checkcorruption()
#define kmm_checkcorruption()

#endif /* CONFIG_DEBUG_MM */

/* Functions contained in fs_procfspressure.c *******************************/

#ifdef CONFIG_FS_PROCFS_INCLUDE_PRESSURE
void mm_notify_pressure(size_t remaining, size_t largest);
#else
#  define mm_notify_pressure(remaining, largest)
#endif

/* Functions contained in mm_heapinfo_utils.c / mm_heapinfo_parse_heap.c ***
 * (TizenRT heapinfo port: per-node caller/pid tagging and per-pid
 * allocation accounting.  Callers must hold the heap lock around the
 * accounting helpers, exactly as the allocator internals do.)
 */

#ifdef CONFIG_DEBUG_MM_HEAPINFO
struct mm_allocnode_s; /* Forward reference */

/* Allocation-failure request passed to the mminfo driver
 * (MMINFOIOC_MNG_ALLOCFAIL); mirrors the old TizenRT layout.
 */

struct mm_alloc_fail_s {
	uint32_t size;
	uint32_t align;
	mmaddress_t caller;
};

void heapinfo_parse_heap(FAR struct mm_heap_s *heap, int mode, pid_t pid);
void heapinfo_update_node(FAR struct mm_allocnode_s *node,
                          mmaddress_t caller_retaddr);
void heapinfo_set_caller_addr(FAR void *address, mmaddress_t caller_retaddr);

/* Heap resolution helpers (mm_getheap.c) */

struct mm_heap_s *mm_get_heap(FAR void *address);
struct mm_heap_s *mm_get_heap_with_index(int index);
int mm_get_index_of_heap(FAR void *mem);
#ifdef CONFIG_APP_BINARY_SEPARATION
struct mm_heap_s *mm_get_app_heap_with_name(FAR char *app_name);
#endif
void heapinfo_set_pid(FAR void *address, pid_t pid);

/* Kernel-side allocation against an explicitly named user heap
 * (umm_xalloc_user_at.c, built when CONFIG_MM_KERNEL_HEAP is set).
 * These thin wrappers forward to the mm_* primitives and record the
 * caller's return address for heapinfo accounting, following the
 * CONFIG_SCHED_BACKTRACE convention used across the mm layer.
 */

void free_user_at(struct mm_heap_s *heap, void *mem);
void *malloc_user_at(struct mm_heap_s *heap, size_t size);
void *calloc_user_at(struct mm_heap_s *heap, size_t n, size_t elem_size);
void *zalloc_user_at(struct mm_heap_s *heap, size_t size);
void *realloc_user_at(struct mm_heap_s *heap, void *oldmem, size_t newsize);
void *memalign_user_at(struct mm_heap_s *heap, size_t alignment, size_t size);

void heapinfo_set_stack_node(FAR void *stack_ptr, pid_t pid);
void heapinfo_exclude_stacksize(FAR void *stack_ptr);
void heapinfo_peak_init(FAR struct mm_heap_s *heap);
void heapinfo_reset_peak(FAR struct mm_heap_s *heap);
void heapinfo_dealloc_tcbinfo(FAR void *address, pid_t pid);
void heapinfo_dump_heap(FAR struct mm_heap_s *heap);

/* Per-pid heap usage for procfs 'stat' (heapinfo_show_taskinfo table):
 * sums the alloc_list records of pid across the internal heaps (user
 * heap where task malloc() memory lives plus, when enabled, the kernel
 * heap where its stack and kernel-side allocations are accounted).
 * Returns 0 when at least one heap holds a live record for pid, -1
 * otherwise.
 */

int mm_get_task_heap_usage(pid_t pid, FAR size_t *curr, FAR size_t *peak);

int mm_check_heap_corruption(FAR struct mm_heap_s *heap);
#else
#  define heapinfo_parse_heap(h, m, p)
#endif

/* Heap size query APIs (mm_getsize.c) */

size_t mm_get_largest_freenode_size(void);
size_t mm_get_largest_freenode_size_of(FAR struct mm_heap_s *heap);
#ifdef CONFIG_DEBUG_MM_HEAPINFO
size_t mm_get_heap_free_size(void);
size_t mm_get_heap_free_size_of(FAR struct mm_heap_s *heap);
#endif

size_t umm_get_largest_freenode_size(void);
#ifdef CONFIG_DEBUG_MM_HEAPINFO
size_t umm_get_heap_free_size(void);
#endif

#ifdef CONFIG_MM_KERNEL_HEAP
size_t kmm_get_largest_freenode_size(void);
#ifdef CONFIG_DEBUG_MM_HEAPINFO
size_t kmm_get_heap_free_size(void);
#endif

struct mm_heap_s *kmm_get_baseheap(void);
struct mm_heap_s *kmm_get_heap(FAR void *address);
struct mm_heap_s *kmm_get_heap_with_index(int index);
int kmm_get_index_of_heap(void *mem);
#else /* !CONFIG_MM_KERNEL_HEAP */

/* Flat, single-heap build: the kernel heap IS the user heap
 * (KRN_HEAP == USR_HEAP == g_mmheap, see above).  Provide the TizenRT
 * kernel-heap query APIs as aliases onto the user-heap implementations so
 * existing callers (mem_leak_checker, stackinfo_save_terminated, board
 * drivers) keep compiling and linking without CONFIG_MM_KERNEL_HEAP.
 */

#  define kmm_get_baseheap()           ((FAR struct mm_heap_s *)USR_HEAP)
#  define kmm_get_largest_freenode_size() umm_get_largest_freenode_size()
#  ifdef CONFIG_DEBUG_MM_HEAPINFO
#    define kmm_get_heap(a)            mm_get_heap((FAR void *)(a))
#    define kmm_get_heap_with_index(i) mm_get_heap_with_index(i)
#    define kmm_get_index_of_heap(m)   mm_get_index_of_heap((FAR void *)(m))
#    define kmm_get_heap_free_size()   umm_get_heap_free_size()
#  endif
#endif /* CONFIG_MM_KERNEL_HEAP */

/* Allocation-failure management (mm_manage_allocfail.c) */

/* Heap-type ids are needed by the failure-dump helpers even when the
 * management feature itself is disabled (the dump compiles kernel-side
 * unconditionally). */

#define MM_HEAP_TYPE_USER             0
#define MM_HEAP_TYPE_KERNEL           1

#ifdef CONFIG_MM_MANAGE_ALLOCFAIL
#if defined(CONFIG_APP_BINARY_SEPARATION) && !defined(__KERNEL__)
/* User binaries have no kernel heap access: route the failure report to
 * the kernel through the mminfo driver ioctl (legacy mm.h contract). */

void mm_ioctl_alloc_fail(size_t size, size_t align, mmaddress_t caller);
#define mm_manage_alloc_fail(h, s, a, t, c) 	do { \
							(void)(h); \
							(void)(t); \
							mm_ioctl_alloc_fail((s), (a), (c)); \
						} while (0)
#else
void mm_manage_alloc_fail(FAR struct mm_heap_s *heap, size_t size, size_t align, int heap_type, mmaddress_t caller);
#endif
#ifdef CONFIG_DEBUG_MM_HEAPINFO
mmaddress_t heapinfo_get_caller_addr(void);
#define MM_ALLOCFAIL_CALLER           heapinfo_get_caller_addr()
#else
#define MM_ALLOCFAIL_CALLER           ((mmaddress_t)0)
#endif
#endif

#undef EXTERN
#ifdef __cplusplus
}
#endif

#endif /* __INCLUDE_NUTTX_MM_MM_H */
