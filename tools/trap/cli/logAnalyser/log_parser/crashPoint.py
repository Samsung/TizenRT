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
# File : crashPoint.py
# Description: Contains functions for finding crash point and crash type from log files

from __future__ import print_function
import re

import logAnalyser.logUtils as logUtils
import utils


_ASSERT_PC = re.compile(r'Assert location \(PC\)\s*:\s*(?:0x)?([0-9a-fA-F]+)\s*$')


def extract_crash_info(parser):
    pc = lr = assert_pc = None
    assertion = ''
    with open(parser.log_file) as source:
        for line in logUtils.section_lines(source, (logUtils.assertion_details.strip(),)):
            if 'Assertion failed' in line:
                assertion = line.strip()
            match = _ASSERT_PC.search(line)
            if match:
                assert_pc = int(match.group(1), 16)

        # Match the same bannerless assertions used to split the capture.
        if not assertion:
            source.seek(0)
            for line in source:
                if logUtils.assertion_line.match(line):
                    assertion = line.strip()
                match = _ASSERT_PC.search(line)
                if match:
                    assert_pc = int(match.group(1), 16)
                if assertion and assert_pc is not None:
                    break

        source.seek(0)
        for line in logUtils.section_lines(source, logUtils.register_headings, before_saved_tasks=True):
            regs = logUtils.registers_from_row(line)
            if regs:
                lr, pc = (int(value, 16) for value in regs[-2:])
                break
    return pc or assert_pc, lr, assertion


def print_location(symbol, suffix=''):
    print('\t- symbol addr {0}       : {1:#010x}'.format(suffix, symbol.elf_address))
    print('\t- function name {0}     : {1}'.format(suffix, symbol.function or '??'))
    print('\t- file {0}              : {1}'.format(suffix, symbol.location or '??'))


def find_crash_point(parser):
    parser.g_stext_flash = utils.get_address_of_symbol('_stext_flash')
    parser.g_etext_flash = utils.get_address_of_symbol('_etext_flash')
    if parser.have_ram_kernel_text:
        parser.g_stext_ram = utils.get_address_of_symbol('_stext_ram')
        parser.g_etext_ram = utils.get_address_of_symbol('_etext_ram')

    pc, lr, assertion = extract_crash_info(parser)
    current = logUtils.resolve_address(parser, pc)
    caller = logUtils.resolve_address(parser, lr)
    print('-----------------------------------------------------------------------------------------')
    print('1. Crash Binary             : {}'.format(
        logUtils.binary_name(parser, current.binary) if current else 'NA'))
    parser.crash_type_assert = False
    logUtils.print_crash_type(parser, assertion)
    if not parser.crash_type_assert:
        print('3. Crash point (PC or LR)')
    if lr:
        name = logUtils.binary_name(parser, caller.binary) if caller else 'unknown'
        print('\n\t[ Caller - return address (LR) {:#010x}; binary: {} ]'.format(lr, name))
        if caller:
            print_location(caller)
    if not current:
        if pc:
            print('\t- No text range identified for PC {:#010x}.'.format(pc))
        else:
            print('\t- No fault PC recorded.')
        return
    if parser.crash_type_assert:
        return
    print('\n\t[ Current location (PC) of assert ]')
    print_location(current)
    for offset in (4, 8):
        if pc <= offset:
            continue
        nearby = logUtils.resolve_address(parser, pc - offset)
        if nearby and nearby.binary == current.binary and (nearby.function or nearby.location):
            print('\n\t[ Exact crash point might be -4 or -8 bytes from the PC ]')
            print_location(nearby, 'of (pc - {})'.format(offset))
