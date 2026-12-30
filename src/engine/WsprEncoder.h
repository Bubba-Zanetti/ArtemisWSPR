#pragma once
#include <QString>
#include <array>
#include <cstdint>

namespace artemiswspr {

// Encodes a WSPR message into its 162 channel symbols using the vendored
// get_wspr_channel_symbols() (the K1JT/K9AN encoder, GPLv3). This is the exact
// encoder the decoder validates against, so a signal built from these symbols
// is one wsprd can read back — which the offline TX self-test checks.
class WsprEncoder {
public:
    static constexpr int kNumSymbols = 162;

    // Encode "CALL GRID DBM" (e.g. "VK3ABC QF22 23"). Returns true and fills
    // `symbols` (each 0..3) on success; false if the message is not a valid
    // WSPR type-1/2/3 message. Thread-safe: all scratch is local.
    static bool encode(const QString& message,
                       std::array<uint8_t, kNumSymbols>& symbols);
};

} // namespace artemiswspr
