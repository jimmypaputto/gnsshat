/*
 * Jimmy Paputto 2025
 */

#include "ublox/UartDriver.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>
#include <sys/epoll.h>
#include <errno.h>


namespace JimmyPaputto
{

UartDriver::UartDriver(const char* uartDevice)
:   baudrate_(expectedBaudrate),
    uartFd_(-1),
    uartDevice_(uartDevice),
    epollFd_(-1)
{
    init(baudrate_);
    initEpoll();
}

UartDriver::~UartDriver()
{
    deinitEpoll();
    deinit();
}

void UartDriver::reinit(const uint32_t baudrate)
{
    deinitEpoll();
    deinit();
    baudrate_ = baudrate;
    init(baudrate_);
    initEpoll();
}

void UartDriver::transmitReceive(std::span<const uint8_t> txBuff,
    std::vector<uint8_t>& rxBuff)
{
    if (txBuff.empty())
    {
        return;
    }

    tcflush(uartFd_, TCIFLUSH);
    transmit(txBuff);
    getRxBuff(rxBuff.data(), rxBuff.size());
}

void UartDriver::getRxBuff(uint8_t* rxBuff, const uint32_t size)
{
    if (!rxBuff)
        return;

    const ssize_t readed = read(uartFd_, rxBuff, size);

    if (readed < 0)
    {
        if (errno != EAGAIN && errno != EWOULDBLOCK)
        {
            fprintf(
                stderr,
                "[UART] getRxBuff Error: Failed to read data from UART\r\n"
            );
            perror("[UART] getRxBuff perror");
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

void UartDriver::init(const uint32_t baudrate)
{
    uartFd_ = open(uartDevice_, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (uartFd_ < 0)
    {
        fprintf(stderr, "[UART] Failed to open UART device %s\r\n",
            uartDevice_);
        perror("open");
        exit(EXIT_FAILURE);
    }

    struct termios tty;
    std::memset(&tty, 0, sizeof(tty));

    if (tcgetattr(uartFd_, &tty) != 0)
    {
        fprintf(stderr, "[UART] Failed to get terminal attributes\r\n");
        perror("tcgetattr");
        exit(EXIT_FAILURE);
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
            fprintf(stderr, "[UART] Unsupported baud rate: %u\r\n", baudrate);
            exit(EXIT_FAILURE);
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
    if (tcsetattr(uartFd_, TCSANOW, &tty) != 0)
    {
        fprintf(stderr, "[UART] Failed to set terminal attributes\r\n");
        perror("tcsetattr");
        exit(EXIT_FAILURE);
    }

    // Flush any existing data
    tcflush(uartFd_, TCIOFLUSH);

    baudrate_ = baudrate;
}

void UartDriver::deinit() const
{
    if (uartFd_ >= 0)
    {
        close(uartFd_);
    }
}

void UartDriver::transmit(std::span<const uint8_t> txBuff)
{
    while (!txBuff.empty())
    {
        const ssize_t written = write(uartFd_, txBuff.data(), txBuff.size());
        if (written > 0)
        {
            txBuff = txBuff.subspan(static_cast<size_t>(written));
            continue;
        }

        if (written < 0 && errno == EINTR)
            continue;

        if (written < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
        {
            fprintf(stderr, "[UART] Failed to write to %s\r\n", uartDevice_);
            perror("write");
            exit(EXIT_FAILURE);
        }

        waitUntilWritable(txBuff.size());
    }
}

void UartDriver::waitUntilWritable(const size_t pendingBytes) const
{
    constexpr size_t bitsPerByte = 10;
    constexpr int marginMs = 100;
    const int timeoutMs = static_cast<int>(
        pendingBytes * bitsPerByte * 1000 / baudrate_) + marginMs;

    struct pollfd pollFd { .fd = uartFd_, .events = POLLOUT, .revents = 0 };
    const int ready = poll(&pollFd, 1, timeoutMs);
    if (ready > 0 || (ready < 0 && errno == EINTR))
        return;

    if (ready == 0)
    {
        fprintf(stderr, "[UART] %s not writable for %d ms\r\n",
            uartDevice_, timeoutMs);
        exit(EXIT_FAILURE);
    }

    fprintf(stderr, "[UART] Failed to wait for %s\r\n", uartDevice_);
    perror("poll");
    exit(EXIT_FAILURE);
}

void UartDriver::initEpoll()
{
    epollFd_ = epoll_create1(EPOLL_CLOEXEC);
    if (epollFd_ < 0)
    {
        fprintf(stderr, "[UART] Failed to create epoll instance\r\n");
        perror("epoll_create1");
        exit(EXIT_FAILURE);
    }

    struct epoll_event event;
    event.events = EPOLLIN;
    event.data.fd = uartFd_;
    
    if (epoll_ctl(epollFd_, EPOLL_CTL_ADD, uartFd_, &event) < 0)
    {
        fprintf(stderr, "[UART] Failed to add UART fd to epoll\r\n");
        perror("epoll_ctl");
        exit(EXIT_FAILURE);
    }
}

void UartDriver::deinitEpoll()
{
    if (epollFd_ >= 0)
    {
        close(epollFd_);
        epollFd_ = -1;
    }
}

int UartDriver::epoll(uint8_t* rxBuff, const uint32_t size, int timeoutMs)
{
    constexpr int maxEvents = 12;
    struct epoll_event events[maxEvents];
    const int numEvents = epoll_wait(epollFd_, events, maxEvents, timeoutMs);

    if (numEvents < 0)
    {
        if (errno != EINTR)
            perror("[UART] epoll_wait failed");
        return -1;
    }

    if (numEvents == 0)
        return 0;

    ssize_t totalBytesRead = 0;
    if (events[0].data.fd == uartFd_ && (events[0].events & EPOLLIN))
    {
        while (static_cast<uint32_t>(totalBytesRead) < size)
        {
            const auto bytesRead = read(
                uartFd_,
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

            perror("[UART] Read error in epoll");
            break;
        }
    }

    return totalBytesRead;
}

}  // JimmyPaputto
