/*
 * Jimmy Paputto 2026
 */

#ifndef E_GPSD_PROTOCOL_HPP_
#define E_GPSD_PROTOCOL_HPP_

#include <cstdint>


namespace JimmyPaputto
{

enum class EGpsdProtocol : uint8_t
{
    Ubx  = 0x00,
    Nmea = 0x01
};

}  // JimmyPaputto

#endif  // E_GPSD_PROTOCOL_HPP_
