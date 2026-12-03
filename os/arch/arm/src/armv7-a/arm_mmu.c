/****************************************************************************
 *
 * Copyright 2023 Samsung Electronics All Rights Reserved.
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
 * arch/arm/src/armv7-a/arm_mmu.c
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

#include <stdint.h>
#include <string.h>
#include <stdbool.h>
#include <debug.h>

#include <tinyara/sched.h>

#include "cp15_cacheops.h"
#include "mmu.h"
#include "arm_internal.h"

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: mmu_l1_setentry
 *
 * Description:
 *   Set a one level 1 translation table entry.  Only a single L1 page table
 *   is supported.
 *
 * Input Parameters:
 *   paddr - The physical address to be mapped.  Must be aligned to a 1MB
 *     address boundary
 *   vaddr - The virtual address to be mapped.  Must be aligned to a 1MB
 *     address boundary
 *   mmuflags - The MMU flags to use in the mapping.
 *
 ****************************************************************************/

#ifndef CONFIG_ARCH_ROMPGTABLE
void mmu_l1table_setentry(uintptr_t *l1table, uintptr_t paddr,
                          uintptr_t vaddr, uint32_t mmuflags)
{
	uint32_t index = vaddr >> 20;

	/* Save the page table entry */

	l1table[index] = (paddr | mmuflags);

	/* Flush the data cache entry.  Make sure that the modified contents
	 * of the page table are flushed into physical memory.
	 */

	cp15_clean_dcache_bymva((uint32_t)&l1table[index]);

	/* Invalidate the TLB cache associated with virtual address range */

	mmu_invalidate_region(vaddr, SECTION_SIZE);
}

void mmu_l1_setentry(uintptr_t paddr, uintptr_t vaddr, uint32_t mmuflags)
{
	mmu_l1table_setentry(mmu_l1_getpgtable(), paddr, vaddr, mmuflags);
}
#endif

/****************************************************************************
 * Name: mmu_l1_restore
 *
 * Description:
 *   Restore one L1 table entry previously returned by mmu_l1_getentry() (or
 *   any other encoded L1 page table value).
 *
 * Input Parameters:
 *   vaddr - A virtual address to be mapped
 *   l1entry - The value to write into the page table entry
 *
 ****************************************************************************/

#if !defined(CONFIG_ARCH_ROMPGTABLE) && defined(CONFIG_ARCH_ADDRENV)
void mmu_l1_restore(uintptr_t vaddr, uintptr_t l1entry)
{
	uintptr_t *l1table = mmu_l1_getpgtable();
	uint32_t  index    = vaddr >> 20;

	/* Set the encoded page table entry */

	l1table[index] = l1entry;

	/* Flush the data cache entry.  Make sure that the modified contents
	 * of the page table are flushed into physical memory.
	 */

	cp15_clean_dcache_bymva((uint32_t)&l1table[index]);

	/* Invalidate the TLB cache associated with virtual address range */

	mmu_invalidate_region(vaddr & PMD_PTE_PADDR_MASK, SECTION_SIZE);
}
#endif

/****************************************************************************
 * Name: mmu_l2_setentry
 *
 * Description:
 *   Set one small (4096B) entry in a level2 translation table.
 *
 * Input Parameters:
 *   l2vaddr - the virtual address of the beginning of the L2 translation
 *     table.
 *   paddr - The physical address to be mapped.  Must be aligned to a 4KB
 *     address boundary
 *   vaddr - The virtual address to be mapped.  Must be aligned to a 4KB
 *     address boundary
 *   mmuflags - The MMU flags to use in the mapping.
 *
 ****************************************************************************/

#ifndef CONFIG_ARCH_ROMPGTABLE
void mmu_l2_setentry(uintptr_t l2vaddr, uintptr_t paddr, uintptr_t vaddr,
                     uint32_t mmuflags)
{
	uintptr_t *l2table  = (uintptr_t *)l2vaddr;
	uint32_t index;

	/* The table divides a 1Mb address space up into 256 entries, each
	 * corresponding to 4Kb of address space.  The page table index is
	 * related to the offset from the beginning of 1Mb region.
	 */

	index = (vaddr & 0x000ff000) >> 12;

	/* Save the table entry */

	l2table[index] = (paddr | mmuflags);

	/* Flush the data cache entry.  Make sure that the modified contents
	 * of the page table are flushed into physical memory.
	 */

	cp15_clean_dcache_bymva((uint32_t)&l2table[index]);

	/* Invalidate the TLB cache associated with virtual address range */

	cp15_invalidate_tlb_bymva(vaddr);
}
#endif

