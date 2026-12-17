/*
 * Jimmy Paputto 2025
 */

#include "ublox/UartDriver.hpp"


namespace JimmyPaputto
{

UartDriver::UartDriver(const char* uartDevice)
:   SerialDriver(uartDevice, expectedBaudrate)
{
}

}  // JimmyPaputto
