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
 * mm/mm_heap/mm.h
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

#ifndef __MM_MM_HEAP_MM_H
#define __MM_MM_HEAP_MM_H

/****************************************************************************
 * Included Files
 ****************************************************************************/

#include <tinyara/config.h>

#include <tinyara/mutex.h>
#include <tinyara/sched.h>
#include <tinyara/fs/procfs.h>
#include <tinyara/lib/math32.h>
#include <tinyara/mm/mempool.h>
#include <tinyara/mm/mm.h>

#include <assert.h>
#include <sys/types.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>
#include <syslog.h>
#include <debug.h>

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/

/* Configuration ************************************************************/

/* Chunk Header Definitions *************************************************/

/* These definitions define the characteristics of the allocator:
 *
 * MM_MIN_SHIFT is used to define MM_MIN_CHUNK.
 * MM_MIN_CHUNK - is the smallest physical chunk that can be allocated.
 *   It must be at least as large as sizeof(struct mm_freenode_s). Larger
 *   values may improve performance slightly, but will waste memory due to
 *   quantization losses.
 *
 * MM_MAX_SHIFT is used to define MM_MAX_CHUNK
 * MM_MAX_CHUNK is the largest, contiguous chunk of memory that can be
 *   allocated.  It can range from 16-bytes to 4Gb.  Larger values of
 *   MM_MAX_SHIFT can cause larger data structure sizes and, perhaps,
 *   minor performance losses.
 */
#if CONFIG_MM_BACKTRACE == 0 && defined(CONFIG_DEBUG_MM_HEAPINFO)
#define CONFIG_MM_BACKTRACE 1
#endif

#define CONFIG_MAX_TASKS_MIN 128
#ifndef CONFIG_MAX_TASKS
#define CONFIG_MAX_TASKS CONFIG_MAX_TASKS_MIN
#endif
#define MM_MIN_SHIFT      LOG2_CEIL(sizeof(struct mm_freenode_s))
#if defined(CONFIG_MM_SMALL) && UINTPTR_MAX <= UINT32_MAX
#  define MM_MAX_SHIFT    (15)  /* 32 Kb */
#else
#  define MM_MAX_SHIFT    (22)  /*  4 Mb */
#endif

/* Record the allocation owner (pid + allocation sequence number) and, when
 * configured, the caller information of an allocated node.
 *
 *   CONFIG_SCHED_BACKTRACE=y: the caller stack is walked with
 *   sched_backtrace() (upstream NuttX behaviour).
 *
 *   CONFIG_SCHED_BACKTRACE is not set: sched_backtrace() is not available,
 *   so the allocator APIs carry the old TizenRT trailing 'caller_retaddr'
 *   argument (the __builtin_return_address(0) of the malloc() caller) and it
 *   is stored as the single backtrace frame.  backtrace_format() stops at the
 *   NULL sentinel, so mm_memdump() renders it as one return address per node.
 *
 * A CONFIG_MM_BACKTRACE depth of 0 or 1 cannot hold a stack walk anyway, so
 * in those configurations only the caller address is recorded and no
 * scheduler backtrace support is needed at all.  Every MM_ADD_BACKTRACE()
 * form takes the same 3 arguments, so the call sites are configuration
 * independent.
 *
 * NOTE: keep every preprocessor conditional and every comment OUTSIDE the
 * macro bodies below.  A '#define' logical line ends at the first newline not
 * continued by a backslash, so a nested directive or a multi-line comment
 * without trailing backslashes silently truncates the macro and the rest of
 * its body leaks out as file scope code.
 */

/* NULL terminator of a single frame backtrace.  With a depth of 1 the frame
 * itself fills the array and backtrace_format() stops there, so writing a
 * terminator would corrupt the memory that follows the node.
 */

#if CONFIG_MM_BACKTRACE > 1
#  define MM_BT_SENTINEL(tmp)  (tmp)->backtrace[1] = NULL
#else
#  define MM_BT_SENTINEL(tmp)  ((void)0)
#endif

