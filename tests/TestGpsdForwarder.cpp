/*
 * Jimmy Paputto 2026
 */

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>

#include "common/Notifier.hpp"
#include "gpsd/NmeaForwarder.hpp"
#include "gpsd/UbxForwarder.hpp"
#include "gpsd/UbxFrameQueue.hpp"
#include "gpsd/VirtualSerialPort.hpp"
#include "ublox/NavigationStore.hpp"
#include "ublox/UbxParser.hpp"


using namespace JimmyPaputto;
using namespace std::chrono_literals;

namespace
{

std::vector<uint8_t> ubxFrame(uint8_t msgClass, uint8_t msgId,
    std::size_t payloadSize)
{
    std::vector<uint8_t> frame {
        0xB5, 0x62, msgClass, msgId,
        static_cast<uint8_t>(payloadSize),
        static_cast<uint8_t>(payloadSize >> 8)
    };
    for (std::size_t i = 0; i < payloadSize; i++)
        frame.push_back(static_cast<uint8_t>(i));
    UbxParser::addChecksum(frame);
    return frame;
}

std::vector<uint8_t> navPvt() { return ubxFrame(0x01, 0x07, 92); }
std::vector<uint8_t> navEoe() { return ubxFrame(0x01, 0x61, 4); }
std::vector<uint8_t> navSat() { return ubxFrame(0x01, 0x35, 8 + 12 * 30); }
std::vector<uint8_t> monRf() { return ubxFrame(0x0A, 0x38, 4 + 24 * 2); }

std::vector<uint8_t> concat(std::initializer_list<std::vector<uint8_t>> parts)
{
    std::vector<uint8_t> bytes;
    for (const auto& part : parts)
        bytes.insert(bytes.end(), part.begin(), part.end());
    return bytes;
}

void pushEpoch(UbxFrameQueue& queue)
{
    for (const auto& frame : { navPvt(), monRf(), navSat(), navEoe() })
        queue.push(frame);
}

bool acceptsAll(uint8_t, uint8_t)
{
    return true;
}

class TempDirectory
{
public:
    TempDirectory()
    :   path_(std::filesystem::path(testing::TempDir())
            / ("gnsshat-gpsd-" + std::to_string(getpid()) + "-"
                + testing::UnitTest::GetInstance()->current_test_info()
                    ->name()))
    {
        std::filesystem::remove_all(path_);
    }

    ~TempDirectory()
    {
        std::filesystem::remove_all(path_);
    }

    std::string device(const std::string& name = "gnss") const
    {
        return (path_ / name).string();
    }

private:
    std::filesystem::path path_;
};

bool linkExists(const std::string& path)
{
    return std::filesystem::exists(std::filesystem::symlink_status(path));
}

class Reader
{
public:
    explicit Reader(const std::string& path)
    :   fd_(::open(path.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK))
    {
    }

    ~Reader()
    {
        if (fd_ >= 0)
            ::close(fd_);
    }

    bool isOpen() const { return fd_ >= 0; }
    int fd() const { return fd_; }

    std::vector<uint8_t> read(std::size_t count = SIZE_MAX,
        std::chrono::milliseconds idle = 500ms)
    {
        std::vector<uint8_t> bytes;
        uint8_t buffer[1024];
        while (bytes.size() < count)
        {
            struct pollfd pfd { .fd = fd_, .events = POLLIN, .revents = 0 };
            if (poll(&pfd, 1, static_cast<int>(idle.count())) <= 0)
                break;
            const ssize_t n = ::read(fd_, buffer, sizeof(buffer));
            if (n <= 0)
                break;
            bytes.insert(bytes.end(), buffer, buffer + n);
        }
        return bytes;
    }

    std::string readText(std::chrono::milliseconds idle = 500ms)
    {
        const auto bytes = read(SIZE_MAX, idle);
        return std::string(bytes.begin(), bytes.end());
    }

private:
    int fd_;
};

}  // namespace


