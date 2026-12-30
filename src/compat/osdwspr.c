/* Ordered-statistics decoder for WSPR: a C translation of osdwspr.f90 and
 * indexx.f90 (Steven Franke K9AN / Joe Taylor K1JT, WSJT-X, GPLv3), so the
 * decoder needs no Fortran toolchain. The structure and names follow the
 * original; arrays are 0-based here and the few 1-based values that matter
 * (iflag, box indices) are noted.
 *
 * Called from wsprd.c when the Fano decoder fails and -o is given. */
#include <math.h>
#include <string.h>

#define N 162
#define K 50
#define L 32
#define NTAU_MAX 16

typedef unsigned char bit;

static bit g_gen[K][N];
static int g_first = 1;

/* pairs of generator rows, bucketed by their first ntau parity bits */
static int s_i1[4000], s_i2[4000], s_next[4000];
static int s_head[1 << NTAU_MAX];
static int s_lastpat, s_inext;

static void mrbencode(const bit *me, bit *codeword, bit g2[K][N])
{
    int i, j;
    memset(codeword, 0, N);
    for (i = 0; i < K; i++)
        if (me[i]) for (j = 0; j < N; j++) codeword[j] ^= g2[i][j];
}

/* Next test pattern of weight iorder. *iflag is the 1-based position of the
 * lowest set bit, or -1 when there are no more. */
static void nextpat(bit *mi, int iorder, int *iflag)
{
    bit ms[K];
    int i, ind = -1, sum = 0;
    for (i = 0; i < K - 1; i++)
        if (mi[i] == 0 && mi[i + 1] == 1) ind = i;
    if (ind < 0) { *iflag = -1; return; }
    memset(ms, 0, K);
    memcpy(ms, mi, (size_t)ind);
    ms[ind] = 1;
    if (ind + 1 < K - 1) {
        for (i = 0; i < K; i++) sum += ms[i];
        for (i = K - (iorder - sum); i < K; i++) ms[i] = 1;
    }
    memcpy(mi, ms, K);
    for (i = 0; i < K; i++) if (mi[i]) { *iflag = i + 1; break; }
}

static int pattern(const bit *e2, int ntau)
{
    int i, p = 0;
    for (i = 0; i < ntau; i++) p = (p << 1) | e2[i];
    return p;
}

static void box_put(const bit *e2, int ntau, int idx, int i1, int i2)
{
    const int p = pattern(e2, ntau);
    s_i1[idx] = i1; s_i2[idx] = i2; s_next[idx] = -1;
    if (s_head[p] < 0) s_head[p] = idx;
    else {
        int q = s_head[p];
        while (s_next[q] >= 0) q = s_next[q];
        s_next[q] = idx;
    }
}

static int box_get(const bit *e2, int ntau, int *i1, int *i2)
{
    const int p = pattern(e2, ntau);
    int idx = (p != s_lastpat) ? s_head[p] : s_inext;
    s_lastpat = p;
    if (idx < 0) { s_inext = -1; return 0; }
    *i1 = s_i1[idx]; *i2 = s_i2[idx]; s_inext = s_next[idx];
    return 1;
}

