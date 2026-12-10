#!/usr/bin/env python
###########################################################################
#
# Copyright 2026 Samsung Electronics All Rights Reserved.
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
# http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing,
# software distributed under the License is distributed on an
# "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND,
# either express or implied. See the License for the specific
# language governing permissions and limitations under the License.
#
###########################################################################
# File : tcbInfo.py
# Description: Contains functions for parsing TCB (Task Control Block) information from log files.
#              This module extracts and displays detailed information about the asserted task including
#              its state, syscall information, and thread flags. It uses addr2line to resolve addresses
#              to symbol names for both kernel and application text sections.
#
#              The parse_tcb_info function is the main API that:
#              - Parses the asserted task's TCB information from the crash log
#              - Decodes task state values to human-readable format
#              - Resolves syscall addresses to function names
#              - Interprets TCB flags to show thread type, scheduling policy, and various states

from __future__ import print_function
import re
import logAnalyser.logUtils as logUtils

TCB_FLAG_TTYPE_SHIFT      = (0)	                         # Bits 0-1: thread type 
TCB_FLAG_TTYPE_MASK       = (3 << TCB_FLAG_TTYPE_SHIFT)
TCB_FLAG_TTYPE_TASK       = (0 << TCB_FLAG_TTYPE_SHIFT)	 # Normal user task 
TCB_FLAG_TTYPE_PTHREAD    = (1 << TCB_FLAG_TTYPE_SHIFT)	 # User pthread 
TCB_FLAG_TTYPE_KERNEL     = (2 << TCB_FLAG_TTYPE_SHIFT)	 # Kernel thread 
TCB_FLAG_NONCANCELABLE    = (1 << 2)                     # Bit 2: Pthread is non-cancelable 
TCB_FLAG_CANCEL_DEFERRED  = (1 << 3)                     # Bit 3: Deferred (vs asynch) cancellation type 
TCB_FLAG_CANCEL_PENDING   = (1 << 4)                     # Bit 4: Pthread cancel is pending 
TCB_FLAG_POLICY_SHIFT     = (5)                          # Bit 5-6: Scheduling policy 
TCB_FLAG_POLICY_MASK      = (3 << TCB_FLAG_POLICY_SHIFT)
TCB_FLAG_SCHED_FIFO       = (0 << TCB_FLAG_POLICY_SHIFT) # FIFO scheding policy 
TCB_FLAG_ROUND_ROBIN      = (1 << TCB_FLAG_POLICY_SHIFT) # Round robin scheding policy 
TCB_FLAG_SCHED_SPORADIC   = (2 << TCB_FLAG_POLICY_SHIFT) # Sporadic scheding policy 
TCB_FLAG_SCHED_OTHER      = (3 << TCB_FLAG_POLICY_SHIFT) # Other scheding policy 
TCB_FLAG_CPU_LOCKED       = (1 << 7)                     # Bit 7: Locked to this CPU 
TCB_FLAG_EXIT_PROCESSING  = (1 << 8)                     # Bit 8: Exitting 
TCB_FLAG_SYSCALL          = (1 << 10)                    # Bit 9: In a system call 


def describe_flags(flag):
    description = ''
    task_type = flag & TCB_FLAG_TTYPE_MASK
    if task_type == TCB_FLAG_TTYPE_TASK:
        description += "\t - User Task"
    elif task_type == TCB_FLAG_TTYPE_PTHREAD:
        description += "\t - User Pthread"
    elif task_type == TCB_FLAG_TTYPE_KERNEL:
        description += "\t - Kernel Thread"
    if TCB_FLAG_NONCANCELABLE & flag:
        description += "\t - Non-cancellable Pthread"
    if TCB_FLAG_CANCEL_DEFERRED & flag:
        description += "\t - Cancel Deferred"
    if TCB_FLAG_CANCEL_PENDING & flag:
        description += "\t - Cancel Pending"
    policy = flag & TCB_FLAG_POLICY_MASK
    if policy == TCB_FLAG_ROUND_ROBIN:
        description += "\t - Round Robin"
    elif policy == TCB_FLAG_SCHED_FIFO:
        description += "\t - FIFO"
    elif policy == TCB_FLAG_SCHED_SPORADIC:
        description += "\t - Sporadic"
    elif policy == TCB_FLAG_SCHED_OTHER:
        description += "\t - Other"
    if TCB_FLAG_CPU_LOCKED & flag:
        description += "\t - CPU Locked"
    if TCB_FLAG_EXIT_PROCESSING & flag:
        description += "\t - Exiting"
    if TCB_FLAG_SYSCALL & flag:
        description += "\t - In a System Call"
    return description


def parse_tcb_info(parser):
    print("\nt. Asserted TCB info:\n")
    with open(parser.log_file) as source:
        for row in logUtils.section_lines(source, logUtils.tcb_headings, before_saved_tasks=True):
            line = re.sub(r'^\s*task_show_tcbinfo:\s*', '', row.rstrip())
            label, separator, value = line.partition(':')
            field = label.strip()
            data = value.strip()
            if field == 'State':
                value = parser.task_state.get(data, value)
            elif field == 'Flags' and data.isdecimal():
                value += describe_flags(int(data))
            elif re.fullmatch(r'Syscall\s+\d+', field) and re.fullmatch(r'(?:0[xX])?[0-9a-fA-F]+', data):
                symbol = logUtils.resolve_address(parser, int(data, 16))
                if symbol and symbol.function:
                    value = ' ' + symbol.function
            print(' ' + label + separator + value)
