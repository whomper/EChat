# Proposal for the hub: common/ changes for Direct on a FireBee and a Vampire V4SA

EChat's own audit (branch `direct-fb-v4sa`) found no blocker in EChat's code on either machine. Three places in
`common/` are guesses about what a real FireTOS, EmuTOS or Vampire TOS says. None is known to fail; each costs
a few lines and removes a way for Direct to stop on a machine nobody here has. Nothing below is applied.

## 1. `common/atari/tls_ovl.c`: no "needs a 68020" refusal on a ColdFire

`tls_ovl_load` refuses when `_CPU` < 20 ("a Direct connection needs a 68020 or better"). A FireBee's FireTOS
says `_CPU` 60, so it passes; whether EmuTOS on a FireBee does too is not confirmed. If a FireBee ever read
below 20 (or had no `_CPU`), Direct would stop there although `tlsfb.ovl` is the right file. The check runs
before `ovl_path` picks `tlsfb.ovl`, so it can leave `_CF_` machines out:

```diff
-	if (cpu < 20) {
+	if (cpu < 20 && !get_cookie(0x5F43465FL)) {	/* '_CF_': a ColdFire's _CPU is not the test */
```

## 2. `common/atari/dsprsa.c`, `dspec.c`, `dsppoly.c`, `dspjpeg.c`: the DSP is "present" on `_SND` bit 3 alone

`_SND` bit 3 is the whole test. A machine whose TOS copies a Falcon's `_SND` without a DSP behind it would have
the DSP's host port at `0xFFFFA200` poked: a bus error. The FireBee stand-in clears the bit by
hand (`FBSTAND.PRG`; EmuTOS leaves it set under Hatari's `--dsp none`), so what a real FireTOS says is not
known here; nor is a V4SA's TOS. Leaving out the machine the family knows to have none:

```diff
 int dsp_rsa_present(void)
 {
-	return (get_cookie(0x5F534E44L) & 8) != 0;	/* _SND: a DSP56001 */
+	return (get_cookie(0x5F534E44L) & 8) != 0 && !get_cookie(0x5F43465FL);	/* _SND: a DSP56001; never on a ColdFire */
 }
```

(a ColdFire build, `__mcoldfire__`, has no DSP source at all: `tlsovl/Makefile` leaves `DSPSRC` empty; the lines
matter for a 68000 program on a FireBee and for `dspjpeg.c` in the programs). For the V4SA, a `_MCH` of
Falcon with no DSP cannot be told apart from the cookies alone: if a tester's log shows `_SND` with bit 3 set
on a V4SA, add `&& !cpu_is_080()` to the same four lines.

## 3. `common/atari/tls_ovl.c`: `tls060.ovl` for a 68040 (already on the hub's list)

Unchanged from NEXT.md: `_CPU` >= 60 for `tls060.ovl`; `>= 40` would suit a Milan040 or an Afterburner040.
Not a FireBee or V4SA item; kept so the list is in one place.

## What does not need a change

- `cpu_is_080()` probes only where `_CPU` >= 40 and no `_CF_`; a V4SA reading 20 or 30 takes the 68030 files
  without a probe, which is the same answer. A V4SA reading 40, 60 or 80 is probed and found.
- `pic_ovl.c` never loads PIC.OVL on `_CF_`; `ovl.c` flushes a ColdFire with `cpushl`.
