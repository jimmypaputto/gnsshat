#include <gtest/gtest.h>
#include <chrono>
#include <initializer_list>
#include <memory>
#include <optional>
#include <stop_token>
#include <vector>
#include <cstring>

#include "common/BlockingCalls.hpp"
#include "common/Notifier.hpp"
#include "ublox/Rtcm3Parser.hpp"
#include "ublox/Rtcm3Store.hpp"
#include "ublox/RtkFactory.hpp"


using namespace JimmyPaputto;

namespace
{

std::vector<uint8_t> buildValidRtcm3Frame(uint16_t msgId)
{
    uint16_t dataLength = 4;
    std::vector<uint8_t> frame;
    frame.push_back(0xD3);
    frame.push_back(0x00);
    frame.push_back(dataLength);

    // msgId w 12 MSB payload
    uint8_t b0 = static_cast<uint8_t>((msgId >> 4) & 0xFF);
    uint8_t b1 = static_cast<uint8_t>((msgId << 4) & 0xF0);
    frame.push_back(b0);
    frame.push_back(b1);
    frame.push_back(0x00);
    frame.push_back(0x00);

    size_t crcDataLen = 3 + dataLength;
    uint32_t crc = Rtcm3Parser::crc24q(frame.data(), crcDataLen);
    frame.push_back((crc >> 16) & 0xFF);
    frame.push_back((crc >> 8) & 0xFF);
    frame.push_back(crc & 0xFF);

    return frame;
}

std::vector<uint8_t> msmFrame(uint16_t msgId, bool multipleMessageBit,
    uint8_t epochTag)
{
    std::vector<uint8_t> payload(8, 0);
    payload[0] = static_cast<uint8_t>(msgId >> 4);
    payload[1] = static_cast<uint8_t>((msgId << 4) & 0xF0);
    payload[6] = multipleMessageBit ? 0x02 : 0x00;
    payload[7] = epochTag;

    std::vector<uint8_t> frame { 0xD3, 0x00,
        static_cast<uint8_t>(payload.size()) };
    frame.insert(frame.end(), payload.begin(), payload.end());
    const uint32_t crc = Rtcm3Parser::crc24q(frame.data(), frame.size());
    frame.push_back(static_cast<uint8_t>(crc >> 16));
    frame.push_back(static_cast<uint8_t>(crc >> 8));
    frame.push_back(static_cast<uint8_t>(crc));
    return frame;
}

std::vector<uint8_t> concat(
    std::initializer_list<std::vector<uint8_t>> frames)
{
    std::vector<uint8_t> bytes;
    for (const auto& frame : frames)
        bytes.insert(bytes.end(), frame.begin(), frame.end());
    return bytes;
}

bool notified(Notifier& notifier)
{
    std::stop_source stop;
    return notifier.waitFor(stop.get_token(), std::chrono::milliseconds(0))
        == Notifier::EWaitFor::Notified;
}

GnssConfig rtkConfig(ERtkMode mode)
{
    GnssConfig config{};
    config.rtk = RtkConfig {
        .mode = mode,
        .base = RtkBaseConfig { .mode = BaseConfig::SurveyIn { 60, 2.0 } }
    };
    return config;
}

}  // namespace


TEST(Crc24q, KnownValues)
{
    uint8_t data[] = { 0xD3, 0x00, 0x00 };
    uint32_t crc = Rtcm3Parser::crc24q(data, 3);
    EXPECT_NE(crc, 0u);
    EXPECT_EQ(crc & 0xFF000000, 0u);
}

TEST(Crc24q, Deterministic)
{
    uint8_t data[] = { 0xD3, 0x00, 0x04, 0x01, 0x02, 0x03, 0x04 };
    uint32_t crc1 = Rtcm3Parser::crc24q(data, sizeof(data));
    uint32_t crc2 = Rtcm3Parser::crc24q(data, sizeof(data));
    EXPECT_EQ(crc1, crc2);
}

TEST(Crc24q, DifferentInputsDifferentCrc)
{
    uint8_t data1[] = { 0xD3, 0x00, 0x01, 0xAA };
    uint8_t data2[] = { 0xD3, 0x00, 0x01, 0xBB };
    EXPECT_NE(Rtcm3Parser::crc24q(data1, 4), Rtcm3Parser::crc24q(data2, 4));
}


TEST(Rtcm3Parser, ParsesValidFrame)
{
    auto frame = buildValidRtcm3Frame(1005);
    Notifier correctionsNotifier;
    Rtcm3Store store { correctionsNotifier };
    Rtcm3Parser parser(store);

    std::vector<uint8_t> unfinished;
    parser.parse(frame, unfinished);

    EXPECT_TRUE(unfinished.empty());
}

TEST(Rtcm3Parser, StoresFrameInStore)
{
    auto frame = buildValidRtcm3Frame(1077);
    Notifier correctionsNotifier;
    Rtcm3Store store { correctionsNotifier };
    Rtcm3Parser parser(store);

    std::vector<uint8_t> unfinished;
    parser.parse(frame, unfinished);

    auto stored = store.getFrame(1077);
    EXPECT_FALSE(stored.empty());
}

