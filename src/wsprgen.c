/* ArtemisWSPR -- closed-loop test-signal generator (Milestone 1).
 *
 * Synthesises a clean WSPR audio file for a known message by calling the
 * vendored encoder get_wspr_channel_symbols(), then writing continuous-phase
 * 4-FSK at 12000 Hz / 16-bit mono -- exactly the format third_party/wsprd
 * expects. Decoding this WAV with wsprd.exe and recovering the original
 * message proves the decode chain end to end before any live radio is wired.
 *
 * This is ArtemisWSPR code (not vendored); it links against the GPLv3 wsprd
 * sources, so it is GPLv3 too.
 *
 * Usage: wsprgen "CALL GRID DBM" out.wav [noise_rms]
 *   e.g. wsprgen "K9AN EN50 33" test.wav
 *
 * A clean tone over pure silence gives the decoder a ~zero noise floor, which
 * breaks its SNR/sync statistics, so by default a little white Gaussian noise
 * is added across the whole file (optional 3rd arg overrides the RMS level;
 * 0 disables it).
 */
#define _USE_MATH_DEFINES
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>

#include "wsprsim_utils.h"   /* get_wspr_channel_symbols() */

/* get_wspr_channel_symbols() references the decoder's global debug flag
 * (normally defined in wsprd.c, which we don't link here) and verifies its
 * packing via unpk_() in wsprd_utils.c. Supply the flag, link wsprd_utils.c. */
int printdata = 0;

#define FS        12000.0        /* sample rate (Hz)                    */
#define NSYM      162            /* WSPR channel symbols                */
#define NSPS      8192           /* samples per symbol at 12 kHz        */
#define F0        1500.0         /* tone 0 carrier (Hz), WSPR convention*/
#define DT        1.0            /* signal start offset (s)             */
#define TOTAL_S   114            /* file length the decoder reads (s)   */
#define AMP       0.4            /* peak amplitude (fraction of full)   */

static void put_u32(FILE *f, uint32_t v){ fputc(v&0xff,f);fputc((v>>8)&0xff,f);fputc((v>>16)&0xff,f);fputc((v>>24)&0xff,f); }
static void put_u16(FILE *f, uint16_t v){ fputc(v&0xff,f);fputc((v>>8)&0xff,f); }

static void write_wav_header(FILE *f, uint32_t nsamples){
    uint32_t datalen = nsamples * 2;           /* 16-bit mono */
    fwrite("RIFF",1,4,f);
    put_u32(f, 36 + datalen);
    fwrite("WAVE",1,4,f);
    fwrite("fmt ",1,4,f);
    put_u32(f, 16);                            /* PCM fmt chunk size */
    put_u16(f, 1);                             /* PCM */
    put_u16(f, 1);                             /* mono */
    put_u32(f, (uint32_t)FS);                  /* sample rate */
    put_u32(f, (uint32_t)FS * 2);              /* byte rate */
    put_u16(f, 2);                             /* block align */
    put_u16(f, 16);                            /* bits/sample */
    fwrite("data",1,4,f);
    put_u32(f, datalen);
}

int main(int argc, char *argv[]){
    if(argc < 3 || argc > 4){
        fprintf(stderr,"Usage: %s \"CALL GRID DBM\" out.wav [noise_rms]\n", argv[0]);
        return 2;
    }
    const char *message = argv[1];
    const char *outpath = argv[2];
    double noise_rms = (argc == 4) ? atof(argv[3]) : 0.02;

    /* Encode message -> 162 channel symbols (values 0..3). */
    unsigned char symbols[NSYM];
    char *hashtab = (char*)calloc(32768L*13, sizeof(char));
    char *loctab  = (char*)calloc(32768L*5,  sizeof(char));
    if(!hashtab || !loctab){ fprintf(stderr,"calloc failed\n"); return 1; }

    /* get_wspr_channel_symbols() returns 1 on success, 0 on failure. */
    if(!get_wspr_channel_symbols((char*)message, hashtab, loctab, symbols)){
        fprintf(stderr,"get_wspr_channel_symbols: could not encode \"%s\"\n", message);
        return 1;
    }
    free(hashtab); free(loctab);

    printf("message : \"%s\"\n", message);
    printf("symbols : ");
    for(int i=0;i<NSYM;i++) printf("%d", symbols[i]);
    printf("\n");

    uint32_t total = (uint32_t)(TOTAL_S * FS);
    uint32_t start = (uint32_t)(DT * FS);
    double spacing = FS / (double)NSPS;        /* 12000/8192 ~= 1.4648 Hz */

    FILE *f = fopen(outpath,"wb");
    if(!f){ fprintf(stderr,"cannot open %s\n", outpath); return 1; }
    write_wav_header(f, total);

    srand(1);                                  /* deterministic test vector */
    double phase = 0.0;
    for(uint32_t n=0; n<total; n++){
        double s = 0.0;
        if(n >= start && n < start + (uint32_t)NSYM*NSPS){
            int sym = symbols[(n - start)/NSPS];
            double freq = F0 + sym * spacing;
            phase += 2.0*M_PI*freq/FS;
            if(phase > 2.0*M_PI) phase -= 2.0*M_PI;
            s = AMP * sin(phase);
        }
        if(noise_rms > 0.0){
            /* Box-Muller white Gaussian noise */
            double u1 = (rand()+1.0)/((double)RAND_MAX+1.0);
            double u2 = (rand()+1.0)/((double)RAND_MAX+1.0);
            s += noise_rms * sqrt(-2.0*log(u1)) * cos(2.0*M_PI*u2);
        }
        int v = (int)lround(s * 32767.0);
        if(v > 32767) v = 32767; else if(v < -32768) v = -32768;
        put_u16(f, (uint16_t)(int16_t)v);
    }
    fclose(f);
    printf("wrote   : %s  (%u samples, %.1f s, %.0f Hz mono 16-bit)\n",
           outpath, total, total/FS, FS);
    return 0;
}
