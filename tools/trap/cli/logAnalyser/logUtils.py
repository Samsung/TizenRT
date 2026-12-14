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
# File : utils.py
# Description: Contains utility functions for log parsing including
# formatting, crash type detection, address validation, and state mapping

from __future__ import print_function
from collections import namedtuple
import re

import utils

# strings used for log analysis
assertion_details = "Assertion details\n"
# ARMv8-M prefixes the assertion with the emitting function. ARMv7-A prints it directly.
assertion_line = re.compile(r'^\s*(?:(?:print_assert_detail|up_assert):\s*)?Assertion failed\b')
stack_details = "Asserted task's stack details\n"
register_headings = ("Task register dump",)
all_tasks_heading = "All tasks: register and stack dump"
BIN_ADDR_FXN = "Loading location information\n"
tcb_headings = ("Task TCB info",)

partition_string = "==========================================================="

# used in heapNode
closing_log_line = "##########################################################################################################################################"



def section_lines(source, headings, before_saved_tasks=False):
    """Yield the first matching section. The final separator is optional."""
    if before_saved_tasks:
        # A watchdog may print another task's registers before it raises the assertion.
        start = source.tell()
        for line in source:
            if line.strip() == assertion_details.strip() or assertion_line.match(line):
                break
        else:
            source.seek(start)

    for line in source:
        heading = line.strip()
        if before_saved_tasks and (heading in (all_tasks_heading, assertion_details.strip()) or
                                   heading.startswith('Task pid=')):
            return
        if heading in headings:
            for number, row in enumerate(source):
                if row.strip() == partition_string:
                    if number == 0:
                        continue
                    return
                yield row
            return


_REGISTERS = re.compile(r'^(?:(?:arm|up)_registerdump:\s*)?R8:\s*((?:[0-9a-fA-F]{8}\s+){7}[0-9a-fA-F]{8})$')
_STACK_ROW = re.compile(r'^(?:up_stackdump:\s*)?([0-9a-fA-F]{8}):\s*(.*)$')


def registers_from_row(line):
    match = _REGISTERS.fullmatch(line.strip())
    return match.group(1).split() if match else None


def stack_words(base, contents):
    for i, word in enumerate(contents.split()):
        if re.fullmatch(r'[0-9a-fA-F]{1,8}', word):
            yield base + 4 * i, int(word, 16)


def stack_row(line):
    match = _STACK_ROW.fullmatch(line.strip())
    if match:
        yield from stack_words(int(match.group(1), 16), match.group(2))


def print_crash_type(parser, string):
    if 'up_memfault' in string:
        print('\n2. Crash type               : memory fault')
    elif 'up_busfault' in string:
        print('\n2. Crash type               : bus fault')
    elif 'up_usagefault' in string:
        print('\n2. Crash type               : usage fault')
    elif 'up_hardfault' in string:
        print('\n2. Crash type               : hard fault')
    elif 'dataabort' in string:
        print('\n2. Crash type               : data abort')
    elif 'prefetchabort' in string:
        print('\n2. Crash type               : prefetch abort')
    elif 'undefinedinsn' in string:
        print('\n2. Crash type               : undefined instruction abort')
    elif 'Assertion failed' in string:
        parser.crash_type_assert = True
        print('\n2. Crash type               : code assertion by code ASSERT or PANIC')
    else:
        print('\n2. Crash type               : etc')
    if (parser.crash_type_assert == True):
        print('\n3. Crash point\n\t-', string[string.index('Assertion failed'):])
    else:
        print('   Crash log\n\t-', string)

def is_kernel_text_address(parser, address):
    if isinstance(address, str):
        try:
            address = int(address, 16)
        except ValueError:
            return False
    if not isinstance(address, int):
        return False
    return any(start is not None and end is not None and start <= address < end
               for start, end in ((parser.g_stext_flash, parser.g_etext_flash),
                                  (parser.g_stext_ram, parser.g_etext_ram)))


