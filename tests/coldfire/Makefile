# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
# EChat's network core as ColdFire code (-mcpu=5475, the FireBee's MCF5474) under qemu-m68k -cpu
# cfv4e, built on common/tests/coldfire's stand-ins for the C library and Linux calls (rt.S, libc.c),
# and the same test built for the host: make test (run from the repository's root as `make test-cf`)
CROSS  ?= m68k-linux-gnu-
CC     := $(CROSS)gcc
GCCINC := $(shell $(CC) -print-file-name=include 2>/dev/null)
R      := ../..
C      := $(R)/common
CT     := $(C)/tests/coldfire
TG     := $(R)/src/net/telegram
B      := $(R)/build/cftest
QEMU   ?= qemu-m68k -cpu cfv4e
CF     := -mcpu=5475 -O2 -fomit-frame-pointer -ffreestanding -fno-builtin -fno-pic -fno-pie \
          -fno-tree-loop-distribute-patterns -nostdinc -isystem $(GCCINC) -I$(C)/atari/include -I$(C)/src \
          -I$(CT) -I$(R)/src/net -I$(TG) -Wall -Wno-pointer-sign
OBJ    := test_core mtp_pq mtp_pq_nw tg_chats tl tl_gen
HOSTCC ?= cc

test: $(B)/test_core $(B)/test_core_host
	$(QEMU) $(B)/test_core > $(B)/core_cf.txt
	$(B)/test_core_host > $(B)/core_host.txt
	cmp $(B)/core_cf.txt $(B)/core_host.txt
	@tail -1 $(B)/core_cf.txt
	@echo "core: pq's two copies and tg_chat_id as ColdFire code give the host's lines"

$(B)/test_core: $(addprefix $(B)/,$(addsuffix .o,$(OBJ))) $(B)/rt.o $(B)/libc.o $(B)/ll64.o
	$(CC) -mcpu=5475 -nostdlib -static -no-pie -Wl,-z,noexecstack -o $@ $^
$(B)/test_core.o: test_core.c | $(B)
	$(CC) $(CF) -DMTP_PQ_NW -c -o $@ $<
$(B)/mtp_pq.o: $(TG)/mtp_pq.c | $(B)
	$(CC) $(CF) -c -o $@ $<
$(B)/mtp_pq_nw.o: $(TG)/mtp_pq.c | $(B)
	$(CC) $(CF) -DMTP_PQ_NW -c -o $@ $<
$(B)/%.o: $(TG)/%.c | $(B)
	$(CC) $(CF) -c -o $@ $<
$(B)/rt.o: $(CT)/rt.S | $(B)
	$(CC) -mcpu=5475 -c -o $@ $<
$(B)/libc.o: $(CT)/libc.c | $(B)
	$(CC) $(CF) -c -o $@ $<
$(B)/ll64.o: $(C)/atari/ll64.c | $(B)
	$(CC) $(CF) -c -o $@ $<

# the host's: both copies of mtp_pq.c, the same test
$(B)/test_core_host: test_core.c $(TG)/mtp_pq.c $(TG)/tg_chats.c $(TG)/tl.c $(TG)/tl_gen.c | $(B)
	$(HOSTCC) -O1 -Wall -DHOST -I$(C)/src -I$(R)/src/net -I$(TG) -I$(C)/third_party/bearssl/inc -c -o $(B)/pq_h.o $(TG)/mtp_pq.c
	$(HOSTCC) -O1 -Wall -DMTP_PQ_NW -I$(C)/src -I$(R)/src/net -I$(TG) -c -o $(B)/pq_h_nw.o $(TG)/mtp_pq.c
	$(HOSTCC) -O1 -Wall -DHOST -I$(C)/src -I$(R)/src/net -I$(TG) -DMTP_PQ_NW -o $@ test_core.c $(B)/pq_h.o $(B)/pq_h_nw.o \
	    $(TG)/tg_chats.c $(TG)/tl.c $(TG)/tl_gen.c

$(B):
	mkdir -p $@
.PHONY: test
