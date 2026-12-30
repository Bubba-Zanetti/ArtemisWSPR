/* ArtemisWSPR MSVC shim: the vendored wsprd.c does `#include <unistd.h>`
 * purely for getopt(). On Windows/MSVC there is no <unistd.h>, so this stand-in
 * (reached via /I src/compat) supplies the getopt declarations and nothing else.
 * The vendored sources are left byte-for-byte unchanged. */
#ifndef ARTEMISWSPR_COMPAT_UNISTD_H
#define ARTEMISWSPR_COMPAT_UNISTD_H

extern char *optarg;
extern int optind, opterr, optopt;
int getopt(int argc, char *const argv[], const char *optstring);

/* wsprd.c also calls access(path, R_OK|W_OK). On MSVC these live in <io.h>
 * as _access, and the R_OK/W_OK mode bits are not defined anywhere, so
 * provide them here. The vendored sources stay unchanged. */
#ifdef _MSC_VER
#include <io.h>
#define access _access
#ifndef R_OK
#define R_OK 4
#endif
#ifndef W_OK
#define W_OK 2
#endif
#endif

#endif
