/****************************************************************************
 * mm/mm_heap/mm_heapinfo_compat.c
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * TizenRT heapinfo API compat layer.  The legacy mm_heapinfo_utils.c
 * walked the old allocnode layout (caller_addr / pid fields in every
 * node).  NuttX 12.13 only stores that information when
 * CONFIG_MM_BACKTRACE >= 0; with backtrace disabled (this config) there
 * is nothing to record, so the hooks degrade to no-ops (TD-BUILD-02).
 *
 ****************************************************************************/

#include <tinyara/config.h>
#include <sys/types.h>

#ifdef CONFIG_DEBUG_MM_HEAPINFO

void heapinfo_set_pid(void *address, pid_t pid)
{
	(void)address;
	(void)pid;
}

void heapinfo_set_caller_addr(void *address, void *caller_addr)
{
	(void)address;
	(void)caller_addr;
}

#endif /* CONFIG_DEBUG_MM_HEAPINFO */