/****************************************************************************
 * Name: mmu_l1_map_region
 *
 * Description:
 *   Set multiple level 1 translation table entries in order to map a
 *   region of memory.
 *
 * Input Parameters:
 *   mapping - Describes the mapping to be performed.
 *
 ****************************************************************************/

#ifndef CONFIG_ARCH_ROMPGTABLE
void mmu_l1_map_region(const struct section_mapping_s *mapping)
{
	uint32_t paddr    = mapping->physbase;
	uint32_t vaddr    = mapping->virtbase;
	uint32_t mmuflags = mapping->mmuflags;
	int i;

	/* Loop, writing each mapping into the L1 page table */

	for (i = 0; i < mapping->nsections; i++) {
		mmu_l1_setentry(paddr, vaddr, mmuflags);
		paddr += SECTION_SIZE;
		vaddr += SECTION_SIZE;
	}
}
#endif

/****************************************************************************
 * Name: mmu_l1_map_regions
 *
 * Description:
 *   Set multiple level 1 translation table entries in order to map a region
 *   array of memory.
 *
 * Input Parameters:
 *   mappings - Describes the array of mappings to be performed.
 *   count    - The number of mappings to be performed.
 *
 ****************************************************************************/

#ifndef CONFIG_ARCH_ROMPGTABLE
void mmu_l1_map_regions(const struct section_mapping_s *mappings,
                        size_t count)
{
	size_t i;

	for (i = 0; i < count; i++) {
		mmu_l1_map_region(&mappings[i]);
	}
}
#endif

/****************************************************************************
 * Name: mmu_l1_map_page
 *
 * Description:
 *   Set level 1 page entry in order to map a region
 *   array of memory.
 *
 * Input Parameters:
 *   mapping - Describes the mapping to be performed.
 *
 ****************************************************************************/

#ifndef CONFIG_ARCH_ROMPGTABLE
void mmu_l1_map_page(const struct section_mapping_s *mapping)
{
	uintptr_t virtaddr = mapping->virtbase;
	uintptr_t l2table = mapping->physbase;
	uint32_t i;

	for (i = 0; i < mapping->nsections; i++) {
		mmu_l1_setentry(l2table, virtaddr, mapping->mmuflags);

		/* Update the L2 page table address for the next L1 table entry. */

		virtaddr += SECTION_SIZE;
		l2table += 1024;
	}
}
#endif

/****************************************************************************
 * Name: mmu_l1_map_pages
 *
 * Description:
 *   Set multiple level 1 page entries in order to map a region
 *   array of memory.
 *
 * Input Parameters:
 *   mappings - Describes the mapping to be performed.
 *   count    - The number of mappings to be performed.
 *
 ****************************************************************************/

#ifndef CONFIG_ARCH_ROMPGTABLE
void mmu_l1_map_pages(const struct section_mapping_s *mappings,
                      size_t count)
{
	size_t i;

	for (i = 0; i < count; i++) {
		mmu_l1_map_page(&mappings[i]);
	}
}
#endif

/****************************************************************************
 * Name: mmu_l2_map_page
 *
 * Description:
 *   Set level 2 page entry in order to map a region
 *   array of memory.
 *
 * Input Parameters:
 *   mapping - Describes the mapping to be performed.
 *
 ****************************************************************************/

#ifndef CONFIG_ARCH_ROMPGTABLE
void mmu_l2_map_page(const struct page_mapping_s *mapping)
{
	uint32_t l2table = mapping->l2table;
	struct page_entry_s *entry;
	uint32_t paddr;
	uint32_t vaddr;
	uint32_t entry_cnt;
	uint32_t page_cnt;

	for (entry_cnt = 0; entry_cnt < mapping->entrynum; entry_cnt++) {
		entry = (struct page_entry_s *)&mapping->entry[entry_cnt];
		paddr = entry->physbase;
		vaddr = entry->virtbase;

		for (page_cnt = 0; page_cnt < entry->npages; page_cnt++) {
			mmu_l2_setentry(l2table, paddr, vaddr, entry->mmuflags);

			paddr += 4096;
			vaddr += 4096;

			if ((vaddr & 0x000ff000) == 0) {
				l2table += 1024;
			}
		}
	}
}
#endif

/****************************************************************************
 * Name: mmu_l2_map_pages
 *
 * Description:
 *   Set multiple level 2 page entries in order to map a region
 *   array of memory.
 *
 * Input Parameters:
 *   mappings - Describes the mapping to be performed.
 *   count    - The number of mappings to be performed.
 *
 ****************************************************************************/

