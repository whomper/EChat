# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 AERA | Erez Yaary
# src/hwgate.h's decisions (what _CPU, _SND and _CF_ allow) on their own, and
# that the atari/ files call them: make test
B := build
$(B)/test_hwgate: test_hwgate.c ../../src/hwgate.h | $(B)
	cc -O1 -Wall -Wextra -fsanitize=address,undefined -o $@ test_hwgate.c
$(B):
	mkdir -p $@
test: $(B)/test_hwgate
	./$(B)/test_hwgate
	@grep -q 'tls_cpu_ok(' ../../atari/tls_ovl.c && echo "ok   tls_ovl.c calls tls_cpu_ok" \
	  || { echo "FAIL tls_ovl.c does not call tls_cpu_ok"; exit 1; }
	@for f in dsprsa dspec dsppoly dspjpeg; do \
	  grep -q 'dsp_cookies_present(' ../../atari/$$f.c && echo "ok   $$f.c calls dsp_cookies_present" \
	  || { echo "FAIL $$f.c does not call dsp_cookies_present"; exit 1; }; done
clean:
	rm -rf $(B)
.PHONY: test clean
