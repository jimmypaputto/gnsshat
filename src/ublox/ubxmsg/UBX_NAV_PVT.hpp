/*
 * Jimmy Paputto 2022
 */

#ifndef UBX_NAV_PVT_HPP_
#define UBX_NAV_PVT_HPP_

#include <algorithm>

#include "IUbxMsg.hpp"

#include "ublox/PositionVelocityTime.hpp"
#include "common/Utils.hpp"


namespace JimmyPaputto::ubxmsg
{

class UBX_NAV_PVT: public IUbxMsg
{
public:
    explicit UBX_NAV_PVT() = default;

    std::vector<uint8_t> serialize() const override
    {
        return {};
    }

    bool deserialize(std::span<const uint8_t> serialized) override
    {
        if (payloadLength(serialized) < 92)
            return false;

        pvt_.iTOW = readLE<uint32_t>(serialized, 6);

        // The flags are passed on as they are; how much to trust the date and
        // time is the user's choice. Confirmation can take minutes or not come
        // at all, while the receiver's own NMEA gives the time at once.
        const bool confirmedAvai = getBit(serialized[28], 5);

        pvt_.date.day = serialized[13];
        pvt_.date.month = serialized[12];
        pvt_.date.year = readLE<uint16_t>(serialized, 10);
        pvt_.date.valid = getBit(serialized[17], 0);
        pvt_.date.confirmed = confirmedAvai && getBit(serialized[28], 6);

        pvt_.utc.hh = serialized[14];
        pvt_.utc.mm = serialized[15];
        pvt_.utc.ss = serialized[16];
        pvt_.utc.nano = readLE<int32_t>(serialized, 22);
        pvt_.utc.valid = getBit(serialized[17], 1);
        pvt_.utc.fullyResolved = getBit(serialized[17], 2);
        pvt_.utc.confirmed = confirmedAvai && getBit(serialized[28], 7);
        pvt_.utc.accuracy = readLE<int32_t>(serialized, 18);

        const auto fixType = EFixType(serialized[26]);
        pvt_.fixType = fixType;
        pvt_.fixStatus = EFixStatus(serialized[27] & (1 << 0));

        auto fixQuality = EFixQuality::Invalid;
        if (fixType == EFixType::Fix2D || fixType == EFixType::Fix3D)
        {
            fixQuality = EFixQuality::GpsFix2D3D;
        }
        else if (fixType == EFixType::DeadReckoningOnly)
        {
            fixQuality = EFixQuality::DeadReckoning;
        }
        if (getBit(serialized[27], 1))
        {
            fixQuality = EFixQuality::DGNSS;
        }
        if (getBit(serialized[27], 6))
        {
            fixQuality = EFixQuality::FloatRtk;
        }
        else if (getBit(serialized[27], 7))
        {
            fixQuality = EFixQuality::FixedRTK;
        }
        pvt_.fixQuality = fixQuality;

        pvt_.satellitesUsedInFix = serialized[29];
        pvt_.longitude = readLE<int32_t>(serialized, 30) / 10000000.0;
        pvt_.latitude = readLE<int32_t>(serialized, 34) / 10000000.0;
        pvt_.altitude = readLE<int32_t>(serialized, 38) / 1000.0;
        pvt_.altitudeMSL = readLE<int32_t>(serialized, 42) / 1000.0;
        pvt_.horizontalAccuracy = readLE<uint32_t>(serialized, 46) / 1000.0;
        pvt_.verticalAccuracy = readLE<uint32_t>(serialized, 50) / 1000.0;
        pvt_.velocityNorth = readLE<int32_t>(serialized, 54) / 1000.0;
        pvt_.velocityEast = readLE<int32_t>(serialized, 58) / 1000.0;
        pvt_.velocityDown = readLE<int32_t>(serialized, 62) / 1000.0;
        pvt_.speedOverGround = readLE<int32_t>(serialized, 66) / 1000.0;
        pvt_.heading = readLE<int32_t>(serialized, 70) / 100000.0;
        pvt_.speedAccuracy = readLE<uint32_t>(serialized, 74) / 1000.0;
        pvt_.headingAccuracy = readLE<uint32_t>(serialized, 78) / 100000.0;

        const uint8_t correctionAgeCode =
            (readLE<uint16_t>(serialized, 84) >> 1) & 0x0F;
        pvt_.lastCorrectionAge = ECorrectionAge(std::min(correctionAgeCode,
            static_cast<uint8_t>(ECorrectionAge::AtLeast120s)));
        return true;
    }

    PositionVelocityTime pvt() const
    {
        return pvt_;
    }

private:
    PositionVelocityTime pvt_;
};

}  // JimmyPaputto::ubxmsg

#endif  // UBX_NAV_PVT_HPP_
