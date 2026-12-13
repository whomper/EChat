/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/* tg_thumb.h - a stripped photo size made a whole JPEG (tg_thumb.c) */
#ifndef TG_THUMB_H
#define TG_THUMB_H
#include <stddef.h>
/* from malloc, *len bytes; 0 when it isn't a stripped size (0x01, h, w, body) */
unsigned char *tg_thumb_jpeg(const unsigned char *packed, size_t n, size_t *len);
#endif
