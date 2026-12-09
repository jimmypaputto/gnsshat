/*
 * Jimmy Paputto 2026
 */

#include "gpsd/UbxFrameQueue.hpp"

#include <utility>


namespace JimmyPaputto
{

UbxFrameQueue::UbxFrameQueue()
{
    bytes_.reserve(capacity);
}

void UbxFrameQueue::open(Filter filter)
{
    std::lock_guard lock(mtx_);
    filter_ = std::move(filter);
    bytes_.clear();
    open_.store(true);
}

void UbxFrameQueue::close()
{
    {
        std::lock_guard lock(mtx_);
        open_.store(false);
        bytes_.clear();
    }
    cv_.notify_all();
}

bool UbxFrameQueue::isOpen() const
{
    return open_.load();
}

void UbxFrameQueue::push(std::span<const uint8_t> frame)
{
    constexpr std::size_t classOffset = 2;
    constexpr std::size_t idOffset = 3;
    if (frame.size() <= idOffset)
        return;

    {
        std::lock_guard lock(mtx_);
        if (!open_.load() || !filter_(frame[classOffset], frame[idOffset]))
            return;
        if (bytes_.size() + frame.size() > capacity)
            return;
        bytes_.insert(bytes_.end(), frame.begin(), frame.end());
    }
    cv_.notify_one();
}

bool UbxFrameQueue::waitAndTake(std::vector<uint8_t>& bytes,
    std::stop_token stoken)
{
    bytes.clear();
    bytes.reserve(capacity);

    std::unique_lock lock(mtx_);
    cv_.wait(lock, stoken, [this] {
        return !open_.load() || !bytes_.empty();
    });
    if (stoken.stop_requested() || !open_.load())
        return false;

    bytes.swap(bytes_);
    return true;
}

}  // JimmyPaputto