#if CONFIG_MM_BACKTRACE == 0

/* No backtrace stack walk in the node: pid (+ heapinfo caller slot
 * backtrace[0]) only */

#  define MM_ADD_BACKTRACE(heap, ptr, caller) \
     do \
       { \
         FAR struct mm_allocnode_s *tmp = (FAR struct mm_allocnode_s *)(ptr); \
         tmp->pid = _SCHED_GETTID(); \
         MM_INCSEQNO(tmp); \
       } \
     while (0)

#elif CONFIG_MM_BACKTRACE > 0

#  if defined(CONFIG_SCHED_BACKTRACE) && \
      (defined(CONFIG_BUILD_FLAT) || defined(__KERNEL__))

/* NuttX convention: walk the stack of the allocating task */

#    define MM_ADD_BACKTRACE(heap, ptr, caller) \
       do \
         { \
           FAR struct mm_allocnode_s *tmp = (FAR struct mm_allocnode_s *)(ptr); \
           FAR struct tcb_s *tcb; \
           tmp->pid = _SCHED_GETTID(); \
           tcb = nxsched_get_tcb(tmp->pid); \
           if ((heap)->mm_procfs.backtrace || (tcb && tcb->flags & TCB_FLAG_HEAP_DUMP)) \
             { \
               int n = sched_backtrace(tmp->pid, tmp->backtrace, CONFIG_MM_BACKTRACE, \
                                       CONFIG_MM_BACKTRACE_SKIP); \
               if (n < CONFIG_MM_BACKTRACE) \
                 { \
                   tmp->backtrace[n] = NULL; \
                 } \
             } \
           else if ((caller) != 0) \
             { \
               tmp->backtrace[0] = (FAR void *)(uintptr_t)(caller); \
             } \
           MM_INCSEQNO(tmp); \
         } \
       while (0)

#  else /* !CONFIG_SCHED_BACKTRACE */

/* Old TizenRT convention: the caller return address handed down by the
 * allocator wrappers is the whole backtrace.
 */

#    define MM_ADD_BACKTRACE(heap, ptr, caller) \
       do \
         { \
           FAR struct mm_allocnode_s *tmp = (FAR struct mm_allocnode_s *)(ptr); \
           tmp->pid = _SCHED_GETTID(); \
           MM_BT_SENTINEL(tmp); \
           MM_INCSEQNO(tmp); \
         } \
       while (0)

#  endif /* CONFIG_SCHED_BACKTRACE */

#else

#  define MM_ADD_BACKTRACE(heap, ptr, caller)

#endif

/* All other definitions derive from these two */

#define MM_MIN_CHUNK     (1 << MM_MIN_SHIFT)
#define MM_MAX_CHUNK     (1 << MM_MAX_SHIFT)
#define MM_NNODES        (MM_MAX_SHIFT - MM_MIN_SHIFT + 1)

#define MM_GRAN_MASK     (MM_ALIGN - 1)
#define MM_ALIGN_UP(a)   (((a) + MM_GRAN_MASK) & ~MM_GRAN_MASK)
#define MM_ALIGN_DOWN(a) ((a) & ~MM_GRAN_MASK)

/* Due to alignment, the lowest two bits of valid chunk size are always
 * zero, thus the two bits are reused to depict allocation status: bit
 * 0 depicts the allocation state of current chunk, and bit 1 depicts that
 * of the physically preceding chunk.
 */

#define MM_ALLOC_BIT     0x1
#define MM_PREVFREE_BIT  0x2
#define MM_MASK_BIT      (MM_ALLOC_BIT | MM_PREVFREE_BIT)
#ifdef CONFIG_MM_SMALL
#  define MMSIZE_MAX     UINT16_MAX
#else
#  define MMSIZE_MAX     UINT32_MAX
#endif

/* What is the size of the allocnode? */

#define MM_SIZEOF_ALLOCNODE sizeof(struct mm_allocnode_s)

/* What is the overhead of the allocnode
 * Remove the space of preceding field since it locates at the end of the
 * previous freenode
 */

