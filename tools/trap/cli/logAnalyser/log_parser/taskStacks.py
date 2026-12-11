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

import logAnalyser.logUtils as logUtils

_TASK = re.compile(r'^Task pid=(\d+)(?: name=(.*))?$')
_PID = re.compile(r'^\s*(?:[^:]+:\s*)?PID\s*:\s*(\d+)\s*$')


def asserted_pid(log_file):
    """Read the PID from the assertion's Task TCB info section, if present."""
    with open(log_file) as source:
        for line in logUtils.section_lines(source, logUtils.tcb_headings, before_saved_tasks=True):
            match = _PID.match(line)
            if match:
                return int(match.group(1))
    return None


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
        candidates = logUtils.print_stack_symbol(parser, location, value) or candidates
    if not candidates:
        print('  No stack symbols resolved.')


def _first_body_row(rows):
    """Read past the optional underline immediately after a section heading."""
    row = next(rows, None)
    if row == logUtils.partition_string:
        row = next(rows, None)
    return row


def print_task_stacks(parser, fault_pid):
    """Print the saved tasks in the first all-task dump."""
    with open(parser.log_file) as source:
        rows = filter(None, map(str.strip, source))
        if logUtils.all_tasks_heading not in rows:
            return
        print('\nSaved task register and stack dumps:')
        if parser.read_all_elf and not parser.xip_enabled:
            print('  Application stack addresses cannot be relocated without loading locations.')

        task = None
        row = _first_body_row(rows)
        while row is not None and row != logUtils.partition_string:
            match = _TASK.fullmatch(row)
            if match:
                if task is not None:
                    _print_task(parser, task, fault_pid)
                task = (int(match.group(1)), match.group(2), None, [], None)
                row = next(rows, None)
                if row == logUtils.partition_string:
                    # After a PID, a separator can open the register heading or end the dump.
                    heading = next(rows, None)
                    if heading not in logUtils.register_headings:
                        break
                    row = heading
                if row in logUtils.register_headings:
                    row = _first_body_row(rows)
                continue

            if task is not None:
                registers = logUtils.registers_from_row(row)
                if registers:
                    task = (task[0], task[1], registers, task[3], task[4])
                task[3].extend(logUtils.stack_row(row))
                if 'Task stack bounds unavailable' in row or 'SP outside usable stack' in row:
                    task = (task[0], task[1], task[2], task[3], row)
            row = next(rows, None)

        if task is None:
            print('  No task dumps recorded.')
        else:
            _print_task(parser, task, fault_pid)
            if row is None:
                print('  All-task dump ended at end of file; it may be incomplete.')
