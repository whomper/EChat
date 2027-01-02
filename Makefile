# EChat: the host tests, and the Atari programs so far: TGBENCH (phase 0's
# measurements). ECHAT.PRG comes in phase 1a.
#   src/net/net.h          the networks' interface (EChat's core knows only it)
#   src/net/telegram/      the Telegram network: MTProto, TL, its schema
#   make                   binary/TGBENCH.TOS, and the Atari build (atari/Makefile:
#                          build/atari/TGNET.TOS, the adapter's rig); needs m68k-linux-gnu-gcc
#   make test              the host tests (gcc only)
#   make test-cf           the network core as ColdFire code under qemu-m68k -cpu cfv4e (the FireBee)
#   make check060          ECHAT.PRG without the 64-bit mulu.l/divu.l a 68060 traps (needs the cross compiler)
#   make itest             the adapter against tests/standin's stand-in DC
#   make firebee           build/cf/ECHAT.PRG, the FireBee's (ColdFire)
#   make dist              dist/: echat-<version>.zip and echat-<version>-firebee.zip
#   make help              binary/ECHAT.HYP, the guide (HCP=/path/to/hcp)
CC ?= gcc
SAN = -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Wall -Wextra
B = build
TG = src/net/telegram
TGT = tools/telegram
# common/: AERA-Atari's shared code, a subtree (tools/sync-common.sh)
COMMON ?= common
VERSION_STR := $(shell cat VERSION)

all: binary/TGBENCH.TOS atari

atari: $(TG)/tl_gen.c
	$(MAKE) -C atari


# ---- TGBENCH: TGB030.PRG, the 68030's, as a TOS program ----
binary/TGBENCH.TOS: FORCE $(TG)/tl_gen.c
	$(MAKE) -C tests/tgbench build/TGB030.PRG COMMON=$(abspath $(COMMON))
	@mkdir -p binary
	cp tests/tgbench/build/TGB030.PRG $@
FORCE:

# ECHAT.HYP, the guide (the AERA guidelines, 4.3): docs/GUIDE.md through
# common's mkhelp.py, the family's front page (common/tools/helpfront.py,
# from docs/front.json, once common/help/ECHAT.IMG, EChat's banner, is in
# common; until then the guide's own Main page), then hcp, ST-Guide's
# compiler (common/tools/build-hcp.sh builds it):
#   make help HCP=/path/to/hcp
# It fails when the guide doesn't show the version in VERSION.
HCP ?= hcp
HCP_RUN := $(if $(findstring /,$(HCP)),$(abspath $(HCP)),$(HCP))
help: binary/ECHAT.HYP
.PHONY: icons help
binary/ECHAT.HYP: docs/GUIDE.md $(COMMON)/tools/mkhelp.py VERSION docs/front.json docs/help/WINDOW.IMG \
		$(COMMON)/tools/helpfront.py $(wildcard $(COMMON)/help/ECHAT.IMG)
	@mkdir -p binary $(B)
	python3 -I $(COMMON)/tools/mkhelp.py docs/GUIDE.md VERSION $(B)/ECHAT.STG --app EChat \
		--database "EChat - chats on your Atari" --help-page Keys
	@if [ -f $(COMMON)/help/ECHAT.IMG ]; then \
		echo "python3 -I $(COMMON)/tools/helpfront.py page docs/front.json $(B)/ECHAT.STG $(B)/ECHAT.STG"; \
		python3 -I $(COMMON)/tools/helpfront.py page docs/front.json $(B)/ECHAT.STG $(B)/ECHAT.STG; \
	else \
		echo "NOTE  no $(COMMON)/help/ECHAT.IMG yet: the guide's own Main page, not the family's front page"; \
	fi
	@grep -qF '@$$VER: ECHAT.HYP $(VERSION_STR)' $(B)/ECHAT.STG && \
		grep -qF '@node "Main" "EChat $(VERSION_STR)"' $(B)/ECHAT.STG || \
		{ echo "ECHAT.STG doesn't show the version $(VERSION_STR) (VERSION)"; exit 1; }
	cd $(B) && $(HCP_RUN) -o $(abspath $@) ECHAT.STG