Symbol = namedtuple('Symbol', 'binary elf_address function location')


def binary_candidates(parser, address):
    """Yield (binary index, ELF address) for a runtime code address."""
    if not address:
        return
    if is_kernel_text_address(parser, address):
        yield 0, address
    elif parser.read_all_elf:
        # Only fixed-address XIP binaries can be searched without load locations.
        if parser.xip_enabled:
            for index in range(1, len(parser.app_name) + 1):
                yield index, address
    else:
        for index, (start, end) in enumerate(zip(parser.g_stext_app, parser.g_etext_app), 1):
            if start <= address < end:
                yield index, address if parser.xip_enabled else address - start
                return


def _lookup_source_lines(parser, elf, addresses):
    if not getattr(parser, 'addr2line_missing', False):
        try:
            return utils.lookup_source_lines(elf, addresses)
        except FileNotFoundError:
            parser.addr2line_missing = True
            print('Warning: arm-none-eabi-addr2line was not found. '
                  'Using nm symbols without source file and line information.')
    return dict.fromkeys(addresses, (None, None))


def cache_stack_symbols(parser):
    addresses = {}
    with open(parser.log_file) as source:
        for line in source:
            for _, value in stack_row(line):
                for index, address in binary_candidates(parser, value):
                    addresses.setdefault(index, set()).add(address)
    for index, values in addresses.items():
        elf = parser.elf if index == 0 else parser.app_elfs[index - 1]
        if elf:
            parser.source_lines.setdefault(index, {}).update(_lookup_source_lines(parser, elf, sorted(values)))


def resolve_address(parser, address):
    for index, elf_address in binary_candidates(parser, address):
        cache = parser.source_lines.setdefault(index, {})
        if elf_address not in cache:
            elf = parser.elf if index == 0 else parser.app_elfs[index - 1]
            if elf:
                cache.update(_lookup_source_lines(parser, elf, [elf_address]))
            else:
                cache[elf_address] = (None, None)
        function, location = cache[elf_address]
        function = function or utils.code_symbol(index, elf_address)
        if not index or not parser.read_all_elf or function or location:
            return Symbol(index, elf_address, function, location)
    return None


def binary_name(parser, index):
    return parser.app_name[index - 1] if index else 'kernel'


def print_stack_symbol(parser, stack_addr, address):
    symbol = resolve_address(parser, address)
    if not symbol or not (symbol.function or symbol.location):
        return False
    print("{:8}\t {:8}\t {} binary    {: <45}  {}".format(
        hex(stack_addr), hex(symbol.elf_address), binary_name(parser, symbol.binary),
        symbol.function or '??', symbol.location or 'File not found'))
    return True


def convert_stateno_statemsg(parser):
	# Build task state mapping.
	# The task state indices are fixed by the TizenRT task scheduler and do
	# not depend on any configuration option, so no .config read is needed.
	state_no = 0
	parser.task_state[str(state_no)] = " Invalid"
	state_no+=1
	parser.task_state[str(state_no)] = " Pending preemption unlock"
	state_no+=1
	parser.task_state[str(state_no)] = " Wait to scheduling (Ready)"
	state_no+=1
	parser.task_state[str(state_no)] = " Assigned to CPU (Ready)"
	state_no+=1
	parser.task_state[str(state_no)] = " Running"
	state_no+=1
	parser.task_state[str(state_no)] = " Inactive"
	state_no+=1
	parser.task_state[str(state_no)] = " Wait Semaphore"
	state_no+=1
	parser.task_state[str(state_no)] = " Wait FIN"
	state_no+=1
	parser.task_state[str(state_no)] = " Wait Signal"
	state_no+=1
	parser.task_state[str(state_no)] = " Wait MQ Receive (MQ Empty)"
	state_no+=1
	parser.task_state[str(state_no)] = " Wait MQ Send (MQ Full)"
	state_no+=1
	parser.task_state[str(state_no)] = " Wait Page Fill"
	state_no+=1
      

