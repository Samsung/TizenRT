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
# File : trap.py
# Description: Tool to parse the assert/crash log and ram dump
# Gdb and NM tools are used to read the symbols

from __future__ import print_function
import re
import os
import string
import sys, time
from getopt import GetoptError, getopt as GetOpt
from dumpParser import dumpParser
from logAnalyser.log_parser.logParser import logParser
from logAnalyser.logPreprocessor import preprocessLogFile

# Global variables
# Variable to check if board has kernel text in RAM region
have_ram_kernel_text = False

# Variable to check CONFIG_XIP_ELF enabled
xip_enabled = False

# variable to check architecture family. holds true if it is armv7-r or armv8-r or armv7-a
arch_family_v7r = False

BIN_PATH = '../../../build/output/bin/'
CONFIG_PATH = '../../../os/.config'
MAKEFILE_PATH = '../../../os/Make.defs'
# Kernel ELF file names probed in order when Make.defs is unavailable
KERNEL_ELF_CANDIDATES = ['tinyara.axf', 'tinyara', 'tinyara.elf']


def usage():
	print('*************************************************************')
	print('\nUsage: %s -r DUMP_FILE [OPTIONS]' % sys.argv[0])
	print('                  OR')
	print('Usage: %s -t LOG_FILE [OPTIONS]\n' % sys.argv[0])
	print('Following options are available')
	print('\t-r, --dump_file                 RAM/FLASH dump_file along with path')
	print('\t-t, --log_file                  Enter Logfile which contains stackdump during assert')
	print('\t-b, --bin_path                  Enter binary folder path other than default binary')
	print('\t-c, --config_Path               Enter configuration file path for above binary')
	print('\t-e, --elf_path                  Enter kernel elf file name in the binary folder')
	print('\t                                Default: tinyara<EXEEXT> from Make.defs, or if Make.defs is absent,')
	print('\t                                the first existing one of ' + ', '.join(KERNEL_ELF_CANDIDATES))
	print('\t    --arch=ARCH                 Target architecture (e.g. armv7-r). Fallback for dump parsing when .config is absent')
	print('\t-h, --help                      Show help')
	print('Note: Architecture other than arm v7-r don\'t support dump parsing')
	print('')
	print('syntax :')
	print('--------')
	print('python3 %s -r Filename_ramBaseAddr_ramEndAddr.bin' % sys.argv[0])
	print('')
	print('Below example if you give dump file as path: ')
	print('--------------------------------------------')
	print('python3 trap.py -r build/output/bin/ramdump_0x4a0000_0x6a0000.bin')
	print('')
	print('Below example if you give simple assert log file as path: ')
	print('---------------------------------------------------------')
	print('python3 trap.py -t log.txt ')
	print('')
	print('Below example if you give binary file other than default as path: ')
	print('---------------------------------------------------------')
	print('python3 trap.py -t log.txt -b ../../../os/vidisha/bin/ -c ../../../os/cfile -e tinayara.axf')
	print('')
	print('')
	print('Note:')
	print('--------')
	print('1) For getting call stack CONFIG_FRAME_POINTER flag should be enabled in your build')
	print('')
	print('python3 trap.py -r /build/bin/ramdump_0x4a0000_0x6a0000.bin')
	print('')
	print('')
	print('*************************************************************')

	sys.exit(1)

	# Print TRAP output Header information i.e. log_file, dump file, elf files, etc.
def print_trap_output_header(lparser):
	print('')
	print('')
	print('*************************************************************')
	print('log_file                    :', lparser.log_file)
	if (lparser.g_app_idx > 0):
		print('Number of binaries          : %d [kernel + apps]' % (lparser.g_app_idx + 1))
	else:
		print('Number of binary            : 1 [kernel]')
	if lparser.elf:
		print('"kernel" elf_file           :', lparser.elf)
	else:
		print('"kernel" elf_file           : None (not provided / not found)')
	for app_idx in range(lparser.g_app_idx):
		app_elf = lparser.bin_path + lparser.app_name[app_idx] + '_dbg'
		if os.path.exists(app_elf):
			print('"' + lparser.app_name[app_idx] + '"', 'elf_file            :', app_elf + ' ')
		else:
			print('"' + lparser.app_name[app_idx] + '"', 'elf_file            : None (not found)')
	print('*************************************************************')
	print('')

def check_required_config(data, arch_arg=None):
	global have_ram_kernel_text
	global xip_enabled
	global arch_family_v7r

	# Determine architecture family (armv7-r). Priority: .config first, then
	# the --arch command line argument. If neither indicates armv7-r, dump
	# parsing is not supported (see main()).
	arch_family_v7r = False
	if data is not None and ('CONFIG_ARCH_FAMILY="armv7-r"' in data):
		arch_family_v7r = True
	elif arch_arg is not None:
		if arch_arg == 'armv7-r':
			arch_family_v7r = True
		else:
			print('Warning: Unsupported architecture "{0}". TRAP dump parsing supports only armv7-r.'.format(arch_arg))

	# check if CONFIG_XIP_ELF is enabled.
	# When .config is absent, xip_enabled is left False here and refined
	# later from the xipelf_initialize symbol presence (see logParser.parse_log).
	if data is not None and 'CONFIG_XIP_ELF=y' in data:
		xip_enabled = True

	# check if board has kernel text in RAM region.
	# When .config is absent, have_ram_kernel_text is left False here and
	# refined later from the _stext_ram/_etext_ram symbol presence.
	if data is not None and 'CONFIG_ARCH_HAVE_RAM_KERNEL_TEXT=y' in data:
		have_ram_kernel_text = True

	# Hint the user to enable CONFIG_DEBUG_MM_HEAPINFO only when .config is
	# actually available. When .config is absent we cannot tell, so skip the
	# hint to avoid misleading noise.
	if data is not None and not 'CONFIG_DEBUG_MM_HEAPINFO=y' in data:
			print('DEBUG_MM_HEAPINFO is not enable. Enable DEBUG_MM_HEAPINFO to see heap usage')

