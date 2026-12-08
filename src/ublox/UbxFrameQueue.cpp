/*
 * Jimmy Paputto 2026
 */

#include "ublox/UbxFrameQueue.hpp"


namespace JimmyPaputto
{

UbxFrameQueue::UbxFrameQueue()
{
    bytes_.reserve(capacity);
}

UbxFrameQueue::Session UbxFrameQueue::open(Filter filter)
{
    std::lock_guard lock(mtx_);
    bytes_.clear();
    closed_ = false;
    filter_.store(filter, std::memory_order_release);
    return ++session_;
}

void UbxFrameQueue::close(Session session)
{
    {
        std::lock_guard lock(mtx_);
        if (session != session_)
            return;
        closed_ = true;
        filter_.store(nullptr, std::memory_order_release);
        bytes_.clear();
    }
    cv_.notify_all();
}

void UbxFrameQueue::push(std::span<const uint8_t> frame)
{
    constexpr std::size_t classOffset = 2;
    constexpr std::size_t idOffset = 3;
    if (frame.size() <= idOffset)
        return;

    const Filter filter = filter_.load(std::memory_order_acquire);
    if (filter == nullptr || !filter(frame[classOffset], frame[idOffset]))
        return;

    {
        std::lock_guard lock(mtx_);
        // Closed, or opened again with another filter, since the check above.
        if (filter_.load(std::memory_order_relaxed) != filter)
            return;
        if (bytes_.size() + frame.size() > capacity)
            return;
        bytes_.insert(bytes_.end(), frame.begin(), frame.end());
    }
    cv_.notify_one();
}

bool UbxFrameQueue::waitAndTake(Session session, std::vector<uint8_t>& bytes,
    std::stop_token stoken)
{
    bytes.clear();
    // What goes back to the queue must hold a full queue without growing,
    // or push() would allocate on the receive thread.
    bytes.reserve(capacity);

    std::unique_lock lock(mtx_);
    const auto ended = [this, session] {
        return closed_ || session != session_;
    };
    cv_.wait(lock, stoken, [this, &ended] {
        return ended() || !bytes_.empty();
    });
    // A stop with frames pending still ends the wait: they are not taken.
    if (stoken.stop_requested() || ended())
        return false;

    bytes.swap(bytes_);
    return true;
}

}  // JimmyPaputto
