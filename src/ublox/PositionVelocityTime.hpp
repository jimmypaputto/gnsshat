/*
 * Jimmy Paputto 2022
 */

#ifndef POSITION_VELOCITY_TIME_HPP_
#define POSITION_VELOCITY_TIME_HPP_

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
    // Signed fraction of the second [ns], as NAV-PVT reports it: the epoch
    // time is hh:mm:ss + nano, so a negative nano lies before ss.
    int32_t nano;
    bool valid;
    int32_t accuracy;
};

struct Date
{
    uint8_t day;
    uint8_t month;
    uint16_t year;
    bool valid;
};

struct PositionVelocityTime
{
    // GPS time of week of the navigation epoch [ms]. Every NAV message of one
    // epoch carries the same value, so it identifies the epoch.
    uint32_t iTOW;

    EFixQuality fixQuality;
    EFixStatus fixStatus;
    EFixType fixType;

    UTC utc;
    Date date;

    float altitude;
    float altitudeMSL;

    double latitude;
    double longitude;

    float speedOverGround;
    float speedAccuracy;
    float heading;
    float headingAccuracy;

    uint8_t visibleSatellites;

    float horizontalAccuracy;
    float verticalAccuracy;
};

}  // JimmyPaputto

#endif  // POSITION_VELOCITY_TIME_HPP_
