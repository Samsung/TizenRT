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
import re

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
                start = int(address, 16)
                # Some captures split the decimal length with a serial padding block.
                length = int(re.sub(r'(?<=\d) {154,157}(?=\d)', '', size))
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
        # Escape undecodable bytes even on code pages that cannot encode U+FFFD.
        with open(original, errors='backslashreplace') as source, cleaned.open('w') as output:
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
                output.write(strip_padding_corruption(line))
        parser.log_file = str(cleaned)
        try:
            yield
        finally:
            parser.log_file = original


# Affected serial captures insert 157 spaces after column 80. Preserve
# adjacent spaces and the variable-width padding before the first task name.
_SERIAL_COLUMN = 80
_SERIAL_PADDING = ' ' * 157


def strip_padding_corruption(line):
    if line.startswith(_SERIAL_PADDING, _SERIAL_COLUMN) and line[:_SERIAL_COLUMN].strip():
        return line[:_SERIAL_COLUMN] + line[_SERIAL_COLUMN + len(_SERIAL_PADDING):]
    return line


def crash_boundaries(lines):
    """Return offsets of subsequent crashes and a lower bound on the dump count."""
    starts = []
    assertions = task_lists = 0
    seen_banner = seen_body = False
    for index, line in enumerate(lines):
        heading = line.strip()
        if heading == 'List of all tasks in the system':
            task_lists += 1
            seen_body = True
            continue

        if heading == logUtils.assertion_details.strip():
            if not index or lines[index - 1].strip() != logUtils.partition_string:
                continue
            # A bannerless assertion can precede the first intact banner.
            if seen_banner or seen_body:
                starts.append(index - 1)
            seen_banner = True
            seen_body = False
        elif logUtils.assertion_line.match(line):
            assertions += 1
            # The first assertion belongs to its banner. A second assertion
            # without an intervening banner starts another crash.
            if seen_body:
                separator = index and lines[index - 1].strip() == logUtils.partition_string
                starts.append(index - 1 if separator else index)
            seen_body = True

    return starts, max(assertions, task_lists)


@contextmanager
def crash_sections(parser):
    """Keep the preamble with crash #1 and each dump's trailing data with that crash."""
    original = parser.log_file
    with open(original, errors='replace') as source:
        lines = source.readlines()
    chunk_starts, dumps = crash_boundaries(lines)
    count = len(chunk_starts) + 1
    if dumps > count:
        print('Warning: %d crash dumps found but only %d crash sections;'
              ' dumps may have merged' % (dumps, count))
    if chunk_starts:
        with TemporaryDirectory() as directory:
            bounds = [0] + chunk_starts + [len(lines)]
            sections = []
            for number, (begin, end) in enumerate(zip(bounds, bounds[1:]), 1):
                section = Path(directory) / ('crash_%d.log' % number)
                with section.open('w') as output:
                    output.writelines(lines[begin:end])
                sections.append(str(section))
            parser.log_file = sections[0]
            try:
                yield sections
            finally:
                parser.log_file = original
    else:
        yield [original]
