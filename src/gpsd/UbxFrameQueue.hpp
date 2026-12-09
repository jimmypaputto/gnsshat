/*
 * Jimmy Paputto 2026
 */

#ifndef JIMMY_PAPUTTO_UBX_FRAME_QUEUE_HPP_
#define JIMMY_PAPUTTO_UBX_FRAME_QUEUE_HPP_

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <span>
#include <stop_token>
#include <vector>


namespace JimmyPaputto
{

class UbxFrameQueue final
{
public:
    using Filter = std::function<bool(uint8_t msgClass, uint8_t msgId)>;

    static constexpr std::size_t capacity = 32 * 1024;

    UbxFrameQueue();

    void open(Filter filter);
    void close();
    bool isOpen() const;

    void push(std::span<const uint8_t> frame);
    bool waitAndTake(std::vector<uint8_t>& bytes, std::stop_token stoken);

private:
    std::atomic<bool> open_{false};
    std::mutex mtx_;
    std::condition_variable_any cv_;
    Filter filter_;
    std::vector<uint8_t> bytes_;
};

}  // JimmyPaputto

#endif  // JIMMY_PAPUTTO_UBX_FRAME_QUEUE_HPP_
