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
"""Display saved task registers and possible code addresses from stack dumps."""
from __future__ import print_function
import re

import utils
import logAnalyser.logUtils as logUtils

_TASK = re.compile(r'^Task pid=(\d+)(?: name=(.*))?$')
_PID = re.compile(r'^\s*(?:[^:]+:\s*)?PID\s*:\s*(\d+)\s*$')
_STACK = re.compile(r'\bup_stackdump:\s*([0-9a-fA-F]+):\s*(.*)')
_REGS = re.compile(r'\b(?:arm|up)_registerdump:\s*R8:\s*(.*)')
_WORD = re.compile(r'^[0-9a-fA-F]{8}$')


def asserted_pid(log_file):
    """Read the PID from the assertion's Task TCB info section, if present."""
    with open(log_file) as source:
        in_tcb = False
        for line in source:
            if not in_tcb:
                if line.strip() == logUtils.task_tcb_info:
                    in_tcb = True
                continue
            match = _PID.match(line)
            if match:
                return int(match.group(1))
            if line.strip() == 'List of all tasks in the system':
                break
    return None


def _print_address(parser, location, value):
    """Resolve a stack word with the same binary ranges used by TRAP."""
    if any(start <= value < end for start, end in (
            (parser.g_stext_flash, parser.g_etext_flash),
            (parser.g_stext_ram, parser.g_etext_ram))):
        utils.print_symbol(location, value, 0, parser.bin_path, parser.app_name)
        return True
    if parser.read_all_elf:
        # Without recorded load addresses a non-XIP ELF cannot be relocated.
        if parser.xip_enabled:
            for index in range(parser.g_app_idx):
                utils.print_symbol(location, value, index + 1, parser.bin_path, parser.app_name)
            return parser.g_app_idx > 0
        return False
    index = logUtils.is_app_text_address(parser, hex(value))
    if index:
        address = value if parser.xip_enabled else value - parser.g_stext_app[index - 1]
        utils.print_symbol(location, address, index, parser.bin_path, parser.app_name)
        return True
    return False


def _print_task(parser, task, fault_pid):
    pid, name, registers, words, reason = task
    label = 'Task PID {}'.format(pid)
    if name:
        label += ' ({})'.format(name)
    if pid == fault_pid:
        label += ' [asserted task; saved context]'
    print('\n' + label + ':')
    if registers:
        print('  Saved LR: 0x{}  PC: 0x{}'.format(registers[-2], registers[-1]))
    if reason:
        print('  ' + reason)
    if not words:
        if not reason:
            print('  No stack dump recorded.')
        return
    print('  Stack code-address candidates (not an unwound call stack):')
    print('Stack_address\t Symbol_address\t Symbol location  {: <45}  File_name'.format('Symbol_name'))
    candidates = False
    for location, value in words:
        candidates = _print_address(parser, location, value) or candidates
    if not candidates:
        print('  No stack words matched known executable address ranges.')


def print_task_stacks(parser, fault_pid):
    """Print each all-task dump, keeping separate sections and task contexts."""
    with open(parser.log_file) as source:
        in_dump = False
        task = None
        for line in source:
            stripped = line.strip()
            if not in_dump:
                if stripped == 'All tasks: register and stack dump':
                    in_dump = True
                    print('\nSaved task register and stack dumps:')
                    if parser.read_all_elf and not parser.xip_enabled:
                        print('  Application stack addresses cannot be relocated without loading locations.')
                continue
            match = _TASK.match(stripped)
            if match:
                if task is not None:
                    _print_task(parser, task, fault_pid)
                task = (int(match.group(1)), match.group(2), None, [], None)
                continue
            if task is not None:
                if stripped == logUtils.partition_string and (task[2] or task[3] or task[4]):
                    _print_task(parser, task, fault_pid)
                    return
                match = _REGS.search(line)
                if match:
                    registers = match.group(1).split()
                    if len(registers) == 8 and all(_WORD.match(word) for word in registers):
                        task = (task[0], task[1], registers, task[3], task[4])
                match = _STACK.search(line)
                if match:
                    start = int(match.group(1), 16)
                    for index, word in enumerate(match.group(2).split()):
                        if _WORD.match(word):
                            task[3].append((start + 4 * index, int(word, 16)))
                if 'Task stack bounds unavailable' in line or 'SP outside usable stack' in line:
                    task = (task[0], task[1], task[2], task[3], stripped)
        if task is not None:
            _print_task(parser, task, fault_pid)
            print('  All-task dump ended at end of file; it may be incomplete.')
        elif in_dump:
            print('  No task dumps recorded.')
