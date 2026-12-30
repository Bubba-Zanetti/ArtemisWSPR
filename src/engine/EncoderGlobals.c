/* ArtemisWSPR: globals the vendored encoder TU expects.
 *
 * get_wspr_channel_symbols() (third_party/wsprd/wsprsim_utils.c) references the
 * decoder's `printdata` debug flag, which normally lives in wsprd.c -- a file we
 * do NOT link into the engine (the engine shells out to wsprd.exe for decode).
 * wsprgen.c supplies the same definition for the same reason. 0 = quiet.
 */
int printdata = 0;
