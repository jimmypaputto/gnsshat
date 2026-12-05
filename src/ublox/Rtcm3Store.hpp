/*
 * Jimmy Paputto 2025
 */

#ifndef JP_RTCM3_STORE_HPP_
#define JP_RTCM3_STORE_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stop_token>
#include <unordered_map>
#include <vector>

#include "common/JPGuard.hpp"
#include "common/Notifier.hpp"


namespace JimmyPaputto
{

class Rtcm3Store final
{
public:
    // 3-byte header, up to 1023 bytes of payload, 3-byte CRC.
    static constexpr std::size_t maxFrameSize = 3 + 1023 + 3;
    static constexpr std::size_t maxFramesInBundle = 16;

    explicit Rtcm3Store(Notifier& correctionsNotifier);

    void updateFrame(const uint16_t id, std::span<const uint8_t> newFrame);
    std::vector<std::vector<uint8_t>> corrections() const;
    bool waitForCorrections(std::stop_token hatStop, std::stop_token stop);
    void updateFramesAndNotify(
        const std::vector<std::vector<uint8_t>>& newFrames
    );

    std::vector<uint8_t> getFrame(const uint16_t id) const;

    std::vector<std::vector<uint8_t>> waitForFrames();

    // Hands the next batch over by swapping it into `frames` rather than
    // copying it, so the waiting thread does not allocate. Returns false,
    // with `frames` empty, when stopped or the store stays locked.
    bool waitForFrames(std::stop_token stoken,
        std::vector<std::vector<uint8_t>>& frames);

private:
    struct Bundle
    {
        std::array<uint16_t, maxFramesInBundle> ids;
        std::array<std::vector<uint8_t>, maxFramesInBundle> frames;
        std::size_t size;
    };

    static Bundle reservedBundle();
    void addToOpenBundle(const uint16_t id, std::span<const uint8_t> frame);
    void publishOpenBundle();

    Bundle openBundle_;
    Bundle readyBundle_;
    Notifier& correctionsNotifier_;
    std::unordered_map<uint16_t, std::vector<uint8_t>> frames_;
    std::vector<std::vector<uint8_t>> incomingFrames_;
    mutable JPGuard xSemaphore_;
    Notifier roverNotifier_;
};

}  // JimmyPaputto

#endif  // JP_RTCM3_STORE_HPP_
