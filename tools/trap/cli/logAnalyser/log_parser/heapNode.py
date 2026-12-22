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
# Description: It contains heap node class which helps in parsing kernel and user heap corruption from log file

from __future__ import print_function
import re

import logAnalyser.logUtils as logUtils

HEAP_HEADING = re.compile(r'Checking (kernel|app(?: \d+)?) heap for corruption')
CORRUPTION_MARKERS = ('Heap corruption detected', 'ERROR: Backward traversal of heap')


def heap_sections(source):
    """Bound each heap check so an incomplete node cannot consume the next heap."""
    heap = None
    rows = []
    for line in source:
        match = HEAP_HEADING.fullmatch(line.strip())
        if match:
            if heap is not None:
                yield heap, iter(rows)
            heap = match.group(1).replace('app', 'application')
            rows = []
        elif heap is not None:
            if line.strip() == logUtils.partition_string:
                if rows:
                    yield heap, iter(rows)
                    heap = None
            elif line.strip():
                rows.append(line)
    if heap is not None:
        yield heap, iter(rows)


class heap_node:
    def __init__(self, node_info, parser):
        #Split node data using "," and parse info
        node_info = node_info.split(",")
        addr_at = node_info[0].index("addr =") + len("addr =")
        type_at = node_info[1].index("type =") + len("type =")
        size_at = node_info[2].index("size =") + len("size =")
        prec_add_at = node_info[3].index("preceding size =") + len("preceding size =")

        # mm_dump_node marks stack allocations with a negative PID and
        # appends "'s stack" to the owner's name.
        owner = re.search(r'owner pid =\s*(-?\d+)\s*(?:\((.*)\))?\s*$', node_info[4])
        if not owner:
            raise ValueError('Missing heap owner PID')
        pid = int(owner.group(1))
        name = owner.group(2)
        if pid < 0 and name and name.endswith("'s stack"):
            name = name[:-len("'s stack")]
        self.ownerpid = str(abs(pid)) + (' (' + name + ')' if name else '')
        self.stacknode = 'O' if pid < 0 else 'X'

        alloca_at = node_info[5].index("allocated by code at addr = ")+len("allocated by code at addr = ")

        self.addr = node_info[0][addr_at:].replace(" ","")

        self.isAllocated = "O"
        if node_info[1][type_at:].replace(" ","") == "F" or node_info[1][type_at:].replace(" ","") == "f":
            self.isAllocated = "X"

        self.size = node_info[2][size_at:].replace(" ","")
        self.preceding_size = node_info[3][prec_add_at:].replace(" ","")

        self.allocAt =  node_info[5][alloca_at:].replace(" ","")

        symbol = logUtils.resolve_address(parser, int(self.allocAt, 16))
        self.filename = (symbol.location or symbol.function) if symbol else None

    def print_info(self):
        print("\tAddress        : ", self.addr)
        print("\tAllocated node : ", self.isAllocated)
        print("\tSize           : ", self.size)
        print("\tPreceding size : ", self.preceding_size)
        print("\tOwner pid      : ", self.ownerpid)
        print("\tStack node     : ", self.stacknode)
        print("\tAllocated by   : ", self.allocAt + " (" + (self.filename or '??') +")")

def parseCorruptHeapInfo(line, searchfile, parser):
    heap_corrupted =  False
    while line != "No more lines" and 'Heap start =' in line:
        #Read start and end address from heap
        heap_start_at =  line.index("Heap start = ") + len("Heap start = ")
        start_info = line[heap_start_at:].split(' ')
        heap_start_add = start_info[0]
        heap_end_add = start_info[-1].strip()
        line = next(searchfile, "No more lines")
        print("Checking corruption ({} - {}) : ".format(heap_start_add,heap_end_add), end="")

        if '#######' in line:
            line = next(searchfile, "No more lines")

        # The firmware advances to the next region only after a successful check.
        if 'No heap corruption detected' in line or 'Heap start =' in line:
            print("Heap NOT corrupted")
            continue
        if not any(marker in line for marker in CORRUPTION_MARKERS):
            print("Heap check incomplete.")
            break

        if 'Heap corruption detected in mm_heapstart node' in line:
            heap_corrupted = True
            print("Heap corruption detected in heap start node")
            while 'HEAP START NODE' not in line:
                line = next(searchfile)
            node_info = ""
            while ('HEAP START NODE' in line):
                node_info+= line[:-1] + ","
                line =next(searchfile)
            print("  Heap Start Node : ")
            start_heap_node = heap_node(node_info, parser)
            start_heap_node.print_info()
 
        elif 'Heap corruption detected.' in line:
            heap_corrupted = True
            print("Heap corrupted")
            line = next(searchfile)

            while 'Forward traversal of heap' in line:
                line = next(searchfile)
                if ('==========' in line):
                    line =next(searchfile)

                    # PREV TO PREV NODE ends with PREV NODE but is one node farther back.
                    while 'PREV TO PREV NODE' in line:
                        line = next(searchfile)

                    #Parse previous, current and next node
                    node_info = ""
                    while ('PREV NODE' in line):
                        node_info+= line[:-1] + ","
                        line =next(searchfile)
                    print("  Previous Node : ")
                    prev_heap_node = heap_node(node_info, parser)
                    prev_heap_node.print_info()

                    node_info = ""
                    while ('CORRUPT NODE' in line):
                        node_info+= line[:-1] + ","
                        line =next(searchfile)
                    curr_heap_node = heap_node(node_info, parser)

                    while 'CORRUPT NODE' not in line and 'HEAP END NODE'  not in line:
                        line = next(searchfile)

                    if 'CORRUPT NODE' not in line:
                        print(" Corrupt Node : ")
                        curr_heap_node.print_info()

                    if ('CORRUPT NODE' in line):
                        node_info = ""
                        while ('CORRUPT NODE' in line):
                            node_info+= line[:-1] + ","
                            line =next(searchfile)
                        curr_heap_node_2 = heap_node(node_info, parser)

                        if(curr_heap_node.addr != curr_heap_node_2.addr):
                            print(" Corrupt Node 1 : ")
                            curr_heap_node.print_info()
                            print(" Corrupt Node 2: ")
                            curr_heap_node_2.print_info()
                        else:
                            print(" Corrupt Node : ")
                            curr_heap_node.print_info()

                        node_info = ""
                        while ('PREV NODE' in line):
                            node_info+= line[:-1] + ","
                            line =next(searchfile)
                        print("  Next Node : ")
                        next_heap_node = heap_node(node_info, parser)
                        next_heap_node.print_info()

                    elif ('HEAP END NODE' in line):
                        node_info = ""
                        while ('HEAP END NODE' in line):
                            node_info+= line[:-1] + ","
                            line =next(searchfile)
                        print("  Next Node : ")
                        next_heap_node = heap_node(node_info, parser)
                        next_heap_node.print_info()
            print()
        else:
            # A corrupt end node or backward-only failure has no forward node pair.
            print(line.strip())
            heap_corrupted = True
    return heap_corrupted
