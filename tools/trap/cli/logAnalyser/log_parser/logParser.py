#!/usr/bin/env python
###########################################################################
#
# Copyright 2024 Samsung Electronics All Rights Reserved.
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
# File : logParser.py
# Description: It contains a logParser class which has APIs for parsing assert/crash log by using elfs.
# Gdb and NM tools are used to read the symbols

from __future__ import print_function
import re
import subprocess
import utils
import logAnalyser.logUtils as logUtils
import logAnalyser.log_parser.heapNode as heapNode
import logAnalyser.log_parser.assertInfo as assertInfo
import logAnalyser.log_parser.crashPoint as crashPoint
import logAnalyser.log_parser.tcbInfo as tcbInfo
import logAnalyser.log_parser.semaphoreInfo as semaphoreInfo
import logAnalyser.log_parser.taskStacks as taskStacks


class logParser:

	# Init function for logParser Class
	def __init__(self, elf = None, log_file = None, bin_path = None, config_path= None, xip_enabled = False, have_ram_kernel_text = False):
		self.elf = elf				         # Elf file
		self.log_file = log_file			 # Path of Log file passed as argument

		self.g_app_idx = 0                        # To extract number of apps dynamically
		self.g_stext_app = []
		self.g_etext_app = []
		self.app_name = []
		self.app_elfs = []
		self.symbol_cache = {}  # Raw ELF tables can be shared across crashes in this capture.
		self.source_lines = {}
		self.read_all_elf = False
		self.crash_type_assert = False
		self.task_state = dict()

		# Kernel text start & end addresses in FLASH & RAM regions
		self.g_stext_flash = 0
		self.g_etext_flash = 0
		self.g_stext_ram = 0
		self.g_etext_ram = 0

		self.bin_path = bin_path
		self.config_path = config_path
		self.xip_enabled = xip_enabled
		self.have_ram_kernel_text = have_ram_kernel_text

		logUtils.convert_stateno_statemsg(self)

	# API to Parse the call stack from input log file and to print stack values
	def parse_call_stack(self):
		print('Stack_address\t Symbol_address\t Symbol location  {: <45}  File_name'.format("Symbol_name"))
		with open(self.log_file) as source:
			for line in logUtils.section_lines(source, (logUtils.stack_details.strip(),)):
				if line.rstrip().endswith(('stack:', 'stack dump:')):
					print(line.strip())
				for location, value in logUtils.stack_row(line):
					logUtils.print_stack_symbol(self, location, value)

	def print_wrong_sp(self):
		with open(self.log_file) as source:
			for line in source:
				match = re.search(r'\bWrong Stack pointer\s+([0-9a-fA-F]+)(?::\s*(.*))?$', line.rstrip())
				if not match:
					continue
				sp = int(match.group(1), 16)
				print('\t- SP {:#010x} is outside the stack range.'.format(sp))
				if match.group(2):
					print('Stack_address\t Symbol_address\t Symbol location  {: <45}  File_name'.format("Symbol_name"))
					for location, value in logUtils.stack_words(sp, match.group(2)):
						logUtils.print_stack_symbol(self, location, value)

	# API to parse heap region information and check heap corruption details
	def parse_heap_info(self):
		print('\nh. Heap Region information:\n')

		with open(self.log_file) as source:
			corruption = False
			checks = completed = 0
			for line in source:
				if heapNode.HEAP_HEADING.fullmatch(line.strip()):
					checks += 1
				elif any(marker in line for marker in heapNode.CORRUPTION_MARKERS):
					corruption = True
				elif 'No heap corruption detected' in line:
					completed += 1
			if corruption:
				print('\t!!!! HEAP CORRUPTION DETECTED !!!!\n')
			elif checks and completed == checks:
				print('\t!!!! NO HEAP CORRUPTION DETECTED !!!!\n')

			source.seek(0)
			for heap, rows in heapNode.heap_sections(source):
				print('Checking {} heap for corruption'.format(heap))
				first = next(rows, '')
				if first.strip().startswith('mm_holder:'):
					print(first.strip())
					first = next(rows, '')
				if 'Heap start =' not in first:
					print('Heap region information unavailable.')
					continue
				try:
					heapNode.parseCorruptHeapInfo(first, rows, self)
				except (StopIteration, ValueError, IndexError):
					print('Incomplete heap node information.')

	# API to print all the runnning TCB in the system
	def print_task_list(self):
		with open(self.log_file) as source:
			if any('Stack overflow error has occurred' in line for line in source):
				print("\n!! Stack overflow error has occurred !!")
			source.seek(0)
			for number, line in enumerate(logUtils.section_lines(source, ('List of all tasks in the system',))):
				if number == 0:
					print("\nList of all tasks in the system:\n")
				head, separator, state = line.rstrip('\r\n').rpartition('|')
				key = state.strip()
				if separator and key in self.task_state:
					# Swap the right-aligned state number for its message, keeping
					# one column space before it and the original trailing space,
					# so the row keeps the layout of the device task list.
					newline = line[len(head) + len(separator) + len(state):]
					tail = state[len(state.rstrip()):]
					lead = ' ' if state[:1] == ' ' else ''
					print(head + separator + lead + self.task_state[key] + tail + newline, end='')
				else:
					print(line, end='')

	# Function to Parse the i/p log file in case of app crashes to corresponding app display debug symbols
	def parse_log(self):

		utils.code_tables.clear()
		self.source_lines.clear()
		if self.elf:
			utils.load_log_symbols(self.elf, 0, self.symbol_cache)
		else:
			utils.ksymbol_lookup_table.clear()

		# Refine build feature flags from the kernel symbol table when .config
		# did not provide them. This makes -t (log) mode work without .config.
		# XIP ELF: the xipelf_initialize symbol is compiled in only when
		# CONFIG_XIP_ELF is enabled, so its presence is an accurate indicator.
		if not self.xip_enabled:
			if utils.get_address_of_symbol("xipelf_initialize") is not None:
				self.xip_enabled = True
		# RAM kernel text: the _stext_ram/_etext_ram symbols exist only when
		# the board maps kernel text into a RAM region.
		if not self.have_ram_kernel_text:
			if utils.get_address_of_symbol("_stext_ram") is not None and utils.get_address_of_symbol("_etext_ram") is not None:
				self.have_ram_kernel_text = True

		for index, elf in enumerate(self.app_elfs, 1):
			if elf:
				try:
					utils.load_log_symbols(elf, index, self.symbol_cache)
				except (OSError, subprocess.CalledProcessError) as error:
					print("Warning: Cannot load application symbols from {}: {}".format(elf, error))
					self.app_elfs[index - 1] = None

		# Find crash Point
		crashPoint.find_crash_point(self)
		logUtils.cache_stack_symbols(self)

		# Find point of assertion and assertion details
		assertInfo.parse_assert_info(self)

		# It displays the debug symbols corresponding to all the addresses in the kernel and application text address range
		fault_pid = taskStacks.asserted_pid(self.log_file)
		if fault_pid is not None:
			print('Asserted task PID: {}'.format(fault_pid))
		self.parse_call_stack()

		# Parse heap region information
		self.parse_heap_info()

		# Parse asserted tcb information
		tcbInfo.parse_tcb_info(self)

		# Parse semaphore relationships and identify circular waits
		semaphoreInfo.parse_semaphore_info(self)

		print('\nx. Miscellaneous information:')

		# It displays the debug symbols corresponding to all the wrong sp addresses (if any)
		self.print_wrong_sp()

		# print current running task List
		self.print_task_list()

		# Show saved task stacks after the rest of the crash report.
		taskStacks.print_task_stacks(self, fault_pid)

	