#ifndef CONFIG_ARCH_ROMPGTABLE
void mmu_l2_map_pages(const struct page_mapping_s *mappings,
                      size_t count)
{
	size_t i;

	for (i = 0; i < count; i++) {
		mmu_l2_map_page(&mappings[i]);
	}
}
#endif

/****************************************************************************
 * Name: mmu_invalidate_region
 *
 * Description:
 *   Invalidate TLBs for a range of addresses (all 4KB aligned).
 *
 * Input Parameters:
 *   vaddr - The beginning of the region to invalidate.
 *   size  - The size of the region in bytes to be invalidated.
 *
 ****************************************************************************/

#ifndef CONFIG_ARCH_ROMPGTABLE
void mmu_invalidate_region(uintptr_t vstart, size_t size)
{
	uint32_t vaddr = vstart & 0xfffff000;
	uint32_t vend  = vstart + size;

	/* Loop, invalidating regions */

	while (vaddr < vend) {
		cp15_invalidate_tlb_bymva(vaddr);
		vaddr += 4096;
	}
}
#endif

#ifdef CONFIG_APP_BINARY_SEPARATION
/****************************************************************************
 * Private Functions
 ****************************************************************************/

static int l2_idx = 0;

static void mmu_set_flags(uint32_t *val, bool ro, bool exec, uint8_t isL1)
{
	if (isL1) {
		if (ro && exec) {
			*val |= MMU_APP_L1_ROX;
		} else if (ro) {
			*val |= MMU_APP_L1_RO;
		} else if (exec) {
			*val |= MMU_APP_L1_RWX;
		} else {
			*val |= MMU_APP_L1_RW;
		}
	} else {
		if (ro && exec) {
			*val |= MMU_APP_L2_ROX;
		} else if (ro) {
			*val |= MMU_APP_L2_RO;
		} else if (exec) {
			*val |= MMU_APP_L2_RWX;
		} else {
			*val |= MMU_APP_L2_RW;
		}
	}
}

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: mmu_get_os_l1_pgtbl
 *
 * Description:
 *   Returns the virtual address of the kernel L1 page table.
 *
 * Returned Value: Page table address
 ****************************************************************************/

uint32_t *mmu_get_os_l1_pgtbl(void)
{
	return (uint32_t *)PGTABLE_BASE_VADDR;
}

/****************************************************************************
 * Name: mmu_allocate_app_l1_pgtbl
 *
 * Description:
 *   Allocate space for L1 page table of application.
 *
 * Returned Value: L1 Page table address
 ****************************************************************************/

uint32_t *mmu_allocate_app_l1_pgtbl(int app_id)
{
	uint32_t *addr = (uint32_t *)(PGTABLE_BASE_VADDR + (app_id * L1_PGTBL_SIZE));
	l2_idx = 0;
	return addr;
}

/****************************************************************************
 * Name: mmu_allocate_app_l2_pgtbl
 *
 * Description:
 *   Allocate space for L2 page table of application.
 *
 * Returned Value: L2 Page table address
 ****************************************************************************/

uint32_t *mmu_allocate_app_l2_pgtbl(int app_id, int l2idx)
{
	/* Page table structure as follows:
	 *
	 * | Kernel L1 | App1 L1 | App2 L1 | Common L2 1 ... CONFIG_NUM_L2_PER_APP |
	 * | App1 L2 1 ... CONFIG_NUM_L2_PER_APP | App2 L2 1 ... CONFIG_NUM_L2_PER_APP |
	 */

	uint32_t *addr = (uint32_t *)(PGTABLE_BASE_VADDR + ((CONFIG_NUM_APPS + 1) * L1_PGTBL_SIZE) +
			(app_id * CONFIG_NUM_L2_PER_APP * L2_PGTBL_SIZE) + (l2idx * L2_PGTBL_SIZE));
	return addr;
}

/****************************************************************************
 * Name: mmu_clean_dcache_range
 *
 * Description:
 *   Clean [start, end) of the D-cache to the point of coherence.  The
 *   app-separation page tables are modified with plain C stores.  The
 *   L1 D-caches of the two cores are not coherent and the hardware page
 *   table walker of the other core does not see lines that are still
 *   dirty in this core's cache, so every page-table write must be
 *   pushed out of the D-cache before the other core is allowed to walk
 *   it.  This mirrors the cp15_clean_dcache_bymva() performed by
 *   mmu_l1_setentry()/mmu_l2_setentry() for the kernel page tables.
 *
 ****************************************************************************/

