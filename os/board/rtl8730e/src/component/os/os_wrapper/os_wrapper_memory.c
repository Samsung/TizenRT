/*
 * Copyright (c) 2024 Realtek Semiconductor Corp.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <string.h>
#include "ameba.h"
#include "os_wrapper.h"

/* For Smart, need to align malloc to 64bytes (cache line size of AP) for cache operations */
#define ALIGN 64
#define ALIGN_MASK 0x003f

void *rtos_mem_malloc(uint32_t size)
{
	size = (size + ALIGN_MASK) & ~ALIGN_MASK;

	void *pbuf = kmm_memalign(ALIGN, size);
#ifdef CONFIG_DEBUG_MM_HEAPINFO
	if (pbuf) {
		DEBUG_SET_CALLER_ADDR(pbuf);
	}
#endif
	return pbuf;
}

void *rtos_mem_zmalloc(uint32_t size)
{
	size = (size + ALIGN_MASK) & ~ALIGN_MASK;

	void *pbuf = kmm_memalign(ALIGN, size);
	if (pbuf) {
		memset(pbuf, 0, size);
#ifdef CONFIG_DEBUG_MM_HEAPINFO
		DEBUG_SET_CALLER_ADDR(pbuf);
#endif
	}
	return pbuf;
}

void *rtos_mem_calloc(uint32_t elementNum, uint32_t elementSize)
{
	uint32_t size;

	if (__builtin_mul_overflow(elementNum, elementSize, &size)) {
		return NULL;
	}

	void *pbuf = rtos_mem_zmalloc(size);
#ifdef CONFIG_DEBUG_MM_HEAPINFO
	if (pbuf) {
		DEBUG_SET_CALLER_ADDR(pbuf);
	}
#endif
	return pbuf;
}

void *rtos_mem_realloc(void *pbuf, uint32_t size)
{
	if (pbuf == NULL) {
		return rtos_mem_malloc(size);
	}

	if (size == 0) {
		rtos_mem_free(pbuf);
		return NULL;
	}

	void *pnew = rtos_mem_malloc(size);
	if (pnew) {
		/* kmm_realloc may not cache line align. Allocate and copy. node->size includes header, so it bounds the old payload. */
		struct mm_allocnode_s *node = (struct mm_allocnode_s *)((char *)pbuf - SIZEOF_MM_ALLOCNODE);
		memcpy(pnew, pbuf, MIN(node->size - SIZEOF_MM_ALLOCNODE, size));
		rtos_mem_free(pbuf);
#ifdef CONFIG_DEBUG_MM_HEAPINFO
		DEBUG_SET_CALLER_ADDR(pnew);
#endif
	}
	return pnew;
}

void rtos_mem_free(void *pbuf)
{
	kmm_free(pbuf);
}

uint32_t rtos_mem_get_free_heap_size(void)
{
	struct mallinfo heap_info;
#ifdef CONFIG_CAN_PASS_STRUCTS
	/* Check kernel heap */
	heap_info = kmm_mallinfo();
#else
	(void)kmm_mallinfo(&heap_info);
#endif
	return heap_info.fordblks;
}

uint32_t rtos_mem_get_minimum_ever_free_heap_size(void)
{
	/* TIZEN_RT_NOT_REQUIRED */
	dbg("%s not implemented\n", __FUNCTION__);
	return 0;
}