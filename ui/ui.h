/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * ui.h - EChat's drawing (ClaudeST's st/ui.h) under the names the AERA programs' shared GEM
 * building blocks use (common/ui/gemui.h: the popup and the About box).
 * Only those include this file; echat.c has the ec_ui_ functions.
 */
#ifndef EC_UI_H
#define EC_UI_H

#include "grect.h"

#define TX_BOLD    1
#define TX_INVERSE 2
#define TX_LTR     16
#define TX_DIM     128

#define KEY_SCAN(k)  (((unsigned short)(k)) >> 8)
#define KEY_ASCII(k) ((unsigned char)((k) & 0xff))

/* echat.c's own fill(), line() and text() take other arguments */
#define fill           ec_ui_fill
#define frame          ec_ui_frame
#define hline          ec_ui_hline
#define line_col       ec_ui_line_col
#define text_at        ec_ui_text_at
#define clip_on        ec_ui_clip_on
#define clip_off       ec_ui_clip_off
#define st_ram         ec_ui_st_ram
#define font_sys_push  ec_ui_font_sys_push
#define font_sys_pop   ec_ui_font_sys_pop
#define vdi_h          vh
#define gl_wchar       ec_gl_wchar	/* the AES's cell, set with sys_cw, sys_ch */
#define gl_hchar       ec_gl_hchar

#endif
