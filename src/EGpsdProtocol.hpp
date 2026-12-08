/*
 * Jimmy Paputto 2026
 */

#ifndef E_GPSD_PROTOCOL_HPP_
#define E_GPSD_PROTOCOL_HPP_

#include <cstdint>


namespace JimmyPaputto
{

// What IGnssHat::startForwardForGpsd() writes to the virtual serial port.
enum class EGpsdProtocol : uint8_t
{
    // The receiver's own UBX frames, on /dev/jimmypaputto/gnss. gpsd decodes
    // them with its u-blox driver.
    Ubx,
    // NMEA sentences built from the navigation data, one epoch per second, on
    // /dev/jimmypaputto/gnss-nmea. For readers that cannot decode UBX.
    Nmea
};

}  // JimmyPaputto

#endif  // E_GPSD_PROTOCOL_HPP_