#define MM_ALLOCNODE_OVERHEAD (CONFIG_MM_NODE_GUARDSIZE + \
                               MM_SIZEOF_ALLOCNODE - sizeof(mmsize_t))

/* Get the node size */

#define MM_SIZEOF_NODE(node) ((node)->size & (~MM_MASK_BIT))

/* Check if node/prenode is free */

#define MM_NODE_IS_ALLOC(node) (((node)->size & MM_ALLOC_BIT) != 0)
#define MM_NODE_IS_FREE(node) (((node)->size & MM_ALLOC_BIT) == 0)

#define MM_PREVNODE_IS_ALLOC(node) (((node)->size & MM_PREVFREE_BIT) == 0)
#define MM_PREVNODE_IS_FREE(node) (((node)->size & MM_PREVFREE_BIT) != 0)

/****************************************************************************
 * Public Types
 ****************************************************************************/

/* Determines the size of the chunk size/offset type */

#ifdef CONFIG_MM_SMALL
typedef uint16_t mmsize_t;
#else
typedef size_t mmsize_t;
#endif

/* Backtrace frames stored in an allocated node.  With CONFIG_MM_BACKTRACE > 0
 * this is the requested stack depth; with CONFIG_DEBUG_MM_HEAPINFO alone the
 * node carries a single frame: the caller return address stamped by
 * heapinfo_update_node() / MM_ADD_CALLER_ADDR().
 */


/* This describes an allocated chunk */

struct mm_allocnode_s {
	mmsize_t preceding;                       /* Physical preceding chunk size */
	mmsize_t size;                            /* Size of this chunk */
#if CONFIG_MM_BACKTRACE >= 0 || defined(CONFIG_DEBUG_MM_HEAPINFO)
	pid_t pid;                                /* The pid for caller */
#  ifdef CONFIG_MM_BACKTRACE_SEQNO
	unsigned long seqno;                      /* The sequence of memory malloc */
#  endif
#  if CONFIG_MM_BACKTRACE > 0 || defined(CONFIG_DEBUG_MM_HEAPINFO)
	FAR void *backtrace[CONFIG_MM_BACKTRACE+2]; /* frame 0: caller/stack walk */
#  endif
#endif
#ifdef CONFIG_DEBUG_MM_HEAPINFO
	uint16_t memory_state;                    /* Memory state for leak detection */
	uint16_t heapinfo_reserved;               /* Padding, keeps 4-byte alignment */
#endif
};

/* This describes a free chunk */

struct mm_freenode_s {
	mmsize_t preceding;                       /* Physical preceding chunk size */
	mmsize_t size;                            /* Size of this chunk */
#if CONFIG_MM_BACKTRACE >= 0 || defined(CONFIG_DEBUG_MM_HEAPINFO)
	pid_t pid;                                /* The pid for caller */
	unsigned long seqno;                      /* The sequence of memory malloc */
#  if CONFIG_MM_BACKTRACE > 0 || defined(CONFIG_DEBUG_MM_HEAPINFO)
	FAR void *backtrace[CONFIG_MM_BACKTRACE+2]; /* The backtrace buffer for caller */
#  endif
#endif
	FAR struct mm_freenode_s *flink;          /* Supports a doubly linked list */
	FAR struct mm_freenode_s *blink;
};

/* Use-after-free detection: MM_UAF_PATTERN is written into the data area of
 * freed chunks by mm_uaf_poison() and re-checked by mm_uaf_verify() before
 * a free node is unlinked or merged.  SIZEOF_MM_FREENODE is the size of the
 * node header itself: the allocnode header plus the two free-list pointers
 * (this port carries no per-node call-address debug fields).
 */

#define MM_UAF_PATTERN   0x5a5a5a5a
#define MM_PTR_SIZE      sizeof(FAR void *)
#define SIZEOF_MM_FREENODE \
	(sizeof(struct mm_allocnode_s) + 2 * MM_PTR_SIZE)

