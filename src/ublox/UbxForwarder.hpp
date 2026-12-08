/*
 * Jimmy Paputto 2026
 */

#ifndef JIMMY_PAPUTTO_UBX_FORWARDER_HPP_
#define JIMMY_PAPUTTO_UBX_FORWARDER_HPP_

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "ublox/EUbxMsg.hpp"
#include "ublox/GpsdForwarder.hpp"
#include "ublox/UbxFrameQueue.hpp"


namespace JimmyPaputto
{

// Writes the receiver's own UBX frames, unchanged and in the order received,
// to /dev/jimmypaputto/gnss, so that gpsd decodes them with its u-blox driver
// as if the receiver were wired to it. Every epoch goes out.
class UbxForwarder final : public GpsdForwarder
{
public:
    static constexpr const char* devicePath = "/dev/jimmypaputto/gnss";

    // What gpsd's u-blox driver takes from a receiver it cannot configure,
    // as gpsd runs with -b:
    //   NAV-PVT       fix, position, velocity, accuracy, and UTC time for
    //                 NTP and for labelling the PPS edge
    //   NAV-EOE       last message of an epoch; gpsd reports the epoch on it
    //   NAV-SAT       satellites in view and in use
    //   NAV-DOP       dilutions of precision
    //   NAV-HPPOSLLH  high-precision position, RTK HAT only
    // The HATs output nothing else gpsd decodes; the rest of their output
    // (MON-*, NAV-GEOFENCE, TIM-TM2) is the library's and stays out.
    static constexpr std::array<EUbxMsg, 5> forwardedMessages {
        EUbxMsg::UBX_NAV_PVT,
        EUbxMsg::UBX_NAV_EOE,
        EUbxMsg::UBX_NAV_SAT,
        EUbxMsg::UBX_NAV_DOP,
        EUbxMsg::UBX_NAV_HPPOSLLH
    };

    // `path` other than devicePath is for tests.
    explicit UbxForwarder(UbxFrameQueue& frames,
        std::string path = devicePath);
    ~UbxForwarder() override;

    EGpsdProtocol protocol() const override { return EGpsdProtocol::Ubx; }

    static bool forwards(uint8_t msgClass, uint8_t msgId);

private:
    void forward(std::stop_token stoken) override;

    UbxFrameQueue& frames_;
    std::vector<uint8_t> batch_;
};

}  // JimmyPaputto

#endif  // JIMMY_PAPUTTO_UBX_FORWARDER_HPP_
