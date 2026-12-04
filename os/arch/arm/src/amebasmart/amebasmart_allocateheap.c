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
 * arch/arm/src/amebasmart/amebasmart_allocateheap.c
 ****************************************************************************/

/****************************************************************************
 * Included Files
 ****************************************************************************/

#include <tinyara/config.h>

#include <sys/types.h>
#include <stdint.h>
#include <debug.h>

#include <tinyara/arch.h>

#include "arm_internal.h"
#include "mmu.h"
#include "cp15_cacheops.h"
#include "chip.h"

/****************************************************************************
 * Public Data
 ****************************************************************************/

/* Start of the free PSRAM after the image (see the linker script) */

extern uint8_t _psram_heap_start[];

#ifdef CONFIG_BUILD_PROTECTED

/* L2 translation table for the top user section [0x63F00000, 0x64000000).
 * 1KB aligned as required by the ARMv7-A short-descriptor format.  Lives in
 * .bss; DDR is identity mapped so its virtual address is its physical
 * address. */

static uint32_t g_user_l2table[256]
  __attribute__((aligned(1024)));

/****************************************************************************
 * Name: amebasmart_map_usermemory
 *
 * Description:
 *   Make the user DDR bands accessible from user mode (PL0).
 *
 *   The boot-time mapping in arm_head.S maps all of RAM with
 *   MMU_MEMFLAGS (privileged RW, user none).  In the flat build every
 *   thread runs privileged so that does not matter, but in the
 *   protected/loadable build the user task's stack (umm band), the app1
 *   dynamic region and the common binary's static RAM are all touched by
 *   user-mode code and the first user-mode write aborts with
 *   DFSR=0x80d (permission fault, page) - exactly what the wifiapp task
 *   showed right after its SYS_task_start SVC.
 *
 *   Remap at L1 granularity:
 *     [0x63A00000, 0x63F00000)  five 1MB sections, privileged RW + user RW
 *                               (umm heap + app1 dynamic region)
 *     [0x63F00000, 0x63FF0000)  252 small pages, privileged RW + user RW
 *                               (common binary static RAM, 448KB)
 *     [0x63FF0000, 0x64000000)  4 small pages, privileged RW only
 *                               (kernel L1 page tables + idle stack; never
 *                               exposed to user mode)
 *
 *   Called once from up_allocate_heap(), i.e. early in nx_start() on the
 *   boot CPU with the MMU already enabled and before any user task can
 *   exist.  Secondary CPUs pick the new descriptors up from memory when
 *   they enable their MMU.
 *
 ****************************************************************************/

static void amebasmart_map_usermemory(void)
{
  uintptr_t vaddr;
  int i;

  DEBUGASSERT(((uintptr_t)g_user_l2table & 0x3ffu) == 0u);

  /* umm heap + app1 dynamic region: five 1MB user sections */

  for (vaddr = 0x63A00000u; vaddr < 0x63F00000u; vaddr += SECTION_SIZE)
    {
      mmu_l1_setentry(vaddr, vaddr, MMU_USERMEMFLAGS);
    }

  /* Last MB: common binary static RAM user-accessible, kernel area below
   * 0x64000000 stays privileged. */

  for (i = 0; i < 252; i++)
    {
      g_user_l2table[i] = (uint32_t)(0x63F00000u + ((uint32_t)i << 12)) |
                          MMU_L2_USERMEMFLAGS;
    }

  for (; i < 256; i++)
    {
      g_user_l2table[i] = (uint32_t)(0x63F00000u + ((uint32_t)i << 12)) |
                          MMU_L2_KDATAFLAGS;
    }

  /* Make the L2 table visible to the MMU walker, then install its L1
   * entry (PTE descriptor, privileged only, domain 0). */

  for (i = 0; i < 256; i++)
    {
      cp15_clean_dcache_bymva((uintptr_t)&g_user_l2table[i]);
    }

  mmu_l1_setentry((uintptr_t)g_user_l2table & PMD_PTE_PADDR_MASK,
                  0x63F00000u, MMU_L1_DATAFLAGS);

  cp15_invalidate_tlbs();
}