static void mmu_clean_dcache_range(uint32_t start, uint32_t end)
{
	uint32_t addr;

	start &= ~31;
	for (addr = start; addr < end; addr += 32) {
		cp15_clean_dcache_bymva(addr);
	}
}

/****************************************************************************
 * Name: mmu_update_app_l1_pgtbl_ospgtbl
 *
 * Description:
 *   Copy kernel L1 page table to app page table.
 ****************************************************************************/

void mmu_update_app_l1_pgtbl_ospgtbl(uint32_t *app_l1_pgtbl)
{
	uint32_t *os_l1_pgtbl = (uint32_t *)PGTABLE_BASE_VADDR;

	memcpy((void *)app_l1_pgtbl, (void *)os_l1_pgtbl, L1_PGTBL_SIZE);

	/* Push the copied L1 table out of this core's D-cache before the
	 * other core switches to it.
	 */

	mmu_clean_dcache_range((uint32_t)app_l1_pgtbl,
			       (uint32_t)app_l1_pgtbl + L1_PGTBL_SIZE);
}

/****************************************************************************
 * Name: mmu_tlbflush_ipi
 *
 * Description:
 *   SMP-call handler that invalidates the TLB on the calling CPU.  Used to
 *   purge stale global TLB entries on other CPUs after the shared page
 *   tables have been modified.
 *
 * Input Parameters:
 *   arg - unused
 *
 * Returned Value:
 *   OK
 *
 ****************************************************************************/

#ifdef CONFIG_SMP
static int mmu_tlbflush_ipi(FAR void *arg)
{
	cp15_invalidate_tlbs();
	return 0;
}

/****************************************************************************
 * Name: mmu_invalidate_tlbs_all
 *
 * Description:
 *   Invalidate the TLB on every CPU.  cp15_invalidate_tlbs() is local to
 *   the executing CPU, so flushing only the mapping CPU leaves stale
 *   entries on the others (e.g. the boot-time XN entries for the flash
 *   window, which then cause permission aborts the first time the new
 *   mapping is fetched there).
 *
 *   Must only be called from task context with interrupts enabled after
 *   the secondary CPUs are up (i.e. from the binary load/unload paths).
 *
 * Input Parameters:
 *   None
 *
 * Returned Value:
 *   None
 *
 ****************************************************************************/

static void mmu_invalidate_tlbs_all(void)
{
	int me = (int)this_cpu();
	int cpu;

	/* Flush the local TLB first */

	cp15_invalidate_tlbs();

	/* Then flush the TLB of every other CPU */

	for (cpu = 0; cpu < CONFIG_SMP_NCPUS; cpu++) {
		if (cpu != me) {
			nxsched_smp_call((cpu_set_t)(1 << cpu), mmu_tlbflush_ipi, NULL);
		}
	}
}
#else
#define mmu_invalidate_tlbs_all() cp15_invalidate_tlbs()
#endif


/****************************************************************************
 * Name: mmu_clear_app_pgtbl
 *
 * Description:
 *   Clear the app page tables. If required reset the entries in the
 *   L1 page table.
 ****************************************************************************/

void mmu_clear_app_pgtbl(uint32_t app_id)
{
	uint32_t *addr;

	/* Clear L2 page tables */

	addr = (uint32_t *)(PGTABLE_BASE_VADDR + ((CONFIG_NUM_APPS + 1) * L1_PGTBL_SIZE) + (app_id * CONFIG_NUM_L2_PER_APP * L2_PGTBL_SIZE));

	memset(addr, 0, CONFIG_NUM_L2_PER_APP * L2_PGTBL_SIZE);

	mmu_clean_dcache_range((uint32_t)addr,
			       (uint32_t)addr + CONFIG_NUM_L2_PER_APP * L2_PGTBL_SIZE);

	if (app_id == 0) {
		/* Reset the L2 page entries in L1 page table */

		addr = (uint32_t *)PGTABLE_BASE_VADDR;
		for (int i = 0; i < L1_PGTBL_NENTRIES; i++) {
			if ((addr[i] & PMD_TYPE_MASK) == PMD_TYPE_PTE) {
				addr[i] = addr[i - 1] & PMD_SECT_PADDR_MASK;
				addr[i] += SECTION_SIZE;
				addr[i] |= MMU_MEMFLAGS;
			}
		}
	} else {
		/* Clear L1 page table */

		addr = (uint32_t *)(PGTABLE_BASE_VADDR + (app_id * L1_PGTBL_SIZE));
		memset(addr, 0, L1_PGTBL_SIZE);
	}

	/* Push the cleared / re-written L1 descriptors to the point of
	 * coherence before any core re-walks them.
	 */

	if (app_id == 0) {
		mmu_clean_dcache_range((uint32_t)(PGTABLE_BASE_VADDR),
				       (uint32_t)(PGTABLE_BASE_VADDR) + L1_PGTBL_SIZE);
	} else {
		mmu_clean_dcache_range((uint32_t)(PGTABLE_BASE_VADDR) + app_id * L1_PGTBL_SIZE,
				       (uint32_t)(PGTABLE_BASE_VADDR) + (app_id + 1) * L1_PGTBL_SIZE);
	}

	cp15_wrttb((uint32_t)(mmu_get_os_l1_pgtbl()) | TTBR0_RGN_WBWA | TTBR0_IRGN0);
	mmu_invalidate_tlbs_all();
}

