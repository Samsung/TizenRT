/****************************************************************************
 *
 * Copyright 2019 Samsung Electronics All Rights Reserved.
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
 * Included Files
 ****************************************************************************/

#include <tinyara/config.h>

#include <string.h>
#include <debug.h>
#include <errno.h>
#if defined(CONFIG_BINARY_MANAGER) && !defined(CONFIG_DISABLE_SIGNALS)
#include <signal.h>
#endif

#include <tinyara/kmalloc.h>
#include <tinyara/sched.h>
#include <tinyara/binfmt/binfmt.h>
#include <tinyara/binary_manager.h>

#ifdef CONFIG_SAVE_BIN_SECTION_ADDR
#include "libelf/libelf.h"
#endif

#include "binfmt.h"
#include "binfmt_arch_apis.h"
#include "binary_manager/binary_manager_internal.h"

#ifdef CONFIG_BINFMT_ENABLE

#include <tinyara/mm/mm.h>

#ifdef CONFIG_SUPPORT_COMMON_BINARY
struct binary_s *g_lib_binp;
uint32_t *g_umm_app_id;
#endif

#if defined(CONFIG_APP_BINARY_SEPARATION) && defined(CONFIG_BUILD_PROTECTED) && \
	defined(CONFIG_BINARY_MANAGER) && defined(CONFIG_SUPPORT_COMMON_BINARY)
/****************************************************************************
 * Name: binfmt_default_uheap
 *
 * Description:
 *   Heap to attach to EL0 tasks that are spawned by kernel tasks (which
 *   have no binary heap of their own): the common binary's heap, the
 *   first user binary loaded.  Its memory is PL0-accessible, so stacks
 *   and libc allocations taken from it remain usable at EL0.
 *
 ****************************************************************************/

extern struct binary_s *g_lib_binp;

FAR void *binfmt_default_uheap(void)
{
	return (g_lib_binp != NULL) ? (FAR void *)g_lib_binp->uheap : NULL;
}
#endif

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: load_binary
 *
 * Description:
 *   This is a convenience function that wraps load_module and exec_module into
 *   one call.  If CONFIG_BINFMT_LOADABLE is defined, this function will
 *   schedule to unload the module when task exits.
 *
 * Input Parameters:
 *   filename  - The path to the program to be executed. If
 *               CONFIG_LIB_ENVPATH is defined in the configuration, then
 *               this may be a relative path from the current working
 *               directory. Otherwise, path must be the absolute path to the
 *               program.
 *
 *   load_attr - This structure contains the information that the binary
 *               to be loaded. load_attr will be NULL while loading a library.
 *
 * Returned Value:
 *   This is an end-user function, so it follows the normal convention:
 *   It returns the PID of the exec'ed module.  On failure, it returns
 *   -1 (ERROR) and sets errno appropriately.
 *
 ****************************************************************************/
