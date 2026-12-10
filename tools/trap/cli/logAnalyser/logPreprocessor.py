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
# File : log_preprocessor.py
# Description: Contains preprocessing functions for log files including
# format validation and binary discovery

from __future__ import print_function
from contextlib import contextmanager
from pathlib import Path
from tempfile import TemporaryDirectory

import logAnalyser.logUtils as logUtils


def find_number_of_binaries(parser):
    root = Path(parser.bin_path).resolve()
    debug_files = {}
    for path in sorted(root.glob('*_dbg')):
        target = path.resolve()
        if target.parent == root and target.is_file():
            debug_files[path.name[:-4]] = str(target)

    parser.app_name = []
    parser.g_stext_app = []
    parser.g_etext_app = []
    with open(parser.log_file) as source:
        for row in logUtils.section_lines(source, (logUtils.BIN_ADDR_FXN.strip(),)):
            label, marker, limits = row.partition('] Text Addr : ')
            address, size_marker, size = limits.partition(', Text Size : ')
            if not marker or not size_marker or '[' not in label:
                continue
            try:
                start, length = int(address, 16), int(size)
            except ValueError:
                continue
            if start < 0 or length <= 0 or start + length > 0x100000000:
                continue
            parser.app_name.append(label.rsplit('[', 1)[1])
            parser.g_stext_app.append(start)
            parser.g_etext_app.append(start + length)

    parser.read_all_elf = not parser.app_name and bool(debug_files)
    if parser.read_all_elf:
        parser.app_name = list(debug_files)
    # Log labels are display names. Only use paths discovered inside the binary directory.
    parser.app_elfs = [debug_files.get(name) for name in parser.app_name]
    parser.g_app_idx = len(parser.app_name)


@contextmanager
def preprocessed_log(parser):
    """Strip serial timestamps on a private copy, preserving the captured evidence."""
    original = parser.log_file
    with TemporaryDirectory() as directory:
        cleaned = Path(directory) / 'assert.log'
        with open(original, errors='replace') as source, cleaned.open('w') as output:
            for line in source:
                if line.startswith(('|', '[')):
                    separator = '|' if line[0] == '|' else ']'
                    _, end, rest = line[1:].partition(separator)
                    if end and not rest.startswith(' Text Addr : '):
                        if rest.startswith(' '):
                            # Remove only the single space after the timestamp; any
                            # further indentation is column padding (e.g. the right
                            # aligned NAME column of the task list) and must survive.
                            rest = rest[1:]
                        line = rest
                output.write(line)
        parser.log_file = str(cleaned)
        try:
            find_number_of_binaries(parser)
            yield
        finally:
            parser.log_file = original