static_assert(MM_SIZEOF_ALLOCNODE <= MM_MIN_CHUNK,
              "Error size for struct mm_allocnode_s\n");

static_assert(MM_ALIGN >= sizeof(uintptr_t) &&
              (MM_ALIGN & MM_GRAN_MASK) == 0,
              "Error memory alignment\n");

struct mm_delaynode_s {
	FAR struct mm_delaynode_s *flink;
};

/* This describes one heap (possibly with multiple regions) */

struct mm_heap_s {
	/* Mutex for controlling access to this heap */

	mutex_t mm_lock;

	/* This is the size of the heap provided to mm */

	size_t mm_heapsize;

	/* This is the heap maximum used memory size */

	size_t mm_maxused;

	/* This is the current used size of the heap */

	size_t mm_curused;

#ifdef CONFIG_DEBUG_MM_HEAPINFO
	/* Heapinfo accounting: current / peak total allocated size and
	 * per-pid allocation records indexed by PIDHASH(pid).
	 */

	size_t peak_alloc_size;
	size_t total_alloc_size;
	heapinfo_tcb_info_t alloc_list[CONFIG_MAX_TASKS];
#endif

	/* The first and last allocated nodes of each region */

	FAR struct mm_allocnode_s *mm_heapstart[CONFIG_MM_REGIONS];
	FAR struct mm_allocnode_s *mm_heapend[CONFIG_MM_REGIONS];

#if CONFIG_MM_REGIONS > 1
	int mm_nregions;
#endif

	/* All free nodes are maintained in a doubly linked list.  This
	 * array provides some hooks into the list at various points to
	 * speed up searching of free nodes.
	 */

	struct mm_freenode_s mm_nodelist[MM_NNODES];

	/* Free delay list, as sometimes we can't do free immdiately. */

	FAR struct mm_delaynode_s *mm_delaylist[CONFIG_SMP_NCPUS];

#if CONFIG_MM_FREE_DELAYCOUNT_MAX > 0
	size_t mm_delaycount[CONFIG_SMP_NCPUS];
#endif

	/* The is a multiple mempool of the heap */

#ifdef CONFIG_MM_HEAP_MEMPOOL
	size_t                         mm_threshold;
	FAR struct mempool_multiple_s *mm_mpool;
#endif

#if defined(CONFIG_FS_PROCFS) && !defined(CONFIG_FS_PROCFS_EXCLUDE_MEMINFO)
	struct procfs_meminfo_entry_s mm_procfs;
#endif

	/* Kasan is disable or enable for this heap */

	bool mm_nokasan;
};

/* This describes the callback for mm_foreach */

typedef CODE void (*mm_node_handler_t)(FAR struct mm_allocnode_s *node,
                                       FAR void *arg);

/****************************************************************************
 * Public Function Prototypes
 ****************************************************************************/

/* Functions contained in mm_lock.c *****************************************/

int mm_lock(FAR struct mm_heap_s *heap);
void mm_unlock(FAR struct mm_heap_s *heap);
irqstate_t mm_lock_irq(FAR struct mm_heap_s *heap);
void mm_unlock_irq(FAR struct mm_heap_s *heap, irqstate_t state);

/* Functions contained in mm_shrinkchunk.c **********************************/

void mm_shrinkchunk(FAR struct mm_heap_s *heap,
                    FAR struct mm_allocnode_s *node, size_t size);

/* Functions contained in mm_foreach.c **************************************/

void mm_foreach(FAR struct mm_heap_s *heap, mm_node_handler_t handler,
                FAR void *arg);

/* Functions contained in mm_free.c *****************************************/

void mm_delayfree(FAR struct mm_heap_s *heap, FAR void *mem, bool delay);

/* Functions contained in mm_malloc.c ***************************************/

void mm_free_delaylist(FAR struct mm_heap_s *heap);

/****************************************************************************
 * Inline Functions
 ****************************************************************************/