#ifdef CONFIG_BINARY_MANAGER
int load_binary(int binary_idx, FAR const char *filename, load_attr_t *load_attr)
{
	FAR struct binary_s *bin = NULL;
	int pid;
	int errcode;
	int ret;

	/* Sanity check */
	if (!load_attr) {
		berr("ERROR: Invalid load_attr\n");
		errcode = -EINVAL;
		goto errout;
	} else if (load_attr->bin_size <= 0) {
		berr("ERROR: Invalid file length!\n");
		errcode = -EINVAL;
		goto errout;
	}

#ifdef CONFIG_OPTIMIZE_APP_RELOAD_TIME
	bin = load_attr->binp;

	/* If we find a non-null value for bin, it means that
	 * we are in a reload scenario.
	 */
	if (bin) {
		if (!bin->data_backup) {
			errcode = -EINVAL;
			berr("ERROR: Failed to find copy of data section from previous load\n");
			goto errout_with_bin;
		}

		memcpy((void *)bin->sections[BIN_DATA], (const void *)bin->data_backup, bin->sizes[BIN_DATA]);
		memset((void *)bin->sections[BIN_BSS], 0, bin->sizes[BIN_BSS]);
		bin->reload = false;
	} else {
#endif

		/* Allocate the load information */

		bin = (FAR struct binary_s *)kmm_zalloc(sizeof(struct binary_s));
		if (!bin) {
			berr("ERROR: Failed to allocate binary_s\n");
			errcode = -ENOMEM;
			goto errout_with_bin;
		}

		/* Initialize the binary structure */

		bin->filename = filename;

		if (load_attr) {
#ifdef CONFIG_SUPPORT_COMMON_BINARY
			if (binary_idx == BM_CMNLIB_IDX) {
				bin->islibrary = true;
				bin->filelen = load_attr->bin_size;
				bin->offset = load_attr->offset;
				bin->bin_ver = load_attr->bin_ver;
#ifdef CONFIG_HAVE_CXX
				bin->run_library_ctors = true;
#endif
				g_lib_binp = bin;
			} else
#endif
			{
				bin->exports = NULL;
				bin->nexports = 0;
				bin->filelen = load_attr->bin_size;
				bin->offset = load_attr->offset;
				bin->stacksize = load_attr->stack_size;
				bin->priority = load_attr->priority;
				bin->binary_idx = binary_idx;
				bin->bin_ver = load_attr->bin_ver;
#ifdef CONFIG_OPTIMIZE_APP_RELOAD_TIME
				strncpy(bin->bin_name, load_attr->bin_name, BIN_NAME_MAX);
#else
				bin->bin_name = load_attr->bin_name;
#endif
				bin->ramsize = load_attr->ram_size;
			}
		}

		/* Load the module into memory */
		ret = load_module(bin);
		if (ret < 0) {
			errcode = ret;
			berr("ERROR: Failed to load program '%s': %d\n", filename, errcode);
			goto errout_with_bin;
		}

#ifdef CONFIG_OPTIMIZE_APP_RELOAD_TIME
		if (!bin->data_backup) {
			errcode = -EINVAL;
			berr("ERROR: data section backup address not initialized\n");
			goto errout_with_bin;
		}

		memcpy((void *)bin->data_backup, (const void *)bin->sections[BIN_DATA], bin->sizes[BIN_DATA]);
	}
#endif

	/* Print Binary section address & size details */

	binfo("[%s] text    start addr =  0x%x  size = %u\n", bin->bin_name, bin->sections[BIN_TEXT], bin->sizes[BIN_TEXT]);
#ifdef CONFIG_OPTIMIZE_APP_RELOAD_TIME
	binfo("[%s] rodata  start addr =  0x%x  size = %u\n", bin->bin_name, bin->sections[BIN_RO], bin->sizes[BIN_RO]);
#endif
	binfo("[%s] data    start addr =  0x%x  size = %u\n", bin->bin_name, bin->sections[BIN_DATA], bin->sizes[BIN_DATA]);
	binfo("[%s] bss     start addr =  0x%x  size = %u\n", bin->bin_name, bin->sections[BIN_BSS], bin->sizes[BIN_BSS]);

	elf_save_bin_section_addr(bin);
	binfmt_arch_init_mem_protect(bin);

#ifdef CONFIG_SUPPORT_COMMON_BINARY
	if (bin->islibrary) {
		g_umm_app_id = (uint32_t *)(bin->sections[BIN_DATA] + 4);

		/* Publish the userspace_s header of the common binary (located
		 * right after the reserved LONG(0) word at the start of its
		 * .text) so that the kernel can route new user tasks through
		 * the user-side task_startup wrapper (see SYS_task_start in
		 * arm_syscall.c). */

		g_lib_userspace =
		  (FAR const struct userspace_s *)(uintptr_t)(bin->sections[BIN_TEXT] + 4);

		/* Initialize the common binary's own heap (TD-INIT-06).  The
		 * common library never goes through exec_module(), so the heap
		 * object must be placed at the start of the BIN_HEAP section
		 * and its pointer stored in the first word of the binary's
		 * .data (the .us_heap slot = the user libc's g_mmheap).
		 * Without this the first user-mode malloc() dereferences a
		 * NULL heap pointer. */

		if (bin->sections[BIN_HEAP] != 0) {
			struct mm_heap_config_s heapcfg;

			memset(&heapcfg, 0, sizeof(heapcfg));
			heapcfg.name  = BM_CMNLIB_NAME;
			heapcfg.start =
			  (FAR void *)(uintptr_t)bin->sections[BIN_HEAP];
			heapcfg.size  = bin->sizes[BIN_HEAP];

			bin->uheap = mm_initialize_heap(&heapcfg);
			if (bin->uheap == NULL) {
				berr("ERROR: Failed to init common heap\n");
				errcode = -ENOMEM;
				goto errout_with_bin;
			}

			*(FAR uint32_t *)(bin->sections[BIN_DATA]) =
			  (uint32_t)(uintptr_t)bin->uheap;

			/* Register with the app-heap registry under the common
			 * binary name so 'heapinfo -a' can dump it (legacy
			 * mm_add_app_heap_list() contract). */

			mm_add_app_heap_list(bin->uheap, (FAR char *)BM_CMNLIB_NAME);
		}

		/* Update binary table */
		BIN_STATE(binary_idx) = BINARY_RUNNING;
		BIN_LOADVER(binary_idx) = bin->bin_ver;
		BIN_LOADINFO(binary_idx) = bin;
		return OK;
	}
	/* If we support common binary, then we need to place a pointer to the app's heap object
	 * into the heap table which is present at the start of the common library data section
	 */
	uint32_t *heap_table = (uint32_t *)(g_lib_binp->sections[BIN_DATA] + 8);
	heap_table[binary_idx] = bin->sections[BIN_HEAP];
#endif

	/* Start the module */
	pid = exec_module(bin);
	if (pid < 0) {
		errcode = pid;
		berr("ERROR: Failed to execute program '%s': %d\n", filename, errcode);
		elf_delete_bin_section_addr(bin->binary_idx);
		goto errout_with_unload;
	}

	return pid;

errout_with_unload:
	(void)unload_module(bin);
errout_with_bin:
	kmm_free(bin);
#ifdef CONFIG_SUPPORT_COMMON_BINARY
	g_lib_binp = NULL;
#endif
errout:
	set_errno(errcode);
	return ERROR;

}
#endif							/* CONFIG_BINARY_MANAGER */
#endif							/* CONFIG_BINFMT_ENABLE */