TEST(Rtcm3Parser, RejectsCorruptedCrc)
{
    auto frame = buildValidRtcm3Frame(1005);
    frame.back() ^= 0xFF; // corrupt CRC

    Notifier correctionsNotifier;
    Rtcm3Store store { correctionsNotifier };
    Rtcm3Parser parser(store);

    std::vector<uint8_t> unfinished;
    parser.parse(frame, unfinished);

    auto stored = store.getFrame(1005);
    EXPECT_TRUE(stored.empty());
}

TEST(Rtcm3Parser, HandlesIncompleteFrame)
{
    auto frame = buildValidRtcm3Frame(1005);
    frame.resize(frame.size() / 2);

    Notifier correctionsNotifier;
    Rtcm3Store store { correctionsNotifier };
    Rtcm3Parser parser(store);

    std::vector<uint8_t> unfinished;
    parser.parse(frame, unfinished);

    EXPECT_FALSE(unfinished.empty());
}

TEST(Rtcm3Parser, ParsesMultipleFrames)
{
    auto frame1 = buildValidRtcm3Frame(1005);
    auto frame2 = buildValidRtcm3Frame(1077);

    std::vector<uint8_t> buffer;
    buffer.insert(buffer.end(), frame1.begin(), frame1.end());
    buffer.insert(buffer.end(), frame2.begin(), frame2.end());

    Notifier correctionsNotifier;
    Rtcm3Store store { correctionsNotifier };
    Rtcm3Parser parser(store);

    std::vector<uint8_t> unfinished;
    parser.parse(buffer, unfinished);

    EXPECT_FALSE(store.getFrame(1005).empty());
    EXPECT_FALSE(store.getFrame(1077).empty());
}


TEST(Rtcm3Parser, FindsFramesInsideAHeaderWithBadCrc)
{
    const auto frames =
        concat({ buildValidRtcm3Frame(1005), buildValidRtcm3Frame(1077) });
    const std::vector<uint8_t> fakeHeader { 0xD3,
        static_cast<uint8_t>(frames.size() >> 8),
        static_cast<uint8_t>(frames.size()) };
    auto buffer = concat({ fakeHeader, frames, std::vector<uint8_t>(3, 0) });

    Notifier correctionsNotifier;
    Rtcm3Store store { correctionsNotifier };
    Rtcm3Parser parser(store);

    std::vector<uint8_t> unfinished;
    parser.parse(buffer, unfinished);

    EXPECT_TRUE(unfinished.empty());
    EXPECT_FALSE(store.getFrame(1005).empty());
    EXPECT_FALSE(store.getFrame(1077).empty());
}

TEST(Rtcm3Parser, SkipsHeaderWithReservedBitsSet)
{
    const std::vector<uint8_t> fakeHeader { 0xD3, 0xFF, 0xFF };
    auto buffer = concat({ fakeHeader, buildValidRtcm3Frame(1005) });

    Notifier correctionsNotifier;
    Rtcm3Store store { correctionsNotifier };
    Rtcm3Parser parser(store);

    std::vector<uint8_t> unfinished;
    parser.parse(buffer, unfinished);

    EXPECT_TRUE(unfinished.empty());
    EXPECT_FALSE(store.getFrame(1005).empty());
}

TEST(Rtcm3Store, UpdateAndGetFrame)
{
    Notifier correctionsNotifier;
    Rtcm3Store store { correctionsNotifier };
    std::vector<uint8_t> data = { 0x01, 0x02, 0x03 };
    store.updateFrame(1005, data);

    auto result = store.getFrame(1005);
    EXPECT_EQ(result, data);
}

TEST(Rtcm3Store, GetNonExistentFrame)
{
    Notifier correctionsNotifier;
    Rtcm3Store store { correctionsNotifier };
    auto result = store.getFrame(9999);
    EXPECT_TRUE(result.empty());
}

TEST(Rtcm3Store, OverwriteExistingFrame)
{
    Notifier correctionsNotifier;
    Rtcm3Store store { correctionsNotifier };
    store.updateFrame(1005, std::vector<uint8_t>{ 0x01 });
    store.updateFrame(1005, std::vector<uint8_t>{ 0x02, 0x03 });

    auto result = store.getFrame(1005);
    EXPECT_EQ(result, (std::vector<uint8_t>{ 0x02, 0x03 }));
}

TEST(Rtcm3Bundle, EndsWithTheMsmWithoutMultipleMessageBit)
{
    Notifier correctionsNotifier;
    Rtcm3Store store { correctionsNotifier };
    Rtcm3Parser parser(store);
    std::vector<uint8_t> unfinished;
    const std::vector<std::vector<uint8_t>> epoch {
        buildValidRtcm3Frame(1005),
        msmFrame(1077, true, 1),
        msmFrame(1087, true, 1),
        buildValidRtcm3Frame(1230),
        msmFrame(1097, true, 1),
        msmFrame(1127, false, 1)
    };

    auto openEpoch =
        concat({ epoch[0], epoch[1], epoch[2], epoch[3], epoch[4] });
    parser.parse(openEpoch, unfinished);
    EXPECT_FALSE(notified(correctionsNotifier));
    EXPECT_TRUE(store.corrections().empty());

    auto closingMsm = epoch[5];
    parser.parse(closingMsm, unfinished);
    EXPECT_TRUE(notified(correctionsNotifier));
    EXPECT_EQ(store.corrections(), epoch);
}

