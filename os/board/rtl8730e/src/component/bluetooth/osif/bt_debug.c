/*
 * Copyright (c) 2025 Realtek Corporation
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdio.h>
#include <string.h>
#include <basic_types.h>
#include "ameba.h"
#include <bt_debug.h>

#define _LE_TO_U32(_a)                                  \
        (((uint32_t)(*((uint8_t *)(_a) + 0)) << 0)  |   \
         ((uint32_t)(*((uint8_t *)(_a) + 1)) << 8)  |   \
         ((uint32_t)(*((uint8_t *)(_a) + 2)) << 16) |   \
         ((uint32_t)(*((uint8_t *)(_a) + 3)) << 24))

#define _LE_TO_U16(_a)                                  \
        (((uint16_t)(*((uint8_t *)(_a) + 0)) << 0)  |   \
         ((uint16_t)(*((uint8_t *)(_a) + 1)) << 8))

uint32_t hci_cfg_sw_val = 0xFF;    /* Open BT trace log & FW log use 0xDD
                                      Open BT trace log only use 0xDF
                                      Open BT FW log only use 0xFD */

#if defined(BT_LOG_USE_MUTEX) && BT_LOG_USE_MUTEX
void *bt_log_mtx = NULL;
#endif

void rtk_bt_log_init(void)
{
#if defined(BT_LOG_USE_MUTEX) && BT_LOG_USE_MUTEX
	if (bt_log_mtx == NULL) {
		osif_mutex_create(&bt_log_mtx);
	}
#endif
}

void rtk_bt_log_deinit(void)
{
#if defined(BT_LOG_USE_MUTEX) && BT_LOG_USE_MUTEX
	if (bt_log_mtx) {
		osif_mutex_delete(bt_log_mtx);
		bt_log_mtx = NULL;
	}
#endif
}

#ifndef CONFIG_PLATFORM_TIZENRT_OS
void rtk_bt_log_dump(uint8_t unit, const char *str, void *buf, uint16_t len)
{
	int i = 0;
	int num = 16 / unit;

	if (!buf || !len) {
		return;
	}

	BT_LOG_MUTEX_TAKE
	RTK_LOGS(NOTAG, RTK_LOG_ALWAYS, str);
	for (i = 0; i < len; i++) {
		if (unit == 4) {
			RTK_LOGS(NOTAG, RTK_LOG_ALWAYS, "%08x ", _LE_TO_U32((uint8_t *)buf + i * 4)); /* *(buf + i) may crash at AmebaLite when (buf + i) isn't aligned with 4.*/
		} else if (unit == 2) {
			RTK_LOGS(NOTAG, RTK_LOG_ALWAYS, "%04x ", _LE_TO_U16((uint8_t *)buf + i * 2));
		} else {
			RTK_LOGS(NOTAG, RTK_LOG_ALWAYS, "%02x ", *((uint8_t *)buf + i));
		}
		if ((i + 1) % num == 0 || (i + 1) == len) {
			RTK_LOGS(NOTAG, RTK_LOG_ALWAYS, "\r\n");
		}
	}
	BT_LOG_MUTEX_GIVE
}

void rtk_bt_log_dumphex(const char *str, void *buf, uint16_t len, bool reverse)
{
	int i = 0;

	if (!buf || !len) {
		return;
	}

	BT_LOG_MUTEX_TAKE
	RTK_LOGS(NOTAG, RTK_LOG_ALWAYS, str);
	for (i = 0; i < len; i++) {
		if (reverse) {
			RTK_LOGS(NOTAG, RTK_LOG_ALWAYS, "%02x", *((uint8_t *)(buf) + len - 1 - i));
		} else {
			RTK_LOGS(NOTAG, RTK_LOG_ALWAYS, "%02x", *((uint8_t *)(buf) + i));
		}
	}
	RTK_LOGS(NOTAG, RTK_LOG_ALWAYS, "\r\n");
	BT_LOG_MUTEX_GIVE
}
#endif //#ifndef CONFIG_PLATFORM_TIZENRT_OS

void rtk_bt_fw_log_open(void)
{
#if !(defined(CONFIG_AMEBAPRO3) && CONFIG_AMEBAPRO3) \
    && !(defined(CONFIG_AMEBAD) && CONFIG_AMEBAD)
	LOGUART_Relay_InitTypeDef LOGUART_Relay_InitStruct;

	LOGUART_WaitTxComplete();
	LOGUART_AGGSetTimeOut(LOGUART_DEV, 120);
	LOGUART_AGGSetThreshold(LOGUART_DEV, LOGUART_AGG_THRESHOLD_LEVEL_4BYTES);

	LOGUART_AGGCmd(LOGUART_DEV, ENABLE);
	LOGUART_AGGPathCmd(LOGUART_DEV, LOGUART_PATH_INDEX_5, ENABLE);

	LOGUART_Relay_StructInit(&LOGUART_Relay_InitStruct);
	LOGUART_Relay_ClearRxFifo(LOGUART_DEV);
	LOGUART_Relay_SetFormat(LOGUART_DEV, &LOGUART_Relay_InitStruct);
	LOGUART_Relay_SetBaud(LOGUART_DEV, 500000);    //If capture FW log before patch download, please change baudrate to 115200.
	LOGUART_Relay_RxCmd(LOGUART_DEV, ENABLE);
#endif
}

