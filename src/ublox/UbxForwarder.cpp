/*
 * Jimmy Paputto 2026
 */

#include "ublox/UbxForwarder.hpp"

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
    stopAndJoin();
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
    // Frames received while no one reads the device are dropped by the port,
    // so a reader never starts with a backlog of old epochs.
    const auto session = frames_.open(&UbxForwarder::forwards);
    while (frames_.waitAndTake(session, batch_, stoken))
        port_.write(batch_);
    frames_.close(session);
}

}  // JimmyPaputto
