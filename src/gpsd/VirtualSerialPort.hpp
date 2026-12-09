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

class VirtualSerialPort final
{
public:
    static constexpr uint32_t baudrate = 921600;

    VirtualSerialPort() = default;
    ~VirtualSerialPort();
    VirtualSerialPort(const VirtualSerialPort&) = delete;
    VirtualSerialPort& operator=(const VirtualSerialPort&) = delete;

    bool open(const std::string& path);
    void unlink();
    bool write(std::span<const uint8_t> bytes);

    const std::string& path() const { return path_; }

private:
    static bool makeRaw8N1(int fd);

    bool hasReader() const;
    void discardInput();
    void close();

    int masterFd_ = -1;
    std::string path_;
    std::string ptyPath_;
};

}  // JimmyPaputto

#endif  // JIMMY_PAPUTTO_VIRTUAL_SERIAL_PORT_HPP_
