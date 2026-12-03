// Bounded, transport-independent Stratum V2 extended-channel mining protocol.
#pragma once
#include "stratum.h"
#include <array>

namespace sv2 {
// Limits for Stratum V2: 16384 bytes per frame is the spec maximum.
// PSRAM boards can use the full limit; non-PSRAM boards need to stay below 8192
// to avoid fragmenting internal RAM (WiFi, lwIP, DMA stacks).
constexpr size_t kMaxPayload = 16384;

// PSRAM detection: platform-specific implementation.
// ESP32: uses heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0
// Other platforms: returns false (fallback to non-PSRAM limits)
inline bool hasPSRAM() {
#ifdef CONFIG_ESP32_HAS_PSRAM
    return heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0;
#else
    return false;
#endif
}
struct Frame {
    uint16_t extension; uint8_t type; std::vector<uint8_t> payload;
    Frame(uint16_t ext = 0, uint8_t message = 0, std::vector<uint8_t> data = {})
        : extension(ext), type(message), payload(std::move(data)) {}
};
enum class Event { None, Setup, Opened, Job, Target, Accepted, Rejected, Error };

// A software miner can keep the pool's version unchanged. The ASIC backends
// need rolling bits to avoid exhausting/repeating their nonce space.
#ifdef BOARD_ASIC
constexpr bool kRequireVersionRolling = true;
#else
constexpr bool kRequireVersionRolling = false;
#endif

class Protocol {
public:
    Frame setup(const char *host, uint16_t port, const char *agent, const char *firmware,
                bool requireVersionRolling = kRequireVersionRolling);
    Frame open(const char *user, float hashrate);
    Frame submit(const stratum::Share &share);
    Event handle(const Frame &frame);
    const work::Job &job() const { return current_; }
    bool hasJob() const { return haveCurrent_; }
    bool opened() const { return state_ == 2; }
    size_t pending() const { return pendingCount_; }
    uint32_t acknowledged() const { return acknowledged_; }
    uint32_t submissionId() const { return sequence_ - 1; }
    const stratum::ShareAck &acknowledgment(size_t i) const { return acknowledgments_[i]; }
    double difficulty() const;
    const std::string &error() const { return error_; }
    bool versionRollingRefused() const { return versionRollingRefused_; }
private:
    struct Slot {
        uint32_t id = 0, order = 0;  // order: arrival, to replace the oldest
        bool valid = false, future = true, dynamicTarget = true;
        work::Job job;
    };
    std::array<Slot, 8> jobs_;
    size_t pendingCount_ = 0;
    uint32_t order_ = 0;
    stratum::ShareAck pending_[32]{}, acknowledgments_[32]{};
    uint32_t sequence_ = 0, channel_ = 0, group_ = 0, acknowledged_ = 0;
    uint8_t target_[32]{}, previous_[32]{};
    uint32_t ntime_ = 0, nbits_ = 0;
    std::vector<uint8_t> prefix_;
    uint16_t extranonceSize_ = 0;
    bool havePrevious_ = false, haveCurrent_ = false;
    bool requireVersionRolling_ = false, fixedVersion_ = false, versionRollingRefused_ = false;
    uint8_t state_ = 0;
    work::Job current_;
    std::string error_;
    Event fail(const char *message);
    Event failVersionRolling();
    void activate(Slot &slot, uint32_t ntime, bool clean);
    size_t pendingIndex(uint32_t sequence) const;
    size_t freeSlot() const;
};
} // namespace sv2
