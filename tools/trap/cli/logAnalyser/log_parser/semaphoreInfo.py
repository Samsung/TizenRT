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
"""Parse semaphore assertion dumps and find cycles in recorded wait relations."""
from __future__ import print_function
import re

import logAnalyser.logUtils as logUtils

_WAIT = re.compile(r'^W\s+(\d+)\s+(0x[0-9a-fA-F]+)\((-?\d+),(\d+)\)(?:\s+H\s+(\d+)\((\d+)\))?\s*$')
_HELD = re.compile(r'^H\s+(\d+)\((\d+)\)\s+(0x[0-9a-fA-F]+)\((-?\d+),(\d+)\)\s*$')


def _reachable(graph, start):
    seen = set()
    pending = [start]
    while pending:
        node = pending.pop()
        if node in seen:
            continue
        seen.add(node)
        pending.extend(graph.get(node, ()))
    return seen


def _cycles(edges):
    """Return strongly connected sets, including self-waits, without recursion."""
    graph, reverse = {}, {}
    for waiter, holder, sem in edges:
        graph.setdefault(waiter, set()).add(holder)
        reverse.setdefault(holder, set()).add(waiter)
    remaining = set(graph) | set(reverse)
    cycles = []
    while remaining:
        node = min(remaining)
        component = _reachable(graph, node) & _reachable(reverse, node)
        remaining.difference_update(component)
        if len(component) > 1 or node in graph.get(node, ()):
            cycles.append(component)
    return cycles


def _print_section(lines, complete):
    waits, held, edges, warnings = [], [], set(), []
    for line in lines:
        line = line.strip()
        match = _WAIT.match(line)
        if match:
            waiter, sem, count, flags, holder, refs = match.groups()
            sem = sem.lower()
            waits.append((waiter, sem, count, flags, holder, refs))
            if holder is not None:
                edges.add((int(waiter), int(holder), sem))
            continue
        match = _HELD.match(line)
        if match:
            held.append(match.groups())
        elif line.startswith('TRUNCATED '):
            warnings.append(line)
        elif 'Holder tracking not available' in line:
            warnings.append('Holder tracking is unavailable (CONFIG_PRIORITY_INHERITANCE is disabled).')
        elif line.startswith(('W ', 'H ')):
            warnings.append('Unrecognised semaphore record: ' + line)
    if not complete:
        warnings.append('Semaphore section ends at end of file; the log may be incomplete.')

    print('\nSemaphore information:')
    print('  Count: negative = number of waiters; zero or positive = available count')
    print('  Flags in this log:')
    flag_values = sorted(set(int(wait[3]) for wait in waits) |
                         set(int(item[4]) for item in held))
    for value in flag_values:
        names = [name for bit, name in ((1, 'priority inheritance disabled'),
                                        (2, 'initialized'), (4, 'signaling'),
                                        (8, 'mutex')) if value & bit]
        unknown = value & ~15
        if unknown:
            names.append('unknown bits {}'.format(hex(unknown)))
        print('    {} = {}'.format(value, ', '.join(names) if names else 'none'))
    cycles = _cycles(edges)
    cycle_waits = set()
    if cycles:
        print('  Possible circular waits:')
        for index, component in enumerate(cycles, 1):
            print('    Cycle group {}: PIDs {}'.format(index, ', '.join(str(pid) for pid in sorted(component))))
            for wait in waits:
                waiter, sem, count, flags, holder, refs = wait
                if holder is not None and int(waiter) in component and int(holder) in component:
                    print('      PID {} waits on {} (count: {}, flags: {}) held by PID {} (refs {})'.format(
                        waiter, sem, count, flags, holder, refs))
                    cycle_waits.add(wait)
    else:
        print('  No circular wait found in the recorded holder relationships.')

    other_waits = [wait for wait in waits if wait not in cycle_waits]
    if other_waits or held:
        print('  Other semaphore relationships:' if cycles else '  Semaphore relationships:')
    for waiter, sem, count, flags, holder, refs in other_waits:
        description = '    PID {} waits on {} (count: {}, flags: {})'.format(waiter, sem, count, flags)
        if holder is not None:
            description += '; holder PID {} (refs {})'.format(holder, refs)

        print(description)
    for pid, refs, sem, count, flags in held:
        print('    PID {} holds {} (refs {}, count: {}, flags: {})'.format(pid, sem, refs, count, flags))
    if not waits and not held:
        print('  No semaphore relationships recorded.')

    if any(wait[4] is None for wait in waits):
        warnings.append('Some waiters have no recorded holder; circular waits may be missed.')
    for warning in warnings:
        print('  Warning: ' + warning)


def parse_semaphore_info(parser):
    """Read each semaphore section separately so different crashes never mix."""
    with open(parser.log_file) as searchfile:
        in_section = False
        separators = 0
        lines = []
        for line in searchfile:
            stripped = line.strip()
            if not in_section:
                if stripped == 'Semaphore info':
                    in_section, separators, lines = True, 0, []
                continue
            if stripped == logUtils.partition_string:
                separators += 1
                if separators == 3:
                    _print_section(lines, True)
                    in_section = False
                continue
            if separators >= 1:
                # Ignore the two format-description lines before the data.
                if separators >= 2 or 'Holder tracking not available' in stripped:
                    lines.append(line)
        if in_section:
            _print_section(lines, False)
