/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * icons_gem.h - the pictures' GEM side (docs/DESIGN-ICONS.md 3): a small JPEG or PNG decoded to the size shown with
 * common's pic.c, made into the screen's own form (true colour in its format, a palette by its nearest register,
 * written into the planes and given to the VDI's vr_trnfm) and drawn with one vro_cpyfm.
 *
 * The making is a job on a stack of its own (common's coro.h, as the photos' decode is): it gives the machine back
 * every 10 ms or so, from pic.c's pic_poll and between rows of the form, so that no stretch of it holds the event loop.
 * One job at a time, and not while a photo's job is under way (ui/echat.c asks icons_gem_busy first, and a photo
 * about to start has it put aside with icons_gem_abort).
 */
#ifndef ICONS_GEM_H
#define ICONS_GEM_H
/* the screen: its VDI handle, planes and colours; 1 when pictures can be made for it (more than 4 colours), else 0 */
int icons_gem_init(short vdi, short planes, short ncolors);
void icons_gem_exit(void);
/* icons.h's make callback: the bytes d (n of them) made into the screen's form of size x size pixels, the corners cut
   round (white) where round; 1 done (*form malloc'd, free() it), 0 failed, 2 not finished: called again at the next
   turn with the same arguments */
int icons_gem_make(const unsigned char *d, long n, int size, int round, void **form);
/* a job is under way (between a make that said 2 and the next); abort puts it aside, to start again at the next make */
int icons_gem_busy(void);
void icons_gem_abort(void);
/* the form of size x size pixels copied to the screen at x, y (the VDI's clip is the caller's) */
void icons_gem_draw(const void *form, int size, short x, short y);
#endif