# the release (.github/workflows/release.yml): echat-x.y.zip with EChat,
# the family's overlays as they come with common/ (never built here: TLS.OVL
# for the Direct connection, TLS060.OVL its 68060 build, PIC.OVL the photos'
# decoder), the guide, and the desktop icons; names in lower case, as the
# family's zips. Never ECHATT.PRG (the rigs' build)
DIST    := build/atari/ECHAT.PRG $(COMMON)/tlsovl/tls.ovl $(COMMON)/tlsovl/tls060.ovl \
           $(COMMON)/picovl/pic.ovl $(COMMON)/certs/CACERT.PEM binary/ECHAT.HYP binary/ECHAT.REF
ICONS   := icons/ECHAT.RSC icons/ECHATNV.RSC icons/ECHAT.ICN icons/ECHATMK.ICN
lc = $(shell basename $(1) | tr A-Z a-z)
# the FireBee's package (decided 22 Nov 2026: native, a zip of its own, the same file names): ECHAT.PRG as
# ColdFire code (common's mkfirebee.py, --chdir atari: its rules over atari/Makefile's), TLS.OVL as common's
# tlsfb.ovl under its standard name, no PIC.OVL (pic_ovl.c never loads it where _CF_ is set: the CPU's own
# path draws photos, and the FireBee has no DSP) and no tls060.ovl
firebee: atari
	python3 -I $(COMMON)/tools/mkfirebee.py --chdir atari --elf ../build/atari/echat.elf --outdir ../build/cf/ build/cf/ECHAT.PRG
FBDIST  := build/cf/ECHAT.PRG $(COMMON)/tlsovl/tlsfb.ovl $(COMMON)/certs/CACERT.PEM binary/ECHAT.HYP binary/ECHAT.REF
# what `dist` puts in each zip, by the same DIST/FBDIST/ICONS and lc rules (FireBee: tlsfb.ovl as tls.ovl), one
# "zip/name" or "fb/name" a line: tests/zipcheck.py reads it (`make test-zip`), so it runs without hcp or a build
zip-list:
	@$(foreach f,$(DIST),echo zip/$(call lc,$(f));) $(foreach f,$(ICONS),echo zip/icons/$(call lc,$(f));) \
	$(foreach f,$(patsubst %/tlsfb.ovl,%/tls.ovl,$(FBDIST)),echo fb/$(call lc,$(f));) $(foreach f,$(ICONS),echo fb/icons/$(call lc,$(f));) true

dist: all help firebee
	rm -rf dist
	mkdir -p dist/zip/icons dist/fb/icons
	$(foreach f,$(DIST),cp $(f) dist/zip/$(call lc,$(f)) &&) true
	$(foreach f,$(ICONS),cp $(f) dist/zip/icons/$(call lc,$(f)) &&) true
	cd dist/zip && zip -q -9 -X -r ../echat-$(VERSION_STR).zip .
	$(foreach f,$(FBDIST),cp $(f) dist/fb/$(call lc,$(f)) &&) true
	mv dist/fb/tlsfb.ovl dist/fb/tls.ovl
	$(foreach f,$(ICONS),cp $(f) dist/fb/icons/$(call lc,$(f)) &&) true
	cd dist/fb && zip -q -9 -X -r ../echat-$(VERSION_STR)-firebee.zip .
	rm -rf dist/zip dist/fb

# ---- Telegram: the TL tables from the pinned schema ----
$(TG)/tl_gen.c $(TG)/tl_gen.h: $(TGT)/tlgen.py $(TGT)/tl-subset.txt $(TG)/schema/PIN $(TG)/schema/telegram_api.tl $(TG)/schema/mtproto_api.tl
	python3 $(TGT)/tlgen.py $(TG)/schema $(TGT)/tl-subset.txt $(TG)

$(B):
	mkdir -p $(B)

