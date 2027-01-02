# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
# EChat's Atari build (make -C atari, or make at the root): the program
# and the rigs' programs:
#   ../build/atari/ECHAT.PRG   EChat: the window (../ui/echat.c, ClaudeST's
#                              copied) over the network core
#                              (tests/hatari/window: run.py)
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
DC      := ../src/net/discord
GW      := ../src/net/gateway
CFLAGS  := -m68000 -Os -fomit-frame-pointer -ffreestanding -fno-builtin -ffunction-sections -fdata-sections \
           -fno-pic -fno-pie -fno-tree-loop-distribute-patterns -fno-store-merging -fdisable-tree-bswap \
           -fno-asynchronous-unwind-tables -Wall -Wno-pointer-sign -DECHAT_TOS \
           -nostdinc -isystem $(GCCINC) -I. -I../src -I../src/net -I$(TG) -I$(DC) \
           -I$(COMMON)/atari/include -I$(COMMON)/atari -I$(COMMON)/src -I$(COMMON)/ui -I../ui \
           "-DMTP_MAXPACKET=(64*1024+4096)"
# the window's dialogs as ClaudeST builds them (its st/Makefile): drawn by
# the CPU on a 68000 (common dialog.c, DLG_CPU), and one click asked of the
# AES in a dialog's loop (DLG_CLICK); they change only common/ui's dialogs
CFLAGS  += -DDLG_CPU -DDLG_CLICK
LDFLAGS := -m68000 -nostdlib -static -no-pie -Wl,--emit-relocs -Wl,-T,$(COMMON)/atari/link.ld \
           -Wl,--build-id=none -Wl,-z,noexecstack -Wl,--no-warn-rwx-segments -Wl,--gc-sections

# the network core: the networks, Telegram's adapter and MTProto
NET     := nets tg_net tg_chats tg_srp tg_thumb tg_link mtp mtp_keys mtp_pq mtp_pq_nw tl tl_gen \
           dc_net dc_msg dc_rest dc_zlib dc_perm gw_net gw_signal gw_wire gw_sha ws http json charset
# the Atari's: the host for the networks, files, TCP, TLS.OVL
ATARI   := echat_host plat_tos libc tos net_tos sting tls_ovl ovl conn util secret ctime futil bigbuf inflate ll64
OBJS    := $(addprefix $(O)/,crt0.o nf.o sting_s.o $(addsuffix .o,$(NET) $(ATARI)))
# the window: ClaudeST's common/ui and common/atari objects (its st/Makefile's
# list; plat_tos.c is EChat's), and charset.c for the network's UTF-8
UI      := cpucheck gem bidi crash help av alert dialog mbar popup aboutbox iconify winset clip dd fontsel panebar \
           text notify aboutline offdraw click hebkey arrowed theme tooltip dlgbuild field eye settings filepick \
           dirlist fsel dirread gem_emu tz country find keepview qr qrdraw icons icons_gem \
           pic jpegdc tjpgd scrfmt scrpens pic_ovl dspjpeg bell progbar statbar
PRGOBJS := $(addprefix $(O)/,crt0_prg.o nf.o sting_s.o crash_s.o echat.o version.o \
           $(addsuffix .o,$(NET) $(ATARI) $(UI)) coro_s.o bell_snd.o)