#endif /* CONFIG_BUILD_PROTECTED */

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: up_allocate_heap
 *
 * Description:
 *   Return the heap of the FLAT build.  The common arm_allocateheap.c of
 *   NuttX starts the heap at g_idle_topstack, but on AmebaSmart the IDLE
 *   stack and the page tables are at the end of the PSRAM (see
 *   hardware/amebasmart_memorymap.h).  The heap is the PSRAM between the
 *   end of the image and the IDLE stack.
 *
 ****************************************************************************/

void up_allocate_heap(void **heap_start, size_t *heap_size)
{
#ifdef CONFIG_BUILD_PROTECTED
	/* Make the umm/app1/common DDR bands user-accessible before any user
	 * task is spawned (see amebasmart_map_usermemory). */

	amebasmart_map_usermemory();
#endif

	/* Base (user) heap for CONFIG_SUPPORT_COMMON_BINARY: NuttX 12.13's
	 * nx_start() calls up_allocate_heap() + kumm_initialize(=umm_initialize)
	 * in addition to kmm_initialize(up_allocate_kheap()).  Give umm its own
	 * band so it never overlaps kmm (overlap = heap corruption at first
	 * alloc).
	 *
	 * Static top-of-DRAM reservations baked into each binary's .trpk by its
	 * generated linker script (build/output/bin/{app1,common}_*.ld):
	 *   app1    0x63A80000..0x63F80000 (5MB, CONFIG_APP1_BIN_DYN_RAMSIZE)
	 *   common  0x63F80000..0x63FF0000 (448KB static RAM)
	 *   pgtables + idle stack 0x63FF0000..0x64000000
	 * umm gets the 512KB directly below app1:
	 * Band: [0x63A00000, 0x63A80000) */
	uintptr_t base = (uintptr_t)0x63A00000u;
	uintptr_t end = (uintptr_t)0x63A80000u;

	*heap_start = (void *)base;
	*heap_size = end - base;
}

/****************************************************************************
 * Name: up_allocate_kheap
 *
 * Description:
 *   Return the kernel-mode heap region.
 *
 *   The synced common arm_allocateheap.c derives the base from
 *   USERSPACE->us_bssend, but the TizenRT binary-separation build has no
 *   userspace image (CONFIG_NUTTX_USERSPACE=0) and dereferencing the
 *   resulting null USERSPACE pointer faults during early boot.
 *
 *   Restore the legacy TizenRT behaviour (ap_core/ameba_app_start.c
 *   os_heap_init() + common/up_allocateheap.c): kmm owns all free DDR
 *   from the end of the image up to the top-of-DRAM reservations.
 *
 *   Reservations at the top of the 64MB DRAM (0x60000000..0x64000000):
 *   - usram region 0x63f80000..0x63ff0000 (448KB): app RAM of the common
 *     binary (BIN_DATA/BIN_BSS/BIN_HEAP, _sapp_ram/_eapp_heap in
 *     userspace_all.ld) - carved out at load time by the binfmt loader,
 *     kmm must never hand it out.
 *   - 0x63ff0000..0x64000000: kernel L1 page tables + idle stack
 *     (PGTABLE / IDLE_STACK_VBASE in amebasmart_memorymap.h).
 *
 ****************************************************************************/

void up_allocate_kheap(FAR void **heap_start, FAR size_t *heap_size)
{
	/* Static reservations at the top of the 64MB DRAM (see up_allocate_heap
	 * and the generated app1_*.ld / common_*.ld): app1 5MB at 0x63A80000,
	 * common 448KB at 0x63F80000, pgtables+idle stack at 0x63FF0000.
	 * kmm ends just below the umm band [0x63A00000, 0x63A80000) - this
	 * matches the legacy APP_RAM_SIZE reservation:
	 * kmm_end = 0x64000000 - (APP1_DYN + COMMON_STATIC) = 0x63A80000
	 * minus the 512KB umm band = 0x63A00000. */
	uintptr_t end = (uintptr_t)0x63A00000u;

	uintptr_t base = (uintptr_t)_psram_heap_start;

	DEBUGASSERT(end > base);

	*heap_start = (FAR void *)base;
	*heap_size = (size_t)(end - base);
}
