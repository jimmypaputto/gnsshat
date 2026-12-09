/*
 * Jimmy Paputto 2026
 */

#include "gpsd/UbxForwarder.hpp"

#include <algorithm>
#include <utility>

#include "ublox/UbxClassMsgId.hpp"


namespace JimmyPaputto
{

UbxForwarder::UbxForwarder(UbxFrameQueue& frames, std::string path)
:   GpsdForwarder(std::move(path)),
    frames_(frames)
{
    batch_.reserve(UbxFrameQueue::capacity);
}

UbxForwarder::~UbxForwarder()
{
    // Not stop(): a forwarder started after this one may have reopened the
    // queue.
    stopAndJoin();
}

bool UbxForwarder::start()
{
    frames_.open(&UbxForwarder::forwards);
    if (GpsdForwarder::start())
        return true;

    frames_.close();
    return false;
}

void UbxForwarder::stop()
{
    GpsdForwarder::stop();
    frames_.close();
}

bool UbxForwarder::forwards(uint8_t msgClass, uint8_t msgId)
{
    const UbxClassMsgId::ClassMsgId classMsgId { msgClass, msgId };
    return std::ranges::any_of(forwardedMessages,
        [&classMsgId](const EUbxMsg msg) {
            return UbxClassMsgId::translate(msg) == classMsgId;
        });
}

void UbxForwarder::forward(std::stop_token stoken)
{
    while (frames_.waitAndTake(batch_, stoken))
        port_.write(batch_);
}

}  // JimmyPaputto