static inline_function int mm_size2ndx(size_t size)
{
	DEBUGASSERT(size >= MM_MIN_CHUNK);
	if (size >= MM_MAX_CHUNK) {
		return MM_NNODES - 1;
	}

	size >>= MM_MIN_SHIFT;
	return flsl(size) - 1;
}

#ifdef CONFIG_DEBUG_MM_UAF
/* Functions contained in mm_uaf.c (1-arg freenode-based API) */

void mm_uaf_poison(FAR struct mm_freenode_s *node);
void mm_uaf_verify(FAR struct mm_freenode_s *node);
#else
#  define mm_uaf_poison(node)   ((void)(node))
#  define mm_uaf_verify(node)   ((void)(node))
#endif

#if defined(CONFIG_DEBUG_MM_UAF) || defined(CONFIG_DEBUG_MM_HEAPINFO)
void mm_dump_node(FAR struct mm_allocnode_s *node, FAR char *node_type);
void mm_dump_heap_region(uint32_t start, uint32_t end);
void mm_dump_heap_free_node_list(struct mm_heap_s *heap);
int heap_dbg(FAR const char *fmt, ...);

/* abort_mode: TizenRT global, set while the system is aborting so that
 * debug output can bypass syslog channel locking.  Old TizenRT declared
 * it in <tinyara/mm/mm.h> and defined it strongly in the arch assert
 * files; this NuttX port has no arch-level definition, so it is defined
 * weakly in mm_heap_dbg.c and set on entry by os/kernel/misc/assert.c.
 */
extern bool abort_mode;

/* This port has no dedicated low-level syslog channel; old TizenRT's
 * syslog.h mapped lowvsyslog() onto vsyslog() in exactly that case.
 */
#define lowvsyslog(priority, fmt, ap)   vsyslog(priority, fmt, ap)
#endif

/* Heapinfo per-thread accounting (mm_heapinfo_utils.c).  Keep in sync
 * with the definitions in mm_heapinfo_utils.c.
 */

void heapinfo_update_node(FAR struct mm_allocnode_s *node,
                          mmaddress_t caller_retaddr);
void heapinfo_add_size(FAR struct mm_heap_s *heap, int pid, mmsize_t size);
void heapinfo_subtract_size(FAR struct mm_heap_s *heap, int pid,
                            mmsize_t size);
void heapinfo_update_total_size(FAR struct mm_heap_s *heap, ssize_t size,
                                int pid);
void heapinfo_set_pid(FAR void *address, pid_t pid);
void heapinfo_set_caller_addr(FAR void *address, mmaddress_t addr);
#endif

/* mm_check_heap_corruption() is declared (int) in <tinyara/mm/mm.h>;
 * mm_dump_heap_region()/mm_dump_heap_free_node_list()/heap_dbg() are
 * defined in mm_heap_dbg.c with matching prototypes above.
 */

static inline_function void mm_addfreechunk(FAR struct mm_heap_s *heap,
                                            FAR struct mm_freenode_s *node)
{
#ifdef CONFIG_DEBUG_MM_UAF
	/* Poison the data area of the chunk before it enters the free list.
	 * node->size already holds its final value here.
	 */
	mm_uaf_poison(node);
#endif
	FAR struct mm_freenode_s *next;
	FAR struct mm_freenode_s *prev;
	size_t nodesize = MM_SIZEOF_NODE(node);
	int ndx;

	DEBUGASSERT(nodesize >= MM_MIN_CHUNK);
	DEBUGASSERT(MM_NODE_IS_FREE(node));

	/* Convert the size to a nodelist index */

	ndx = mm_size2ndx(nodesize);

	/* Now put the new node into the next */

	for (prev = &heap->mm_nodelist[ndx],
	     next = heap->mm_nodelist[ndx].flink;
	     next && next->size && MM_SIZEOF_NODE(next) < nodesize;
	     prev = next, next = next->flink);

	/* Does it go in mid next or at the end? */

	prev->flink = node;
	node->blink = prev;
	node->flink = next;

	if (next) {
		/* The new node goes between prev and next */

		next->blink = node;
	}
}

