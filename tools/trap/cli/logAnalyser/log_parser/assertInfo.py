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
# File : assertInfo.py
# Description: Contains functions for parsing assertion information from log files

from __future__ import print_function
import logAnalyser.logUtils as logUtils


def get_assert_location(log_file):
    with open(log_file) as searchfile:
        found_type = 0
        for line in searchfile:
            if 'Code asserted in nested IRQ state!' in line:
                found_type = 1
                print('\n\t- Code asserted in Nested IRQ state.')
                break
            elif 'Code asserted in IRQ state!' in line:
                found_type = 1
                print('\n\t- Code asserted in IRQ state.')
                break
            elif 'Running work function is' in line:
                found_type = 1
                print('\n\t- Code asserted in workqueue.')
                break
        if (found_type == 0):
                print('\n\t- Code asserted in normal thread.')


def check_IRQ_assertion(parser):
    log_file = parser.log_file
    is_interrupt_mode = 0
    with open(log_file) as searchfile:
        for line in searchfile:
            # Print the interrupt data during crash (if crashed during interrupt context)
            if 'IRQ num:' in line:
                word = line.split(' ')
                # Last word[-1] contains the interrupt number
                irq_num = word[-1]
                print('\n\t- Interrupt number\t\t\t:',irq_num)
            if 'Code asserted in IRQ state!' in line:
                is_interrupt_mode = 1
                # It displays the interrupt handler information corresponding to the Interrupt
                print("\n5. Assertion Data during interrupt mode:\n")
                print('\t- Interrupt handler at addr\t\tSymbol_name')
            if is_interrupt_mode and 'IRQ handler:' in line:
                print_code_address(parser, line.rsplit(':', 1)[-1])

    with open(log_file) as searchfile:
        for line in searchfile:
            if 'Nested IRQ stack:' in line:
                is_interrupt_mode = 2
                print("- IRQ Stack information:\n")
            if (is_interrupt_mode >= 2 and is_interrupt_mode < 9):
                is_interrupt_mode = is_interrupt_mode + 1
                print("\033[F", line)

    return is_interrupt_mode


def memory_allocation_failure(log_file):
    with open(log_file) as searchfile:
        mm_fail = 0
        for line in searchfile:
            # Print the mm allocation failure data during crash (if crashed during mm allocation)
            if ('mm_manage_alloc_fail:' in line) and (mm_fail == 0):
                print('\nMemory allocation failure logs are as below:')
                mm_fail = 1
            if (mm_fail == 1):
                print(line)


def print_code_address(parser, value):
    try:
        address = int(value.strip().rstrip('.'), 16)
    except ValueError:
        return
    symbol = logUtils.resolve_address(parser, address)
    if symbol:
        print('\t  {:#x}\t{}'.format(address, symbol.function or '??'))


def print_current_task(parser):
    with open(parser.log_file) as source:
        for line in logUtils.section_lines(source, (logUtils.stack_details.strip(),)):
            if ' sp:' in line:
                print("\n\t- Current stack pointer:\t\t", line.rsplit(':', 1)[-1].strip())
        source.seek(0)
        for line in source:
            if 'Running work function is' in line:
                address = line.split()[-1]
                print("\t- Current running work function is:\t", address.rstrip('.'))
                print_code_address(parser, address)

# API to find point of assertion
def parse_assert_info(parser):
    log_file = parser.log_file

    with open(parser.log_file) as searchfile:
        for line in searchfile:
            if 'ERROR: Stack pointer is not within any of the allocated stack' in line:
                print('\n\t-', line[line.index('ERROR:'):].rstrip())

    print('\n4. Code asserted in:')

    # Parse the contents based on tokens in log file to determine point of assertion in details
    get_assert_location(log_file)


    # Parse the contents based on tokens in log file for assert during interrupt context
    is_interrupt_mode = check_IRQ_assertion(parser)


    if (is_interrupt_mode):
        print('\n6. Call stack of last run thread')
    else:
        print('\n5. Call stack of last run thread')

    # Parse the contents based on tokens in log file for memory allocation failure data
    memory_allocation_failure(log_file)


    # Parse the contents based on tokens in log file.
    print_current_task(parser)

    
