# Test fixtures

WSPR test signals are **generated on demand** by `build/wsprgen.exe`, not
checked in (a 114-second WAV is ~2.7 MB). The decoder parses the UTC date and
time from the filename, so a fixture must be named `..._YYMMDD_HHMM.wav`
(11 characters `YYMMDD_HHMM` immediately before `.wav`); `000000_0000.wav`
works for offline tests.

Regenerate and decode the Milestone 1 closed-loop vector:

    build\wsprgen.exe "K9AN EN50 33" fixtures\000000_0000.wav
    build\wsprd.exe fixtures\000000_0000.wav

Expected decode line: `... K9AN EN50 33`.

The automated regression test `tests\closed-loop.cmd` does this end to end
with its own temporary WAV and asserts the message round-trips.