/****************************************************************************
 * Name: mmu_map_app_region
 *
 * Description:
 *   Create page tables for the given section of app and update them with
 *   the access permissions as mentioned in the input parameters.
 *
 *   app_id:	Id of the app being updated.
 *   l1_pgtbl:	Pointer to the L1 page table allocated for the app.
 *   start:	Start address of memory region to be mapped.
 *   size:	Size of the memory region to be mapped.
 *   ro:		Whether this region is read-only?
 *   exec:	Whether this region has execute permission?
 ****************************************************************************/

void mmu_map_app_region(int app_id, uint32_t *l1_pgtbl, uint32_t start, uint32_t size, bool ro, bool exec)
{
	uint32_t idx;
	uint32_t val;
	uint32_t end = start + size;

	/* Run a loop until the entire region is mapped. */

	while (start < end) {
		/* Check if this address can be mapped to a section. */

		if (!(start & SECTION_MASK) && size >= SECTION_SIZE) {
			/* Yes. Update the section entry in the L1 page table. */

			idx = start >> 20;
			val = start & PMD_PTE_PADDR_MASK;
			mmu_set_flags(&val, ro, exec, true);
			l1_pgtbl[idx] = val;
			mmu_clean_dcache_range((uint32_t)&l1_pgtbl[idx],
					       (uint32_t)&l1_pgtbl[idx] + 4);

			start += SECTION_SIZE;
			size -= SECTION_SIZE;
		} else {
			/* Check if this address can be mapped to a small page. */

			idx = (start & 0xfff00000) >> 20;
			uint32_t *l2_pgtbl = (uint32_t *)(l1_pgtbl[idx] & PMD_PTE_PADDR_MASK);

			if ((l1_pgtbl[idx] & PMD_TYPE_MASK) != PMD_TYPE_PTE) {
				/* Allocate L2 page table for app. */

				l2_pgtbl = mmu_allocate_app_l2_pgtbl(app_id, l2_idx++);

				/* Fill the newly allocated l2 page table with default
				 * kernel page entries */

				uint32_t l2_start = start & PMD_SECT_PADDR_MASK;
				for (int i = 0; i < L2_PGTBL_NENTRIES; i++) {
					l2_pgtbl[i] = l2_start | MMU_L2_MEMFLAGS;
					l2_start += SMALL_PAGE_SIZE;
				}

				/* The whole default-filled L2 table must reach the point of
				 * coherence before the entry below exposes it to a walk.
				 */

				mmu_clean_dcache_range((uint32_t)l2_pgtbl,
					       (uint32_t)l2_pgtbl + L2_PGTBL_SIZE);

				/* Update L2 page table address in L1 page table. */

				val = (uint32_t)l2_pgtbl & PMD_PTE_PADDR_MASK;
				val |= MMU_L1_PGTABFLAGS;
				l1_pgtbl[idx] = val;
				mmu_clean_dcache_range((uint32_t)&l1_pgtbl[idx],
					       (uint32_t)&l1_pgtbl[idx] + 4);
			}

			/* Update the L2 page table entry. */

			idx = (start & 0x000ff000) >> 12;
			val = start & PTE_SMALL_PADDR_MASK;
			mmu_set_flags(&val, ro, exec, false);
			l2_pgtbl[idx] = val;
			mmu_clean_dcache_range((uint32_t)&l2_pgtbl[idx],
					       (uint32_t)&l2_pgtbl[idx] + 4);

			start += SMALL_PAGE_SIZE;
			size -= SMALL_PAGE_SIZE;
		}
	}

	mmu_invalidate_tlbs_all();
}
#endif /* CONFIG_APP_BINARY_SEPARATION */
