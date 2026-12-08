/*
 * Jimmy Paputto 2026
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <new>
#include <span>
#include <stop_token>
#include <vector>

#include "common/Notifier.hpp"
#include "ublox/GnssConfig.hpp"
#include "ublox/ICommDriver.hpp"
#include "ublox/NavigationStore.hpp"
#include "ublox/Rtcm3Parser.hpp"
#include "ublox/Rtcm3Store.hpp"
#include "ublox/Run.hpp"
#include "ublox/UbloxConfigRegistry.hpp"
#include "ublox/UbxForwarder.hpp"
#include "ublox/UbxFrameQueue.hpp"
#include "ublox/UbxParser.hpp"


using namespace JimmyPaputto;

namespace
{

thread_local bool countingAllocations = false;
thread_local std::size_t allocationCount = 0;

// Counts the operator new calls made on this thread while alive. Take the
// count with stop() before asserting: gtest allocates on its own.
class AllocationCounter
{
public:
    AllocationCounter()
    {
        allocationCount = 0;
        countingAllocations = true;
    }

    ~AllocationCounter()
    {
        countingAllocations = false;
    }

    std::size_t stop()
    {
        countingAllocations = false;
        return allocationCount;
    }
};

}  // namespace

// Replaces the global allocation functions of the whole test binary, gnsshat
// included; outside an AllocationCounter they only forward to malloc.
void* operator new(std::size_t size)
{
    if (countingAllocations)
        ++allocationCount;
    if (void* p = std::malloc(size ? size : 1))
        return p;
    throw std::bad_alloc();
}

void operator delete(void* p) noexcept
{
    std::free(p);
}

void operator delete(void* p, std::size_t) noexcept
{
    std::free(p);
}

namespace
{

std::vector<uint8_t> concat(std::initializer_list<std::vector<uint8_t>> parts)
{
    std::vector<uint8_t> bytes;
    for (const auto& part : parts)
        bytes.insert(bytes.end(), part.begin(), part.end());
    return bytes;
}

std::vector<uint8_t> ubxFrame(uint8_t classId, uint8_t msgId,
    const std::vector<uint8_t>& payload)
{
    const auto length = static_cast<uint16_t>(payload.size());
    std::vector<uint8_t> frame {
        0xB5, 0x62, classId, msgId,
        static_cast<uint8_t>(length), static_cast<uint8_t>(length >> 8)
    };
    frame.insert(frame.end(), payload.begin(), payload.end());
    UbxParser::addChecksum(frame);
    return frame;
}

void putITOW(std::vector<uint8_t>& payload, uint32_t iTOW)
{
    std::memcpy(payload.data(), &iTOW, sizeof(iTOW));
}

// The UTC second tags each epoch, so a test can tell which PVT came last;
// the epoch's iTOW is that second in ms.
std::vector<uint8_t> navPvt(uint8_t second)
{
    std::vector<uint8_t> payload(92, 0);
    putITOW(payload, second * 1000u);
    payload[10] = second;
    return ubxFrame(0x01, 0x07, payload);
}

std::vector<uint8_t> navEoe(uint8_t second)
{
    std::vector<uint8_t> payload(4, 0);
    putITOW(payload, second * 1000u);
    return ubxFrame(0x01, 0x61, payload);
}

std::vector<uint8_t> navEpoch(uint8_t second)
{
    return concat({ navPvt(second), navEoe(second) });
}

std::vector<uint8_t> navHpposllh(uint8_t second, bool invalidLlh)
{
    std::vector<uint8_t> payload(36, 0);
    payload[3] = invalidLlh ? 0x01 : 0x00;
    const uint32_t iTOW = second * 1000u;
    std::memcpy(&payload[4], &iTOW, 4);
    const int32_t lon = 124567890;
    std::memcpy(&payload[8], &lon, 4);
    const int32_t lat = 419028000;
    std::memcpy(&payload[12], &lat, 4);
    const int32_t height = 150123;
    std::memcpy(&payload[16], &height, 4);
    const int32_t hMSL = 148456;
    std::memcpy(&payload[20], &hMSL, 4);
    payload[24] = static_cast<uint8_t>(-37);
    payload[25] = 42;
    payload[26] = 7;
    payload[27] = static_cast<uint8_t>(-3);
    const uint32_t hAcc = 142;
    std::memcpy(&payload[28], &hAcc, 4);
    const uint32_t vAcc = 205;
    std::memcpy(&payload[32], &vAcc, 4);
    return ubxFrame(0x01, 0x14, payload);
}

std::vector<uint8_t> navGeofence(uint8_t second)
{
    std::vector<uint8_t> payload(8, 0);
    putITOW(payload, second * 1000u);
    return ubxFrame(0x01, 0x39, payload);
}

std::vector<uint8_t> navPvtHeader(uint16_t length)
{
    return {
        0xB5, 0x62, 0x01, 0x07,
        static_cast<uint8_t>(length), static_cast<uint8_t>(length >> 8)
    };
}

std::vector<uint8_t> navDop(uint8_t second = 0)
{
    std::vector<uint8_t> payload(18, 0);
    putITOW(payload, second * 1000u);
    return ubxFrame(0x01, 0x04, payload);
}

std::vector<uint8_t> navSat(uint8_t numSvs, uint8_t second = 0)
{
    std::vector<uint8_t> payload(8 + 12 * numSvs, 0);
    putITOW(payload, second * 1000u);
    payload[5] = numSvs;
    for (uint8_t i = 0; i < numSvs; i++)
        payload[8 + 12 * i + 1] = i + 1;  // svId
    return ubxFrame(0x01, 0x35, payload);
}

std::vector<uint8_t> monRf(uint8_t numberOfRfBlocks)
{
    std::vector<uint8_t> payload(4 + 24 * numberOfRfBlocks, 0);
    payload[1] = numberOfRfBlocks;
    return ubxFrame(0x0A, 0x38, payload);
}

std::vector<uint8_t> monSpan(uint8_t numberOfRfBlocks)
{
    std::vector<uint8_t> payload(4 + 272 * numberOfRfBlocks, 0);
    payload[1] = numberOfRfBlocks;
    return ubxFrame(0x0A, 0x31, payload);
}

std::vector<uint8_t> navEpochBurst(uint8_t firstSecond, uint8_t count)
{
    std::vector<uint8_t> bytes;
    for (uint8_t i = 0; i < count; i++)
    {
        const auto frames = navEpoch(firstSecond + i);
        bytes.insert(bytes.end(), frames.begin(), frames.end());
    }
    return bytes;
}

std::vector<uint8_t> rtcm3Frame(uint16_t msgId, uint16_t dataLength)
{
    std::vector<uint8_t> frame {
        0xD3,
        static_cast<uint8_t>((dataLength >> 8) & 0x03),
        static_cast<uint8_t>(dataLength),
        static_cast<uint8_t>(msgId >> 4),
        static_cast<uint8_t>((msgId << 4) & 0xF0)
    };
    frame.resize(3 + dataLength, 0x55);
    const uint32_t crc = Rtcm3Parser::crc24q(frame.data(), frame.size());
    frame.push_back(static_cast<uint8_t>(crc >> 16));
    frame.push_back(static_cast<uint8_t>(crc >> 8));
    frame.push_back(static_cast<uint8_t>(crc));
    return frame;
}

// Behaves like the module on SPI: hands out the queued bytes, then 0xFF
// idle padding once its output buffer is drained.
class FakeSpiDriver final : public ICommDriver
{
public:
    FakeSpiDriver()
    {
        queue_.reserve(64 * 1024);
    }

    void queue(std::span<const uint8_t> bytes)
    {
        queue_.insert(queue_.end(), bytes.begin(), bytes.end());
    }

    void transmitReceive(std::span<const uint8_t>,
        std::vector<uint8_t>&) override
    {
    }

    void getRxBuff(uint8_t* rxBuff, const uint32_t size) override
    {
        const auto count = std::min<std::size_t>(size, queue_.size() - read_);
        std::memcpy(rxBuff, queue_.data() + read_, count);
        std::memset(rxBuff + count, 0xFF, size - count);
        read_ += count;
        if (read_ == queue_.size())
        {
            queue_.clear();
            read_ = 0;
        }
    }

private:
    std::vector<uint8_t> queue_;
    std::size_t read_ = 0;
};

// What GnssHat::start() wires around an M9NRun, without the hardware.
struct M9NHarness
{
    GnssConfig config{};
    UbloxConfigRegistry configRegistry{config};
    NavigationStore navigationStore;
    Notifier timeMarkNotifier;
    Notifier txReadyNotifier;
    Notifier navigationNotifier;
    UbxFrameQueue rawFrames;
    UbxParser parser{configRegistry, navigationStore, timeMarkNotifier,
        rawFrames};
    FakeSpiDriver driver;
    M9NRun run{driver, parser, txReadyNotifier, navigationNotifier};
    std::stop_source stop;

    // One TX-READY wakeup carrying `burst`, then `extraPasses` more passes
    // for a burst that overruns the receive buffer. Returns the allocations
    // the run loop made.
    std::size_t receive(std::span<const uint8_t> burst, int extraPasses = 0)
    {
        driver.queue(burst);
        txReadyNotifier.notify();
        const auto token = stop.get_token();

        AllocationCounter counter;
        run.execute(token);
        for (int pass = 0; pass < extraPasses; pass++)
            run.execute(token);
        return counter.stop();
    }

    // Consumes the notification, as a waiting reader would.
    bool notified()
    {
        return navigationNotifier.waitFor(stop.get_token(),
            std::chrono::milliseconds(0)) == Notifier::EWaitFor::Notified;
    }
};

struct F9PParserHarness
{
    GnssConfig config{};
    UbloxConfigRegistry configRegistry{config};
    NavigationStore navigationStore;
    Notifier timeMarkNotifier;
    UbxFrameQueue rawFrames;
    UbxParser parser{configRegistry, navigationStore, timeMarkNotifier,
        rawFrames};
};

}  // namespace


// Every buffer is ready before the first epoch, so not even the first
// message of each type allocates.
TEST(RunAllocations, M9NDoesNotAllocateFromTheFirstEpoch)
{
    M9NHarness hat;
    const auto nav = concat({ navPvt(1), navDop(), navSat(40, 1), navEoe(1) });
    const auto mon = concat({ monRf(1), monSpan(1) });

    std::size_t allocations = 0;
    for (int epoch = 0; epoch < 20; epoch++)
    {
        allocations += hat.receive(nav);
        allocations += hat.receive(mon);
    }

    EXPECT_EQ(allocations, 0u);
    const auto navigation = hat.navigationStore.navigation();
    EXPECT_EQ(navigation.satellites.size(), 40u);
    EXPECT_EQ(navigation.rfBlocks.size(), 1u);
    EXPECT_EQ(navigation.rfBlocksSpectrumData.size(), 1u);
}

// With gpsd forwarding on, the receive thread also copies gpsd's frames into
// a queue reserved up front.
TEST(RunAllocations, M9NHandsGpsdItsFramesWithoutAllocating)
{
    M9NHarness hat;
    const auto session = hat.rawFrames.open(&UbxForwarder::forwards);
    std::vector<uint8_t> forwarded;
    std::stop_source stop;

    std::size_t allocations = 0;
    for (uint8_t second = 1; second <= 20; second++)
    {
        allocations += hat.receive(concat({ navPvt(second), navDop(second),
            navSat(40, second), navGeofence(second), navEoe(second) }));
        allocations += hat.receive(concat({ monRf(1), monSpan(1) }));
        ASSERT_TRUE(hat.rawFrames.waitAndTake(session, forwarded,
            stop.get_token()));
    }

    EXPECT_EQ(allocations, 0u);
    EXPECT_EQ(forwarded, concat({ navPvt(20), navDop(20), navSat(40, 20),
        navEoe(20) }));
}

TEST(RunAllocations, M9NMoreSatellitesThanEverDoesNotAllocate)
{
    M9NHarness hat;
    hat.receive(concat({ navPvt(1), navSat(4), navEoe(1) }));

    // 90 satellites make a NAV-SAT frame longer than one 1 KB SPI read.
    const auto crowdedSky = concat({ navPvt(2), navSat(90), navEoe(2) });
    const auto allocations = hat.receive(crowdedSky);

    EXPECT_EQ(allocations, 0u);
    EXPECT_EQ(hat.navigationStore.navigation().satellites.size(), 90u);
}

TEST(RunAllocations, M9NFrameCutByFullBufferIsCarriedOver)
{
    M9NHarness hat;

    // 82 epochs of 112 bytes overrun the 8 KB receive buffer: the first pass
    // stops with the last frame cut off, the second one completes it.
    const auto warmUp = navEpochBurst(1, 82);
    ASSERT_GT(warmUp.size(), 8192u);
    hat.receive(warmUp, 1);

    const auto allocations = hat.receive(navEpochBurst(101, 82), 1);

    EXPECT_EQ(allocations, 0u);
    EXPECT_EQ(hat.navigationStore.navigation().pvt.utc.ss, 182);
}

// F10TRun parses whatever the UART has delivered, so frames are routinely
// cut between reads, headers included.
TEST(RunAllocations, ParserCarriesFramesAcrossReadsWithoutAllocating)
{
    GnssConfig config{};
    UbloxConfigRegistry configRegistry(config);
    NavigationStore navigationStore;
    Notifier timeMarkNotifier;
    UbxFrameQueue rawFrames;
    UbxParser parser(configRegistry, navigationStore, timeMarkNotifier,
        rawFrames);
    std::vector<uint8_t> buffer(8192);

    const auto feed = [&](const std::vector<uint8_t>& stream) {
        constexpr std::size_t readSize = 37;
        std::size_t offset = 0;
        for (std::size_t pos = 0; pos < stream.size(); pos += readSize)
        {
            const auto count = std::min(readSize, stream.size() - pos);
            std::memcpy(buffer.data() + offset, stream.data() + pos, count);
            offset = UbxParser::moveUnfinishedToFront(
                parser.parse({ buffer.data(), offset + count }), buffer
            );
        }
        return offset;
    };

    feed(concat({ navPvt(1), navDop(1), navSat(30, 1), navHpposllh(1, false),
        navEoe(1), monRf(2), monSpan(2) }));

    const auto stream = concat({ navPvt(2), navDop(2), navSat(31, 2),
        navHpposllh(2, false), navEoe(2), monRf(2), monSpan(2) });
    AllocationCounter counter;
    const auto leftover = feed(stream);
    const auto allocations = counter.stop();

    EXPECT_EQ(allocations, 0u);
    EXPECT_EQ(leftover, 0u);
    const auto navigation = navigationStore.navigation();
    EXPECT_EQ(navigation.pvt.utc.ss, 2);
    EXPECT_EQ(navigation.satellites.size(), 31u);
    EXPECT_EQ(navigation.rfBlocksSpectrumData.size(), 2u);
}

// As F9PRun::executeUartBase: UART reads into a 2 KB buffer, with frames of
// the same type growing between epochs as more satellites come into view.
TEST(RunAllocations, Rtcm3BaseStoresGrowingFramesInPlace)
{
    Notifier correctionsNotifier;
    Rtcm3Store store { correctionsNotifier };
    Rtcm3Parser parser(store);
    std::vector<uint8_t> unfinished;
    unfinished.reserve(Rtcm3Store::maxFrameSize);
    std::vector<uint8_t> buffer(2048);

    const auto feed = [&](const std::vector<uint8_t>& stream) {
        constexpr std::size_t readSize = 300;
        std::size_t offset = 0;
        for (std::size_t pos = 0; pos < stream.size(); pos += readSize)
        {
            const auto count = std::min(readSize, stream.size() - pos);
            std::memcpy(buffer.data() + offset, stream.data() + pos, count);
            parser.parse({ buffer.data(), offset + count }, unfinished);
            offset = unfinished.size();
            std::copy(unfinished.begin(), unfinished.end(), buffer.begin());
            unfinished.clear();
        }
    };
    const auto epoch = [](uint16_t extraLength) {
        return concat({
            rtcm3Frame(1005, 19),
            rtcm3Frame(1077, 200 + extraLength),
            rtcm3Frame(1087, 150 + extraLength)
        });
    };

    feed(epoch(0));

    const auto grownEpoch = epoch(800);
    AllocationCounter counter;
    feed(grownEpoch);
    const auto allocations = counter.stop();

    EXPECT_EQ(allocations, 0u);
    EXPECT_EQ(store.getFrame(1077), rtcm3Frame(1077, 1000));
    EXPECT_EQ(store.getFrame(1087), rtcm3Frame(1087, 950));
}

TEST(RunAllocations, Rtcm3RoverTakesBatchesWithoutCopying)
{
    Notifier correctionsNotifier;
    Rtcm3Store store { correctionsNotifier };
    std::stop_source stop;
    std::vector<std::vector<uint8_t>> frames;

    for (uint16_t extraLength : { 0, 100 })
    {
        const std::vector<std::vector<uint8_t>> corrections {
            rtcm3Frame(1005, 19), rtcm3Frame(1077, 300 + extraLength)
        };
        store.updateFramesAndNotify(corrections);

        AllocationCounter counter;
        const bool received = store.waitForFrames(stop.get_token(), frames);
        const auto allocations = counter.stop();

        EXPECT_TRUE(received);
        EXPECT_EQ(allocations, 0u);
        EXPECT_EQ(frames, corrections);
    }

    stop.request_stop();
    EXPECT_FALSE(store.waitForFrames(stop.get_token(), frames));
    EXPECT_TRUE(frames.empty());
}

TEST(RunResync, ParserSkipsHeaderWithImpossibleLength)
{
    M9NHarness hat;
    const uint16_t tooLong = UbxParser::maxFrameSize - 8 + 1;

    const auto unfinished =
        hat.parser.parse(concat({ navPvtHeader(tooLong), navEpoch(7) }));

    EXPECT_TRUE(unfinished.empty());
    EXPECT_EQ(hat.navigationStore.navigation().pvt.utc.ss, 7);
}

TEST(RunResync, ParserFindsFramesInsideAHeaderWithBadChecksum)
{
    M9NHarness hat;
    const auto epoch = navEpoch(7);
    const auto bytes = concat({
        navPvtHeader(static_cast<uint16_t>(epoch.size())),
        epoch,
        std::vector<uint8_t>(2, 0)
    });

    const auto unfinished = hat.parser.parse(bytes);

    EXPECT_TRUE(unfinished.empty());
    EXPECT_EQ(hat.navigationStore.navigation().pvt.utc.ss, 7);
}

TEST(RunResync, ParserKeepsLongestFrameAsUnfinished)
{
    M9NHarness hat;
    const uint16_t longest = UbxParser::maxFrameSize - 8;
    const auto bytes =
        concat({ navEpoch(7), navPvtHeader(longest), navEpoch(8) });

    const auto unfinished = hat.parser.parse(bytes);

    EXPECT_EQ(unfinished.size(), bytes.size() - navEpoch(7).size());
    EXPECT_EQ(hat.navigationStore.navigation().pvt.utc.ss, 7);
}

TEST(RunResync, M9NKeepsNavigatingAfterHeaderWithImpossibleLength)
{
    M9NHarness hat;
    hat.receive(navEpoch(1));

    hat.receive(navPvtHeader(0xFFFF));
    for (uint8_t second = 2; second <= 61; second++)
        hat.receive(navEpoch(second));

    EXPECT_EQ(hat.navigationStore.navigation().pvt.utc.ss, 61);
}

TEST(RunResync, ParserCarriesFramesCutAtAnyByte)
{
    const auto streamSize = navDop().size() + navEpoch(0).size();

    for (uint8_t cut = 1; cut < streamSize; cut++)
    {
        const auto stream = concat({ navDop(), navEpoch(cut) });
        M9NHarness hat;
        std::vector<uint8_t> buffer(stream.size());
        std::memcpy(buffer.data(), stream.data(), cut);
        const auto offset = UbxParser::moveUnfinishedToFront(
            hat.parser.parse({ buffer.data(), cut }), buffer
        );
        const auto rest = stream.size() - cut;
        std::memcpy(buffer.data() + offset, stream.data() + cut, rest);

        const auto unfinished = hat.parser.parse({ buffer.data(), offset + rest });

        EXPECT_TRUE(unfinished.empty()) << "cut after byte " << int(cut);
        EXPECT_EQ(hat.navigationStore.navigation().pvt.utc.ss, cut)
            << "cut after byte " << int(cut);
    }
}

TEST(NavigationStore, IsZeroBeforeTheFirstMessage)
{
    alignas(NavigationStore) unsigned char storage[sizeof(NavigationStore)];
    std::memset(storage, 0xAA, sizeof(storage));
    auto* store = new (storage) NavigationStore;

    const auto navigation = store->navigation();
    EXPECT_EQ(navigation.pvt.utc.ss, 0);
    EXPECT_EQ(navigation.pvt.latitude, 0.0);
    EXPECT_EQ(navigation.pvt.satellitesUsedInFix, 0);
    EXPECT_EQ(navigation.dop.geometric, 0.0f);
    EXPECT_EQ(navigation.geofencing.cfg.confidenceLevel, 0);
    EXPECT_EQ(navigation.pvt.lastCorrectionAge, ECorrectionAge::NotAvailable);

    store->~NavigationStore();
}

// The module ends each epoch with NAV-EOE, after all its NAV messages.
TEST(NavigationEpoch, NotifiesOnEndOfEpochNotOnPvt)
{
    M9NHarness hat;

    hat.receive(concat({ navPvt(1), navDop(), navSat(10, 1) }));
    EXPECT_FALSE(hat.notified());

    hat.receive(navEoe(1));
    EXPECT_TRUE(hat.notified());
}

// At 10 Hz the module sometimes pauses after NAV-PVT for longer than one SPI
// batch read, so the epoch arrives in two passes. The notification has to
// wait for the second one, or NAV-SAT and NAV-GEOFENCE are a whole epoch old.
TEST(NavigationEpoch, EpochSplitBetweenReadsIsReportedWhole)
{
    M9NHarness hat;
    hat.receive(concat({
        navPvt(1), navDop(), navSat(10, 1), navGeofence(1), navEoe(1) }));
    ASSERT_TRUE(hat.notified());

    hat.receive(concat({ navPvt(2), navDop() }));
    EXPECT_FALSE(hat.notified());
    hat.receive(concat({ navSat(12, 2), navGeofence(2), navEoe(2) }));
    ASSERT_TRUE(hat.notified());

    const auto navigation = hat.navigationStore.navigation();
    EXPECT_EQ(navigation.pvt.iTOW, 2000u);
    EXPECT_EQ(navigation.satellites.size(), 12u);
    EXPECT_EQ(navigation.geofencing.nav.iTOW, 2000u);
}

// A lost NAV-PVT leaves the previous one in the store; reporting the epoch
// would hand that one out a second time.
TEST(NavigationEpoch, EndOfEpochWithoutItsPvtIsNotReported)
{
    M9NHarness hat;
    hat.receive(concat({ navPvt(1), navSat(10, 1), navEoe(1) }));
    ASSERT_TRUE(hat.notified());

    hat.receive(concat({ navDop(), navSat(10, 2), navEoe(2) }));

    EXPECT_FALSE(hat.notified());
    EXPECT_EQ(hat.navigationStore.navigation().pvt.iTOW, 1000u);
}

// The first read after start can begin mid-epoch, past its NAV-PVT.
TEST(NavigationEpoch, FirstEpochWithoutPvtIsNotReported)
{
    M9NHarness hat;

    hat.receive(concat({ navSat(10, 1), navEoe(1) }));

    EXPECT_FALSE(hat.notified());
}

TEST(NavigationEpoch, NextEpochWithoutItsEndIsNotVisible)
{
    M9NHarness hat;
    hat.receive(concat({ navPvt(1), navDop(1), navSat(10, 1), navEoe(1) }));

    hat.receive(concat({ navPvt(2), navDop(2), navSat(12, 2) }));

    const auto navigation = hat.navigationStore.navigation();
    EXPECT_EQ(navigation.pvt.iTOW, 1000u);
    EXPECT_EQ(navigation.dop.iTOW, 1000u);
    EXPECT_EQ(navigation.satellites.size(), 10u);
}

TEST(NavigationEpoch, MonitorMessagesAppearWithTheNextEpoch)
{
    M9NHarness hat;
    hat.receive(concat({ navEpoch(1), monRf(1), monSpan(1) }));
    EXPECT_TRUE(hat.navigationStore.navigation().rfBlocks.empty());
    EXPECT_TRUE(hat.navigationStore.navigation().rfBlocksSpectrumData.empty());

    hat.receive(navEpoch(2));

    EXPECT_EQ(hat.navigationStore.navigation().rfBlocks.size(), 1u);
    EXPECT_EQ(hat.navigationStore.navigation().rfBlocksSpectrumData.size(), 1u);
}

TEST(NavigationEpoch, GeofencingConfigIsVisibleBeforeTheFirstEpoch)
{
    M9NHarness hat;
    Geofencing::Cfg cfg{};
    cfg.confidenceLevel = 3;
    cfg.geofences = { Geofence { .lat = 52.0f, .lon = 21.0f, .radius = 50.0f } };

    hat.navigationStore.geofencingCfg(cfg);
    EXPECT_EQ(hat.navigationStore.navigation().geofencing.cfg.confidenceLevel, 3);

    hat.receive(navEpoch(1));
    const auto navigation = hat.navigationStore.navigation();
    EXPECT_EQ(navigation.geofencing.cfg.confidenceLevel, 3);
    EXPECT_EQ(navigation.geofencing.cfg.geofences.size(), 1u);
}

TEST(NavigationEpoch, HighPrecisionPositionReplacesThePvtPosition)
{
    F9PParserHarness hat;

    hat.parser.parse(concat({ navPvt(1), navHpposllh(1, false), navEoe(1) }));

    const auto pvt = hat.navigationStore.navigation().pvt;
    EXPECT_NEAR(pvt.longitude, 12.456788963, 1e-12);
    EXPECT_NEAR(pvt.latitude, 41.902800042, 1e-12);
    EXPECT_NEAR(pvt.altitude, 150.1237, 1e-9);
    EXPECT_NEAR(pvt.altitudeMSL, 148.4557, 1e-9);
    EXPECT_FLOAT_EQ(pvt.horizontalAccuracy, 0.0142f);
    EXPECT_FLOAT_EQ(pvt.verticalAccuracy, 0.0205f);
}

TEST(NavigationEpoch, HighPrecisionPositionOfAnotherEpochIsIgnored)
{
    F9PParserHarness hat;

    hat.parser.parse(concat({ navHpposllh(1, false), navPvt(2), navEoe(2) }));

    const auto pvt = hat.navigationStore.navigation().pvt;
    EXPECT_EQ(pvt.iTOW, 2000u);
    EXPECT_EQ(pvt.latitude, 0.0);
    EXPECT_EQ(pvt.altitude, 0.0);
    EXPECT_EQ(pvt.horizontalAccuracy, 0.0f);
}

TEST(NavigationEpoch, InvalidHighPrecisionPositionIsIgnored)
{
    F9PParserHarness hat;

    hat.parser.parse(concat({ navPvt(1), navHpposllh(1, true), navEoe(1) }));

    const auto pvt = hat.navigationStore.navigation().pvt;
    EXPECT_EQ(pvt.latitude, 0.0);
    EXPECT_EQ(pvt.altitudeMSL, 0.0);
    EXPECT_EQ(pvt.verticalAccuracy, 0.0f);
}

TEST(NavigationEpoch, MonitorMessagesDoNotNotify)
{
    M9NHarness hat;
    hat.receive(concat({ navPvt(1), navEoe(1) }));
    ASSERT_TRUE(hat.notified());

    hat.receive(concat({ monRf(1), monSpan(1) }));

    EXPECT_FALSE(hat.notified());
}