$(B)/test_tl: tests/telegram/tl/test_tl.c $(TG)/tl.c $(TG)/tl_gen.c $(TG)/tl.h $(TG)/tl_gen.h | $(B)
	$(CC) $(SAN) -DTL_NAMES -o $@ tests/telegram/tl/test_tl.c $(TG)/tl.c $(TG)/tl_gen.c

test-tl: $(B)/test_tl
	python3 tests/telegram/tl/test_tlgen.py
	for s in 1 2 3 4 5; do python3 tests/telegram/tl/mkobjects.py $(TG)/schema $(TG)/tl_gen.h 4000 $$s $(B)/objs.bin && $(B)/test_tl $(B)/objs.bin || exit 1; done

# ---- Telegram: MTProto on the build machine, with common's BearSSL (TLS.OVL's) ----
BEAR = $(COMMON)/third_party/bearssl
BEAR_SRC = $(shell find $(BEAR)/src -name '*.c')
BEAR_OBJ = $(patsubst $(BEAR)/src/%.c,$(B)/bear/%.o,$(BEAR_SRC))
HOSTINC = -I$(BEAR)/inc -I$(BEAR)/src -I$(TG) -Isrc/net -I$(COMMON)/src -Isrc
MTP_CORE = $(TG)/mtp.c $(TG)/mtp_pq.c $(TG)/mtp_keys.c $(TG)/tl.c $(TG)/tl_gen.c $(TG)/tg_link.c $(TG)/tg_chats.c $(TG)/tg_srp.c $(TG)/tg_thumb.c \
           $(COMMON)/src/inflate.c $(COMMON)/src/util.c
MTP_SRC = $(MTP_CORE) host/telegram/crypto_bearssl.c

$(B)/bear/%.o: $(BEAR)/src/%.c
	@mkdir -p $(dir $@)
	$(CC) -O2 -I$(BEAR)/inc -I$(BEAR)/src -c $< -o $@

$(B)/libbear.a: $(BEAR_OBJ)
	ar rcs $@ $^

$(B)/test_mtp: tests/telegram/mtp/test_mtp.c $(MTP_SRC) $(TG)/mtp.h $(TG)/mtp_crypto.h $(B)/libbear.a | $(B)
	$(CC) $(SAN) $(HOSTINC) -o $@ tests/telegram/mtp/test_mtp.c $(MTP_SRC) $(B)/libbear.a

# the same tests through common's tlscrypto.c (TLS.OVL 1.26's entries)
TLSC_SRC = $(MTP_CORE) host/telegram/crypto_tlsc.c $(COMMON)/src/tlscrypto.c
$(B)/test_mtp_tlsc: tests/telegram/mtp/test_mtp.c $(TLSC_SRC) $(TG)/mtp.h $(TG)/mtp_crypto.h $(B)/libbear.a | $(B)
	$(CC) $(SAN) $(HOSTINC) -I$(COMMON)/src -o $@ tests/telegram/mtp/test_mtp.c $(TLSC_SRC) $(B)/libbear.a

$(B)/dhprime.hex: $(TG)/mtp_keys.c | $(B)
	python3 -c "import re;s=open('$(TG)/mtp_keys.c').read().split('mtp_dh_prime')[1];print(''.join('%02x'%int(x,16) for x in re.findall(r'0x([0-9a-f]{2})',s)))" > $@

# mtp_pq.c's second copy, for a 68040 and 68060 (-DMTP_PQ_NW: no 64-bit mulu.l), against the first
$(B)/pq_nw.o: $(TG)/mtp_pq.c $(TG)/mtp.h | $(B)
	$(CC) $(SAN) $(HOSTINC) -DMTP_PQ_NW -c -o $@ $<
$(B)/test_pq_nw: tests/telegram/mtp/test_pq_nw.c $(TG)/mtp_pq.c $(B)/pq_nw.o $(TG)/mtp.h | $(B)
	$(CC) $(SAN) $(HOSTINC) -DMTP_PQ_NW -c -o $(B)/pq_030.o $(TG)/mtp_pq.c -UMTP_PQ_NW
	$(CC) $(SAN) $(HOSTINC) -DMTP_PQ_NW -o $@ tests/telegram/mtp/test_pq_nw.c $(B)/pq_030.o $(B)/pq_nw.o

