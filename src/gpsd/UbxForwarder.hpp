/*
 * Jimmy Paputto 2026
 */

#ifndef JIMMY_PAPUTTO_UBX_FORWARDER_HPP_
#define JIMMY_PAPUTTO_UBX_FORWARDER_HPP_

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "gpsd/GpsdForwarder.hpp"
#include "gpsd/UbxFrameQueue.hpp"
#include "ublox/EUbxMsg.hpp"


namespace JimmyPaputto
{

class UbxForwarder final : public GpsdForwarder
{
public:
    static constexpr const char* devicePath = "/dev/jimmypaputto/gnss";

    static constexpr std::array<EUbxMsg, 5> forwardedMessages {
        EUbxMsg::UBX_NAV_PVT,
        EUbxMsg::UBX_NAV_EOE,
        EUbxMsg::UBX_NAV_SAT,
        EUbxMsg::UBX_NAV_DOP,
        EUbxMsg::UBX_NAV_HPPOSLLH
    };

    explicit UbxForwarder(UbxFrameQueue& frames,
        std::string path = devicePath);
    ~UbxForwarder() override;

    EGpsdProtocol protocol() const override { return EGpsdProtocol::Ubx; }

    bool start() override;
    void stop() override;

    static bool forwards(uint8_t msgClass, uint8_t msgId);

private:
    void forward(std::stop_token stoken) override;

    UbxFrameQueue& frames_;
    std::vector<uint8_t> batch_;
};

}  // JimmyPaputto

#endif  // JIMMY_PAPUTTO_UBX_FORWARDER_HPP_
