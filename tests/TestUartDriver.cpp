#include <gtest/gtest.h>

#include <poll.h>
#include <pty.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <thread>
#include <vector>

#include "ublox/UartDriver.hpp"
#include "ublox/UsbDriver.hpp"


using namespace JimmyPaputto;

namespace
{

void readSlowly(const int fd, const size_t expected,
    std::vector<uint8_t>& received)
{
    constexpr size_t chunkSize = 4096;
    constexpr int silenceLimitMs = 2000;
    std::vector<uint8_t> chunk(chunkSize);
    while (received.size() < expected)
    {
        struct pollfd pollFd { .fd = fd, .events = POLLIN, .revents = 0 };
        if (poll(&pollFd, 1, silenceLimitMs) <= 0)
            return;

        const ssize_t count = read(fd, chunk.data(), chunk.size());
        if (count <= 0)
            return;

        received.insert(received.end(), chunk.begin(), chunk.begin() + count);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

}  // namespace


TEST(UartDriver, TransmitWritesPastAFullTtyBuffer)
{
    int master = -1;
    int slave = -1;
    char slaveName[128] = {};
    ASSERT_EQ(openpty(&master, &slave, slaveName, nullptr, nullptr), 0);

    std::vector<uint8_t> sent(256 * 1024);
    for (size_t i = 0; i < sent.size(); i++)
        sent[i] = static_cast<uint8_t>(i % 251);

    std::vector<uint8_t> received;
    received.reserve(sent.size());
    {
        UartDriver uart(slaveName);
        std::thread reader(readSlowly, master, sent.size(),
            std::ref(received));
        uart.transmit(sent);
        reader.join();
    }

    close(slave);
    close(master);

    ASSERT_EQ(received.size(), sent.size());
    EXPECT_EQ(received, sent);
}

TEST(UsbDriverDeathTest, TerminatesWhenTheDeviceIsUnplugged)
{
    EXPECT_DEATH({
        int master = -1;
        int slave = -1;
        char slaveName[128] = {};
        openpty(&master, &slave, slaveName, nullptr, nullptr);
        UsbDriver usb(slaveName);
        close(slave);
        close(master);
        std::vector<uint8_t> rxBuff(64);
        usb.epoll(rxBuff.data(), rxBuff.size(), 1000);
    }, "disconnected");
}