test-mtp: $(B)/test_mtp $(B)/test_mtp_tlsc $(B)/dhprime.hex $(B)/test_pq_nw
	$(B)/test_pq_nw
	for s in 1 2 3; do python3 tests/telegram/mtp/ref.py $$s $(B)/dhprime.hex > $(B)/vectors.txt && $(B)/test_mtp $(B)/vectors.txt && $(B)/test_mtp_tlsc $(B)/vectors.txt || exit 1; done

# the live check on Telegram's test DCs (MTProto over HTTP: this container passes only HTTP)
$(B)/mtplive: host/telegram/mtplive.c src/net/nets.c $(TG)/tg_net.c $(MTP_SRC) $(TG)/mtp.h $(TG)/tg_link.h src/net/net.h $(B)/libbear.a | $(B)
	$(CC) -O1 -g -Wall -Wextra $(HOSTINC) $(DC_INC) -o $@ host/telegram/mtplive.c src/net/nets.c $(TG)/tg_net.c $(MTP_SRC) $(DC_SRC) $(B)/libbear.a

# the same against tests/standin's stand-in DC, which a -DTG_STANDIN build knows the key of
# EChat's icon from its drawing in common/icons/ECHAT.txt (the family's appicon.py): the desktop
# resources, the ICN files, the window's headers and the pictures in docs/
icons:
	python3 common/tools/appicon.py ECHAT --rsc icons/ECHAT.RSC --rscnv icons/ECHATNV.RSC \
		--icn icons/ECHAT.ICN --mask icons/ECHATMK.ICN --headers ui --docs docs

$(B)/tgsurvey: host/telegram/tgsurvey.c src/net/nets.c $(TG)/tg_net.c $(MTP_SRC) $(TG)/mtp.h $(TG)/tg_link.h src/net/net.h $(B)/libbear.a | $(B)
	$(CC) -O1 -g -Wall -Wextra $(HOSTINC) $(DC_INC) -o $@ host/telegram/tgsurvey.c src/net/nets.c $(TG)/tg_net.c $(MTP_SRC) $(DC_SRC) $(B)/libbear.a

$(B)/itest_live: host/telegram/mtplive.c src/net/nets.c $(TG)/tg_net.c $(MTP_SRC) $(TG)/mtp.h $(TG)/tg_link.h src/net/net.h tests/standin/standin_key.h $(B)/libbear.a | $(B)
	$(CC) $(SAN) -DTG_STANDIN $(HOSTINC) $(DC_INC) -o $@ host/telegram/mtplive.c src/net/nets.c $(TG)/tg_net.c $(MTP_SRC) $(DC_SRC) $(B)/libbear.a

# integration tests against local servers: the adapter and the stand-in DC, both transports
itest: $(B)/itest_live $(B)/dclive $(B)/sglive
	python3 tests/standin/itest.py $(B)/itest_live
	python3 tests/discord/run.py $(B)/dclive
	python3 tests/signal/run.py $(B)/sglive

# ---- Discord: the adapter on the build machine, common's conn.c, http.c and ws.c over plain sockets (no TLS) ----
DC = src/net/discord
GW = src/net/gateway
GW_SRC = $(GW)/gw_net.c $(GW)/gw_signal.c $(GW)/gw_wire.c $(GW)/gw_sha.c
DC_SRC = $(GW_SRC) $(DC)/dc_net.c $(DC)/dc_msg.c $(DC)/dc_rest.c $(DC)/dc_zlib.c $(DC)/dc_perm.c host/discord/hostplat.c \
         $(COMMON)/src/ws.c $(COMMON)/src/conn.c $(COMMON)/src/tls_none.c $(COMMON)/src/http.c $(COMMON)/src/json.c \
         $(COMMON)/src/charset.c
