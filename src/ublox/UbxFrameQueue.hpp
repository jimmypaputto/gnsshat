/*
 * Jimmy Paputto 2026
 */

#ifndef JIMMY_PAPUTTO_UBX_FRAME_QUEUE_HPP_
#define JIMMY_PAPUTTO_UBX_FRAME_QUEUE_HPP_

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <stop_token>
#include <vector>


namespace JimmyPaputto
{

// Hands raw UBX frames, checksum included, from the receive thread to one
// reader thread, e.g. the gpsd forwarder. Closed, it costs the receive thread
// one atomic load per frame.
class UbxFrameQueue final
{
public:
    // Selects the frames the queue takes, by UBX class and message ID.
    using Filter = bool (*)(uint8_t msgClass, uint8_t msgId);
    // Tells one opening from the next, so that a reader on its way out does
    // not close or drain the queue of its successor.
    using Session = uint64_t;

    // Room for many epochs of a crowded sky; with the reader that far
    // behind, frames are dropped whole.
    static constexpr std::size_t capacity = 32 * 1024;

    UbxFrameQueue();

    // Starts taking the frames `filter` accepts, with the queue empty.
    Session open(Filter filter);
    // Stops taking frames, unless the queue was opened again since `session`.
    void close(Session session);

    // Receive thread: copies `frame` into the queue if it is open, accepts the
    // frame and has room for it. Never allocates.
    void push(std::span<const uint8_t> frame);

    // Waits for frames and swaps them into `bytes`, which is cleared first.
    // Returns false once `stoken` is stopped or `session` closed.
    bool waitAndTake(Session session, std::vector<uint8_t>& bytes,
        std::stop_token stoken);

private:
    std::atomic<Filter> filter_{nullptr};
    std::mutex mtx_;
    std::condition_variable_any cv_;
    std::vector<uint8_t> bytes_;
    Session session_ = 0;
    bool closed_ = true;
};

}  // JimmyPaputto

#endif  // JIMMY_PAPUTTO_UBX_FRAME_QUEUE_HPP_
