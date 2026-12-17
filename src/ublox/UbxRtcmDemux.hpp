/*
 * Jimmy Paputto 2026
 */

#ifndef JIMMY_PAPUTTO_UBX_RTCM_DEMUX_HPP_
#define JIMMY_PAPUTTO_UBX_RTCM_DEMUX_HPP_

#include <cstdint>
#include <span>
#include <vector>


namespace JimmyPaputto
{

class UbxRtcmDemux
{
public:
    struct Frames
    {
        std::vector<uint8_t> ubx;
        std::vector<uint8_t> rtcm3;
    };

    static std::span<const uint8_t> split(std::span<const uint8_t> buffer,
        Frames& frames);
};

}  // JimmyPaputto

#endif  // JIMMY_PAPUTTO_UBX_RTCM_DEMUX_HPP_
