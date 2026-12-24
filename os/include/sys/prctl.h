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
 * include/sys/prctl.h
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

#ifndef __INCLUDE_SYS_PRCTL_H
#define __INCLUDE_SYS_PRCTL_H

/****************************************************************************
 * Included Files
 ****************************************************************************/

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/

/* Supported prctl() commands.
 *
 *  PR_SET_NAME
 *    Set the name of the calling thread, using the value in the location
 *    pointed to by (char *) arg2. The name can be up to
 *    CONFIG_TASK_NAME_SIZE long, including the terminating null byte.
 *    (If the length of the string, including the terminating null byte,
 *    exceeds CONFIG_TASK_NAME_SIZE bytes, the string is silently truncated.)
 *    As an example:
 *
 *      prctl(PR_SET_NAME, "MyName");
 *
 *  PR_GET_NAME
 *    Return the name of the calling thread, in the buffer pointed to by
 *    (char *) arg2.  The buffer should allow space for up to
 *    CONFIG_TASK_NAME_SIZE bytes; the returned string will be
 *    null-terminated. As an example:
 *
 *      char myname[CONFIG_TASK_NAME_SIZE];
 *      prctl(PR_GET_NAME, myname);
 *
 *  PR_SET_NAME_EXT
 *    Set the task (or thread) name for the thread whose ID is in required
 *    arg2 (int), using the value in the location pointed to by required arg1
 *    (char*).  The name can be up to CONFIG_TASK_NAME_SIZE long (including
 *    any null termination).  The thread ID of 0 will set the name of the
 *    calling thread. As an example:
 *
 *      prctl(PR_SET_NAME_EXT, "MyName", pid);
 *
 *  PR_GET_NAME_EXT
 *    Return the task (or thread) name for the for the thread whose ID is
 *    optional arg2 (int), in the buffer pointed to by optional arg1
 *    (char *). The buffer must be CONFIG_TASK_NAME_SIZE long (including
 *    any null termination). As an example:
 *
 *      char myname[CONFIG_TASK_NAME_SIZE];
 *      prctl(PR_GET_NAME_EXT, myname, pid);
 */

#define PR_SET_NAME     1
#define PR_GET_NAME     2
#define PR_SET_NAME_EXT 3
#define PR_GET_NAME_EXT 4

#define PR_SET_DUMPABLE 5
#define PR_GET_DUMPABLE 6

/* TizenRT preference prctl() commands.
 *
 *  PR_SET_PREFERENCE
 *    Write a preference key, using the preference_data_t structure pointed
 *    to by (preference_data_t *) arg2.  As an example:
 *
 *      prctl(PR_SET_PREFERENCE, &data);
 *
 *  PR_GET_PREFERENCE
 *    Read a preference key value into the preference_data_t structure
 *    pointed to by (preference_data_t *) arg2.
 *
 *  PR_REMOVE_PREFERENCE
 *    Remove a preference key, passing (int) arg2 as the preference type and
 *    (char *) arg3 as the key.
 *
 *  PR_REMOVEALL_PREFERENCE
 *    Remove all preference keys of one type, passing (int) arg2 as the
 *    preference type and (char *) arg3 as the directory path.
 *
 *  PR_CHECK_PREFERENCE
 *    Check the existence of a preference key, passing (int) arg2 as the
 *    preference type, (char *) arg3 as the key and (bool *) arg4 as the
 *    location where the result is returned.
 *
 *  PR_SET_PREFERENCE_CB
 *    Register a key-change callback, using the preference_callback_t
 *    structure pointed to by (preference_callback_t *) arg2.
 *
 *  PR_UNSET_PREFERENCE_CB
 *    Unregister a key-change callback, passing (char *) arg2 as the key and
 *    (int) arg3 as the preference type.
 */

#define PR_SET_PREFERENCE       7
#define PR_GET_PREFERENCE       8
#define PR_REMOVE_PREFERENCE    9
#define PR_REMOVEALL_PREFERENCE 10
#define PR_CHECK_PREFERENCE     11
#define PR_SET_PREFERENCE_CB    12
#define PR_UNSET_PREFERENCE_CB  13

/* TizenRT reboot reason prctl() commands.
 *
 *  PR_REBOOT_REASON_READ
 *    Read the last recorded reboot reason, returned as a
 *    reboot_reason_code_t value cast to int.
 *
 *  PR_REBOOT_REASON_WRITE
 *    Record a reboot reason, passing the reboot_reason_code_t value
 *    as arg2.
 *
 *  PR_REBOOT_REASON_CLEAR
 *    Clear the recorded reboot reason.
 */
#define PR_REBOOT_REASON_READ   18
#define PR_REBOOT_REASON_WRITE  19
#define PR_REBOOT_REASON_CLEAR  20

/* TizenRT security level prctl() commands.
 *
 *  PR_SET_SECURITY_LEVEL
 *    Re-read the security level from the secure storage slot.
 *
 *  PR_GET_SECURITY_LEVEL
 *    Return the current security level (0 = low, 1 = high).
 */
#define PR_SET_SECURITY_LEVEL   21
#define PR_GET_SECURITY_LEVEL   22

/* TizenRT memory leak checker prctl() command.
 *
 *  PR_MEM_LEAK_CHECKER
 *    Ask the memory leak checker to dump the allocations tracked for the
 *    pid passed as arg2.  The kernel-side handler is re-hooked together
 *    with the debug feature itself (TD-KERNEL-05); the command number is
 *    reserved here so the user-side tool builds.
 */

#define PR_MEM_LEAK_CHECKER 17

/* TizenRT security level prctl() commands.
 *
 *  PR_SET_SECURITY_LEVEL
 *    Re-read the security level that the user-side tool wrote to the
 *    secure storage and apply it to the kernel variable.  The kernel-side
 *    handler ships with the security feature itself; the numbers are
 *    reserved here so the user-side tool builds (TD-BUILD-02).
 *
 *  PR_GET_SECURITY_LEVEL
 *    Return the security level currently applied in the kernel.
 */

#define PR_SET_SECURITY_LEVEL   21
#define PR_GET_SECURITY_LEVEL   22

/* TizenRT stack monitor prctl() command.
 *
 *  PR_GET_STKLOG
 *    Copy the stack information that the stack monitor saved for the
 *    terminated threads into the struct stkmon_save_s array pointed to
 *    by arg2.  Reserved here like the commands above (TD-BUILD-02).
 */

#define PR_GET_STKLOG           23

/****************************************************************************
 * Public Type Definitions
 ****************************************************************************/

/****************************************************************************
 * Public Function Prototypes
 ****************************************************************************/

#undef EXTERN
#if defined(__cplusplus)
#define EXTERN extern "C"
extern "C"
{
#else
#define EXTERN extern
#endif

/****************************************************************************
 * Name: prctl
 *
 * Description:
 *   prctl() is called with a first argument describing what to do (with
 *   values PR_* defined above) and with additional arguments depending on
 *   the specific command.
 *
 * Returned Value:
 *   The returned value may depend on the specific command.  For PR_SET_NAME
 *   and PR_GET_NAME, the returned value of 0 indicates successful operation.
 *   On any failure, -1 is retruend and the errno value is set appropriately.
 *
 *     EINVAL The value of 'option' is not recognized.
 *     EFAULT optional arg1 is not a valid address.
 *     ESRCH  No task/thread can be found corresponding to that specified
 *       by optional arg1.
 *
 ****************************************************************************/

int prctl(int option, ...);

#undef EXTERN
#if defined(__cplusplus)
}
#endif

#endif /* __INCLUDE_SYS_PRCTL_H */
