/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 AERA | Erez Yaary */
/*
 * icons_gem.c - the pictures' GEM side: see icons_gem.h. The form is made as the photo's (echat.c's ph_make) is,
 * for 24 rows: with 8 planes or fewer each pixel's nearest register of the screen's palette (scrpens.c's colours
 * by hardware register, no dither: a picture of 24 pixels has nothing for the error to spread over), its bits
 * written into the planes 16 pixels a word and given to vr_trnfm, the VDI's own conversion; with more, each pixel
 * in the screen's format (scrfmt.c).
 *
 * A profile photo of 160 pixels is decoded at an eighth (TJpgDec's cheapest: a block a pixel) and enlarged to the
 * size shown: 350 ms of a 16 MHz 68030 at a quarter, a third of that at an eighth.
 */
#include <stdlib.h>
#include <string.h>
#include "tos.h"
#include "gem.h"
#include "coro.h"
#include "plat.h"
#include "pic.h"
#include "scrfmt.h"
#include "scrpens.h"
#include "icons_gem.h"

#define SLICE 10		/* ms of work between two gives of the machine back */
#define STACK 8192		/* (the rigs measured 1.8 KB of it) */

static short vh, planes, ncols, ready;
static PIC_PAL pal;
static short pal_made;
static SCRFMT sf;
static short sf_ok;

/* the job */
static struct {
	const unsigned char *d;
	long n;
	int size, round, ok, stop;
	void *form;
	unsigned long last;
} job;
static char *stack;
static short job_on;

int icons_gem_init(short vdi, short pl, short nc)
{
	vh = vdi;
	planes = pl;
	ncols = nc;
	ready = 0;
	if (planes > 8) {
		static short info[272];
		int has = vq_scrninfo(vh, info);
		sf_ok = scrfmt_set(&sf, planes, has ? info : 0);
		ready = sf_ok;
	} else if (planes >= 4 && ncols >= 16) {
		ready = 1;		/* (the palette is read when the first picture is made) */
	}
	return ready;
}

int icons_gem_busy(void)
{
	return job_on;
}

void icons_gem_exit(void)
{
	icons_gem_abort();
	if (pal_made)
		pic_pal_free(&pal);
	pal_made = 0;
	ready = 0;
}

/* back to the event loop where the slice has gone; 0 when the job is to stop */
static int give_back(void)
{
	if (pf_ms() - job.last >= SLICE)
		coro_yield();
	return !job.stop;
}

/* the screen's palette made into pic.c's, once (the registers' colours as they are now) */
static int palette(void)
{
	static unsigned char rgb[256][3];
	int n;
	if (pal_made)
		return 1;
	n = scr_pens(vh, planes, rgb);
	if (n < 2)
		return 0;
	memset(&pal, 0, sizeof pal);
	pic_pal_init(&pal, n, (const unsigned char (*)[3])rgb);
	pal_made = 1;
	return 1;
}

/* a picture of sw x sh enlarged to size x size, each pixel from its four nearest by their distances (16 steps), the
   5-6-5 channels apart. The columns' places are worked out once (a long division each) and the sums are of shorts,
   which the 68000 multiplies in one instruction (a 32-bit product is a library call: 155 ms for this loop) */
