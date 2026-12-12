# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
# EChat's Atari build (make -C atari, or make at the root): the network
# core as ECHAT.PRG links it, and the rigs' programs:
#   ../build/atari/TGNET.TOS   the Telegram adapter without a window
#                              (tests/hatari/tgnet: run.py)
# A stock m68k ELF cross compiler (apt install gcc-m68k-linux-gnu); no
# MiNTLib: the program is freestanding and common's elf2tos.py writes the
# TOS header. The code is 68000 code, one program for every Atari (the
# guidelines, 7.4), except mtp_pq.c: pq's factoring runs only on the Direct
# connection, which needs a 68020 or better (TLS.OVL), and the 68030's
# mulu.l makes it three times faster.

CROSS   ?= m68k-linux-gnu-
CC      := $(CROSS)gcc
GCCINC  := $(shell $(CC) -print-file-name=include 2>/dev/null)
COMMON  ?= ../common
O       := ../build/atari
TG      := ../src/net/telegram
CFLAGS  := -m68000 -Os -fomit-frame-pointer -ffreestanding -fno-builtin -ffunction-sections -fdata-sections \
           -fno-pic -fno-pie -fno-tree-loop-distribute-patterns -fno-store-merging -fdisable-tree-bswap \
           -fno-asynchronous-unwind-tables -Wall -Wno-pointer-sign -DECHAT_TOS \
           -nostdinc -isystem $(GCCINC) -I. -I../src -I../src/net -I$(TG) \
           -I$(COMMON)/atari/include -I$(COMMON)/atari -I$(COMMON)/src -I$(COMMON)/ui \
           "-DMTP_MAXPACKET=(64*1024+4096)"
LDFLAGS := -m68000 -nostdlib -static -no-pie -Wl,--emit-relocs -Wl,-T,$(COMMON)/atari/link.ld \
           -Wl,--build-id=none -Wl,-z,noexecstack -Wl,--no-warn-rwx-segments -Wl,--gc-sections

# the network core: the networks, Telegram's adapter and MTProto
NET     := nets tg_net tg_link tg_chats mtp mtp_keys mtp_pq tl tl_gen
# the Atari's: the host for the networks, files, TCP, TLS.OVL
ATARI   := echat_host plat_tos libc tos net_tos sting tls_ovl ovl conn util secret ctime futil bigbuf inflate
OBJS    := $(addprefix $(O)/,crt0.o nf.o sting_s.o $(addsuffix .o,$(NET) $(ATARI)))
HDRS    := $(wildcard *.h ../src/*.h ../src/net/*.h $(TG)/*.h $(COMMON)/atari/*.h $(COMMON)/atari/include/*.h \
           $(COMMON)/src/*.h)

all: $(O)/TGNET.TOS

$(O)/TGNET.TOS: $(O)/tgnet.elf $(COMMON)/tools/elf2tos.py
	PRGFLAGS=7 python3 $(COMMON)/tools/elf2tos.py $< $@

$(O)/tgnet.elf: $(OBJS) $(O)/tgnet.o $(COMMON)/atari/link.ld
	$(CC) $(LDFLAGS) -Wl,-Map,$@.map -o $@ $(OBJS) $(O)/tgnet.o -lgcc

$(O)/tgnet.o: ../tests/hatari/tgnet/tgnet.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -c -o $@ $<

$(O)/mtp_pq.o: $(TG)/mtp_pq.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -m68030 -c -o $@ $<
$(O)/%.o: $(TG)/%.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -c -o $@ $<
$(O)/%.o: ../src/net/%.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -c -o $@ $<
$(O)/%.o: %.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -c -o $@ $<
$(O)/%.o: $(COMMON)/atari/%.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -c -o $@ $<
$(O)/%.o: $(COMMON)/src/%.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -c -o $@ $<
$(O)/crt0.o: $(COMMON)/atari/crt0.S | $(O)
	$(CC) -m68000 -DSTACK_SIZE=16384 -c -o $@ $<
$(O)/nf.o: $(COMMON)/atari/nf.S | $(O)
	$(CC) -m68000 -c -o $@ $<
$(O)/sting_s.o: $(COMMON)/atari/sting.S | $(O)
	$(CC) -m68000 -c -o $@ $<

$(O):
	mkdir -p $@

clean:
	rm -rf $(O)
.PHONY: all clean