void osdwspr_(float ss[], unsigned char apmask[], int *ndeep,
              unsigned char cw_out[], int *nhardmin, float *dmin)
{
    static const bit gg[2 * L] = {
        1,1,0,1,0,1,0,0,1,0,0,0,1,1,0,0,1,0,1,0,0,1,0,1,1,1,0,1,1,0,0,0,
        0,1,0,0,0,0,0,0,1,0,0,1,1,1,1,0,0,0,1,0,0,1,0,0,1,0,1,1,1,1,1,1};
    static bit g2[K][N];              /* row i = codeword of MRB bit i */
    float rx[N], absrx0[N], absrx[N];
    bit hdec0[N], hdec[N], ap[N], m0[K], me[K], mi[K], misub[K];
    bit ce[N], cw[N], e2sub[N - K], e2[N - K];
    int indices[N];
    int i, j, id, icol, ii, n1, i2, iorder, iflag;
    int nord, npre1, npre2, nt = 66, ntheta = 22, ntau = 16, systematic = 1;

    if (g_first) {
        memset(g_gen, 0, sizeof g_gen);
        memcpy(g_gen[0], gg, sizeof gg);
        for (i = 1; i < K; i++)
            for (j = 0; j < N; j++) g_gen[i][j] = g_gen[i - 1][(j + N - 2) % N];
        g_first = 0;
    }

    for (i = 0; i < N; i++) {
        rx[i] = ss[i] / 127.0f;
        hdec0[i] = rx[i] >= 0.0f;
        absrx0[i] = fabsf(rx[i]);
    }

    /* order the columns by decreasing reliability */
    for (i = 0; i < N; i++) {
        for (j = i; j > 0 && absrx0[indices[j - 1]] < absrx0[i]; j--) indices[j] = indices[j - 1];
        indices[j] = i;
    }
    for (i = 0; i < K; i++)
        for (j = 0; j < N; j++) g2[i][j] = g_gen[i][indices[j]];

    /* Gaussian elimination: most reliable independent bits into columns 0..K-1 */
    for (id = 0; id < K; id++) {
        for (icol = id; icol < K + 20; icol++) {
            if (!g2[id][icol]) continue;
            if (icol != id) {
                const int t = indices[id];
                for (i = 0; i < K; i++) { const bit b = g2[i][id]; g2[i][id] = g2[i][icol]; g2[i][icol] = b; }
                indices[id] = indices[icol];
                indices[icol] = t;
            }
            for (ii = 0; ii < K; ii++)
                if (ii != id && g2[ii][id])
                    for (j = 0; j < N; j++) g2[ii][j] ^= g2[id][j];
            break;
        }
        if (icol == K + 20) systematic = 0;
    }

    for (i = 0; i < N; i++) {
        hdec[i] = hdec0[indices[i]];
        absrx[i] = absrx0[indices[i]];
        ap[i] = apmask[indices[i]];
    }
    memcpy(m0, hdec, K);

    mrbencode(m0, cw, g2);            /* order-0 codeword */
    *nhardmin = 0;
    *dmin = 0.0f;
    for (i = 0; i < N; i++)
        if (cw[i] ^ hdec[i]) { ++*nhardmin; *dmin += absrx[i]; }

    if (*ndeep <= 0) goto done;
    if (*ndeep > 5) *ndeep = 5;
    npre1 = *ndeep >= 2;
    npre2 = *ndeep >= 3;
    nord = *ndeep == 5 ? 3 : *ndeep == 4 ? 2 : 1;
    if (*ndeep == 1) ntheta = 16;

    for (iorder = 1; iorder <= nord; iorder++) {
        for (i = 0; i < K; i++) misub[i] = i >= K - iorder;
        iflag = K - iorder + 1;
        while (iflag >= 0) {
            const int iend = (iorder == nord && !npre1) ? iflag : 1;
            float d1 = 0.0f;
            for (n1 = iflag; n1 >= iend; n1--) {
                int nd, masked = 0;
                float dd;
                memcpy(mi, misub, K);
                mi[n1 - 1] = 1;
                for (i = 0; i < K; i++) if (ap[i] & mi[i]) masked = 1;
                if (masked) continue;
                for (i = 0; i < K; i++) me[i] = m0[i] ^ mi[i];
                if (n1 == iflag) {
                    mrbencode(me, ce, g2);
                    nd = 1;
                    for (i = 0; i < N - K; i++) {
                        e2[i] = e2sub[i] = ce[K + i] ^ hdec[K + i];
                        if (i < nt) nd += e2sub[i];
                    }
                    d1 = 0.0f;
                    for (i = 0; i < K; i++) if (me[i] ^ hdec[i]) d1 += absrx[i];
                } else {
                    nd = 2;
                    for (i = 0; i < N - K; i++) {
                        e2[i] = e2sub[i] ^ g2[n1 - 1][K + i];
                        if (i < nt) nd += e2[i];
                    }
                }
                if (nd > ntheta) continue;
                mrbencode(me, ce, g2);
                dd = d1;
                if (n1 != iflag && (ce[n1 - 1] ^ hdec[n1 - 1])) dd += absrx[n1 - 1];
                for (i = 0; i < N - K; i++) if (e2[i]) dd += absrx[K + i];
                if (!systematic)
                    for (dd = 0.0f, i = 0; i < N; i++) if (ce[i] ^ hdec[i]) dd += absrx[i];
                if (dd < *dmin) {
                    *dmin = dd;
                    memcpy(cw, ce, N);
                    *nhardmin = 0;
                    for (i = 0; i < N; i++) *nhardmin += ce[i] ^ hdec[i];
                }
            }
            nextpat(misub, iorder, &iflag);
        }
    }

    if (npre2) {
        int idx = 0, i1;
        for (i = 0; i < (1 << NTAU_MAX); i++) s_head[i] = -1;
        for (i1 = K - 1; i1 >= 0; i1--)
            for (i2 = i1 - 1; i2 >= 0; i2--) {
                bit r[NTAU_MAX];
                for (j = 0; j < ntau; j++) r[j] = g2[i1][K + j] ^ g2[i2][K + j];
                box_put(r, ntau, idx++, i1, i2);
            }
        s_lastpat = -1;
        s_inext = -1;

        for (i = 0; i < K; i++) misub[i] = i >= K - nord;
        iflag = K - nord + 1;
        while (iflag >= 0) {
            for (i = 0; i < K; i++) me[i] = m0[i] ^ misub[i];
            mrbencode(me, ce, g2);
            for (i = 0; i < N - K; i++) e2sub[i] = ce[K + i] ^ hdec[K + i];
            for (i2 = 0; i2 <= ntau; i2++) {
                bit r2pat[NTAU_MAX];
                int in1, in2;
                memcpy(r2pat, e2sub, (size_t)ntau);
                if (i2 > 0) r2pat[i2 - 1] ^= 1;
                while (box_get(r2pat, ntau, &in1, &in2)) {
                    int sum = 0, masked = 0, nh = 0;
                    float dd = 0.0f;
                    memcpy(mi, misub, K);
                    mi[in1] = 1;
                    mi[in2] = 1;
                    for (i = 0; i < K; i++) { sum += mi[i]; if (ap[i] & mi[i]) masked = 1; }
                    if (sum < nord + npre1 + npre2 || masked) break;   /* "cycle" on i2 */
                    for (i = 0; i < K; i++) me[i] = m0[i] ^ mi[i];
                    mrbencode(me, ce, g2);
                    for (i = 0; i < N; i++) if (ce[i] ^ hdec[i]) { nh++; dd += absrx[i]; }
                    if (dd < *dmin) {
                        *dmin = dd;
                        memcpy(cw, ce, N);
                        *nhardmin = nh;
                    }
                }
            }
            nextpat(misub, nord, &iflag);
        }
    }

done:
    for (i = 0; i < N; i++) cw_out[indices[i]] = cw[i];
}