TEST(UbxForwarder, ForwardsWhatGpsdDecodesFromTheHats)
{
    EXPECT_TRUE(UbxForwarder::forwards(0x01, 0x07));   // NAV-PVT
    EXPECT_TRUE(UbxForwarder::forwards(0x01, 0x61));   // NAV-EOE
    EXPECT_TRUE(UbxForwarder::forwards(0x01, 0x35));   // NAV-SAT
    EXPECT_TRUE(UbxForwarder::forwards(0x01, 0x04));   // NAV-DOP
    EXPECT_TRUE(UbxForwarder::forwards(0x01, 0x14));   // NAV-HPPOSLLH

    EXPECT_FALSE(UbxForwarder::forwards(0x01, 0x39));  // NAV-GEOFENCE
    EXPECT_FALSE(UbxForwarder::forwards(0x0A, 0x38));  // MON-RF
    EXPECT_FALSE(UbxForwarder::forwards(0x0A, 0x31));  // MON-SPAN
    EXPECT_FALSE(UbxForwarder::forwards(0x0A, 0x39));  // MON-SYS
    EXPECT_FALSE(UbxForwarder::forwards(0x0A, 0x04));  // MON-VER
    EXPECT_FALSE(UbxForwarder::forwards(0x0D, 0x03));  // TIM-TM2
    EXPECT_FALSE(UbxForwarder::forwards(0x05, 0x01));  // ACK-ACK
    EXPECT_FALSE(UbxForwarder::forwards(0x06, 0x8B));  // CFG-VALGET
}

TEST(UbxFrameQueue, ClosedQueueTakesNothing)
{
    UbxFrameQueue queue;
    EXPECT_FALSE(queue.isOpen());
    queue.push(navPvt());

    queue.open(&acceptsAll);
    EXPECT_TRUE(queue.isOpen());
    queue.push(navEoe());
    std::vector<uint8_t> bytes;
    std::stop_source stop;
    ASSERT_TRUE(queue.waitAndTake(bytes, stop.get_token()));

    EXPECT_EQ(bytes, navEoe());
}

TEST(UbxFrameQueue, TakesTheAcceptedFramesInOrder)
{
    UbxFrameQueue queue;
    queue.open(&UbxForwarder::forwards);
    pushEpoch(queue);

    std::vector<uint8_t> bytes;
    std::stop_source stop;
    ASSERT_TRUE(queue.waitAndTake(bytes, stop.get_token()));

    EXPECT_EQ(bytes, concat({ navPvt(), navSat(), navEoe() }));
}

TEST(UbxFrameQueue, FullQueueDropsWholeFrames)
{
    UbxFrameQueue queue;
    queue.open(&acceptsAll);
    const auto frame = navSat();
    const std::size_t fitting = UbxFrameQueue::capacity / frame.size();
    for (std::size_t i = 0; i <= fitting; i++)
        queue.push(frame);

    std::vector<uint8_t> bytes;
    std::stop_source stop;
    ASSERT_TRUE(queue.waitAndTake(bytes, stop.get_token()));

    EXPECT_EQ(bytes.size(), fitting * frame.size());
}

TEST(UbxFrameQueue, CloseEndsTheWaitAndDropsTheFrames)
{
    UbxFrameQueue queue;
    queue.open(&acceptsAll);
    std::stop_source stop;
    std::vector<uint8_t> bytes;

    std::thread closer([&queue] {
        std::this_thread::sleep_for(50ms);
        queue.close();
    });
    EXPECT_FALSE(queue.waitAndTake(bytes, stop.get_token()));
    closer.join();

    queue.push(navEoe());
    queue.open(&acceptsAll);
    queue.push(navPvt());
    ASSERT_TRUE(queue.waitAndTake(bytes, stop.get_token()));
    EXPECT_EQ(bytes, navPvt());
}

TEST(UbxFrameQueue, StopEndsTheWait)
{
    UbxFrameQueue queue;
    queue.open(&acceptsAll);
    std::stop_source stop;
    std::vector<uint8_t> bytes;

    std::thread stopper([&stop] {
        std::this_thread::sleep_for(50ms);
        stop.request_stop();
    });
    EXPECT_FALSE(queue.waitAndTake(bytes, stop.get_token()));
    stopper.join();
}

TEST(VirtualSerialPort, IsRaw8N1AtItsLabelSpeed)
{
    TempDirectory directory;
    VirtualSerialPort port;
    ASSERT_TRUE(port.open(directory.device()));
    Reader reader(directory.device());
    ASSERT_TRUE(reader.isOpen());

    struct termios tty;
    ASSERT_EQ(tcgetattr(reader.fd(), &tty), 0);
    EXPECT_EQ(cfgetispeed(&tty), static_cast<speed_t>(B921600));
    EXPECT_EQ(tty.c_cflag & CSIZE, static_cast<tcflag_t>(CS8));
    EXPECT_EQ(tty.c_cflag & (PARENB | CSTOPB | CRTSCTS), 0u);
    EXPECT_EQ(tty.c_lflag & (ICANON | ECHO), 0u);
}

