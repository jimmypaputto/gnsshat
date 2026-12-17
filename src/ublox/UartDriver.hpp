/*
 * Jimmy Paputto 2025
 */

#ifndef JIMMY_PAPUTTO_UART_DRIVER_HPP_
#define JIMMY_PAPUTTO_UART_DRIVER_HPP_

#include <cstdint>

#include "ublox/SerialDriver.hpp"

#define UBX_UART_DEV "/dev/ttyAMA0"


namespace JimmyPaputto
{

class UartDriver: public SerialDriver
{
public:
    explicit UartDriver(const char* uartDevice = UBX_UART_DEV);

    static constexpr uint32_t expectedBaudrate = 115200;
};

}  // JimmyPaputto

#endif  // JIMMY_PAPUTTO_UART_DRIVER_HPP_
