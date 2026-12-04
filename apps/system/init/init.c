/****************************************************************************
 *
 * Copyright 2016 Samsung Electronics All Rights Reserved.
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
#include <stdio.h>
#include <tinyara/config.h>
#if defined(CONFIG_BUILTIN_APPS) && defined(CONFIG_USER_ENTRYPOINT)
#include <sched.h>
#include <string.h>
#endif
#ifdef CONFIG_SCHED_USRWORK
#include <tinyara/wqueue.h>
#endif
#ifdef CONFIG_TASH
#include <apps/shell/tash.h>
#include <apps/system/utils.h>
#endif
#ifdef CONFIG_BUILTIN_APPS
#include <apps/builtin.h>
#endif
#ifdef CONFIG_SYSTEM_INFORMATION
#include <apps/system/sysinfo.h>
#endif
#ifdef CONFIG_MEDIA
#include <media/media_init.h>
#endif
#ifdef CONFIG_WIFI_MANAGER
#include <tinyara/wifi/wifi_manager.h>
#endif
#ifdef CONFIG_BLE_MANAGER
#include <tinyara/ble/ble_handler.h>
#endif
#ifdef CONFIG_PREFERENCE
#include <tinyara/preference.h>
#endif
#if defined(CONFIG_HAVE_CXXINITIALIZE) && CONFIG_LIBC_MAX_EXITFUNS > 0
#include <semaphore.h>
#include <errno.h>
#endif
#ifdef CONFIG_LIBCXX_EXCEPTION
extern void register_cxx_terminate_handler(void);
#endif

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/

/* In the protected build (only) we also need to start the user work queue */

#if !defined(CONFIG_BUILD_PROTECTED)
#undef CONFIG_SCHED_USRWORK
#endif

#ifdef CONFIG_ENABLE_IOTJS
extern void iotjs_register_cmds(void);
#endif

/****************************************************************************
 * Private Functions
 ****************************************************************************/
#ifdef CONFIG_TASH
static void tash_register_cmds(void)
{
#if defined(CONFIG_SYSTEM_CMDS)
	system_register_utilcmds();
#endif

#ifdef CONFIG_FS_CMDS
	fs_register_utilcmds();
#endif

#ifdef CONFIG_NET_CMDS
	net_register_utilcmds();
	net_register_appcmds();
#endif

#ifdef CONFIG_BUILTIN_APPS
	register_examples_cmds();
#endif

#ifdef CONFIG_ENABLE_IOTJS
	iotjs_register_cmds();
#endif

#ifdef CONFIG_SECURITY_LEVEL_CMDS
	security_level_register_utilcmds();
#endif
}
#endif							/* CONFIG_TASH */

#if defined(CONFIG_BUILTIN_APPS) && defined(CONFIG_USER_ENTRYPOINT)
/****************************************************************************
 * Name: start_user_entrypoint
 *
 * Description:
 *   Generic boot-application selector (the replacement for the legacy
 *   TizenRT 4.0 CONFIG_ENTRY_xxxx entry-point choice in this port).  It
 *   launches the builtin application named by CONFIG_USER_ENTRYPOINT --
 *   either by its TASH command name ("hello") or by its entry function
 *   name ("hello_main") -- as an asynchronous task, with the priority and
 *   the stack size registered in the builtin table.
 *
 ****************************************************************************/

static void start_user_entrypoint(void)
{
	const builtin_info_t *b;

	for (b = builtin_list; b->name != NULL; b++) {
		size_t len = strlen(b->name);

		if ((strcmp(CONFIG_USER_ENTRYPOINT, b->name) == 0) ||
			(strncmp(CONFIG_USER_ENTRYPOINT, b->name, len) == 0 &&
			 strcmp(CONFIG_USER_ENTRYPOINT + len, "_main") == 0)) {
			char *app_argv[] = { NULL };
			int ret;

			ret = task_create(b->name, b->priority, b->stacksize,
			                  (main_t)b->entry, app_argv);
			if (ret < 0) {
				printf("init: failed to start '%s' at boot\n", b->name);
			}
			return;
		}
	}

	printf("init: USER_ENTRYPOINT '%s' is not a builtin app\n",
	       CONFIG_USER_ENTRYPOINT);
}
#endif

/****************************************************************************
 * Public Functions
 ****************************************************************************/

#ifdef CONFIG_BUILD_KERNEL
int main(int argc, FAR char *argv[])
#else
int preapp_start(int argc, char *argv[])
#endif
{
	printf("<P1>\n");
#if defined(CONFIG_SCHED_USRWORK) || defined(CONFIG_TASH) ||\
	defined(CONFIG_MEDIA) || defined(CONFIG_PREFERENCE)
	int ret;
#endif

#if defined(CONFIG_HAVE_CXXINITIALIZE) && CONFIG_LIBC_MAX_EXITFUNS > 0
	sem_t	sem;
	sem_init(&sem, 0, 0);
#endif
#ifdef CONFIG_LIBCXX_EXCEPTION
	register_cxx_terminate_handler();
#endif

#ifdef CONFIG_SYSTEM_INFORMATION
	sysinfo();
#endif

#ifdef CONFIG_PREFERENCE
	ret = preference_init();
	if (ret < 0) {
		printf("Preference initialization is failed, error %d\n", ret);
	}
#endif

#ifdef CONFIG_SCHED_USRWORK
	/* Start the user-space work queue */
	ret = work_usrstart();
	if (ret <= 0) {
		printf("user work queue is failed to start, error code is %d\n", ret);
		return ret;
	}
#endif

#ifdef CONFIG_TASH
	ret = tash_start();
	if (ret <= 0) {
		printf("TASH is failed to start, error code is %d\n", ret);
		return ret;
	}

	tash_register_cmds();
#endif

#ifdef CONFIG_MEDIA
	ret = media_init();
	if (ret < 0) {
		printf("media is failed to start, error code is %d\n", ret);
		return ret;
	}
#endif

#if defined(CONFIG_WIFI_MANAGER)
	(void)wifimgr_run_msghandler();
#endif

#if defined(CONFIG_BLE_MANAGER)
	(void)blemgr_run_msghandler();
#endif

#if defined(CONFIG_BUILTIN_APPS) && defined(CONFIG_USER_ENTRYPOINT)
	/* Auto-start the builtin application selected by CONFIG_USER_ENTRYPOINT
	 * (runs asynchronously, so the TASH console stays usable) */

	if (CONFIG_USER_ENTRYPOINT[0] != '\0') {
		start_user_entrypoint();
	}
#endif

/***********************************************************************************
 *	the task startup runs the static constructors in the context of
 *	preapp_start before this entry point (lib_cxx_initialize() of
 *	nxtask_startup(), crt0 in the kernel build), and __cxa_atexit()
 *	registers their destructors as the exit functions of this task.
 *	Unlike nsh_main of NuttX, which runs the shell loop in the init task
 *	and never returns, preapp_start starts tash as another task and
 *	returns, and exit() would then destroy the static objects that tash
 *	and the other tasks still use. So keep preapp_start alive. Without
 *	exit functions (CONFIG_LIBC_MAX_EXITFUNS=0) no destructor is registered
 *	and preapp_start returns.
 **********************************************************************************/
#if defined(CONFIG_HAVE_CXXINITIALIZE) && CONFIG_LIBC_MAX_EXITFUNS > 0
	while (sem_wait(&sem) != 0) {
		/* The only case that an error should occur here is if the wait was
		 * awakened by a signal.
		 */
		if (errno == EINTR) {
			printf("awakened by signal..\n");
		}
	}
#endif

	return 0;
}
