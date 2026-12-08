/*
 * Jimmy Paputto 2026
 */

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <span>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>

#include "ublox/UbxForwarder.hpp"
#include "ublox/UbxFrameQueue.hpp"
#include "ublox/UbxParser.hpp"
#include "ublox/VirtualSerialPort.hpp"


using namespace JimmyPaputto;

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

bool acceptsAll(uint8_t, uint8_t)
{
    return true;
}

// A directory of its own per test, so the device links of parallel test runs
// never meet.
class TempDirectory
{
public:
    TempDirectory()
    :   path_(std::filesystem::path(testing::TempDir())
            / ("gnsshat-ubx-" + std::to_string(getpid()) + "-"
                + testing::UnitTest::GetInstance()->current_test_info()
                    ->name()))
    {
        std::filesystem::remove_all(path_);
    }

    ~TempDirectory()
    {
        std::filesystem::remove_all(path_);
    }

    std::string device() const { return (path_ / "gnss").string(); }

private:
    std::filesystem::path path_;
};

// The other end of the virtual serial port, as gpsd opens it.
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

    // Reads until `count` bytes came or nothing came for `idle`.
    std::vector<uint8_t> read(std::size_t count,
        std::chrono::milliseconds idle = std::chrono::milliseconds(500))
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
    queue.push(navPvt());

    const auto session = queue.open(&acceptsAll);
    queue.push(navEoe());
    std::vector<uint8_t> bytes;
    std::stop_source stop;
    ASSERT_TRUE(queue.waitAndTake(session, bytes, stop.get_token()));

    EXPECT_EQ(bytes, navEoe()) << "the frame pushed while closed is gone";
}

TEST(UbxFrameQueue, TakesTheAcceptedFramesInOrder)
{
    UbxFrameQueue queue;
    const auto session = queue.open(&UbxForwarder::forwards);
    for (const auto& frame : { navPvt(), monRf(), navSat(), navEoe() })
        queue.push(frame);

    std::vector<uint8_t> bytes;
    std::stop_source stop;
    ASSERT_TRUE(queue.waitAndTake(session, bytes, stop.get_token()));

    EXPECT_EQ(bytes, concat({ navPvt(), navSat(), navEoe() }));
}

TEST(UbxFrameQueue, FullQueueDropsWholeFrames)
{
    UbxFrameQueue queue;
    const auto session = queue.open(&acceptsAll);
    const auto frame = navSat();
    const std::size_t fitting = UbxFrameQueue::capacity / frame.size();
    for (std::size_t i = 0; i <= fitting; i++)
        queue.push(frame);

    std::vector<uint8_t> bytes;
    std::stop_source stop;
    ASSERT_TRUE(queue.waitAndTake(session, bytes, stop.get_token()));

    EXPECT_EQ(bytes.size(), fitting * frame.size());
}

TEST(UbxFrameQueue, ReaderOnItsWayOutCannotCloseItsSuccessor)
{
    UbxFrameQueue queue;
    const auto first = queue.open(&acceptsAll);
    const auto second = queue.open(&acceptsAll);
    queue.close(first);
    queue.push(navEoe());

    std::vector<uint8_t> bytes;
    std::stop_source stop;
    EXPECT_FALSE(queue.waitAndTake(first, bytes, stop.get_token()));
    ASSERT_TRUE(queue.waitAndTake(second, bytes, stop.get_token()));
    EXPECT_EQ(bytes, navEoe());

    queue.close(second);
    queue.push(navEoe());
    EXPECT_FALSE(queue.waitAndTake(second, bytes, stop.get_token()));
    EXPECT_TRUE(bytes.empty());
}

TEST(UbxFrameQueue, StopEndsTheWait)
{
    UbxFrameQueue queue;
    const auto session = queue.open(&acceptsAll);
    std::stop_source stop;
    std::vector<uint8_t> bytes;

    std::thread stopper([&stop] {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        stop.request_stop();
    });
    EXPECT_FALSE(queue.waitAndTake(session, bytes, stop.get_token()));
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
    EXPECT_EQ(cfgetispeed(&tty), static_cast<speed_t>(B460800));
    EXPECT_EQ(tty.c_cflag & CSIZE, static_cast<tcflag_t>(CS8));
    EXPECT_EQ(tty.c_cflag & (PARENB | CSTOPB | CRTSCTS), 0u);
    EXPECT_EQ(tty.c_lflag & (ICANON | ECHO), 0u);
}

TEST(VirtualSerialPort, NothingWrittenWithoutAReaderReachesTheNextOne)
{
    TempDirectory directory;
    VirtualSerialPort port;
    ASSERT_TRUE(port.open(directory.device()));

    EXPECT_FALSE(port.write(navPvt())) << "no one has the device open";

    Reader reader(directory.device());
    ASSERT_TRUE(reader.isOpen());
    EXPECT_TRUE(reader.read(1, std::chrono::milliseconds(100)).empty());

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

    // gpsd without -b sends configuration for the receiver it believes in.
    const auto config = ubxFrame(0x06, 0x8A, 64);
    for (int i = 0; i < 200; i++)
        ASSERT_EQ(::write(reader.fd(), config.data(), config.size()),
            static_cast<ssize_t>(config.size())) << "write " << i;

    EXPECT_TRUE(port.write(navPvt()));
    EXPECT_EQ(reader.read(navPvt().size()), navPvt())
        << "nothing echoed back";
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
    EXPECT_FALSE(std::filesystem::exists(
        std::filesystem::symlink_status(directory.device())));
}

TEST(UbxForwarder, ReaderGetsTheGpsdFramesUnchanged)
{
    TempDirectory directory;
    UbxFrameQueue queue;
    UbxForwarder forwarder(queue, directory.device());
    ASSERT_TRUE(forwarder.start());
    Reader reader(directory.device());
    ASSERT_TRUE(reader.isOpen());

    const auto pushEpoch = [&queue] {
        for (const auto& frame : { navPvt(), monRf(), navSat(), navEoe() })
            queue.push(frame);
    };

    // The forwarder opens the queue on its own thread; frames pushed before
    // that go nowhere.
    bool flowing = false;
    for (int i = 0; i < 100 && !flowing; i++)
    {
        pushEpoch();
        flowing = !reader.read(1, std::chrono::milliseconds(20)).empty();
    }
    ASSERT_TRUE(flowing);
    reader.read(SIZE_MAX, std::chrono::milliseconds(100));

    pushEpoch();
    EXPECT_EQ(reader.read(SIZE_MAX), concat({ navPvt(), navSat(), navEoe() }));

    forwarder.stop();
    forwarder.join();
    EXPECT_FALSE(forwarder.isRunning());
    EXPECT_FALSE(std::filesystem::exists(
        std::filesystem::symlink_status(directory.device())));
}