void rtk_bt_fw_log_close(void)
{
#if !(defined(CONFIG_AMEBAPRO3) && CONFIG_AMEBAPRO3) \
    && !(defined(CONFIG_AMEBAD) && CONFIG_AMEBAD)
	LOGUART_Relay_RxCmd(LOGUART_DEV, DISABLE);
	LOGUART_WaitTxComplete();
	LOGUART_AGGPathCmd(LOGUART_DEV, LOGUART_PATH_INDEX_5, DISABLE);
#endif
}

void rtk_bt_trace_log_open(void)
{
#if !(defined(CONFIG_AMEBAD) && CONFIG_AMEBAD)
	LOGUART_AGGCmd(LOGUART_DEV, ENABLE);
	LOGUART_AGGPathCmd(LOGUART_DEV, LOGUART_PATH_INDEX_3, ENABLE);
#endif
}

void rtk_bt_trace_log_close(void)
{
#if !(defined(CONFIG_AMEBAD) && CONFIG_AMEBAD)
	LOGUART_WaitTxComplete();
	LOGUART_AGGPathCmd(LOGUART_DEV, LOGUART_PATH_INDEX_3, DISABLE);
#endif
}

#ifdef CONFIG_PLATFORM_TIZENRT_OS
static uint8_t bt_log_level = BT_LOG_LEVEL_ERROR;
void rtk_tizenrt_bt_log_level(uint8_t level)
{
	bt_log_level = level;
}

void rtk_tizenrt_bt_print(uint8_t level, const char *fmt, ...)
{
	if (level <= bt_log_level) {
		u8 tmp_buffer[256];
		va_list arglist;
		int n;

		va_start(arglist, fmt);
		n = vsnprintf((char *)tmp_buffer, sizeof(tmp_buffer), fmt, arglist);
		va_end(arglist);

		if (n >= (int)sizeof(tmp_buffer)) {
			/* Cut message: keep a line ending so the next log does not join this line. */
			memcpy(tmp_buffer + sizeof(tmp_buffer) - 3, "\r\n", 3);
		}

		if (osif_task_context_check()) {
			dbg_noarg("%s", tmp_buffer);
		} else {
			lldbg_noarg("%s", tmp_buffer);
		}
	}
}

/* One print call per row rather than per byte, so other logs are less likely to split a row. */
static void rtk_tizenrt_bt_dump_rows(uint8_t level, uint8_t unit, int num, bool show_addr, const char *str, void *buf, uint16_t len)
{
	char line[64];	/* widest row: 16 x "xx " */
	int pos = 0;

	if (level > bt_log_level || !buf || !len) {
		return;
	}

	for (int i = 0; i < len; i++) {
		uint8_t *p = (uint8_t *)buf + i * unit;

		if (show_addr && pos == 0) {
			pos = snprintf(line, sizeof(line), "[%08x] ", (unsigned int)(uintptr_t)p);
		}
		if (unit == 4) {
			pos += snprintf(line + pos, sizeof(line) - pos, "%08x ", (unsigned int)_LE_TO_U32(p));
		} else if (unit == 2) {
			pos += snprintf(line + pos, sizeof(line) - pos, "%04x ", _LE_TO_U16(p));
		} else {
			pos += snprintf(line + pos, sizeof(line) - pos, "%02x ", *p);
		}
		if ((i + 1) % num == 0 || (i + 1) == len) {
			bool first = i < num;

			rtk_tizenrt_bt_print(level, "%s%s%s\r\n", first ? str : "", first && show_addr ? "\r\n" : "", line);
			pos = 0;
		}
	}
}

void rtk_bt_log_dump(uint8_t unit, const char *str, void *buf, uint16_t len)
{
	rtk_tizenrt_bt_dump_rows(BT_LOG_LEVEL_ALWAYS, unit, 16 / unit, false, str, buf, len);
}

void rtk_tizenrt_bt_dumpd(const char *str, void *buf, uint16_t len)
{
	rtk_tizenrt_bt_dump_rows(BT_LOG_LEVEL_DEBUG, 1, 8, true, str, buf, len);
}

void rtk_bt_log_dumphex(const char *str, void *buf, uint16_t len, bool reverse)
{
	char line[65];	/* 32 bytes per print call */
	int pos = 0;

	if (!buf || !len) {
		return;
	}

	for (int i = 0; i < len; i++) {
		pos += snprintf(line + pos, sizeof(line) - pos, "%02x", *((uint8_t *)buf + (reverse ? len - 1 - i : i)));
		if ((i + 1) % 32 == 0 || (i + 1) == len) {
			BT_LOGD("%s%s%s", i < 32 ? str : "", line, (i + 1) == len ? "\r\n" : "");
			pos = 0;
		}
	}
}
#endif //#ifdef CONFIG_PLATFORM_TIZENRT_OS