TEST(VirtualSerialPort, NothingWrittenWithoutAReaderReachesTheNextOne)
{
    TempDirectory directory;
    VirtualSerialPort port;
    ASSERT_TRUE(port.open(directory.device()));

    EXPECT_FALSE(port.write(navPvt()));

    Reader reader(directory.device());
    ASSERT_TRUE(reader.isOpen());
    EXPECT_TRUE(reader.read(1, 100ms).empty());

    EXPECT_TRUE(port.write(navEoe()));
    EXPECT_EQ(reader.read(navEoe().size()), navEoe());
}

TEST(VirtualSerialPort, WhatTheReaderWritesGoesNowhere)
{
    TempDirectory directory;
    VirtualSerialPort port;
    ASSERT_TRUE(port.open(directory.device()));
    Reader reader(directory.device());
    ASSERT_TRUE(reader.isOpen());

    const auto config = ubxFrame(0x06, 0x8A, 64);
    for (int i = 0; i < 200; i++)
        ASSERT_EQ(::write(reader.fd(), config.data(), config.size()),
            static_cast<ssize_t>(config.size())) << "write " << i;

    EXPECT_TRUE(port.write(navPvt()));
    EXPECT_EQ(reader.read(navPvt().size()), navPvt());
}

TEST(VirtualSerialPort, UnlinkLeavesAPathTakenOverAlone)
{
    TempDirectory directory;
    VirtualSerialPort older;
    ASSERT_TRUE(older.open(directory.device()));
    VirtualSerialPort newer;
    ASSERT_TRUE(newer.open(directory.device()));

    older.unlink();
    EXPECT_TRUE(std::filesystem::is_symlink(directory.device()));

    newer.unlink();
    EXPECT_FALSE(linkExists(directory.device()));
}

TEST(UbxForwarder, ReaderGetsTheGpsdFramesUnchanged)
{
    TempDirectory directory;
    UbxFrameQueue queue;
    UbxForwarder forwarder(queue, directory.device());
    ASSERT_TRUE(forwarder.start());
    EXPECT_TRUE(queue.isOpen());
    Reader reader(directory.device());
    ASSERT_TRUE(reader.isOpen());

    pushEpoch(queue);
    EXPECT_EQ(reader.read(), concat({ navPvt(), navSat(), navEoe() }));

    forwarder.stop();
    forwarder.join();
    EXPECT_FALSE(queue.isOpen());
    EXPECT_FALSE(forwarder.isRunning());
    EXPECT_FALSE(linkExists(directory.device()));
}

TEST(UbxForwarder, StoppedForwarderLeftBehindKeepsItsSuccessorsQueueOpen)
{
    TempDirectory directory;
    UbxFrameQueue queue;
    std::optional<UbxForwarder> stopped;
    stopped.emplace(queue, directory.device("old"));
    ASSERT_TRUE(stopped->start());
    stopped->stop();

    UbxForwarder current(queue, directory.device());
    ASSERT_TRUE(current.start());
    stopped.reset();
    ASSERT_TRUE(queue.isOpen());

    Reader reader(directory.device());
    ASSERT_TRUE(reader.isOpen());
    pushEpoch(queue);
    EXPECT_EQ(reader.read(), concat({ navPvt(), navSat(), navEoe() }));
}

TEST(NmeaForwarder, EveryEpochGoesOut)
{
    TempDirectory directory;
    NavigationStore navigationStore;
    Notifier navigationNotifier;
    NmeaForwarder forwarder(navigationStore, navigationNotifier,
        directory.device("gnss-nmea"));
    ASSERT_TRUE(forwarder.start());
    Reader reader(directory.device("gnss-nmea"));
    ASSERT_TRUE(reader.isOpen());

    PositionVelocityTime pvt{};
    pvt.utc = { .hh = 12, .mm = 0, .ss = 4, .nano = 0, .valid = true,
        .fullyResolved = true, .confirmed = true, .accuracy = 20 };
    pvt.date = { .day = 2, .month = 12, .year = 2026, .valid = true,
        .confirmed = true };

    const std::pair<int32_t, std::string> epochs[] {
        { 0, "$GNRMC,120004.00," },
        { 100'000'000, "$GNRMC,120004.10," },
        { 200'000'000, "$GNRMC,120004.20," }
    };
    for (const auto& [nano, rmc] : epochs)
    {
        pvt.utc.nano = nano;
        pvt.iTOW = 4000 + nano / 1'000'000;
        navigationStore.pvt(pvt);
        navigationStore.commitEpoch();
        navigationNotifier.notify();

        EXPECT_NE(reader.readText(200ms).find(rmc), std::string::npos) << rmc;
    }
}