HDRS    := $(wildcard *.h ../src/*.h ../src/net/*.h $(TG)/*.h $(DC)/*.h $(GW)/*.h $(COMMON)/atari/*.h $(COMMON)/atari/include/*.h \
           $(COMMON)/src/*.h $(COMMON)/ui/*.h ../ui/*.h)

all: $(O)/ECHAT.PRG $(O)/TGNET.TOS $(O)/ECHATT.PRG

# ECHATT.PRG: the rigs' build, ECHAT.PRG with tests/standin's DC (its RSA key,
# a made-up api_id): only the files that know of it are built again
# (-DTG_STANDIN). Never in a release (make dist takes ECHAT.PRG alone)
STOBJS  := $(patsubst $(O)/mtp.o,$(O)/st/mtp.o,$(patsubst $(O)/tg_net.o,$(O)/st/tg_net.o,\
           $(patsubst $(O)/echat_host.o,$(O)/st/echat_host.o,$(PRGOBJS))))
$(O)/ECHATT.PRG: $(O)/echatt.elf $(COMMON)/tools/elf2tos.py
	PRGFLAGS=7 python3 $(COMMON)/tools/elf2tos.py $< $@
$(O)/echatt.elf: $(STOBJS) $(COMMON)/atari/link.ld
	$(CC) $(LDFLAGS) -o $@ $(STOBJS) -lgcc
$(O)/st/%.o: $(TG)/%.c $(HDRS) ../tests/standin/standin_key.h | $(O)
	@mkdir -p $(O)/st
	$(CC) $(CFLAGS) -DTG_STANDIN -c -o $@ $<
$(O)/st/%.o: %.c $(HDRS) | $(O)
	@mkdir -p $(O)/st
	$(CC) $(CFLAGS) -DTG_STANDIN -c -o $@ $<

# the speed rig's build (tests/hatari/speed.py, the guidelines' Speed), not
# in `all` and never in a release:
#   make -C atari speed        ../build/atari/aprof/ECHAT.PRG
# ECHATT.PRG (it reaches tests/standin's stand-in) with common's gem.c and
# the window built with -DAES_PROFILE=20: each stretch of 20 ms or more goes
# to the emulator's console (AESGAP), and the window says where its list's
# bar is (LISTBAR). Linked at ECHAT.PRG's places modulo 256 by common's
# profpad.py (the hub, 17 Nov 2026), so the rig times the layout that
# ships; the objects that differ from ECHAT.PRG's are its --excludes
PO      := $(O)/aprof
PROFOBJS := $(patsubst $(O)/gem.o,$(PO)/gem.o,$(patsubst $(O)/echat.o,$(PO)/echat.o,$(STOBJS)))
PROFDIFF := gem echat
STDIFF  := mtp tg_net echat_host
speed: $(PO)/ECHAT.PRG
$(PO)/ECHAT.PRG: $(PO)/echat.elf $(COMMON)/tools/elf2tos.py
	PRGFLAGS=7 python3 $(COMMON)/tools/elf2tos.py $< $@
$(PO)/echat.elf: $(O)/echat.elf $(PROFOBJS) $(COMMON)/tools/profpad.py $(COMMON)/atari/codepad.S $(COMMON)/atari/link.ld
	python3 $(COMMON)/tools/profpad.py --ship $(O)/echat.elf --out $@ --cpu=-m68000 --dir $(PO)/pads \
	  $(foreach f,$(PROFDIFF),--exclude $(O)/$(f).o --exclude $(PO)/$(f).o) \
	  $(foreach f,$(STDIFF),--exclude $(O)/$(f).o --exclude $(O)/st/$(f).o) \
	  -- $(CC) $(LDFLAGS) $(PROFOBJS) -lgcc
$(PO)/gem.o: $(COMMON)/atari/gem.c $(HDRS) | $(O)
	@mkdir -p $(PO)
	$(CC) $(CFLAGS) -DAES_PROFILE=20 -c -o $@ $<
$(PO)/echat.o: ../ui/echat.c $(HDRS) | $(O)
	@mkdir -p $(PO)
	$(CC) $(CFLAGS) -DAES_PROFILE=20 -c -o $@ $<

# ECHAT.PRG: fast load, program and memory in TT RAM where there is some
$(O)/ECHAT.PRG: $(O)/echat.elf $(COMMON)/tools/elf2tos.py
	PRGFLAGS=7 python3 $(COMMON)/tools/elf2tos.py $< $@

$(O)/echat.elf: $(PRGOBJS) $(COMMON)/atari/link.ld
	$(CC) $(LDFLAGS) -Wl,-Map,$@.map -o $@ $(PRGOBJS) -lgcc

$(O)/echat.o: ../ui/echat.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -c -o $@ $<

# the version the About box shows: ../VERSION as it is (a release raises
# it), as AERA-Atari's repo template has it
$(O)/version.c: ../VERSION mkversion.py | $(O)
	python3 mkversion.py ../VERSION $@
$(O)/version.o: $(O)/version.c
	$(CC) $(CFLAGS) -c -o $@ $<

$(O)/TGNET.TOS: $(O)/tgnet.elf $(COMMON)/tools/elf2tos.py
	PRGFLAGS=7 python3 $(COMMON)/tools/elf2tos.py $< $@

$(O)/tgnet.elf: $(OBJS) $(O)/tgnet.o $(COMMON)/atari/link.ld
	$(CC) $(LDFLAGS) -Wl,-Map,$@.map -o $@ $(OBJS) $(O)/tgnet.o -lgcc

$(O)/tgnet.o: ../tests/hatari/tgnet/tgnet.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -c -o $@ $<

# PALCHG.ACC (tests/hatari/window/palchg.c): the window rig's accessory that changes the screen's pens while EChat runs
# (standin_rig.py --signal ... --only palette); not in `all`, never in a release
palchg: $(O)/PALCHG.ACC
$(O)/PALCHG.ACC: $(O)/palchg.elf $(COMMON)/tools/elf2tos.py
	python3 $(COMMON)/tools/elf2tos.py $< $@
$(O)/palchg.elf: $(addprefix $(O)/,crt0.o nf.o gem.o libc.o tos.o palchg.o) $(COMMON)/atari/link.ld
	$(CC) $(LDFLAGS) -o $@ $(addprefix $(O)/,crt0.o nf.o gem.o libc.o tos.o palchg.o) -lgcc
$(O)/palchg.o: ../tests/hatari/window/palchg.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -c -o $@ $<

# TLSBENCH.TOS (tests/aranym: a key exchange's costs through TLS.OVL's crypto, no network); not in `all`
tlsbench: $(O)/TLSBENCH.TOS
$(O)/TLSBENCH.TOS: $(O)/tlsbench.elf $(COMMON)/tools/elf2tos.py
	PRGFLAGS=7 python3 $(COMMON)/tools/elf2tos.py $< $@
$(O)/tlsbench.elf: $(OBJS) $(O)/tlsbench.o $(COMMON)/atari/link.ld
	$(CC) $(LDFLAGS) -o $@ $(OBJS) $(O)/tlsbench.o -lgcc
$(O)/tlsbench.o: ../tests/aranym/tlsbench.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -DMTP_PQ_NW -c -o $@ $<

$(O)/mtp_pq.o: $(TG)/mtp_pq.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -m68030 -c -o $@ $<
$(O)/mtp.o $(O)/st/mtp.o: CFLAGS += -DMTP_PQ_NW
# the same without the 68030's 64-bit mulu.l, for a 68040 and 68060 (mtp.c's
# pq_begin takes it where echat_host.c's mc_pq_nowide says so)
$(O)/mtp_pq_nw.o: $(TG)/mtp_pq.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -m68060 -DMTP_PQ_NW -c -o $@ $<
$(O)/%.o: $(GW)/%.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -c -o $@ $<

$(O)/%.o: $(DC)/%.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -c -o $@ $<
$(O)/%.o: $(TG)/%.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -c -o $@ $<
$(O)/%.o: ../src/net/%.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -c -o $@ $<
$(O)/%.o: ../ui/%.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -c -o $@ $<
$(O)/%.o: %.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -c -o $@ $<
$(O)/%.o: $(COMMON)/atari/%.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -c -o $@ $<
$(O)/%.o: $(COMMON)/src/%.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -c -o $@ $<
$(O)/%.o: $(COMMON)/ui/%.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -c -o $@ $<
# the photos (DESIGN 3.5): common's pic.c with TJpgDec alone (no PNG, no GIF)
# and the Falcon's DSP for baseline JPEGs (PIC_TJPGD_DSP, common's dspjpeg.c
# with dsp/jpeg.a56; EPDF's way); the dither stays PIC.OVL's or the CPU's
PICFLAGS := -DPIC_NO_PNG -DPIC_NO_GIF -DPIC_TJPGD_DSP -I$(COMMON)/third_party/tjpgd \
            -I$(COMMON)/third_party/nsgif/include
$(O)/pic.o $(O)/jpegdc.o $(O)/tjpgd.o $(O)/dspjpeg.o: CFLAGS += $(PICFLAGS)
$(O)/pic.o $(O)/jpegdc.o $(O)/tjpgd.o $(O)/dspjpeg.o: Makefile	# (their flags are here)
$(O)/%.o: $(COMMON)/third_party/tjpgd/%.c $(HDRS) | $(O)
	$(CC) $(CFLAGS) -c -o $@ $<
$(O)/crt0.o: $(COMMON)/atari/crt0.S | $(O)
	$(CC) -m68000 -DSTACK_SIZE=16384 -c -o $@ $<
# ECHAT.PRG's stack: ClaudeST's 24 KB and TGNET's 16 KB, the window's calls
# and the network's in one program
$(O)/crt0_prg.o: $(COMMON)/atari/crt0.S | $(O)
	$(CC) -m68000 -DSTACK_SIZE=32768 -c -o $@ $<
$(O)/crash_s.o: $(COMMON)/atari/crash.S | $(O)
	$(CC) -m68000 -c -o $@ $<
$(O)/nf.o: $(COMMON)/atari/nf.S | $(O)
	$(CC) -m68000 -c -o $@ $<
$(O)/sting_s.o: $(COMMON)/atari/sting.S | $(O)
	$(CC) -m68000 -c -o $@ $<
# the photos' decode on a stack of its own (common's coro.h)
$(O)/coro_s.o: $(COMMON)/atari/coro.S | $(O)
	$(CC) -m68000 -c -o $@ $<
# the new-message bell's sample, made at build time (common/tools/mkbell.py, EMail's way)
$(O)/bell_snd.o: $(COMMON)/tools/mkbell.py | $(O)
	python3 $(COMMON)/tools/mkbell.py $(O)/bell_snd.c
	$(CC) $(CFLAGS) -c -o $@ $(O)/bell_snd.c

$(O):
	mkdir -p $@

clean:
	rm -rf $(O)
.PHONY: all clean speed tlsbench