static void enlarge(const unsigned short *src, int sw, int sh, unsigned short *dst, int size)
{
	short x, y, x0s[32], x1s[32], wxs[32];
	for (x = 0; x < size; x++) {
		long fx = ((long)x * 2 + 1) * sw * 8 / size - 8;
		short x0 = (short)(fx >> 4), wx = (short)(fx & 15);
		if (fx < 0)
			x0 = 0, wx = 0;
		if (x0 >= sw)
			x0 = (short)(sw - 1);
		x0s[x] = x0;
		x1s[x] = (short)(x0 + 1 < sw ? x0 + 1 : sw - 1);
		wxs[x] = wx;
	}
	for (y = 0; y < size; y++) {
		long fy = ((long)y * 2 + 1) * sh * 8 / size - 8;
		short y0 = (short)(fy >> 4), wy = (short)(fy & 15), y1;
		const unsigned short *r0, *r1;
		if (fy < 0)
			y0 = 0, wy = 0;
		if (y0 >= sh)
			y0 = (short)(sh - 1);
		y1 = (short)(y0 + 1 < sh ? y0 + 1 : sh - 1);
		r0 = src + (long)y0 * sw;
		r1 = src + (long)y1 * sw;
		for (x = 0; x < size; x++) {
			unsigned short a = r0[x0s[x]], b = r0[x1s[x]], d = r1[x0s[x]], e = r1[x1s[x]], out = 0;
			short wx = wxs[x], c;
			for (c = 0; c < 3; c++) {
				short sh_ = c == 0 ? 11 : c == 1 ? 5 : 0, m = c == 1 ? 63 : 31;
				short va = (short)((a >> sh_) & m), vb = (short)((b >> sh_) & m), vd = (short)((d >> sh_) & m), ve = (short)((e >> sh_) & m);
				short top = (short)(va * (16 - wx) + vb * wx), bot = (short)(vd * (16 - wx) + ve * wx);
				short v = (short)((top * (16 - wy) + bot * wy + 128) >> 8);
				out = (unsigned short)(out | (unsigned)(v << sh_));
			}
			dst[(long)y * size + x] = out;
		}
		if ((y & 3) == 3)
			give_back();
	}
}

/* the bytes decoded to size x size 5-6-5 pixels (the picture's alpha over white); 1, or 0 */
static int decode(const unsigned char *d, long n, int size, unsigned short *rgb)
{
	PIC *p;
	int why = 0, i, t = size;
	long sw = 0, sh = 0;
	if (pic_size(d, n, &sw, &sh) && sw == sh && (sw >> 3) * 5 >= (long)size * 4 && (sw >> 3) < size)
		t = (int)(sw >> 3);	/* a big square picture: at an eighth, the cheapest of TJpgDec's, then enlarged a little */
	p = pic_decode(d, n, t, t, 160000L, &why);
	if (!p)
		return 0;
	if (p->w != t || p->h != t) {
		pic_free(p);
		return 0;
	}
	for (i = 0; i < t * t; i++) {
		unsigned short v = p->px[i];
		if (p->alpha && p->alpha[i] < 255) {	/* a clear corner is white, a half clear one half way */
			unsigned a = p->alpha[i], r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
			r = (r * a + 31 * (255 - a)) / 255;
			g = (g * a + 63 * (255 - a)) / 255;
			b = (b * a + 31 * (255 - a)) / 255;
			v = (unsigned short)(r << 11 | g << 5 | b);
		}
		if (t == size)
			rgb[i] = v;
		else
			p->px[i] = v;		/* (kept in place for enlarge) */
	}
	if (t != size)
		enlarge(p->px, t, t, rgb, size);
	pic_free(p);
	return 1;
}

/* the corners of a row's picture made white: a disc of the picture's size, in shorts (the squares are at most 2048) */
static void round_corners(unsigned short *rgb, int size)
{
	short x, y, r2 = (short)(size * size);
	for (y = 0; y < size; y++) {
		short dy = (short)(2 * y + 1 - size), dy2 = (short)(dy * dy);
		for (x = 0; x < size; x++) {
			short dx = (short)(2 * x + 1 - size);
			if ((short)(dx * dx + dy2) > r2)
				rgb[(long)y * size + x] = 0xFFFF;
		}
	}
}

