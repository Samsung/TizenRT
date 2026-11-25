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

#ifndef __INCLUDE_TINYARA_MMINFO_H
#define __INCLUDE_TINYARA_MMINFO_H

/****************************************************************************
 * Included Files
 ****************************************************************************/
#include <tinyara/config.h>
#if defined(CONFIG_DEBUG_MM_HEAPINFO) && defined(CONFIG_APP_BINARY_SEPARATION)
#include <tinyara/binary_manager.h>
#endif
/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/
#define MMINFO_DRVPATH     "/dev/mminfo"

#if defined(CONFIG_DEBUG_MM_HEAPINFO)
/* Heap info parse modes (heapinfo_option_s.mode) */

#define HEAPINFO_SIMPLE             1
#define HEAPINFO_DETAIL_ALL         2
#define HEAPINFO_DETAIL_PID         3
#define HEAPINFO_DETAIL_FREE        4
#define HEAPINFO_DETAIL_SPECIFIC_HEAP 5
#define HEAPINFO_INIT_PEAK          6
#define HEAPINFO_DUMP_HEAP          7
#define HEAPINFO_PID_ALL           (-1)

/* Heap types (heapinfo_option_s.heap_type) */

#define HEAPINFO_HEAP_TYPE_KERNEL   1
#ifdef CONFIG_APP_BINARY_SEPARATION
#define HEAPINFO_HEAP_TYPE_BINARY   2
#endif

struct heapinfo_option_s {
	int heap_type;
	int mode;
	int pid;
#ifdef CONFIG_APP_BINARY_SEPARATION
	char app_name[BIN_NAME_MAX];
#endif
};
typedef struct heapinfo_option_s heapinfo_option_t;
#endif

void mminfo_register(void);

#ifdef __cplusplus
#define EXTERN extern "C"
extern "C" {
#else
#define EXTERN extern
#endif

#undef EXTERN
#ifdef __cplusplus
}
#endif

#endif /* __INCLUDE_TINYARA_MMINFO_H */
