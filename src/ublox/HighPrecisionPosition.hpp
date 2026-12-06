/*
 * Jimmy Paputto 2026
 */

#ifndef JIMMY_PAPUTTO_HIGH_PRECISION_POSITION_HPP_
#define JIMMY_PAPUTTO_HIGH_PRECISION_POSITION_HPP_

#include <cstdint>


namespace JimmyPaputto
{

struct HighPrecisionPosition
{
    uint32_t iTOW;
    bool invalidLlh;

    double latitude;
    double longitude;
    double altitude;
    double altitudeMSL;

    float horizontalAccuracy;
    float verticalAccuracy;
};

}  // JimmyPaputto

#endif  // JIMMY_PAPUTTO_HIGH_PRECISION_POSITION_HPP_
