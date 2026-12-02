/*
 * Jimmy Paputto 2022
 */

#ifndef JIMMY_PAPUTTO_DILUTION_OVER_PRECISION_HPP_
#define JIMMY_PAPUTTO_DILUTION_OVER_PRECISION_HPP_

#include <cstdint>


namespace JimmyPaputto
{

struct DilutionOverPrecision
{
    uint32_t iTOW;

    float geometric;
    float position;
    float time;
    float vertical;
    float horizontal;
    float northing;
    float easting;
};

}  // JimmyPaputto

#endif  // JIMMY_PAPUTTO_DILUTION_OVER_PRECISION_HPP_
