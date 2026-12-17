/*
 * Jimmy Paputto 2026
 */

#ifndef JIMMY_PAPUTTO_SERIAL_DRIVER_HPP_
#define JIMMY_PAPUTTO_SERIAL_DRIVER_HPP_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "ublox/ICommDriver.hpp"


namespace JimmyPaputto
{

class SerialDriver: public ICommDriver
{
public:
    SerialDriver(std::string devicePath, const uint32_t baudrate);
    ~SerialDriver() override;

    void transmitReceive(std::span<const uint8_t> txBuff,
        std::vector<uint8_t>& rxBuff) override;
    void getRxBuff(uint8_t* rxBuff, const uint32_t size) override;

    void reinit(const uint32_t baudrate);
    uint32_t currentBaudrate() const { return baudrate_; }

    void transmit(std::span<const uint8_t> txBuff);
    int epoll(uint8_t* rxBuff, const uint32_t size, int timeoutMs = -1);

private:
    void init(const uint32_t baudrate);
    void deinit() const;
    void initEpoll();
    void deinitEpoll();
    void waitUntilWritable(const size_t pendingBytes) const;

    const std::string devicePath_;
    uint32_t baudrate_;
    int fd_;
    int epollFd_;
};

}  // JimmyPaputto

#endif  // JIMMY_PAPUTTO_SERIAL_DRIVER_HPP_
