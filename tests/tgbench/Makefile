# TGBENCH: what MTProto costs on an Atari. TGB030.PRG (the 68030: TT, Falcon)
# and TGB000.PRG (the 68000: ST), from common's sources as TLS.OVL builds them.
#   make; python3 run.py WORK MACHINE...
CROSS   ?= m68k-linux-gnu-
CC      := $(CROSS)gcc
GCCINC  := $(shell $(CC) -print-file-name=include 2>/dev/null)
COMMON  ?= ../../build/aera/common
VERSION_STR := $(shell cat ../../VERSION 2>/dev/null)
A       := $(COMMON)/atari
S       := $(COMMON)/src
BS      := $(COMMON)/third_party/bearssl
E       := ../../src/net/telegram
BSSLSRC := $(wildcard $(BS)/src/hash/*.c) $(wildcard $(BS)/src/symcipher/aes_big_*.c) \
           $(BS)/src/symcipher/aes_common.c $(wildcard $(BS)/src/codec/*.c) \
           $(filter-out $(BS)/src/int/i31_montmul.c,$(wildcard $(BS)/src/int/i31_*.c)) $(BS)/src/int/i32_div32.c
BSSLDEF := -DBR_USE_URANDOM=0 -DBR_USE_GETENTROPY=0 -DBR_USE_UNIX_TIME=0 -DBR_USE_WIN32_TIME=0 \
           -DBR_USE_WIN32_RAND=0 -DBR_RDRAND=0 -DBR_LOMUL=1
BASEF   := -Os -fomit-frame-pointer -ffreestanding -fno-builtin -fno-pic -fno-pie \
           -fno-tree-loop-distribute-patterns -fno-store-merging -fdisable-tree-bswap \
           -fno-asynchronous-unwind-tables -ffunction-sections -fdata-sections -w -nostdinc \
           -isystem $(GCCINC) -Istub -I$(A)/include -I$(A) -I$(S) -I$(E) -I$(BS)/inc -I$(BS)/src -I. $(BSSLDEF) '-DTGB_VERSION="$(VERSION_STR)"'
LDBASE  := -nostdlib -static -no-pie -Wl,--emit-relocs -Wl,-T,$(A)/link.ld -Wl,--gc-sections \
           -Wl,--build-id=none -Wl,-z,noexecstack -Wl,--no-warn-rwx-segments
B       := build

all: $(B)/TGB030.PRG $(B)/TGB000.PRG

expected.h: mkexpected.py $(E)/mtp_keys.c
	python3 mkexpected.py > $@

# ---- 68030 ----
O30 := $(B)/030
SRC30 := tgbench.c crypto_tgb.c $(E)/mtp.c $(E)/mtp_keys.c $(E)/tl.c $(E)/tl_gen.c $(E)/mtp_pq.c $(S)/rsa030.c $(S)/dspmodexp.c $(A)/dsprsa.c $(A)/tos.c $(A)/libc.c $(BSSLSRC)
OBJ30 := $(patsubst %.c,$(O30)/%.o,$(notdir $(SRC30))) $(O30)/crt0.o $(O30)/nf.o $(O30)/mont030.o
vpath %.c . $(E) $(S) $(A) $(BS)/src/hash $(BS)/src/symcipher $(BS)/src/codec $(BS)/src/int
$(O30)/%.o: %.c expected.h | $(O30)
	$(CC) -m68030 $(BASEF) -DTGB_030 "-DMTP_MAXPACKET=(128*1024+4096)" -c -o $@ $<
$(O30)/crt0.o: $(A)/crt0.S | $(O30)
	$(CC) -m68030 -DSTACK_SIZE=16384 -c -o $@ $<
$(O30)/nf.o: $(A)/nf.S | $(O30)
	$(CC) -m68030 -c -o $@ $<
$(O30)/mont030.o: $(A)/mont030.S | $(O30)
	$(CC) -m68030 -c -o $@ $<
$(B)/TGB030.elf: $(OBJ30)
	$(CC) -m68030 $(LDBASE) -o $@ $^ -lgcc

# ---- 68000 ----
O00 := $(B)/000
SRC00 := tgbench.c crypto_tgb.c $(E)/mtp.c $(E)/mtp_keys.c $(E)/tl.c $(E)/tl_gen.c $(E)/mtp_pq.c $(A)/tos.c $(A)/libc.c $(A)/ll64.c $(BS)/src/int/i31_montmul.c $(BSSLSRC)
OBJ00 := $(patsubst %.c,$(O00)/%.o,$(notdir $(SRC00))) $(O00)/crt0.o $(O00)/nf.o
$(O00)/%.o: %.c expected.h | $(O00)
	$(CC) -m68000 $(BASEF) "-DMTP_MAXPACKET=(128*1024+4096)" -c -o $@ $<
$(O00)/crt0.o: $(A)/crt0.S | $(O00)
	$(CC) -m68000 -DSTACK_SIZE=16384 -c -o $@ $<
$(O00)/nf.o: $(A)/nf.S | $(O00)
	$(CC) -m68000 -c -o $@ $<
$(B)/TGB000.elf: $(OBJ00)
	$(CC) -m68000 $(LDBASE) -o $@ $^

$(B)/%.PRG: $(B)/%.elf $(COMMON)/tools/elf2tos.py
	PRGFLAGS=7 python3 $(COMMON)/tools/elf2tos.py $< $@

$(O30) $(O00):
	mkdir -p $@
clean:
	rm -rf $(B)
.PHONY: all clean
