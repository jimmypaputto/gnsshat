/*
 * Jimmy Paputto 2026
 */

#ifndef JIMMY_PAPUTTO_BLOCKING_CALLS_HPP_
#define JIMMY_PAPUTTO_BLOCKING_CALLS_HPP_

#include <condition_variable>
#include <cstdint>
#include <mutex>


namespace JimmyPaputto
{

class BlockingCalls final
{
public:
    class Call final
    {
    public:
        explicit Call(BlockingCalls& blockingCalls)
        :   blockingCalls_(blockingCalls)
        {
            std::lock_guard lock(blockingCalls_.mtx_);
            ++blockingCalls_.count_;
        }

        ~Call()
        {
            std::lock_guard lock(blockingCalls_.mtx_);
            if (--blockingCalls_.count_ == 0)
                blockingCalls_.cv_.notify_all();
        }

        Call(const Call&) = delete;
        Call& operator=(const Call&) = delete;

    private:
        BlockingCalls& blockingCalls_;
    };

    void waitUntilNone()
    {
        std::unique_lock lock(mtx_);
        cv_.wait(lock, [this] { return count_ == 0; });
    }

private:
    std::mutex mtx_;
    std::condition_variable cv_;
    uint32_t count_{0};
};

}  // JimmyPaputto

#endif  // JIMMY_PAPUTTO_BLOCKING_CALLS_HPP_