TEST(Rtcm3Bundle, NewerEpochReplacesTheOlderOne)
{
    Notifier correctionsNotifier;
    Rtcm3Store store { correctionsNotifier };
    for (uint8_t epoch = 1; epoch <= 2; epoch++)
    {
        store.updateFrame(1077, msmFrame(1077, true, epoch));
        store.updateFrame(1087, msmFrame(1087, false, epoch));
    }

    const std::vector<std::vector<uint8_t>> newest {
        msmFrame(1077, true, 2), msmFrame(1087, false, 2)
    };
    EXPECT_EQ(store.corrections(), newest);
}

TEST(Rtcm3Bundle, LostClosingMsmClosesTheBundleOnARepeatedType)
{
    Notifier correctionsNotifier;
    Rtcm3Store store { correctionsNotifier };
    store.updateFrame(1077, msmFrame(1077, true, 1));
    store.updateFrame(1087, msmFrame(1087, true, 1));
    EXPECT_FALSE(notified(correctionsNotifier));

    store.updateFrame(1077, msmFrame(1077, true, 2));

    EXPECT_TRUE(notified(correctionsNotifier));
    const std::vector<std::vector<uint8_t>> firstEpoch {
        msmFrame(1077, true, 1), msmFrame(1087, true, 1)
    };
    EXPECT_EQ(store.corrections(), firstEpoch);

    store.updateFrame(1087, msmFrame(1087, true, 2));
    store.updateFrame(1127, msmFrame(1127, false, 2));
    const std::vector<std::vector<uint8_t>> secondEpoch {
        msmFrame(1077, true, 2), msmFrame(1087, true, 2),
        msmFrame(1127, false, 2)
    };
    EXPECT_EQ(store.corrections(), secondEpoch);
}

TEST(Rtcm3Bundle, StationMessagesJoinTheOpenBundle)
{
    Notifier correctionsNotifier;
    Rtcm3Store store { correctionsNotifier };
    store.updateFrame(1077, msmFrame(1077, false, 1));
    store.updateFrame(1005, buildValidRtcm3Frame(1005));
    store.updateFrame(1077, msmFrame(1077, false, 2));

    const std::vector<std::vector<uint8_t>> secondEpoch {
        buildValidRtcm3Frame(1005), msmFrame(1077, false, 2)
    };
    EXPECT_EQ(store.corrections(), secondEpoch);
}

TEST(RtkBase, WaitReturnsTheNextEpoch)
{
    Notifier correctionsNotifier;
    Rtcm3Store store { correctionsNotifier };
    std::stop_source hatStop;
    BlockingCalls blockingCalls;
    std::unique_ptr<IRtk> rtk(RtkFactory::create(store,
        rtkConfig(ERtkMode::Base), hatStop.get_token(), blockingCalls));
    ASSERT_NE(rtk->base(), nullptr);

    store.updateFrame(1077, msmFrame(1077, false, 1));

    const std::vector<std::vector<uint8_t>> epoch { msmFrame(1077, false, 1) };
    EXPECT_EQ(rtk->base()->waitAndGetFreshCorrections(), epoch);
}

TEST(RtkBase, WaitReturnsNulloptOnceTheHatStops)
{
    Notifier correctionsNotifier;
    Rtcm3Store store { correctionsNotifier };
    std::stop_source hatStop;
    BlockingCalls blockingCalls;
    std::unique_ptr<IRtk> rtk(RtkFactory::create(store,
        rtkConfig(ERtkMode::Base), hatStop.get_token(), blockingCalls));
    store.updateFrame(1077, msmFrame(1077, false, 1));

    hatStop.request_stop();

    EXPECT_EQ(rtk->base()->waitAndGetFreshCorrections(), std::nullopt);
}

TEST(RtkBase, WaitReturnsNulloptOnItsOwnStop)
{
    Notifier correctionsNotifier;
    Rtcm3Store store { correctionsNotifier };
    std::stop_source hatStop;
    BlockingCalls blockingCalls;
    std::unique_ptr<IRtk> rtk(RtkFactory::create(store,
        rtkConfig(ERtkMode::Base), hatStop.get_token(), blockingCalls));
    std::stop_source stop;

    stop.request_stop();

    EXPECT_EQ(rtk->base()->waitAndGetFreshCorrections(stop.get_token()),
        std::nullopt);
}

TEST(RtkBase, RoverHasNoBase)
{
    Notifier correctionsNotifier;
    Rtcm3Store store { correctionsNotifier };
    std::stop_source hatStop;
    BlockingCalls blockingCalls;
    std::unique_ptr<IRtk> rtk(RtkFactory::create(store,
        rtkConfig(ERtkMode::Rover), hatStop.get_token(), blockingCalls));

    EXPECT_EQ(rtk->base(), nullptr);
}
