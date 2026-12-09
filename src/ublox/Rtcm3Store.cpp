/*
 * Jimmy Paputto 2025
 */

#include "Rtcm3Store.hpp"

#include <algorithm>


#define SEMAPHORE_TIMEOUT 100

namespace JimmyPaputto
{

namespace
{

bool isMsm(const uint16_t id)
{
    const uint16_t msmNumber = id % 10;
    return id >= 1071 && id <= 1137 && msmNumber >= 1 && msmNumber <= 7;
}

bool multipleMessageBit(std::span<const uint8_t> frame)
{
    return frame.size() > 9 && (frame[9] & 0x02) != 0;
}

}  // namespace

Rtcm3Store::Rtcm3Store(Notifier& correctionsNotifier)
:   openBundle_(reservedBundle()),
    readyBundle_(reservedBundle()),
    correctionsNotifier_(correctionsNotifier)
{
    incomingFrames_.reserve(10);
}

Rtcm3Store::Bundle Rtcm3Store::reservedBundle()
{
    Bundle bundle{};
    for (auto& frame : bundle.frames)
        frame.reserve(maxFrameSize);
    return bundle;
}

void Rtcm3Store::updateFrame(const uint16_t id,
    std::span<const uint8_t> newFrame)
{
    if (xSemaphore_.takeResource(SEMAPHORE_TIMEOUT))
    {
        const auto [frameIt, inserted] = frames_.try_emplace(id);
        auto& frame = frameIt->second;

        // Room for the largest frame once, so that later frames of this
        // type - MSM sizes vary with the satellites in view - fit in place.
        if (inserted)
            frame.reserve(maxFrameSize);

        frame.assign(newFrame.begin(), newFrame.end());
        xSemaphore_.releaseResource();
    }
    addToOpenBundle(id, newFrame);
}

void Rtcm3Store::addToOpenBundle(const uint16_t id,
    std::span<const uint8_t> frame)
{
    const auto bundledIds =
        std::span(openBundle_.ids).first(openBundle_.size);
    if (std::ranges::find(bundledIds, id) != bundledIds.end()
        || openBundle_.size == maxFramesInBundle)
        publishOpenBundle();

    openBundle_.ids[openBundle_.size] = id;
    openBundle_.frames[openBundle_.size].assign(frame.begin(), frame.end());
    openBundle_.size++;

    if (isMsm(id) && !multipleMessageBit(frame))
        publishOpenBundle();
}

void Rtcm3Store::publishOpenBundle()
{
    if (xSemaphore_.takeResource(SEMAPHORE_TIMEOUT))
    {
        std::swap(openBundle_, readyBundle_);
        xSemaphore_.releaseResource();
        correctionsNotifier_.notify();
    }
    openBundle_.size = 0;
}

std::vector<std::vector<uint8_t>> Rtcm3Store::corrections() const
{
    std::vector<std::vector<uint8_t>> result;
    if (xSemaphore_.takeResource(SEMAPHORE_TIMEOUT))
    {
        const auto readyFrames = std::span(readyBundle_.frames)
            .first(readyBundle_.size);
        result.assign(readyFrames.begin(), readyFrames.end());
        xSemaphore_.releaseResource();
    }
    return result;
}

bool Rtcm3Store::waitForCorrections(std::stop_token hatStop,
    std::stop_token stop)
{
    return correctionsNotifier_.wait(hatStop, stop);
}

void Rtcm3Store::updateFramesAndNotify(
    const std::vector<std::vector<uint8_t>>& newFrames
)
{
    if (xSemaphore_.takeResource(SEMAPHORE_TIMEOUT))
    {
        incomingFrames_ = newFrames;
        xSemaphore_.releaseResource();
        roverNotifier_.notify();
    }
}

std::vector<uint8_t> Rtcm3Store::getFrame(const uint16_t id) const
{
    if (xSemaphore_.takeResource(SEMAPHORE_TIMEOUT))
    {
        auto frameIt = frames_.find(id);
        if (frameIt == frames_.end())
        {
            xSemaphore_.releaseResource();
            return {};
        }

        const auto result = frameIt->second;
        xSemaphore_.releaseResource();
        return result;
    }
    return {};
}

std::vector<std::vector<uint8_t>> Rtcm3Store::waitForFrames()
{
    roverNotifier_.wait();
    if (xSemaphore_.takeResource(SEMAPHORE_TIMEOUT))
    {
        const auto result = incomingFrames_;
        incomingFrames_.clear();
        xSemaphore_.releaseResource();
        return result;
    }
    return {};
}

bool Rtcm3Store::waitForFrames(std::stop_token stoken,
    std::vector<std::vector<uint8_t>>& frames)
{
    // The previous batch goes now, so the store gets back an empty vector.
    frames.clear();
    if (!roverNotifier_.wait(stoken))
        return false;
    if (!xSemaphore_.takeResource(SEMAPHORE_TIMEOUT))
        return false;

    frames.swap(incomingFrames_);
    xSemaphore_.releaseResource();
    return true;
}

}  // JimmyPaputto
