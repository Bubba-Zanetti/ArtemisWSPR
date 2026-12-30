# Patches to the vendored `wsprd` decoder

Upstream: the `wsprd`/`wsprsim` sources (GPLv3, K1JT / K9AN et al.), as
redistributed in the minimal pffft-based set (no FFTW) at
https://github.com/pavel-demin/wsprd, commit 8aa9030. Changed by K6XOZ in December 2026.

These sources were written for GCC/Clang on Linux. Building them with MSVC
(cl.exe) for ArtemisWSPR needs the small, mechanical changes below. Every
change is marked in the source with a comment containing `ArtemisWSPR PATCH`
so it can be found with `grep -rn "ArtemisWSPR PATCH" .`. Sections 1 to 3 only
make the code compile and run under MSVC; section 4 changes what it decodes.

## 1. C99 variable-length arrays (VLAs) → fixed / heap

MSVC's C compiler does not support VLAs. Three sites used them:

| File | Line (approx) | Original | Patched to | Why it is safe |
|------|---------------|----------|------------|----------------|
| `wsprd.c` | ~590 | `float w[nfilt], partialsum[nfilt];` | `float w[360], partialsum[360];` | `nfilt` is set to the constant `360` a few lines above (`int nfilt=360;`). |
| `wsprd.c` | ~975 | `float ps[512][nffts];` (stack) | heap `float **ps` (512 row pointers, each `nffts` floats), freed near the end of `main()` | `nffts` is runtime (~359 for a 2-minute file). Row-pointer layout keeps every existing `ps[j][i]` access byte-for-byte unchanged. Also moves ~0.7 MB off the stack. |
| `wsprsim_utils.c` | ~299 | `unsigned char channelbits[nbytes*8*2];` | `unsigned char channelbits[176];` | `nbytes` is set to the constant `11` on the line above; `11*8*2 = 176`. The following `memset` still uses `nbytes*8*2`, which equals 176. |

## 2. `access()` and `R_OK`/`W_OK` (no source edit)

`wsprd.c` calls `access(data_dir, R_OK|W_OK)`. On MSVC that function is
`_access` in `<io.h>` and the `R_OK`/`W_OK` mode bits are not defined.
Rather than edit the vendored file, the compatibility header
`src/compat/unistd.h` (already needed so the vendored `#include <unistd.h>`
for `getopt` resolves) maps `access`→`_access` and defines `R_OK`/`W_OK`
under `#ifdef _MSC_VER`. The vendored sources are reached with
`/I src/compat`, so `<unistd.h>` resolves to this shim.

## 3. Build requirement: larger stack (no source edit)

Even with `ps` moved to the heap, the decoder keeps several hundred KB of
other arrays on the stack. Linux's default 8 MB stack absorbs this; MSVC's
default is 1 MB, which overflows (exit code `0xC00000FD`). The build scripts
therefore link with `/link /STACK:16777216` (16 MB). This is a link option
only — no code changes — and matches the headroom the code assumes on Linux.

## 4. Decoding brought up to WSJT-X 3.3.0-beta13

- `wspr_demodulation.[ch]` and `wspr_noncoherent.[ch]` are unmodified copies from
  the WSJT-X `v3.3.0-beta13` tag (`lib/wsprd/`, GPLv3). They replace
  `noncoherent_sequence_detection()` in `wsprd.c`, add the "fading" trial to the
  third pass, and reuse the tone sums between trials.
- `wspr_symbols_from_data()` (`wsprsim_utils.c`) gives the channel symbols of the
  decoded bits. Signals are now subtracted using those, as upstream does. Before,
  a type 3 message from an unknown station ("<...>") ended the pass early and
  weaker stations were missed.
- `osdwspr_()` is `src/compat/osdwspr.c`, a C translation of `osdwspr.f90` with
  upstream's later fix for a non-systematic generator matrix. It is off unless
  `-o` is given; the app gives `-C 500 -o 4`, as WSJT-X does.

`tests/decoder_compare.py`, 2026-12-30, against that WSJT-X release's `wsprd.exe`:
24 slots of 8 stations at -33 to -24 dB gave 128/128 (fast), 175/174 (normal) and
176/175 (deep) decodes, ours first, with no false ones. 12 slots at -22 to 0 dB gave
the same decodes in every slot.

## Not patched

- `getopt` is supplied by `src/compat/getopt.c` (MSVC has no `<unistd.h>` getopt).

## Re-vendoring

If these sources are ever re-synced from upstream, re-apply the three VLA
edits above (search upstream for `[nfilt]`, `[nffts]`, and `channelbits[`)
and keep the `/I src/compat` include and the `/STACK` link option, then section 4.
