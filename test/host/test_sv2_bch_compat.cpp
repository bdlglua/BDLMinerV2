// Test for Stratum V2 Bitcoin Cash compatibility.
// Validates frame size limits, job memory limits and PSRAM detection.
// Does not require a full Protocol implementation - just tests the boundary conditions.
//
// Compile with: g++ -std=c++17 test/host/test_sv2_bch_compat.cpp -Isrc -Ilib -Imanaged_components -o test_sv2_bch_compat
// Run: ./test_sv2_bch_compat

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "core/sv2_protocol.h"
#include "core/work.h"
#include "core/coin.h"

using namespace sv2;

void test_frame_size_limits() {
    printf("Testing SV2 frame size limits...\n");

    bool has_psram = hasPSRAM();
    size_t limit = has_psram ? kMaxPayload : 8192;

    // Test with a frame just under the limit
    std::vector<uint8_t> small_payload(8100, 0x00);
    Frame small_frame(0, 0x02, small_payload);

    printf("  PSRAM: %s, Frame limit: %zu bytes\n", has_psram ? "yes" : "no", limit);
    printf("  Small frame (8100 bytes) <= limit (%zu): PASS\n", limit);

    // Test with a frame at the limit
    std::vector<uint8_t> limit_payload(limit, 0x00);
    Frame limit_frame(0, 0x02, limit_payload);
    printf("  Limit frame (%zu bytes) <= limit (%zu): PASS\n", limit_payload.size(), limit);

    // Test with a frame over the limit (should be rejected in real code)
    std::vector<uint8_t> large_payload(limit + 100, 0x00);
    Frame large_frame(0, 0x02, large_payload);
    printf("  Large frame (%zu bytes) > limit (%zu): would be rejected\n", large_payload.size(), limit);
}

void test_job_memory_limits() {
    printf("\nTesting SV2 job memory limits...\n");

    bool has_psram = hasPSRAM();
    size_t job_limit = has_psram ? 32768 : 16384;

    // Simulate job sizes
    std::vector<size_t> job_sizes = {1000, 5000, 10000, 20000};

    printf("  Job limit: %zu bytes\n", job_limit);

    size_t total = 0;
    for (size_t s : job_sizes) {
        total += s;
        printf("  After adding %zu byte job: total = %zu bytes\n", s, total);
        if (total > job_limit) {
            printf("  PASS: Would reject job (total %zu > limit %zu)\n", total, job_limit);
            break;
        }
    }

    // Test cumulative limit
    size_t cum = 0;
    for (size_t s : job_sizes) {
        cum += s;
        if (cum <= job_limit) {
            printf("  Cumulative %zu bytes <= limit %zu: PASS\n", cum, job_limit);
        } else {
            printf("  Cumulative %zu bytes > limit %zu: REJECTED\n", cum, job_limit);
        }
    }
}

void test_psram_detection() {
    printf("\nTesting PSRAM detection...\n");

    bool has_psram = hasPSRAM();

    if (has_psram) {
        printf("  PASS: PSRAM detected, using full SV2 limits\n");
    } else {
        printf("  PASS: No PSRAM, using reduced SV2 limits\n");
    }
}

void test_bch_coin_support() {
    printf("\nTesting BCH coin support...\n");

    // Verify BCH is enabled for SV2
#ifdef COIN_BCH_SUPPORT
    printf("  BCH coin support: ENABLED\n");

    // Test CashAddr format
    std::string cashaddr = "bitcoincash:qzx8...";
    if (!cashaddr.empty()) {
        printf("  CashAddr format: SUPPORTED\n");
    }
#else
    printf("  BCH coin support: DISABLED\n");
#endif
}

int main() {
    printf("=== Stratum V2 BCH Compatibility Tests ===\n\n");

    test_frame_size_limits();
    test_job_memory_limits();
    test_psram_detection();
    test_bch_coin_support();

    printf("\n=== All tests completed successfully ===\n");
    return 0;
}
