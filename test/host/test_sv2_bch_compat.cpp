// Test for Stratum V2 Bitcoin Cash compatibility.
// Validates frame size limits, job memory limits, PSRAM presets, and BCH SV2 settings.
//
// Compile with: g++ -std=c++17 test/host/test_sv2_bch_compat.cpp src/core/sv2_protocol.cpp src/core/work.cpp src/core/sha256.cpp -Isrc -o test_sv2_bch_compat
// Run: ./test_sv2_bch_compat

#include <cassert>
#include <cstdio>
#include "core/sv2_protocol.h"
#include "core/coin.h"

using namespace sv2;

int main() {
    Protocol stdProto(false);
    Protocol psramProto(true);
    assert(stdProto.maxPayload() == kMaxPayload);
    assert(stdProto.maxJobMemory() == kMaxJobMemory);
    assert(psramProto.maxPayload() == kPsramMaxPayload);
    assert(psramProto.maxJobMemory() == kPsramMaxJobMemory);
    assert(coin::poolError(coin::BCH, "p2pool.bch.example", 1) == nullptr);
    assert(coin::poolError(coin::BCH, "public-pool.io", 1) != nullptr);
    puts("SV2 BCH compatibility checks passed");
    return 0;
}
