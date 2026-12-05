/*
 * Jimmy Paputto 2026
 */

#ifndef E_RTK_CORRECTIONS_HPP_
#define E_RTK_CORRECTIONS_HPP_

#include <cstdint>


namespace JimmyPaputto
{

enum class ERtkCorrections: uint8_t
{
    Full   = 0x00,
    Tiny   = 0x01
};

}  // JimmyPaputto

#endif  // E_RTK_CORRECTIONS_HPP_
