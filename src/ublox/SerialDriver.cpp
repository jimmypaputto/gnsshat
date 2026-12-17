/*
 * Jimmy Paputto 2026
 */

#include "ublox/SerialDriver.hpp"

#include <cstdio>
#include <exception>
#include <cstring>
#include <utility>

#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>
#include <sys/epoll.h>
#include <errno.h>


namespace JimmyPaputto
{

SerialDriver::SerialDriver(std::string devicePath, const uint32_t baudrate)
:   devicePath_(std::move(devicePath)),
    baudrate_(baudrate),
    fd_(-1),
    epollFd_(-1)
{
    init(baudrate_);
    initEpoll();
}

SerialDriver::~SerialDriver()
{
    deinitEpoll();
    deinit();
}

void SerialDriver::reinit(const uint32_t baudrate)
{
    deinitEpoll();
    deinit();
    baudrate_ = baudrate;
    init(baudrate_);
    initEpoll();
}

void SerialDriver::transmitReceive(std::span<const uint8_t> txBuff,
    std::vector<uint8_t>& rxBuff)
{
    if (txBuff.empty())
    {
        return;
    }

    tcflush(fd_, TCIFLUSH);
    transmit(txBuff);
    getRxBuff(rxBuff.data(), rxBuff.size());
}

void SerialDriver::getRxBuff(uint8_t* rxBuff, const uint32_t size)
{
    if (!rxBuff)
        return;

    const ssize_t readed = read(fd_, rxBuff, size);

    if (readed < 0)
    {
        if (errno != EAGAIN && errno != EWOULDBLOCK)
        {
            fprintf(
                stderr,
                "[SERIAL] getRxBuff Error: Failed to read data\r\n"
            );
            perror("[SERIAL] getRxBuff perror");
        }
        std::memset(rxBuff, 0xFF, size);
    }
    else if (readed == 0)
    {
        std::memset(rxBuff, 0xFF, size);
    }
    else if (readed < static_cast<ssize_t>(size))
    {
        std::memset(rxBuff + readed, 0xFF, size - readed);
    }
}

void SerialDriver::init(const uint32_t baudrate)
{
    fd_ = open(devicePath_.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd_ < 0)
    {
        fprintf(stderr, "[SERIAL] Failed to open %s\r\n",
            devicePath_.c_str());
        perror("open");
        std::terminate();
    }

    struct termios tty;
    std::memset(&tty, 0, sizeof(tty));

    if (tcgetattr(fd_, &tty) != 0)
    {
        fprintf(stderr, "[SERIAL] Failed to get terminal attributes\r\n");
        perror("tcgetattr");
        std::terminate();
    }

    speed_t speed;
    switch (baudrate)
    {
        case 9600U:   speed = B9600;   break;
        case 19200U:  speed = B19200;  break;
        case 38400U:  speed = B38400;  break;
        case 57600U:  speed = B57600;  break;
        case 115200U: speed = B115200; break;
        default:
            fprintf(stderr, "[SERIAL] Unsupported baud rate: %u\r\n", baudrate);
            std::terminate();
    }

    cfsetispeed(&tty, speed);
    cfsetospeed(&tty, speed);

    // Configure 8N1 (8 data bits, no parity, 1 stop bit)
    tty.c_cflag &= ~PARENB;        // No parity
    tty.c_cflag &= ~CSTOPB;        // 1 stop bit
    tty.c_cflag &= ~CSIZE;         // Clear size mask
    tty.c_cflag |= CS8;            // 8 data bits
    tty.c_cflag &= ~CRTSCTS;       // No hardware flow control
    tty.c_cflag |= CREAD | CLOCAL; // Enable read, ignore control lines

    // Configure input flags - clear ALL processing for raw binary protocol
    tty.c_iflag &= ~(IGNBRK | BRKINT | PARMRK | ISTRIP |
                      INLCR | IGNCR | ICRNL |
                      IXON | IXOFF | IXANY);

    // Configure output flags
    tty.c_oflag &= ~OPOST;         // Raw output

    // Configure line discipline
    tty.c_lflag &= ~(ICANON | ECHO | ECHONL | ECHOE | ISIG | IEXTEN);

    // Set timeouts
    tty.c_cc[VMIN] = 0;   // Non-blocking read
    tty.c_cc[VTIME] = 1;  // 0.1 second timeout

    // Apply terminal attributes
    if (tcsetattr(fd_, TCSANOW, &tty) != 0)
    {
        fprintf(stderr, "[SERIAL] Failed to set terminal attributes\r\n");
        perror("tcsetattr");
        std::terminate();
    }

    // Flush any existing data
    tcflush(fd_, TCIOFLUSH);

    baudrate_ = baudrate;
}

void SerialDriver::deinit() const
{
    if (fd_ >= 0)
    {
        close(fd_);
    }
}

void SerialDriver::transmit(std::span<const uint8_t> txBuff)
{
    while (!txBuff.empty())
    {
        const ssize_t written = write(fd_, txBuff.data(), txBuff.size());
        if (written > 0)
        {
            txBuff = txBuff.subspan(static_cast<size_t>(written));
            continue;
        }

        if (written < 0 && errno == EINTR)
            continue;

        if (written < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
        {
            fprintf(stderr, "[SERIAL] Failed to write to %s\r\n", devicePath_.c_str());
            perror("write");
            std::terminate();
        }

        waitUntilWritable(txBuff.size());
    }
}

void SerialDriver::waitUntilWritable(const size_t pendingBytes) const
{
    constexpr size_t bitsPerByte = 10;
    constexpr int marginMs = 100;
    const int timeoutMs = static_cast<int>(
        pendingBytes * bitsPerByte * 1000 / baudrate_) + marginMs;

    struct pollfd pollFd { .fd = fd_, .events = POLLOUT, .revents = 0 };
    const int ready = poll(&pollFd, 1, timeoutMs);
    if (ready > 0 || (ready < 0 && errno == EINTR))
        return;

    if (ready == 0)
    {
        fprintf(stderr, "[SERIAL] %s not writable for %d ms\r\n",
            devicePath_.c_str(), timeoutMs);
        std::terminate();
    }

    fprintf(stderr, "[SERIAL] Failed to wait for %s\r\n", devicePath_.c_str());
    perror("poll");
    std::terminate();
}

void SerialDriver::initEpoll()
{
    epollFd_ = epoll_create1(EPOLL_CLOEXEC);
    if (epollFd_ < 0)
    {
        fprintf(stderr, "[SERIAL] Failed to create epoll instance\r\n");
        perror("epoll_create1");
        std::terminate();
    }

    struct epoll_event event;
    event.events = EPOLLIN;
    event.data.fd = fd_;
    
    if (epoll_ctl(epollFd_, EPOLL_CTL_ADD, fd_, &event) < 0)
    {
        fprintf(stderr, "[SERIAL] Failed to add the fd to epoll\r\n");
        perror("epoll_ctl");
        std::terminate();
    }
}

void SerialDriver::deinitEpoll()
{
    if (epollFd_ >= 0)
    {
        close(epollFd_);
        epollFd_ = -1;
    }
}

int SerialDriver::epoll(uint8_t* rxBuff, const uint32_t size, int timeoutMs)
{
    constexpr int maxEvents = 12;
    struct epoll_event events[maxEvents];
    const int numEvents = epoll_wait(epollFd_, events, maxEvents, timeoutMs);

    if (numEvents < 0)
    {
        if (errno != EINTR)
            perror("[SERIAL] epoll_wait failed");
        return -1;
    }

    if (numEvents == 0)
        return 0;

    if (events[0].events & (EPOLLHUP | EPOLLERR))
    {
        fprintf(stderr, "[SERIAL] %s disconnected\r\n", devicePath_.c_str());
        std::terminate();
    }

    ssize_t totalBytesRead = 0;
    if (events[0].data.fd == fd_ && (events[0].events & EPOLLIN))
    {
        while (static_cast<uint32_t>(totalBytesRead) < size)
        {
            const auto bytesRead = read(
                fd_,
                rxBuff + totalBytesRead,
                size - totalBytesRead
            );

            if (bytesRead > 0)
            {
                totalBytesRead += bytesRead;
                continue;
            }

            if (bytesRead == 0)
                break;

            if (errno == EAGAIN || errno == EWOULDBLOCK)
                break;

            perror("[SERIAL] Read error in epoll");
            break;
        }
    }

    return totalBytesRead;
}

}  // JimmyPaputto
