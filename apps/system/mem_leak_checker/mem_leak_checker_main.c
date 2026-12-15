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

#include <tinyara/config.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/prctl.h>
#include <sys/types.h>

static void print_usage(void)
{
	printf("Usage: mem_leak [-S] [--heap=<name>] [--pid=<value>]\n");
	printf("\nOptions:\n");
	printf("  -S               Print summary by task only (no per-block details)\n");
	printf("  --heap=<name>    Check only the specified heap (default: all heaps)\n");
	printf("                    Valid names: kernel, app1, app2, ...\n");
	printf("  --pid=<value>    Show details for the specified PID (0 = CPU0 IDLE task)\n");
	printf("                    default: show details for ALL PIDs\n");
	printf("                    -S with --pid prints the selected PID's details and the summary\n");
	printf("\nExamples:\n");
	printf("  mem_leak                        Check all heaps, details for all PIDs\n");
	printf("  mem_leak -S                     Summary only\n");
	printf("  mem_leak --pid=0                Details for PID 0 (CPU0 IDLE task)\n");
	printf("  mem_leak --heap=app1 --pid=5    Check app1, details for PID 5\n");
}

int mem_leak_checker_main(int argc, char **argv)
{
	int ret;
	int filter_pid = -1;          /* -1 = show details for ALL PIDs (default,
	                               *      same as the original mem_leak).
	                               * Keep in sync with MEM_LEAK_FILTER_* in
	                               * os/kernel/debug/mem_leak_checker.c */
	int pid_filter = -1;          /* --pid= value, -1 = not specified */
	int summary_only = 0;         /* -S flag */
	const char *heap_name = NULL; /* NULL = all heaps (default) */
	int i;

	/* Parse command line arguments */
	for (i = 1; i < argc; i++) {
		if (strncmp(argv[i], "--pid=", 6) == 0) {
			pid_filter = atoi(argv[i] + 6);
			if (pid_filter < 0) {
				printf("Invalid --pid value (must be 0 or greater; use -S for summary): %s\n\n", argv[i] + 6);
				print_usage();
				return ERROR;
			}
		} else if (strcmp(argv[i], "-S") == 0 || strcmp(argv[i], "--summary") == 0) {
			summary_only = 1;
		} else if (strncmp(argv[i], "--heap=", 7) == 0) {
			heap_name = argv[i] + 7;
		} else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
			print_usage();
			return OK;
		} else {
			printf("Unknown argument: %s\n\n", argv[i]);
			print_usage();
			return ERROR;
		}
	}

	/* -S with --pid: details for the selected PID, and the summary table
	 * (always printed by the kernel) covers all PIDs. */
	if (pid_filter >= 0) {
		filter_pid = pid_filter;
	} else if (summary_only) {
		filter_pid = -2;         /* summary only */
	}

	/* Pass both filter_pid and heap_name to kernel.
	 * If heap_name is NULL, kernel checks all heaps.
	 * If heap_name is non-NULL, kernel checks only that heap.
	 */
	ret = prctl(PR_MEM_LEAK_CHECKER, getpid(), filter_pid, heap_name);
	if (ret < 0) {
		printf("Fail to launch MEMORY LEAK CHECKER.\n");
		return ERROR;
	}

	return OK;
}
