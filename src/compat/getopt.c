/* Minimal POSIX getopt() for MSVC. Public-domain style implementation.
 * Enough for wsprd's option parsing (short options with ':' arguments). */
#include <stdio.h>
#include <string.h>

char *optarg = 0;
int optind = 1, opterr = 1, optopt = 0;
static int optpos = 1;

int getopt(int argc, char *const argv[], const char *optstring)
{
    const char *arg;
    if (optind >= argc || argv[optind] == 0 || argv[optind][0] != '-'
        || argv[optind][1] == '\0')
        return -1;
    if (strcmp(argv[optind], "--") == 0) { optind++; return -1; }

    optopt = argv[optind][optpos];
    arg = strchr(optstring, optopt);
    if (optopt == ':' || arg == 0) {
        if (opterr) fprintf(stderr, "%s: illegal option -- %c\n", argv[0], optopt);
        if (argv[optind][++optpos] == '\0') { optind++; optpos = 1; }
        return '?';
    }
    if (arg[1] == ':') {            /* option takes an argument */
        if (argv[optind][optpos + 1] != '\0') {
            optarg = (char *)&argv[optind][optpos + 1];
            optind++; optpos = 1;
        } else if (optind + 1 < argc) {
            optarg = argv[optind + 1];
            optind += 2; optpos = 1;
        } else {
            if (opterr) fprintf(stderr, "%s: option requires an argument -- %c\n",
                                argv[0], optopt);
            optind++; optpos = 1;
            return (optstring[0] == ':') ? ':' : '?';
        }
    } else {                        /* flag option */
        if (argv[optind][++optpos] == '\0') { optind++; optpos = 1; }
    }
    return optopt;
}