/* the form of rgb: its rows 4 at a time with the machine given back between */
static void *make_form(const unsigned short *rgb, int size)
{
	short wpl = (short)((size + 15) / 16), x, y, b;
	long bits = planes <= 8 ? planes : sf_ok ? sf.bytes * 8 : 16;
	long bytes = (long)wpl * 2 * size * bits;
	unsigned char *form = (unsigned char *)malloc((size_t)bytes);
	if (!form)
		return 0;
	if (planes > 8) {
		memset(form, 0, (size_t)bytes);
		for (y = 0; y < size; y++) {
			scrfmt_row(&sf, rgb + (long)y * size, size, form + (long)y * wpl * 16 * sf.bytes);
			if ((y & 3) == 3 && !give_back()) {
				free(form);
				return 0;
			}
		}
		return form;
	} else {
		/* standard format: plane after plane, each row wpl words; the pixels' registers' bits */
		unsigned short *std = (unsigned short *)calloc((size_t)wpl * (size_t)size * (size_t)planes, 2);
		MFDB src, dst;
		if (!std) {
			free(form);
			return 0;
		}
		for (y = 0; y < size; y++) {
			for (x = 0; x < size; x++) {
				unsigned short v = rgb[(long)y * size + x];
				int r = ((v >> 11) & 31) * 255 / 31, g = ((v >> 5) & 63) * 255 / 63, bl = (v & 31) * 255 / 31;
				int reg = pic_pal_nearest(&pal, r, g, bl);
				for (b = 0; b < planes; b++)
					if (reg >> b & 1)
						std[((long)b * size + y) * wpl + (x >> 4)] |= (unsigned short)(0x8000u >> (x & 15));
			}
			if ((y & 1) == 1 && !give_back()) {
				free(std);
				free(form);
				return 0;
			}
		}
		memset(&src, 0, sizeof src);
		memset(&dst, 0, sizeof dst);
		src.fd_addr = std;
		dst.fd_addr = form;
		src.fd_w = dst.fd_w = (short)(wpl * 16);
		src.fd_h = dst.fd_h = (short)size;
		src.fd_wdwidth = dst.fd_wdwidth = wpl;
		src.fd_nplanes = dst.fd_nplanes = planes;
		src.fd_stand = 1;
		vr_trnfm(vh, &src, &dst);
		free(std);
		return form;
	}
}

static void job_fn(void *arg)
{
	unsigned short *rgb = (unsigned short *)malloc((size_t)(2 * job.size * job.size));
	int (*poll)(void) = pic_poll;
	const PIC_DSP *keep = pic_dsp;
	(void)arg;
	job.ok = 0;
	job.form = 0;
	if (!rgb)
		return;
	pic_dsp = 0;		/* (a picture of a few hundred pixels: the DSP's start costs more than it saves) */
	pic_poll = give_back;
	pic_scale_poll_rows = 4;
	job.ok = decode(job.d, job.n, job.size, rgb);
	pic_poll = poll;
	pic_dsp = keep;
	if (job.ok && !job.stop) {
		if (job.round)
			round_corners(rgb, job.size);
		job.form = make_form(rgb, job.size);
	}
	free(rgb);
	job.ok = job.form != 0;
}

int icons_gem_make(const unsigned char *d, long n, int size, int round, void **form)
{
	if (!ready)
		return 0;
	if (!job_on) {
		if (planes <= 8 && !palette())
			return 0;
		if (!stack && !(stack = (char *)malloc(STACK)))
			return 0;
		job.d = d;
		job.n = n;
		job.size = size;
		job.round = round;
		job.stop = 0;
		job.ok = 0;
		job.form = 0;
		if (!coro_start(job_fn, 0, stack, STACK))
			return 0;		/* (a photo's job is under way: the caller waits for the next turn) */
		job_on = 1;
	}
	job.last = pf_ms();
	if (coro_resume())
		return 2;
	job_on = 0;
	free(stack);
	stack = 0;
	if (!job.ok || job.stop) {
		free(job.form);
		return 0;
	}
	*form = job.form;
	return 1;
}

void icons_gem_abort(void)
{
	if (!job_on)
		return;
	job.stop = 1;
	while (coro_resume())
		;
	job_on = 0;
	free(stack);
	stack = 0;
	free(job.form);
	job.form = 0;
}

void icons_gem_draw(const void *form, int size, short x, short y)
{
	MFDB src, dst;
	short pxy[8], wpl = (short)((size + 15) / 16);
	memset(&src, 0, sizeof src);
	memset(&dst, 0, sizeof dst);
	src.fd_addr = (void *)form;
	src.fd_w = (short)(wpl * 16);
	src.fd_h = (short)size;
	src.fd_wdwidth = wpl;
	src.fd_nplanes = planes;
	pxy[0] = 0;
	pxy[1] = 0;
	pxy[2] = (short)(size - 1);
	pxy[3] = (short)(size - 1);
	pxy[4] = x;
	pxy[5] = y;
	pxy[6] = (short)(x + size - 1);
	pxy[7] = (short)(y + size - 1);
	vro_cpyfm(vh, 3, pxy, &src, &dst);
}
