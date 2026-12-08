/*
 * Jimmy Paputto 2026
 */

#include "ublox/VirtualSerialPort.hpp"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>

#include <fcntl.h>
#include <grp.h>
#include <poll.h>
#include <pty.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>


namespace JimmyPaputto
{

namespace
{

// How long write() waits for a slow reader to make room before it gives up
// on the rest of the bytes.
constexpr int writeTimeoutMs = 100;

// Bounds the bytes discardInput() reads per write(), so a reader that writes
// nonstop cannot keep the forwarder from writing.
constexpr int maxDiscardReads = 16;

bool makeRaw8N1(const int fd)
{
    struct termios tty;
    if (tcgetattr(fd, &tty) < 0)
        return false;

    cfmakeraw(&tty);
    tty.c_cflag &= ~(PARENB | PARODD | CSTOPB | CRTSCTS);
    tty.c_cflag |= CS8 | CLOCAL | CREAD;
    tty.c_iflag &= ~(IXON | IXOFF | IXANY);
    // A blocking read() waits for data instead of returning 0, which a
    // reader such as cat takes for the end of the stream.
    tty.c_cc[VMIN] = 1;
    tty.c_cc[VTIME] = 0;
    static_assert(VirtualSerialPort::baudrate == 460800);
    cfsetispeed(&tty, B460800);
    cfsetospeed(&tty, B460800);

    return tcsetattr(fd, TCSANOW, &tty) == 0;
}

}  // anonymous namespace

VirtualSerialPort::~VirtualSerialPort()
{
    unlink();
    close();
}

bool VirtualSerialPort::open(const std::string& path)
{
    int slaveFd = -1;
    char slaveName[256];
    if (openpty(&masterFd_, &slaveFd, slaveName, nullptr, nullptr) < 0)
    {
        fprintf(stderr, "[VirtualSerialPort] Failed to create PTY: %s\r\n",
            strerror(errno));
        masterFd_ = -1;
        return false;
    }

    // The termios of the reader's side outlive this descriptor, which is
    // closed: while the forwarder held it, the master could not tell whether
    // anyone else has the device open.
    const bool configured = makeRaw8N1(slaveFd) && makeRaw8N1(masterFd_);
    ::close(slaveFd);
    if (!configured)
    {
        fprintf(stderr,
            "[VirtualSerialPort] Failed to set terminal attributes: %s\r\n",
            strerror(errno));
        close();
        return false;
    }

    const int flags = fcntl(masterFd_, F_GETFL);
    if (flags < 0 || fcntl(masterFd_, F_SETFL, flags | O_NONBLOCK) < 0)
    {
        fprintf(stderr,
            "[VirtualSerialPort] Failed to make the PTY non-blocking: %s\r\n",
            strerror(errno));
        close();
        return false;
    }

    const std::string directory =
        std::filesystem::path(path).parent_path().string();
    if (mkdir(directory.c_str(), 0755) != 0 && errno != EEXIST)
    {
        fprintf(
            stderr,
            "[VirtualSerialPort] FATAL: Failed to create %s: %s\r\n"
            "[VirtualSerialPort] SOLUTION: Run with sudo privileges:\r\n"
            "[VirtualSerialPort]   sudo ./your_program\r\n"
            "[VirtualSerialPort] Or create directory manually:\r\n"
            "[VirtualSerialPort]   sudo mkdir -p %s\r\n"
            "[VirtualSerialPort]   sudo chmod 755 %s\r\n",
            directory.c_str(), strerror(errno), directory.c_str(),
            directory.c_str()
        );
        close();
        return false;
    }

    ::unlink(path.c_str());
    if (symlink(slaveName, path.c_str()) != 0)
    {
        fprintf(
            stderr,
            "[VirtualSerialPort] FATAL: Failed to create symlink %s: %s\r\n"
            "[VirtualSerialPort] SOLUTION: Check permissions and run with "
                "sudo\r\n",
            path.c_str(),
            strerror(errno)
        );
        close();
        return false;
    }

    path_ = path;
    ptyPath_ = slaveName;

    const struct group* dialoutGroup = getgrnam("dialout");
    const bool ownedByDialout = dialoutGroup != nullptr
        && chown(slaveName, 0, dialoutGroup->gr_gid) == 0;
    chmod(slaveName, ownedByDialout ? 0660 : 0600);

    return true;
}

void VirtualSerialPort::unlink()
{
    if (path_.empty())
        return;

    // Every port of one protocol uses the same path; leave it alone once a
    // newer port has pointed it at its own pty.
    char target[256];
    const ssize_t length =
        readlink(path_.c_str(), target, sizeof(target) - 1);
    if (length > 0 && ptyPath_ == std::string(target, length))
        ::unlink(path_.c_str());
}

bool VirtualSerialPort::write(std::span<const uint8_t> bytes)
{
    if (masterFd_ < 0)
        return false;

    discardInput();
    if (!hasReader())
        return false;

    std::size_t written = 0;
    while (written < bytes.size())
    {
        const ssize_t result = ::write(masterFd_, bytes.data() + written,
            bytes.size() - written);
        if (result > 0)
        {
            written += static_cast<std::size_t>(result);
            continue;
        }
        if (result < 0 && errno == EINTR)
            continue;
        if (result < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
        {
            fprintf(stderr, "[VirtualSerialPort] Write error on %s: %s\r\n",
                path_.c_str(), strerror(errno));
            return false;
        }

        struct pollfd pfd { .fd = masterFd_, .events = POLLOUT, .revents = 0 };
        if (poll(&pfd, 1, writeTimeoutMs) <= 0 || (pfd.revents & POLLHUP))
            return false;
    }
    return true;
}

bool VirtualSerialPort::hasReader() const
{
    // The master reports a hangup while no one has the other side open.
    struct pollfd pfd { .fd = masterFd_, .events = 0, .revents = 0 };
    return poll(&pfd, 1, 0) >= 0 && !(pfd.revents & POLLHUP);
}

void VirtualSerialPort::discardInput()
{
    // Whatever the reader sends, e.g. gpsd configuring what it takes for a
    // receiver, must not pile up in the pty: once full, it blocks the reader.
    // The library alone configures the receiver, so it goes nowhere.
    uint8_t scratch[256];
    for (int i = 0; i < maxDiscardReads; i++)
    {
        if (::read(masterFd_, scratch, sizeof(scratch)) <= 0)
            return;
    }
}

void VirtualSerialPort::close()
{
    if (masterFd_ >= 0)
        ::close(masterFd_);
    masterFd_ = -1;
}

}  // JimmyPaputto
