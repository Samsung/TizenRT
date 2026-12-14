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
# File : heapNode.py
# Description: It act as utility for dumpParser and logParser module

from __future__ import print_function
import os
import subprocess
from bisect import bisect_right
from collections import namedtuple

ksymbol_lookup_table = []  # Includes data and linker symbols used by dumpParser.
CodeSymbol = namedtuple('CodeSymbol', 'start size name')
code_tables = {}


def setup_symbol_table(map_file):
	"""Load the existing three-column system map used by RAM dump analysis."""
	if not os.path.exists(map_file):
		return
	with open(map_file) as source:
		symbols = []
		for line in source:
			fields = line.split(None, 2)
			if len(fields) == 3 and '$' not in fields[2]:
				symbols.append((int(fields[0], 16), fields[2].strip()))
	ksymbol_lookup_table[:] = symbols


def _read_log_symbols(elf, kernel):
	"""Keep executable symbols separate from data with overlapping ELF offsets."""
	result = subprocess.run(['nm', '--defined-only', '-n', '-S', '-C', elf],
							stdout=subprocess.PIPE, check=True, text=True, errors='replace')
	code = []
	kernel_symbols = []
	for line in result.stdout.splitlines():
		fields = line.split(None, 2)
		if len(fields) != 3:
			continue
		start, size_or_type, rest = fields
		if len(size_or_type) == 1:
			kind, name, size = size_or_type, rest, 0
		else:
			kind, name = rest.split(None, 1)
			size = int(size_or_type, 16)
		if name.startswith('$'):
			continue
		start = int(start, 16)
		if kernel:
			kernel_symbols.append((start, name))
		if kind in ('T', 't', 'W', 'w'):
			code.append(CodeSymbol(start, size, name))
	# At the same address prefer a sized function over a linker label.
	code.sort()
	return kernel_symbols, ([symbol.start for symbol in code], code)


def load_log_symbols(elf, index, cache=None):
	"""Bind a per-capture ELF table to the binary index in the current crash."""
	key = (elf, index == 0)
	if cache is not None and key in cache:
		symbols, code_tables[index] = cache[key]
	else:
		symbols, code_tables[index] = _read_log_symbols(*key)
		if cache is not None:
			cache[key] = symbols, code_tables[index]
	if index == 0:
		ksymbol_lookup_table[:] = symbols


def code_symbol(index, address):
	starts, symbols = code_tables.get(index, ((), ()))
	pos = bisect_right(starts, address) - 1
	if pos >= 0:
		symbol = symbols[pos]
		if address == symbol.start or address - symbol.start < symbol.size:
			return symbol.name
	return None


def lookup_source_lines(elf, addresses):
	"""Feed addresses on stdin so large stack dumps use one binutils process per ELF."""
	addresses = list(addresses)
	result = subprocess.run(['arm-none-eabi-addr2line', '-f', '-C', '-e', elf],
							input=''.join(hex(address) + '\n' for address in addresses),
							stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, errors='replace')
	output = result.stdout.splitlines()
	if result.returncode or len(output) != 2 * len(addresses):
		return dict.fromkeys(addresses, (None, None))
	locations = {}
	for address, function, location in zip(addresses, output[::2], output[1::2]):
		locations[address] = (function if function and function != '??' and not function.startswith('$') else None,
							  location if location and not location.startswith('??:') else None)
	return locations


# Function to return the address of a Symbol from mapping table
# Returns None if the symbol is not present in the table (instead of
# raising an IndexError when the symbol is not found).
def get_address_of_symbol(symbol, debug=False):
	if not ksymbol_lookup_table:
		return None
	i = 0
	n = len(ksymbol_lookup_table)
	while i < n and ksymbol_lookup_table[i][1] != symbol:
		i = i + 1
	if i >= n:
		return None
	if debug:
		print("Address of symbol {0:x} {1}".format(ksymbol_lookup_table[i][0], symbol))
	return ksymbol_lookup_table[i][0]

# Function to search for a address from "Address to Symbol" mapping table
# Apply Generic binary search
def symbol_table_lookup(addr, symbol_size=0):
	if (addr is None):
		return ('(Invalid address)', 0x0)

	low, high = 0, len(ksymbol_lookup_table)
	while low < high:
		mid = (low + high) // 2
		if ksymbol_lookup_table[mid][0] <= addr:
			low = mid + 1
		else:
			high = mid

	index = low - 1
	if index < 0:
		return None
	start, name = ksymbol_lookup_table[index]
	if low == len(ksymbol_lookup_table):
		return (name, 0) if addr == start else None
	if symbol_size:
		return name, ksymbol_lookup_table[low][0] - start
	return name, addr - start
