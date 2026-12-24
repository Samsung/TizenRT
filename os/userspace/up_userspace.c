/****************************************************************************
 * os/userspace/up_userspace.c
 *
 *   Copyright (C) 2018 Gregory Nutt. All rights reserved.
 *   Author: Gregory Nutt <gnutt@nuttx.org>
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in
 *    the documentation and/or other materials provided with the
 *    distribution.
 * 3. Neither the name NuttX nor the names of its contributors may be
 *    used to endorse or promote products derived from this software
 *    without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
 * FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
 * COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
 * BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS
 * OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED
 * AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN
 * ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 *
 ****************************************************************************/

/****************************************************************************
 * Included Files
 ****************************************************************************/

#include <tinyara/config.h>
#include <tinyara/userspace.h>
#include <tinyara/init.h>
#include <tinyara/arch.h>

#ifdef CONFIG_XIP_ELF
extern uint32_t _stext_flash;
extern uint32_t _sbss;
extern uint32_t _ebss;
extern uint32_t _sdata;
extern uint32_t _edata;
extern uint32_t _sdata_app;
extern uint32_t _sapp_heap;
extern uint32_t _eapp_heap;
extern uint32_t _sctors;
extern uint32_t _ectors;
extern uint32_t _eapp_flash;
extern uint32_t _sapp_ram;
extern uint32_t _eapp_ram;

extern int main(int argc, char **argv);

/* TizenRT application init entry (apps/system/init/init.c); the kernel
 * starts the init thread at USERSPACE->us_entrypoint (TD-KERNEL-06). */

extern int preapp_start(int argc, char *argv[]);

#ifdef CONFIG_LIBC_USRWORK
extern int work_usrstart(void);
#endif

/* User-side startup trampoline and heap object (defined in libc/user image) */

extern void nxtask_startup(main_t entrypt, int argc, FAR char *argv[]);
extern struct mm_heap_s *g_mmheap;

#ifdef CONFIG_LIBCXX_EXCEPTION
extern uint32_t __exidx_start;
extern uint32_t __exidx_end;

extern int up_init_exidx(void *start, void *end, void *text_start, void *text_end, int bin_idx);
#endif
#endif

#if defined(CONFIG_BUILD_PROTECTED) && !defined(__KERNEL__)

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/

/****************************************************************************
 * Public Data
 ****************************************************************************/

/* TizenRT: user heap handle exposed to the kernel through this table */

#ifdef CONFIG_MM_KERNEL_HEAP
static struct userspace_data_s g_userspace_data = {
	.us_heap = &g_mmheap
};
#endif

const struct userspace_s userspace __attribute__((section(".userspace"))) = {
	/* Task/thread startup routines */
	.task_startup = nxtask_startup,
	/* Signal handler trampoline */
#if defined(CONFIG_ENABLE_ALL_SIGNALS) && !defined(CONFIG_DISABLE_SIGNALS)
	.signal_handler = up_signal_handler,
#endif

	/* User-space work queue support */
#ifdef CONFIG_LIBC_USRWORK
	.work_usrstart = work_usrstart,
#endif

	/* User data (heap handle) interface */
#ifdef CONFIG_MM_KERNEL_HEAP
	.us_data = &g_userspace_data,
#endif

	/* General memory map */
#ifdef CONFIG_XIP_ELF
	/* The kernel spawns the init thread at this entry; TizenRT's
	 * protected-build entry is preapp_start (apps/system/init). */
	.us_entrypoint = preapp_start,
	.us_textstart = (uintptr_t)&_stext_flash,
	.us_textend = (uintptr_t)&_eapp_flash,
	.us_bssstart = (uintptr_t)&_sbss,
	.us_bssend = (uintptr_t)&_ebss,
	.us_datasource = (uintptr_t)&_sdata_app,
	.us_datastart = (uintptr_t)&_sdata,
	.us_dataend = (uintptr_t)&_edata,
	.us_heapend = (uintptr_t)&_eapp_heap,
	.heap_start = &_sapp_heap,
	.sctors = &_sctors,
	.ectors = &_ectors,
	.flash_end = &_eapp_flash,
	.ram_start = &_sapp_ram,
	.ram_end = &_eapp_ram,
#ifndef __COMMON_BINARY__
	.entry = main,
#endif
#ifdef CONFIG_LIBCXX_EXCEPTION
	.exidx_start = &__exidx_start,
	.exidx_end = &__exidx_end,
#ifdef __COMMON_BINARY__
	.register_exidx = up_init_exidx,
#endif
#endif
#endif
};

/****************************************************************************
 * Public Functions
 ****************************************************************************/

#endif							/* CONFIG_BUILD_PROTECTED && !__KERNEL__ */