def find_kernel_elf():
	# Read tinyara extension from Make.defs
	ext = None
	try:
		with open(MAKEFILE_PATH, 'r') as fd:
			lines = fd.readlines()
			for line in lines:
				if 'EXEEXT =' in line:
					ext = (line.split("=")[1].strip())
	except (IOError, OSError):
		pass
	if ext is not None:
		return BIN_PATH + 'tinyara' + ext

	# Make.defs is unavailable: pick the first kernel ELF found in BIN_PATH
	for name in KERNEL_ELF_CANDIDATES:
		if os.path.exists(BIN_PATH + name):
			return BIN_PATH + name
	return BIN_PATH + KERNEL_ELF_CANDIDATES[0]

def check_path(log_file, dump_file, elf_path):
	if not elf_path:
		elf = find_kernel_elf()
	else:
		elf = BIN_PATH + elf_path

	# check either if log file or dump file, one of them exists.
	if not log_file and not dump_file:
		print('Usage error: Must specify one of the -t or -e options. Plz find below for proper usage')
		usage()

	if dump_file:
		if not os.path.exists(dump_file):
			print(f"{dump_file} does not exist. Please provide the proper path for dump_file...")
			sys.exit(1)
		if not os.path.exists(elf):
			print(f"{elf} does not exist. Please provide the proper path for elf...")
			print('Use -e to specify the kernel ELF file name in the binary folder.')
			sys.exit(1)

	if log_file:
		if not os.path.exists(log_file):
			print(f"{log_file} does not exist. Please provide the proper path for log_file...")
			sys.exit(1)
		if not os.path.exists(elf):
			print('Warning: Kernel ELF file not found at {0}'.format(elf))
			print('         Continuing without ELF. Symbol resolution will be skipped.')
			print('         Use -e to specify the kernel ELF file name in the binary folder.')
			elf = None

	return elf

def main():
	global BIN_PATH
	global CONFIG_PATH
	dump_file = None
	log_file = None
	elf = None
	elf_path = None
	framePointer = 0
	stackPointer = 0
	programCounter = 0
	stackSize = 0
	global have_ram_kernel_text
	global xip_enabled
	global arch_family_v7r

	try:
		opts, args = GetOpt(sys.argv[1:],'r:t:b:c:e:h', ['dump_file=','log_file=','bin_path=','config_path=','elf_path=','help','arch='])
	except GetoptError as e:
		print(' ')
		print(' ')
		print('*************************************************************')
		print('Usage error:', e)
		usage()

	arch_arg = None
	for opt, arg in opts:
		if opt in ('-r', '--dump_file'):
			dump_file = arg
		elif opt in ('-t', '--log_file'):
			log_file = arg
		elif opt in ('-b', '--bin_path'):
			bin_path = arg
			BIN_PATH = bin_path
		elif opt in ('-c', '--config_path'):
			config_path = arg
			CONFIG_PATH = config_path
		elif opt in ('-e', '--elf_path'):
			elf_path = arg
		elif opt == '--arch':
			arch_arg = arg
		elif opt in ('-h', '--help'):
			usage()

	elf = check_path(log_file, dump_file, elf_path)

	# Read config information (optional - .config may be absent)
	# When .config is missing, TRAP continues using symbol-based detection
	# (for XIP ELF and RAM kernel text) and the --arch argument (for dump
	# parsing). Heap usage parsing in -r mode additionally requires
	# CONFIG_MAX_TASKS from .config.
	data = None
	try:
		fd = open(CONFIG_PATH, 'r')
		data = fd.read()
		fd.close()
	except (IOError, OSError):
		print('Warning: Could not read config file at {0}'.format(CONFIG_PATH))
		print('         Continuing without .config. Heap usage parsing and')
		print('         architecture detection may be limited.')

	check_required_config(data, arch_arg)

	try:
		if log_file is not None:
			# Instance for assert log Parsing
			lparser = logParser(elf = elf, log_file = log_file, bin_path = BIN_PATH, config_path = CONFIG_PATH, xip_enabled = xip_enabled, have_ram_kernel_text =have_ram_kernel_text)

			# preprocess the log files
			preprocessLogFile(lparser)

			# Print TRAP output Header information i.e. log_file, dump file, elf files, etc.
			print_trap_output_header(lparser)

			# Function to parse the assert/crash log
			lparser.parse_log()

		elif arch_family_v7r:
			# Calling the Constructor with the initial set of arguments
			rParser = dumpParser(dump_file = dump_file, elf = elf, bin_path = BIN_PATH, config_path = CONFIG_PATH, have_ram_kernel_text = have_ram_kernel_text, debug=False)
			# If the log file not given, Consider parsing using full dump
			rParser.parse_ram_dump()

		else:
			# For architecture other than arm v7-r, we don't support dump parsing.
			print('Warning: Could not determine architecture for dump parsing.')
			print('         Dump parsing supports only armv7-r. Provide .config (-c)')
			print('         with CONFIG_ARCH_FAMILY="armv7-r" or use --arch=armv7-r.')
			usage()
			return None

	except Exception as e:
		print("ERROR:", e)


if __name__ == '__main__':
	main()
