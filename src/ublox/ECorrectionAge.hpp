/*
 * Jimmy Paputto 2026
 */

#ifndef E_CORRECTION_AGE_HPP_
#define E_CORRECTION_AGE_HPP_

#include <cstdint>


namespace JimmyPaputto
{

enum class ECorrectionAge: uint8_t
{
    NotAvailable = 0,
    Under1s = 1,
    From1To2s = 2,
    From2To5s = 3,
    From5To10s = 4,
    From10To15s = 5,
    From15To20s = 6,
    From20To30s = 7,
    From30To45s = 8,
    From45To60s = 9,
    From60To90s = 10,
    From90To120s = 11,
    AtLeast120s = 12
};

}  // JimmyPaputto

#endif  // E_CORRECTION_AGE_HPP_