DC_INC = -I$(COMMON)/tests/connslice/stub -I$(DC)
DC_HDR = $(wildcard $(DC)/*.h $(GW)/*.h) $(COMMON)/src/ws.h $(COMMON)/src/json.h src/net/net.h

# the adapter driven through net.h against tests/standin/discord_standin.py (tests/discord/run.py starts it)
$(B)/dclive: host/discord/dclive.c src/net/nets.c $(TG)/tg_net.c $(MTP_SRC) $(DC_SRC) $(DC_HDR) $(B)/libbear.a | $(B)
	$(CC) $(SAN) -Wno-unused-parameter $(HOSTINC) $(DC_INC) -o $@ host/discord/dclive.c src/net/nets.c $(TG)/tg_net.c $(MTP_SRC) $(DC_SRC) $(B)/libbear.a

# the Signal adapter's helpers (SHA-256 and HMAC, the lines and escapes, the pairing secret as typed)
$(B)/test_sg: tests/signal/test_sg.c $(GW)/gw_wire.c $(GW)/gw_sha.c $(GW)/gw.h | $(B)
	$(CC) $(SAN) $(HOSTINC) -o $@ tests/signal/test_sg.c $(GW)/gw_wire.c $(GW)/gw_sha.c

test-sg: $(B)/test_sg
	python3 -I tests/signal/vec.py > $(B)/sgvec.txt
	$(B)/test_sg $(B)/sgvec.txt

# the adapter driven through net.h against tests/standin/signal_standin.py (tests/signal/run.py starts it)
$(B)/sglive: host/signal/sglive.c src/net/nets.c $(TG)/tg_net.c $(MTP_SRC) $(DC_SRC) $(DC_HDR) $(B)/libbear.a | $(B)
	$(CC) $(SAN) -Wno-unused-parameter $(HOSTINC) $(DC_INC) -o $@ host/signal/sglive.c src/net/nets.c $(TG)/tg_net.c $(MTP_SRC) $(DC_SRC) $(B)/libbear.a

# the message reader and the rest of what needs no network
$(B)/test_dc: tests/discord/test_dc.c $(DC)/dc_msg.c $(DC)/dc_perm.c $(COMMON)/src/json.c $(COMMON)/src/charset.c $(COMMON)/src/util.c $(DC_HDR) | $(B)
	$(CC) $(SAN) $(HOSTINC) $(DC_INC) -o $@ tests/discord/test_dc.c $(DC)/dc_msg.c $(DC)/dc_perm.c $(COMMON)/src/json.c $(COMMON)/src/charset.c $(COMMON)/src/util.c

test-dc: $(B)/test_dc $(B)/test_dz
	$(B)/test_dc
	python3 -I tests/discord/zvec.py > $(B)/zvec.txt
	$(B)/test_dz $(B)/zvec.txt

# the Gateway's zlib-stream decoder against zlib's own streams
$(B)/test_dz: tests/discord/test_dz.c $(DC)/dc_zlib.c $(DC_HDR) | $(B)
	$(CC) $(SAN) $(HOSTINC) $(DC_INC) -o $@ tests/discord/test_dz.c $(DC)/dc_zlib.c

# ---- the networks' interface ----
$(B)/test_net: tests/net/test_net.c src/net/net.h src/net/nets.c $(TG)/tg_net.c $(MTP_SRC) $(DC_SRC) $(DC_HDR) $(B)/libbear.a | $(B)
	$(CC) $(SAN) $(HOSTINC) -DTG_TEST_DC=1 $(DC_INC) -o $@ tests/net/test_net.c src/net/nets.c $(TG)/tg_net.c $(MTP_SRC) $(DC_SRC) $(B)/libbear.a

test-net: $(B)/test_net $(B)/test_chat_id
	$(B)/test_net
	$(B)/test_chat_id

# tg_chat_id's digits from 32-bit divisions, the same as printf's
$(B)/test_chat_id: tests/telegram/chats/test_chat_id.c $(TG)/tg_chats.c $(TG)/tl.c $(TG)/tl_gen.c | $(B)
	$(CC) $(SAN) $(HOSTINC) -o $@ tests/telegram/chats/test_chat_id.c $(TG)/tg_chats.c $(TG)/tl.c $(TG)/tl_gen.c $(COMMON)/src/util.c

# ECHAT.LOG without content: the window rig's (standin_rig.py --keep-log) kept as the sample
test-log:
	python3 -I tests/log/check_log.py --selftest
	python3 -I tests/log/check_log.py tests/log/ECHAT.LOG

# the stand-in Discord (REST + gateway, stdlib only) against its own minimal client
test-discord-standin:
	python3 -I tests/standin/test_discord_standin.py

# both release zips hold cacert.pem (and the FireBee's tls.ovl is tlsfb.ovl renamed), and the code opens the
# file names the zips and the guide give: tests/zipcheck.py (no hcp, no build)
test-zip:
	python3 -I tests/zipcheck.py

# Discord over TLS in Hatari (needs hatari, Xvfb and the build: `make -C atari` first, so not in `make test`): a
# throwaway test CA as CACERT.PEM beside ECHATT.PRG, the stand-in serving TLS for fake-discord.test; the service must
# come online. One rig at a time. Usage: make test-rig-tls [RIGWORK=dir]. `test-rig-tls-unfixed ECHATT_PRG=a build
# without the fix` is the same case failing as "no root certificates" said (tests/hatari/window/standin_rig.py)
RIGWORK ?= build/rig
test-rig-tls: atari
	python3 tests/hatari/window/standin_rig.py $(RIGWORK) Falcon-4 --discord-tls

test-rig-tls-unfixed:
	@test -n "$(ECHATT_PRG)" || { echo "ECHATT_PRG=the ECHATT.PRG of a build without the fix"; exit 1; }
	ECHATT_PRG=$(abspath $(ECHATT_PRG)) python3 tests/hatari/window/standin_rig.py $(RIGWORK) Falcon-4 --discord-tls-unfixed

# the stand-in Signal Gateway (docs/GATEWAY-SIGNAL.md) against its own minimal client
test-signal-standin:
	python3 -I tests/standin/test_signal_standin.py

# the pictures' cache and lazy queue (ui/icons.c: DESIGN-ICONS.md), against a fake clock, network and folder
$(B)/test_icons: tests/icons/test_icons.c ui/icons.c ui/icons.h src/plat.h | $(B)
	$(CC) $(SAN) -Isrc -Iui -o $@ tests/icons/test_icons.c ui/icons.c

test-icons: $(B)/test_icons
	$(B)/test_icons

# the view kept between starts (ui/keepview.c): the INF lines' round trip and the fallbacks
$(B)/test_keep: tests/keep/test_keep.c ui/keepview.c ui/keepview.h | $(B)
	$(CC) $(SAN) -Iui -o $@ tests/keep/test_keep.c ui/keepview.c

test-keep: $(B)/test_keep
	$(B)/test_keep

test: test-net test-tl test-mtp test-log test-discord-standin test-signal-standin test-dc test-sg test-icons test-keep test-zip

# the network core as ColdFire code under qemu-m68k -cpu cfv4e (the FireBee), against the host's lines
# (needs the cross compiler and qemu-user, so not in `make test`; tests/coldfire)
test-cf:
	$(MAKE) -C tests/coldfire

# what a 68060 may not run (needs the cross compiler, so not in `make test`): ECHAT.PRG's objects
# without a 64-bit mulu.l/divu.l (but the 68030's pq copy, which mtp.c runs only on a 68030 or a
# 68080), no libgcc member, no MOVEP, NatFeats off by default (tools/check060.py)
check060: atari
	python3 -I tools/check060.py

clean:
	rm -rf $(B)/test_* $(B)/bear $(B)/*.bin $(B)/*.txt $(B)/*.hex $(B)/mtplive $(B)/cf binary dist
	$(MAKE) -C tests/tgbench clean
	$(MAKE) -C atari clean

.PHONY: all atari firebee itest test test-keep test-icons test-sg test-signal-standin test-zip zip-list test-rig-tls test-rig-tls-unfixed test-dc test-discord-standin test-cf check060 test-tl test-mtp test-net test-log clean dist help FORCE
