#include "WsprEncoder.h"

#include <QByteArray>
#include <vector>

// The vendored encoder is C. get_wspr_channel_symbols() fills 162 symbols from
// a "CALL GRID DBM" string, using two large scratch tables for the hashed
// (type-2/3) callsign paths. We allocate those on the heap (as wsprgen does) so
// the call is light on stack.
extern "C" int get_wspr_channel_symbols(const char* message, char* hashtab,
                                         char* loctab, unsigned char* symbols);

namespace artemiswspr {

bool WsprEncoder::encode(const QString& message,
                         std::array<uint8_t, kNumSymbols>& symbols)
{
    const QByteArray msg = message.trimmed().toUpper().toLatin1();

    // Sizes mirror wsprgen.c / the decoder: 32768 entries, 13 and 5 bytes each.
    std::vector<char> hashtab(32768L * 13, 0);
    std::vector<char> loctab(32768L * 5, 0);

    unsigned char sym[kNumSymbols] = {0};
    // The signature takes a non-const char*; the encoder does not modify it, but
    // we hand it a mutable copy to be safe across compilers.
    std::vector<char> mutableMsg(msg.begin(), msg.end());
    mutableMsg.push_back('\0');

    const int ok = get_wspr_channel_symbols(mutableMsg.data(),
                                            hashtab.data(), loctab.data(), sym);
    if (!ok)
        return false;

    for (int i = 0; i < kNumSymbols; ++i)
        symbols[static_cast<std::size_t>(i)] = sym[i];
    return true;
}

} // namespace artemiswspr
