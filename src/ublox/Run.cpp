/*
 * Jimmy Paputto 2025
 */

#include "Run.hpp"

#include "SerialDriver.hpp"
#include "UartDriver.hpp"
#include "UbxRtcmDemux.hpp"
#include "common/ThreadingSignals.hpp"

#include <algorithm>


namespace JimmyPaputto
{

RunBase::RunBase(ICommDriver& commDriver, UbxParser& ubxParser)
:   commDriver_(commDriver),
    ubxParser_(ubxParser),
    runRxBuff_(runRxBuffSize),
    runRxBuffOffset_(0)
{
}

M9NRun::M9NRun(ICommDriver& commDriver, UbxParser& ubxParser,
    Notifier& txReadyNotifier, Notifier& navigationNotifier)
:   RunBase(commDriver, ubxParser),
    txReadyNotifier_(txReadyNotifier),
    navigationNotifier_(navigationNotifier)
{
}

void M9NRun::execute(std::stop_token stoken)
{
    constexpr uint32_t rxBatchSize = 1024;
    static_assert(UbxParser::maxFrameSize <= runRxBuffSize - rxBatchSize + 1,
        "An unfinished frame must always be completable in the buffer");

    // The previous call stopped on a full buffer, so the module still holds
    // data and will not raise a new TX-READY edge to wake us.
    if (!moreDataPending_ && !txReadyNotifier_.wait(stoken))
        return;

    uint32_t counter = runRxBuffOffset_;
    bool drained = false;

    while (counter + rxBatchSize <= runRxBuffSize)
    {
        uint8_t* batch = runRxBuff_.data() + counter;
        commDriver_.getRxBuff(batch, rxBatchSize);

        // The module clocks out 0xFF once its output buffer runs dry - that is
        // the only end-of-burst marker that cannot be missed. Ending the loop
        // on the TX-READY falling edge instead loses the edge whenever it
        // lands while this thread is parsing, after which the loop spins for a
        // whole epoch and overruns the buffer.
        drained = std::all_of(batch, batch + rxBatchSize,
            [](const uint8_t byte) { return byte == 0xFF; });
        if (drained)
            break;

        counter += rxBatchSize;
    }

    moreDataPending_ = !drained;

    const auto unfinishedFrame = ubxParser_.parse(
        std::span<const uint8_t>(runRxBuff_.data(), counter)
    );
    runRxBuffOffset_ =
        UbxParser::moveUnfinishedToFront(unfinishedFrame, runRxBuff_);

    // Only a pass carrying NAV-EOE completes an epoch. The NAV messages of one
    // epoch may span two passes, when the module pauses mid-burst for longer
    // than one batch read, and MON-* come in passes of their own.
    if (ubxParser_.consumeNavigationEpoch())
        navigationNotifier_.notify();
}

F10TRun::F10TRun(ICommDriver& commDriver, UbxParser& ubxParser,
    Notifier& navigationNotifier)
:   RunBase(commDriver, ubxParser),
    navigationNotifier_(navigationNotifier)
{
}

void F10TRun::execute(std::stop_token)
{    
    auto& serialDriver = static_cast<SerialDriver&>(commDriver_);
    constexpr uint32_t parseThreshold = 100;
    const int epollTimeoutMs = (runRxBuffOffset_ > 0) ? 10 : 500;

    const auto incomingBytes = serialDriver.epoll(
        runRxBuff_.data() + runRxBuffOffset_,
        runRxBuffSize - runRxBuffOffset_,
        epollTimeoutMs
    );

    if (incomingBytes > 0)
        runRxBuffOffset_ += incomingBytes;

    const bool shouldParse =
        (runRxBuffOffset_ >= parseThreshold) ||
        (incomingBytes <= 0 && runRxBuffOffset_ > 0);

    if (!shouldParse)
        return;

    const auto unfinishedFrame = ubxParser_.parse(
        std::span<const uint8_t>(runRxBuff_.data(), runRxBuffOffset_)
    );
    runRxBuffOffset_ =
        UbxParser::moveUnfinishedToFront(unfinishedFrame, runRxBuff_);

    if (ubxParser_.consumeNavigationEpoch())
        navigationNotifier_.notify();
}

F9PRun::F9PRun(ICommDriver& commDriver, UbxParser& ubxParser,
    Notifier& txReadyNotifier, Notifier& navigationNotifier,
    Rtcm3Store& rtcm3Store, const GnssConfig& config)
:   M9NRun(commDriver, ubxParser, txReadyNotifier, navigationNotifier),
    rtcm3Parser_(rtcm3Store),
    rtcm3Store_(rtcm3Store),
    uartBuff_(uartBuffSize),
    uartBuffOffset_(0)
{
    if (!config.rtk.has_value())
        return;

    uartDriver_ = std::make_unique<UartDriver>();
    const auto& rtkConfig = config.rtk.value();
    if (rtkConfig.mode == ERtkMode::Base && rtkConfig.base.has_value())
    {
        unfinishedFrameBuff_.reserve(Rtcm3Store::maxFrameSize);
        uart_ = createSignalFreeThread([this] (std::stop_token stoken) {
            while (!stoken.stop_requested())
            {
                executeUartBase();
            }
        });
    }
    else if (rtkConfig.mode == ERtkMode::Rover)
    {
        uart_ = createSignalFreeThread([this](std::stop_token stoken) {
            while (!stoken.stop_requested())
            {
                executeUartRover(stoken);
            }
        });
    }
}

F9PRun::~F9PRun()
{
    if (uart_.joinable())
    {
        uart_.request_stop();
        uart_.join();
    }
}

void F9PRun::executeUartBase()
{
    auto& serialDriver = static_cast<SerialDriver&>(*uartDriver_);
    constexpr int epollTimeoutMs = 500;
    const auto incomingBytes = serialDriver.epoll(
        uartBuff_.data() + uartBuffOffset_,
        uartBuffSize - uartBuffOffset_,
        epollTimeoutMs
    );

    if (incomingBytes <= 0)
        return;

    uartBuffOffset_ += incomingBytes;

    rtcm3Parser_.parse(
        std::span<uint8_t>(uartBuff_.data(), uartBuffOffset_),
        unfinishedFrameBuff_
    );

    uartBuffOffset_ = unfinishedFrameBuff_.size();

    if (unfinishedFrameBuff_.empty())
    {
        return;
    }

    std::copy(
        unfinishedFrameBuff_.begin(),
        unfinishedFrameBuff_.end(),
        uartBuff_.begin()
    );
    unfinishedFrameBuff_.clear();
}

void F9PRun::executeUartRover(std::stop_token stoken)
{
    auto& serialDriver = static_cast<SerialDriver&>(*uartDriver_);
    if (!rtcm3Store_.waitForFrames(stoken, roverFrames_))
        return;

    for (const auto& frame : roverFrames_)
    {
        serialDriver.transmit(frame);
    }
}

UbxUsbRun::UbxUsbRun(ICommDriver& commDriver, UbxParser& ubxParser,
    Notifier& navigationNotifier)
:   RunBase(commDriver, ubxParser),
    navigationNotifier_(navigationNotifier)
{
}

bool UbxUsbRun::readAndShouldParse()
{
    auto& serialDriver = static_cast<SerialDriver&>(commDriver_);
    constexpr uint32_t parseThreshold = 100;
    const int epollTimeoutMs = (runRxBuffOffset_ > 0) ? 10 : 500;

    const auto incomingBytes = serialDriver.epoll(
        runRxBuff_.data() + runRxBuffOffset_,
        runRxBuffSize - runRxBuffOffset_,
        epollTimeoutMs
    );

    if (incomingBytes > 0)
        runRxBuffOffset_ += incomingBytes;

    return (runRxBuffOffset_ >= parseThreshold) ||
        (incomingBytes <= 0 && runRxBuffOffset_ > 0);
}

void UbxUsbRun::execute(std::stop_token)
{
    if (!readAndShouldParse())
        return;

    const auto unfinishedFrame = ubxParser_.parse(
        std::span<const uint8_t>(runRxBuff_.data(), runRxBuffOffset_)
    );
    runRxBuffOffset_ =
        UbxParser::moveUnfinishedToFront(unfinishedFrame, runRxBuff_);

    if (ubxParser_.consumeNavigationEpoch())
        navigationNotifier_.notify();
}

F9PUsbRun::F9PUsbRun(ICommDriver& commDriver, UbxParser& ubxParser,
    Notifier& navigationNotifier, Rtcm3Store& rtcm3Store,
    const GnssConfig& config)
:   UbxUsbRun(commDriver, ubxParser, navigationNotifier),
    rtcm3Parser_(rtcm3Store),
    rtcm3Store_(rtcm3Store)
{
    if (!config.rtk.has_value())
        return;

    base_ = config.rtk->mode == ERtkMode::Base && config.rtk->base.has_value();
    if (base_)
    {
        demuxed_.ubx.reserve(runRxBuffSize);
        demuxed_.rtcm3.reserve(runRxBuffSize);
        rtcm3UnfinishedBuff_.reserve(runRxBuffSize);
    }
    else if (config.rtk->mode == ERtkMode::Rover)
    {
        rover_ = createSignalFreeThread([this](std::stop_token stoken) {
            while (!stoken.stop_requested())
            {
                executeUsbRover(stoken);
            }
        });
    }
}

F9PUsbRun::~F9PUsbRun()
{
    if (rover_.joinable())
    {
        rover_.request_stop();
        rover_.join();
    }
}

void F9PUsbRun::execute(std::stop_token stoken)
{
    if (!base_)
    {
        UbxUsbRun::execute(stoken);
        return;
    }

    if (!readAndShouldParse())
        return;

    const auto unfinishedFrame = UbxRtcmDemux::split(
        std::span<const uint8_t>(runRxBuff_.data(), runRxBuffOffset_),
        demuxed_
    );
    runRxBuffOffset_ =
        UbxParser::moveUnfinishedToFront(unfinishedFrame, runRxBuff_);

    ubxParser_.parse(demuxed_.ubx);
    rtcm3Parser_.parse(demuxed_.rtcm3, rtcm3UnfinishedBuff_);
    rtcm3UnfinishedBuff_.clear();

    if (ubxParser_.consumeNavigationEpoch())
        navigationNotifier_.notify();
}

void F9PUsbRun::executeUsbRover(std::stop_token stoken)
{
    auto& serialDriver = static_cast<SerialDriver&>(commDriver_);
    if (!rtcm3Store_.waitForFrames(stoken, roverFrames_))
        return;

    for (const auto& frame : roverFrames_)
    {
        serialDriver.transmit(frame);
    }
}

}  // JimmyPaputto
