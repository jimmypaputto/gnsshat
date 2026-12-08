/*
 * Jimmy Paputto 2026
 */

#ifndef JIMMY_PAPUTTO_VIRTUAL_SERIAL_PORT_HPP_
#define JIMMY_PAPUTTO_VIRTUAL_SERIAL_PORT_HPP_

#include <cstdint>
#include <span>
#include <string>


namespace JimmyPaputto
{

// Pseudo-terminal linked under a fixed path for one reader, such as gpsd.
// Bytes go out only while a reader has the device open: written with no
// reader, they would wait in the kernel and reach the next reader stale.
// Not thread-safe; one thread writes.
class VirtualSerialPort final
{
public:
    // A pty moves data at memory speed whatever its termios say, so the
    // speed is only what readers see. It is set to one a real UART would
    // need for the UBX stream of a 25 Hz epoch with a crowded sky.
    static constexpr uint32_t baudrate = 460800;

    VirtualSerialPort() = default;
    ~VirtualSerialPort();
    VirtualSerialPort(const VirtualSerialPort&) = delete;
    VirtualSerialPort& operator=(const VirtualSerialPort&) = delete;

    // Creates a raw 8N1 pty and points `path` at it, creating the directory
    // of `path` if needed. Needs root under /dev.
    bool open(const std::string& path);
    // Removes the link, unless a newer port has pointed it elsewhere.
    void unlink();

    // Drops what the reader wrote to the device, then writes `bytes` if a
    // reader has it open. A reader too slow to make room within a short
    // wait loses the rest of `bytes`. Returns true when all of them went out.
    bool write(std::span<const uint8_t> bytes);

    const std::string& path() const { return path_; }

private:
    bool hasReader() const;
    void discardInput();
    void close();

    int masterFd_ = -1;
    std::string path_;
    std::string ptyPath_;
};

}  // JimmyPaputto

#endif  // JIMMY_PAPUTTO_VIRTUAL_SERIAL_PORT_HPP_
