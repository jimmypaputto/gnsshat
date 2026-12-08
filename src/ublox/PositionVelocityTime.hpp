/*
 * Jimmy Paputto 2022
 */

#ifndef POSITION_VELOCITY_TIME_HPP_
#define POSITION_VELOCITY_TIME_HPP_

#include "ECorrectionAge.hpp"
#include "EFixQuality.hpp"
#include "EFixStatus.hpp"
#include "EFixType.hpp"


namespace JimmyPaputto
{

struct UTC
{
    uint8_t hh;
    uint8_t mm;
    uint8_t ss;
    int32_t nano;
    // UBX-NAV-PVT validTime: the receiver has a time of day.
    bool valid;
    // No ambiguity of whole seconds is left.
    bool fullyResolved;
    // Confirmed by a second, independent source. False also on a receiver
    // that does not report confirmation.
    bool confirmed;
    int32_t accuracy;
};

struct Date
{
    uint8_t day;
    uint8_t month;
    uint16_t year;
    // UBX-NAV-PVT validDate: the receiver has a date.
    bool valid;
    // Confirmed by a second, independent source. False also on a receiver
    // that does not report confirmation.
    bool confirmed;
};

struct PositionVelocityTime
{
    uint32_t iTOW;

    EFixQuality fixQuality;
    EFixStatus fixStatus;
    EFixType fixType;

    UTC utc;
    Date date;

    double altitude;
    double altitudeMSL;

    double latitude;
    double longitude;

    float velocityNorth;
    float velocityEast;
    float velocityDown;
    float speedOverGround;
    float speedAccuracy;
    float heading;
    float headingAccuracy;

    uint8_t satellitesUsedInFix;

    float horizontalAccuracy;
    float verticalAccuracy;

    ECorrectionAge lastCorrectionAge;
};

}  // JimmyPaputto

#endif  // POSITION_VELOCITY_TIME_HPP_
