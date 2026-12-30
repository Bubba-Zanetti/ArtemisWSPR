/* Synthesise a WSPR band: several stations in white noise, at known levels.
 * Used by decoder-compare.ps1 to compare decoders on identical audio.
 *
 *   wsprband out.wav seed snr_lo snr_hi msg [msg ...]
 *
 * Each message gets a random frequency (1405..1590 Hz, at least 8 Hz apart), DT,
 * drift (mostly none) and SNR, all derived from the seed. SNR is in 2500 Hz, as
 * WSPR reports it. Prints one line per station: "message|snr|hz|dt|drift". */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wsprsim_utils.h"

int printdata = 0;

static uint64_t s_state;
static double uni(void)
{
    uint64_t x = (s_state += 0x9E3779B97F4A7C15ULL);
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return (double)((x ^ (x >> 31)) >> 11) / 9007199254740992.0;
}
static void le(FILE *f, uint32_t v, int n) { while (n--) { fputc((int)(v & 255), f); v >>= 8; } }

int main(int argc, char **argv)
{
    enum { FS = 12000, NT = 114 * FS, NSPS = 8192 };
    const double sigma = 0.05;                       /* noise rms, full 6 kHz band */
    int i, n, k, ns = argc - 5;
    double lo, hi, freqs[64];
    float *x;
    char *hashtab = calloc(32768 * 13, 1), *loctab = calloc(32768 * 5, 1);
    FILE *f;
    if (ns < 1 || ns > 20) { fprintf(stderr, "usage: wsprband out.wav seed lo hi msg...\n"); return 2; }
    s_state = strtoull(argv[2], NULL, 10) * 7919ULL + 17;
    lo = atof(argv[3]); hi = atof(argv[4]);
    x = calloc(NT, sizeof *x);
    for (n = 0; n < NT; n++)
        x[n] = (float)(sigma * sqrt(-2.0 * log(1.0 - uni())) * cos(2.0 * M_PI * uni()));
    for (i = 0; i < ns; i++) {
        unsigned char sym[162];
        char msg[32];
        double snr = lo + (hi - lo) * uni(), dt = -0.3 + 0.9 * uni();
        double drift = uni() < 0.75 ? 0 : (double)(int)(uni() * 5 - 2), f0, amp, ph = 2 * M_PI * uni();
        int ok;
        do {
            f0 = 1405 + 185 * uni(); ok = 1;
            for (k = 0; k < i; k++) if (fabs(freqs[k] - f0) < 8) ok = 0;
        } while (!ok);
        freqs[i] = f0;
        strncpy(msg, argv[5 + i], 31); msg[31] = 0;
        if (!get_wspr_channel_symbols(msg, hashtab, loctab, sym)) { fprintf(stderr, "bad message %s\n", argv[5 + i]); return 1; }
        amp = sqrt(2.0 * sigma * sigma * 2500.0 / 6000.0 * pow(10.0, snr / 10.0));
        for (n = 0; n < 162 * NSPS; n++) {
            const double t = (double)n / (162.0 * NSPS) - 0.5;
            const int at = n + (int)((1.0 + dt) * FS);
            ph += 2 * M_PI * (f0 + sym[n / NSPS] * (double)FS / NSPS + drift * t) / FS;
            if (at >= 0 && at < NT) x[at] += (float)(amp * sin(ph));
        }
        printf("%s|%.1f|%.1f|%.2f|%.0f\n", argv[5 + i], snr, f0 + 1.5 * FS / NSPS, dt, drift);
    }
    f = fopen(argv[1], "wb");
    if (!f) return 1;
    fwrite("RIFF", 1, 4, f); le(f, 36 + NT * 2, 4); fwrite("WAVEfmt ", 1, 8, f);
    le(f, 16, 4); le(f, 1, 2); le(f, 1, 2); le(f, FS, 4); le(f, FS * 2, 4); le(f, 2, 2); le(f, 16, 2);
    fwrite("data", 1, 4, f); le(f, NT * 2, 4);
    for (n = 0; n < NT; n++) {
        double v = x[n] * 32767.0;
        v = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
        le(f, (uint32_t)(int32_t)lrint(v), 2);
    }
    fclose(f);
    return 0;
}
