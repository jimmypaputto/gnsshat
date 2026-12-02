/*
 * Jimmy Paputto 2022
 */

#ifndef DILUTION_OVER_PRECISION_HPP_
#define DILUTION_OVER_PRECISION_HPP_

#include <cstdint>


namespace JimmyPaputto
{

struct DilutionOverPrecision
{
    uint32_t iTOW;  // epoch of the NAV-DOP message, as PositionVelocityTime::iTOW
    float geometric;
    float position;
    float time;
    float vertical;
    float horizontal;
    float northing;
    float easting;
};

}  // JimmyPaputto

#endif  // DILUTION_OVER_PRECISION_HPP_
