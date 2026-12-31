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
############################################################################
# external/cmsis_nn/Makefile
#
#   Copyright (C) 2012 Gregory Nutt. All rights reserved.
#   Author: Gregory Nutt <gnutt@nuttx.org>
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions
# are met:
#
# 1. Redistributions of source code must retain the above copyright
#    notice, this list of conditions and the following disclaimer.
# 2. Redistributions in binary form must reproduce the above copyright
#    notice, this list of conditions and the following disclaimer in
#    the documentation and/or other materials provided with the
#    distribution.
# 3. Neither the name NuttX nor the names of its contributors may be
#    used to endorse or promote products derived from this software
#    without specific prior written permission.
#
# THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
# "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
# LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
# FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
# COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
# INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
# BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS
# OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED
# AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
# LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN
# ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
# POSSIBILITY OF SUCH DAMAGE.
#
############################################################################

-include $(TOPDIR)/.config
-include $(TOPDIR)/Make.defs

ASRCS		=
CSRCS		=

AOBJS		= $(ASRCS:.S=$(OBJEXT))
COBJS		= $(CSRCS:.c=$(OBJEXT))

SRCS		= $(ASRCS) $(CSRCS)
OBJS		= $(AOBJS) $(COBJS)

ifeq ($(CONFIG_WINDOWS_NATIVE),y)
  BIN		= ..\libexternal$(LIBEXT)
else
ifeq ($(WINTOOL),y)
  BIN		= ..\\libexternal$(LIBEXT)
else
  BIN		= ../libexternal$(LIBEXT)
endif
endif

DEPPATH	= --dep-path .

# CMSIS-NN ships as a prebuilt archive per board (no sources in this tree).
# The board directory is selected from CONFIG_ARCH_BOARD (quoted in .config).
DELIM		?= $(strip /)
CMSIS_NN_BOARD_DIR	= $(patsubst "%",%,$(CONFIG_ARCH_BOARD))
ifeq ($(CMSIS_NN_BOARD_DIR),)
CMSIS_NN_BOARD_DIR	= rtl8730e
endif
CMSIS_NN_DIR_NAME_UNQUOTATED	?= $(CMSIS_NN_BOARD_DIR)
CMSIS_NN_LIB		?= lib_cmsis_nn
CMSIS_NN_PREBUILT	= .$(DELIM)$(CMSIS_NN_DIR_NAME_UNQUOTATED)$(DELIM)$(CMSIS_NN_LIB)$(LIBEXT)
CMSIS_NN_EXTRACT_DIR	= cmsisnn_extract

# Common build

VPATH		=

all: .built
.PHONY: depend clean distclean

$(AOBJS): %$(OBJEXT): %.S
	$(call ASSEMBLE, $<, $@)

$(COBJS): %$(OBJEXT): %.c
	$(call COMPILE, $<, $@)

# Extract the prebuilt archive's members and archive them into libexternal.a
# (onert-micro's cmsisnn PAL resolves arm_softmax_s8 / arm_max_pool_s8 / etc.
# from these members at pass1 link time).
#
# FORCE: the recipe must run on EVERY invocation.  On a clean build
# ../libexternal.a is deleted and re-created by the other external/* makes;
# a plain up-to-date .built would skip re-archiving the members into the
# fresh archive and the link would fail with undefined arm_* symbols.
#
# NOTE: the member list MUST be globbed by the shell AFTER the extraction
# runs.  Make expands every recipe line (including a $(eval)$(wildcard) or a
# make-side $(call ARCHIVE,...) argument) before the first recipe line
# executes, so a make-side wildcard sees an empty extract dir on a clean
# build and silently archives nothing -- the link then fails with undefined
# arm_* symbols even though incremental builds pass (stale .o files from the
# previous run satisfy the wildcard at expansion time).  Chaining extract &&
# ar inside one shell command keeps ordering correct.

.PHONY: FORCE
FORCE:

.built: $(CMSIS_NN_PREBUILT) FORCE
	$(Q) rm -rf $(CMSIS_NN_EXTRACT_DIR)
	$(Q) mkdir -p $(CMSIS_NN_EXTRACT_DIR)
	$(Q) (cd $(CMSIS_NN_EXTRACT_DIR) && \
		$(CROSSDEV)ar x ../$(CMSIS_NN_DIR_NAME_UNQUOTATED)/$(CMSIS_NN_LIB)$(LIBEXT) && \
		flock /tmp/ar.lock $(CROSSDEV)ar rcs ../../libexternal$(LIBEXT) ./*.o)
	$(Q) touch .built

.depend: Makefile $(SRCS)
	$(Q) $(MKDEP) $(DEPPATH) "$(CC)" -- $(CFLAGS) -- $(SRCS) >Make.dep
	$(Q) touch $@

depend: .depend

clean:
	$(call DELFILE, .built)

distclean: clean
	$(call DELFILE, Make.dep)
	$(call DELFILE, .depend)
	@find . -name "*.o" -delete

-include Make.dep

