/*
 * Jimmy Paputto 2026
 */

#ifndef UBX_NAV_HPPOSLLH_HPP_
#define UBX_NAV_HPPOSLLH_HPP_

#include "IUbxMsg.hpp"

#include "ublox/HighPrecisionPosition.hpp"
#include "common/Utils.hpp"


namespace JimmyPaputto::ubxmsg
{

class UBX_NAV_HPPOSLLH: public IUbxMsg
{
public:
    explicit UBX_NAV_HPPOSLLH() = default;

    std::vector<uint8_t> serialize() const override
    {
        return {};
    }

    bool deserialize(std::span<const uint8_t> serialized) override
    {
        if (payloadLength(serialized) < 36)
            return false;

        position_.invalidLlh = getBit(serialized[9], 0);
        position_.iTOW = readLE<uint32_t>(serialized, 10);

        const auto lon = readLE<int32_t>(serialized, 14);
        const auto lat = readLE<int32_t>(serialized, 18);
        const auto height = readLE<int32_t>(serialized, 22);
        const auto hMSL = readLE<int32_t>(serialized, 26);
        const auto lonHp = static_cast<int8_t>(serialized[30]);
        const auto latHp = static_cast<int8_t>(serialized[31]);
        const auto heightHp = static_cast<int8_t>(serialized[32]);
        const auto hMSLHp = static_cast<int8_t>(serialized[33]);

        position_.longitude = lon * 1e-7 + lonHp * 1e-9;
        position_.latitude = lat * 1e-7 + latHp * 1e-9;
        position_.altitude = (height + heightHp * 0.1) / 1000.0;
        position_.altitudeMSL = (hMSL + hMSLHp * 0.1) / 1000.0;
        position_.horizontalAccuracy =
            readLE<uint32_t>(serialized, 34) * 0.1 / 1000.0;
        position_.verticalAccuracy =
            readLE<uint32_t>(serialized, 38) * 0.1 / 1000.0;
        return true;
    }

    HighPrecisionPosition position() const
    {
        return position_;
    }

private:
    HighPrecisionPosition position_{};
};

}  // JimmyPaputto::ubxmsg

#endif  // UBX_NAV_HPPOSLLH_HPP_
