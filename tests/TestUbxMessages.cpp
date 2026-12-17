#include <gtest/gtest.h>
#include <algorithm>
#include <cstring>
#include <vector>

#include "ublox/ubxmsg/UBX_NAV_PVT.hpp"
#include "ublox/ubxmsg/UBX_NAV_DOP.hpp"
#include "ublox/ubxmsg/UBX_NAV_EOE.hpp"
#include "ublox/ubxmsg/UBX_NAV_SAT.hpp"
#include "ublox/ubxmsg/UBX_MON_RF.hpp"
#include "ublox/ubxmsg/UBX_MON_SYS.hpp"
#include "ublox/ubxmsg/UBX_NAV_GEOFENCE.hpp"
#include "ublox/ubxmsg/UBX_NAV_HPPOSLLH.hpp"
#include "ublox/ubxmsg/UBX_CFG_CFG.hpp"
#include "ublox/ubxmsg/UBX_CFG_RST.hpp"
#include "ublox/ubxmsg/UBX_CFG_VALSET.hpp"
#include "ublox/ubxmsg/UBX_CFG_VALGET.hpp"
#include "ublox/UbxCfgKeys.hpp"
#include "ublox/UbxFactory.hpp"
#include "ublox/UbxParser.hpp"
#include "common/Utils.hpp"

using namespace JimmyPaputto;
using namespace JimmyPaputto::ubxmsg;

namespace
{

// Fills sync, class, id and the length field into the first 6 bytes of
// header + payload and appends the checksum, giving the frame the parser
// hands to deserialize().
std::vector<uint8_t> completeFrame(std::vector<uint8_t> frame,
    uint8_t classId, uint8_t msgId)
{
    const auto length = static_cast<uint16_t>(frame.size() - 6);
    frame[0] = 0xB5;
    frame[1] = 0x62;
    frame[2] = classId;
    frame[3] = msgId;
    frame[4] = static_cast<uint8_t>(length);
    frame[5] = static_cast<uint8_t>(length >> 8);
    UbxParser::addChecksum(frame);
    return frame;
}

}  // namespace


class NavPvtTest : public ::testing::Test
{
protected:
    std::vector<uint8_t> buildPvtFrame()
    {
        std::vector<uint8_t> frame(6 + 92, 0);

        // iTOW at offset 6
        uint32_t iTOW = 304245200;
        std::memcpy(&frame[6], &iTOW, 4);

        // year=2025 at offset 10
        uint16_t year = 2025;
        std::memcpy(&frame[10], &year, 2);
        frame[12] = 3;   // month
        frame[13] = 15;  // day
        frame[14] = 12;  // hh
        frame[15] = 30;  // mm
        frame[16] = 45;  // ss
        frame[17] = 0x07; // validDate, validTime, fullyResolved

        // tAcc at offset 18
        int32_t tAcc = 50;
        std::memcpy(&frame[18], &tAcc, 4);

        // nano at offset 22: the epoch lies 50 ns before 12:30:45
        int32_t nano = -50;
        std::memcpy(&frame[22], &nano, 4);

        frame[26] = 0x03; // fixType = Fix3D
        frame[27] = 0x01; // gnssFixOK (bit 0)
        frame[28] = 0xE0; // confirmedAvai, confirmedDate, confirmedTime
        frame[29] = 12;   // numSV

        // lon at offset 30: 12.4567890° → 124567890
        int32_t lon = 124567890;
        std::memcpy(&frame[30], &lon, 4);

        // lat at offset 34: 41.9028000° → 419028000
        int32_t lat = 419028000;
        std::memcpy(&frame[34], &lat, 4);

        // altitude at offset 38: 150000 mm → 150.0 m
        int32_t alt = 150000;
        std::memcpy(&frame[38], &alt, 4);

        // altitudeMSL at offset 42: 148500 mm → 148.5 m
        int32_t altMSL = 148500;
        std::memcpy(&frame[42], &altMSL, 4);

        // hAcc at offset 46: 2500 mm → 2.5 m
        uint32_t hAcc = 2500;
        std::memcpy(&frame[46], &hAcc, 4);

        // vAcc at offset 50: 3200 mm → 3.2 m
        uint32_t vAcc = 3200;
        std::memcpy(&frame[50], &vAcc, 4);

        // velN, velE, velD at offsets 54, 58, 62 in mm/s
        int32_t velN = 1200;
        std::memcpy(&frame[54], &velN, 4);
        int32_t velE = -900;
        std::memcpy(&frame[58], &velE, 4);
        int32_t velD = -35;
        std::memcpy(&frame[62], &velD, 4);

        // speed at offset 66: 1500 mm/s → 1.5 m/s
        int32_t speed = 1500;
        std::memcpy(&frame[66], &speed, 4);

        // heading at offset 70: 18000000 → 180.0 deg
        int32_t heading = 18000000;
        std::memcpy(&frame[70], &heading, 4);

        // sAcc at offset 74: 500 mm/s → 0.5 m/s
        uint32_t sAcc = 500;
        std::memcpy(&frame[74], &sAcc, 4);

        // headAcc at offset 78: 1000000 → 10.0 deg
        uint32_t headAcc = 1000000;
        std::memcpy(&frame[78], &headAcc, 4);

        return frame;
    }
};

TEST_F(NavPvtTest, DeserializesDateAndTime)
{
    auto frame = buildPvtFrame();
    UBX_NAV_PVT msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x07)));
    auto pvt = msg.pvt();

    EXPECT_EQ(pvt.date.year, 2025);
    EXPECT_EQ(pvt.date.month, 3);
    EXPECT_EQ(pvt.date.day, 15);
    EXPECT_TRUE(pvt.date.valid);
    EXPECT_TRUE(pvt.date.confirmed);

    EXPECT_EQ(pvt.utc.hh, 12);
    EXPECT_EQ(pvt.utc.mm, 30);
    EXPECT_EQ(pvt.utc.ss, 45);
    EXPECT_EQ(pvt.utc.nano, -50);
    EXPECT_TRUE(pvt.utc.valid);
    EXPECT_TRUE(pvt.utc.fullyResolved);
    EXPECT_TRUE(pvt.utc.confirmed);
    EXPECT_EQ(pvt.utc.accuracy, 50);

    EXPECT_EQ(pvt.iTOW, 304245200u);
}

TEST_F(NavPvtTest, FlagsFollowEveryCombinationOfBits)
{
    for (int bits = 0; bits < 64; bits++)
    {
        SCOPED_TRACE(bits);
        const bool validDate = bits & 0x01;
        const bool validTime = bits & 0x02;
        const bool fullyResolved = bits & 0x04;
        const bool confirmedAvai = bits & 0x08;
        const bool confirmedDate = bits & 0x10;
        const bool confirmedTime = bits & 0x20;

        auto frame = buildPvtFrame();
        frame[17] = bits & 0x07;
        frame[28] = (bits >> 3) << 5;
        UBX_NAV_PVT msg;
        ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x07)));

        EXPECT_EQ(msg.pvt().date.valid, validDate);
        EXPECT_EQ(msg.pvt().date.confirmed, confirmedAvai && confirmedDate);
        EXPECT_EQ(msg.pvt().utc.valid, validTime);
        EXPECT_EQ(msg.pvt().utc.fullyResolved, fullyResolved);
        EXPECT_EQ(msg.pvt().utc.confirmed, confirmedAvai && confirmedTime);
    }
}

TEST_F(NavPvtTest, UnconfirmedDateAndTimeAreValid)
{
    auto frame = buildPvtFrame();
    frame[28] = 0x20;
    UBX_NAV_PVT msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x07)));

    EXPECT_TRUE(msg.pvt().date.valid);
    EXPECT_FALSE(msg.pvt().date.confirmed);
    EXPECT_TRUE(msg.pvt().utc.valid);
    EXPECT_FALSE(msg.pvt().utc.confirmed);
}

TEST_F(NavPvtTest, TimeNotFullyResolvedIsValid)
{
    auto frame = buildPvtFrame();
    frame[17] = 0x03;
    UBX_NAV_PVT msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x07)));

    EXPECT_TRUE(msg.pvt().utc.valid);
    EXPECT_FALSE(msg.pvt().utc.fullyResolved);
}

TEST_F(NavPvtTest, NothingIsConfirmedWithoutConfirmationInfo)
{
    auto frame = buildPvtFrame();
    frame[28] = 0xC0;  // confirmedDate and confirmedTime without confirmedAvai
    UBX_NAV_PVT msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x07)));

    EXPECT_TRUE(msg.pvt().date.valid);
    EXPECT_FALSE(msg.pvt().date.confirmed);
    EXPECT_TRUE(msg.pvt().utc.valid);
    EXPECT_FALSE(msg.pvt().utc.confirmed);
}

TEST_F(NavPvtTest, DeserializesFixInfo)
{
    auto frame = buildPvtFrame();
    UBX_NAV_PVT msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x07)));
    auto pvt = msg.pvt();

    EXPECT_EQ(pvt.fixType, EFixType::Fix3D);
    EXPECT_EQ(pvt.fixStatus, EFixStatus::Active);
    EXPECT_EQ(pvt.fixQuality, EFixQuality::GpsFix2D3D);
    EXPECT_EQ(pvt.satellitesUsedInFix, 12);
}

TEST_F(NavPvtTest, DeserializesPosition)
{
    auto frame = buildPvtFrame();
    UBX_NAV_PVT msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x07)));
    auto pvt = msg.pvt();

    EXPECT_NEAR(pvt.longitude, 12.456789, 0.0000002);
    EXPECT_NEAR(pvt.latitude, 41.9028, 0.0000002);
    EXPECT_NEAR(pvt.altitude, 150.0f, 0.01f);
    EXPECT_NEAR(pvt.altitudeMSL, 148.5f, 0.01f);
}

TEST_F(NavPvtTest, DeserializesAccuracyAndSpeed)
{
    auto frame = buildPvtFrame();
    UBX_NAV_PVT msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x07)));
    auto pvt = msg.pvt();

    EXPECT_NEAR(pvt.horizontalAccuracy, 2.5f, 0.01f);
    EXPECT_NEAR(pvt.verticalAccuracy, 3.2f, 0.01f);
    EXPECT_NEAR(pvt.speedOverGround, 1.5f, 0.01f);
    EXPECT_NEAR(pvt.heading, 180.0f, 0.01f);
    EXPECT_NEAR(pvt.speedAccuracy, 0.5f, 0.01f);
    EXPECT_NEAR(pvt.headingAccuracy, 10.0f, 0.01f);
}

TEST_F(NavPvtTest, DeserializesSignedNedVelocity)
{
    auto frame = buildPvtFrame();
    UBX_NAV_PVT msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x07)));
    EXPECT_FLOAT_EQ(msg.pvt().velocityNorth, 1.2f);
    EXPECT_FLOAT_EQ(msg.pvt().velocityEast, -0.9f);
    EXPECT_FLOAT_EQ(msg.pvt().velocityDown, -0.035f);

    int32_t velN = -2500;
    std::memcpy(&frame[54], &velN, 4);
    int32_t velE = 40;
    std::memcpy(&frame[58], &velE, 4);
    int32_t velD = 1001;
    std::memcpy(&frame[62], &velD, 4);
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x07)));
    EXPECT_FLOAT_EQ(msg.pvt().velocityNorth, -2.5f);
    EXPECT_FLOAT_EQ(msg.pvt().velocityEast, 0.04f);
    EXPECT_FLOAT_EQ(msg.pvt().velocityDown, 1.001f);
}

TEST_F(NavPvtTest, CorrectionAgeCodesAboveTwelveMeanAtLeast120s)
{
    for (uint16_t code = 0; code < 16; code++)
    {
        SCOPED_TRACE(code);
        auto frame = buildPvtFrame();
        const uint16_t flags3 = 0xFFE1 | (code << 1);
        std::memcpy(&frame[84], &flags3, 2);
        UBX_NAV_PVT msg;
        ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x07)));

        EXPECT_EQ(msg.pvt().lastCorrectionAge,
            ECorrectionAge(std::min<uint16_t>(code, 12)));
    }
}

TEST_F(NavPvtTest, DGNSSQuality)
{
    auto frame = buildPvtFrame();
    frame[27] = 0x03; // gnssFixOK + diffSoln (bit 1)
    UBX_NAV_PVT msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x07)));
    EXPECT_EQ(msg.pvt().fixQuality, EFixQuality::DGNSS);
}

TEST_F(NavPvtTest, FloatRtkQuality)
{
    auto frame = buildPvtFrame();
    frame[27] = 0x41; // gnssFixOK + carrSoln bit6=1
    UBX_NAV_PVT msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x07)));
    EXPECT_EQ(msg.pvt().fixQuality, EFixQuality::FloatRtk);
}

TEST_F(NavPvtTest, FixedRtkQuality)
{
    auto frame = buildPvtFrame();
    frame[27] = 0x81; // gnssFixOK + carrSoln bit7=1
    UBX_NAV_PVT msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x07)));
    EXPECT_EQ(msg.pvt().fixQuality, EFixQuality::FixedRTK);
}

TEST_F(NavPvtTest, NoFix)
{
    auto frame = buildPvtFrame();
    frame[26] = 0x00; // NoFix
    frame[27] = 0x00;
    UBX_NAV_PVT msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x07)));
    EXPECT_EQ(msg.pvt().fixType, EFixType::NoFix);
    EXPECT_EQ(msg.pvt().fixQuality, EFixQuality::Invalid);
}


TEST(NavDop, DeserializesAllFields)
{
    std::vector<uint8_t> frame(24, 0);

    auto setU16 = [&](size_t off, uint16_t val) {
        std::memcpy(&frame[off], &val, 2);
    };

    uint32_t iTOW = 304245300;
    std::memcpy(&frame[6], &iTOW, 4);
    setU16(10, 150);  // gDOP = 1.50
    setU16(12, 120);  // pDOP = 1.20
    setU16(14, 80);   // tDOP = 0.80
    setU16(16, 100);  // vDOP = 1.00
    setU16(18, 70);   // hDOP = 0.70
    setU16(20, 60);   // nDOP = 0.60
    setU16(22, 50);   // eDOP = 0.50

    UBX_NAV_DOP msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x04)));
    auto dop = msg.dop();

    EXPECT_NEAR(dop.geometric, 1.50f, 0.01f);
    EXPECT_NEAR(dop.position, 1.20f, 0.01f);
    EXPECT_NEAR(dop.time, 0.80f, 0.01f);
    EXPECT_NEAR(dop.vertical, 1.00f, 0.01f);
    EXPECT_NEAR(dop.horizontal, 0.70f, 0.01f);
    EXPECT_NEAR(dop.northing, 0.60f, 0.01f);
    EXPECT_NEAR(dop.easting, 0.50f, 0.01f);
    EXPECT_EQ(dop.iTOW, 304245300u);
}

TEST(NavEoe, DeserializesITOW)
{
    std::vector<uint8_t> frame(6 + 4, 0);
    uint32_t iTOW = 304245400;
    std::memcpy(&frame[6], &iTOW, 4);

    UBX_NAV_EOE msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x61)));
    EXPECT_EQ(msg.iTOW(), 304245400u);
}


class NavSatTest : public ::testing::Test
{
protected:
    std::vector<uint8_t> buildSatFrame(uint8_t numSvs,
        const std::vector<SatelliteInfo>& sats)
    {
        constexpr uint8_t headerSize = 14;
        constexpr uint8_t blockSize = 12;
        std::vector<uint8_t> frame(headerSize + numSvs * blockSize, 0);
        frame[11] = numSvs;

        for (uint8_t i = 0; i < numSvs && i < sats.size(); i++)
        {
            size_t off = headerSize + i * blockSize;
            frame[off + 0] = static_cast<uint8_t>(sats[i].gnssId);
            frame[off + 1] = sats[i].svId;
            frame[off + 2] = sats[i].cno;
            frame[off + 3] = static_cast<uint8_t>(sats[i].elevation);

            int16_t az = sats[i].azimuth;
            std::memcpy(&frame[off + 4], &az, 2);

            uint32_t flags = static_cast<uint8_t>(sats[i].quality) & 0x07;
            if (sats[i].usedInFix) flags |= (1 << 3);
            if (sats[i].healthy) flags |= (1 << 4);
            if (sats[i].diffCorr) flags |= (1 << 6);
            if (sats[i].ephAvail) flags |= (1 << 8);
            if (sats[i].almAvail) flags |= (1 << 9);
            std::memcpy(&frame[off + 8], &flags, 4);
        }
        return frame;
    }
};

TEST_F(NavSatTest, DeserializesOneSatellite)
{
    SatelliteInfo sat {};
    sat.gnssId = EGnssId::GPS;
    sat.svId = 5;
    sat.cno = 42;
    sat.elevation = 45;
    sat.azimuth = 270;
    sat.quality = ESvQuality::CodeAndCarrierLocked3;
    sat.usedInFix = true;
    sat.healthy = true;
    sat.ephAvail = true;

    auto frame = buildSatFrame(1, { sat });
    uint32_t iTOW = 304245500;
    std::memcpy(&frame[6], &iTOW, 4);
    UBX_NAV_SAT msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x35)));

    EXPECT_EQ(msg.iTOW(), 304245500u);
    ASSERT_EQ(msg.satellites().size(), 1u);
    const auto& s = msg.satellites()[0];
    EXPECT_EQ(s.gnssId, EGnssId::GPS);
    EXPECT_EQ(s.svId, 5);
    EXPECT_EQ(s.cno, 42);
    EXPECT_EQ(s.elevation, 45);
    EXPECT_EQ(s.azimuth, 270);
    EXPECT_EQ(s.quality, ESvQuality::CodeAndCarrierLocked3);
    EXPECT_TRUE(s.usedInFix);
    EXPECT_TRUE(s.healthy);
    EXPECT_TRUE(s.ephAvail);
}

TEST_F(NavSatTest, DeserializesMultipleSatellites)
{
    SatelliteInfo gps { .gnssId = EGnssId::GPS, .svId = 1, .cno = 35 };
    SatelliteInfo gal { .gnssId = EGnssId::Galileo, .svId = 10, .cno = 28 };
    SatelliteInfo glo { .gnssId = EGnssId::GLONASS, .svId = 20, .cno = 15 };

    auto frame = buildSatFrame(3, { gps, gal, glo });
    UBX_NAV_SAT msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x35)));

    ASSERT_EQ(msg.satellites().size(), 3u);
    EXPECT_EQ(msg.satellites()[0].gnssId, EGnssId::GPS);
    EXPECT_EQ(msg.satellites()[1].gnssId, EGnssId::Galileo);
    EXPECT_EQ(msg.satellites()[2].gnssId, EGnssId::GLONASS);
}

TEST_F(NavSatTest, ZeroSatellites)
{
    auto frame = buildSatFrame(0, {});
    UBX_NAV_SAT msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x35)));
    EXPECT_TRUE(msg.satellites().empty());
}

TEST_F(NavSatTest, NegativeElevation)
{
    SatelliteInfo sat {};
    sat.elevation = -10;
    auto frame = buildSatFrame(1, { sat });
    UBX_NAV_SAT msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x35)));
    EXPECT_EQ(msg.satellites()[0].elevation, -10);
}

TEST(MonRf, DeserializesTwoBlocksM9)
{
    std::vector<uint8_t> frame(10 + 2 * 24, 0x00);
    frame[7] = 2; // numberOfRfBlocks

    // Block 0: L1
    frame[10] = 0x00; // L1
    frame[11] = 0x01; // jammingState=Ok
    frame[12] = 0x02; // antennaStatus=Ok
    frame[13] = 0x01; // antennaPower=On
    frame[31] = 0x00; // gnssBand 0x00 for M9

    // Block 1: L2/L5
    frame[10 + 24] = 0x01; // L2/L5
    frame[11 + 24] = 0x02; // jammingState=Warning
    frame[12 + 24] = 0x02;
    frame[13 + 24] = 0x01;
    frame[31 + 24] = 0x00;

    UBX_MON_RF msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x0A, 0x38)));
    ASSERT_EQ(msg.rfBlocks().size(), 2u);

    EXPECT_EQ(msg.rfBlocks()[0].id, 0x00);
    EXPECT_EQ(msg.rfBlocks()[0].jammingState, EJammingState::Ok_NoSignificantJamming);
    EXPECT_EQ(msg.rfBlocks()[0].antennaStatus, EAntennaStatus::Ok);
    EXPECT_EQ(msg.rfBlocks()[0].antennaPower, EAntennaPower::On);
    EXPECT_EQ(msg.rfBlocks()[0].gnssBand, EGnssBand::L1);

    EXPECT_EQ(msg.rfBlocks()[1].id, 0x01);
    EXPECT_EQ(msg.rfBlocks()[1].jammingState, EJammingState::Warning_InterferenceVisibleButFixOk);
    EXPECT_EQ(msg.rfBlocks()[1].antennaStatus, EAntennaStatus::Ok);
    EXPECT_EQ(msg.rfBlocks()[1].antennaPower, EAntennaPower::On);
    EXPECT_EQ(msg.rfBlocks()[1].gnssBand, EGnssBand::L2orL5);
}

TEST(MonRf, DeserializesTwoBlocksF10T)
{
    std::vector<uint8_t> frame(10 + 2 * 24, 0x00);
    frame[7] = 2; // numberOfRfBlocks

    // Block 0: L1
    frame[10] = 0x00; // L1
    frame[11] = 0x01; // jammingState=Ok
    frame[12] = 0x02; // antennaStatus=Ok
    frame[13] = 0x01; // antennaPower=On
    frame[31] = 0x01; // gnssBand 0x00 for M9

    // Block 1: L2/L5
    frame[10 + 24] = 0x01; // L2/L5
    frame[11 + 24] = 0x02; // jammingState=Warning
    frame[12 + 24] = 0x02;
    frame[13 + 24] = 0x01;
    frame[31 + 24] = 0x04;

    UBX_MON_RF msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x0A, 0x38)));
    ASSERT_EQ(msg.rfBlocks().size(), 2u);

    EXPECT_EQ(msg.rfBlocks()[0].id, 0x00);
    EXPECT_EQ(msg.rfBlocks()[0].jammingState, EJammingState::Ok_NoSignificantJamming);
    EXPECT_EQ(msg.rfBlocks()[0].antennaStatus, EAntennaStatus::Ok);
    EXPECT_EQ(msg.rfBlocks()[0].antennaPower, EAntennaPower::On);
    EXPECT_EQ(msg.rfBlocks()[0].gnssBand, EGnssBand::L1);

    EXPECT_EQ(msg.rfBlocks()[1].id, 0x01);
    EXPECT_EQ(msg.rfBlocks()[1].jammingState, EJammingState::Warning_InterferenceVisibleButFixOk);
    EXPECT_EQ(msg.rfBlocks()[1].antennaStatus, EAntennaStatus::Ok);
    EXPECT_EQ(msg.rfBlocks()[1].antennaPower, EAntennaPower::On);
    EXPECT_EQ(msg.rfBlocks()[1].gnssBand, EGnssBand::L5);
}


TEST(NavGeofence, DeserializesActiveGeofencing)
{
    std::vector<uint8_t> frame(22, 0);

    // iTOW at offset 6
    uint32_t iTOW = 123456;
    std::memcpy(&frame[6], &iTOW, 4);

    frame[11] = 0x01; // Active
    frame[12] = 2;    // 2 geofences
    frame[13] = 0x01; // combinedState = Inside

    frame[14] = 0x01; // fence 0 = Inside
    frame[16] = 0x02; // fence 1 = Outside

    UBX_NAV_GEOFENCE msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x39)));
    auto nav = msg.nav();

    EXPECT_EQ(nav.iTOW, 123456u);
    EXPECT_EQ(nav.geofencingStatus, EGeofencingStatus::Active);
    EXPECT_EQ(nav.numberOfGeofences, 2);
    EXPECT_EQ(nav.combinedState, EGeofenceStatus::Inside);
    EXPECT_EQ(nav.geofencesStatus[0], EGeofenceStatus::Inside);
    EXPECT_EQ(nav.geofencesStatus[1], EGeofenceStatus::Outside);
}

TEST(NavGeofence, NotAvailable)
{
    std::vector<uint8_t> frame(14, 0);
    frame[11] = 0x00; // NotAvailable

    UBX_NAV_GEOFENCE msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x39)));
    auto nav = msg.nav();

    EXPECT_EQ(nav.geofencingStatus, EGeofencingStatus::NotAvailable);
    EXPECT_EQ(nav.numberOfGeofences, 0);
}

TEST(MonSys, DeserializesPayload)
{
    // 6-byte UBX header (sync, class, id, len) + 24-byte payload
    std::vector<uint8_t> frame(6 + 24, 0x00);

    constexpr size_t off = 6;
    frame[off + 0]  = 0x01;  // msgVer
    frame[off + 1]  = 0x01;  // bootType = ColdStart
    frame[off + 2]  = 42;    // cpuLoad
    frame[off + 3]  = 78;    // cpuLoadMax
    frame[off + 4]  = 30;    // memUsage
    frame[off + 5]  = 55;    // memUsageMax
    frame[off + 6]  = 12;    // ioUsage
    frame[off + 7]  = 90;    // ioUsageMax

    // runTime U4 LE @ +8 -> 0x12345678
    frame[off + 8]  = 0x78;
    frame[off + 9]  = 0x56;
    frame[off + 10] = 0x34;
    frame[off + 11] = 0x12;

    // noticeCount U2 LE @ +12 = 7
    frame[off + 12] = 0x07;
    frame[off + 13] = 0x00;
    // warnCount U2 LE @ +14 = 256
    frame[off + 14] = 0x00;
    frame[off + 15] = 0x01;
    // errorCount U2 LE @ +16 = 3
    frame[off + 16] = 0x03;
    frame[off + 17] = 0x00;

    // tempValue I1 @ +18 = -5
    frame[off + 18] = static_cast<uint8_t>(static_cast<int8_t>(-5));

    UBX_MON_SYS msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x0A, 0x39)));
    const auto& sh = msg.systemHealth();

    EXPECT_TRUE(sh.valid);
    EXPECT_EQ(sh.msgVersion, 1u);
    EXPECT_EQ(sh.bootType, EBootType::ColdStart);
    EXPECT_EQ(sh.cpuLoad, 42u);
    EXPECT_EQ(sh.cpuLoadMax, 78u);
    EXPECT_EQ(sh.memUsage, 30u);
    EXPECT_EQ(sh.memUsageMax, 55u);
    EXPECT_EQ(sh.ioUsage, 12u);
    EXPECT_EQ(sh.ioUsageMax, 90u);
    EXPECT_EQ(sh.runTime, 0x12345678u);
    EXPECT_EQ(sh.noticeCount, 7u);
    EXPECT_EQ(sh.warnCount, 256u);
    EXPECT_EQ(sh.errorCount, 3u);
    EXPECT_EQ(sh.temperatureC, -5);
}

TEST(MonSys, RejectsTruncatedFrame)
{
    std::vector<uint8_t> frame(6 + 10, 0x00);
    UBX_MON_SYS msg;
    EXPECT_FALSE(msg.deserialize(completeFrame(frame, 0x0A, 0x39)));
    EXPECT_FALSE(msg.systemHealth().valid);
}


TEST(CfgValset, SerializesU1)
{
    auto frame = UBX_CFG_VALSET::setU1(0x20640001, 0x04);

    EXPECT_GE(frame.size(), 8u);
    EXPECT_EQ(frame[0], 0xB5);
    EXPECT_EQ(frame[1], 0x62);
    EXPECT_EQ(frame[2], 0x06); // class
    EXPECT_EQ(frame[3], 0x8A); // id

    EXPECT_TRUE(JimmyPaputto::UbxParser::checkFrame(frame));
}

TEST(CfgValset, SerializesU2)
{
    auto frame = UBX_CFG_VALSET::setU2(0x30210001, 1000);
    EXPECT_TRUE(JimmyPaputto::UbxParser::checkFrame(frame));
}

TEST(CfgValset, SerializesU4)
{
    auto frame = UBX_CFG_VALSET::setU4(0x40520001, 115200);
    EXPECT_TRUE(JimmyPaputto::UbxParser::checkFrame(frame));
}

TEST(CfgValset, DifferentLayerRAM)
{
    auto frame = UBX_CFG_VALSET::setU1(0x20640001, 0x01, EUbxMemoryLayer::RAM);
    EXPECT_TRUE(JimmyPaputto::UbxParser::checkFrame(frame));
    EXPECT_EQ(frame[7], 0x01); // layer byte = RAM
}

TEST(CfgValset, DifferentLayerBBR)
{
    auto frame = UBX_CFG_VALSET::setU1(0x20640001, 0x01, EUbxMemoryLayer::BBR);
    EXPECT_TRUE(JimmyPaputto::UbxParser::checkFrame(frame));
    EXPECT_EQ(frame[7], 0x02); // layer byte = BBR
}

TEST(CfgRst, HotStartFrame)
{
    const auto frame = UBX_CFG_RST::hotStart();
    EXPECT_TRUE(JimmyPaputto::UbxParser::checkFrame(frame));
    const std::vector<uint8_t> expected = {
        0xB5, 0x62, 0x06, 0x04, 0x04, 0x00, 0x00, 0x00, 0x01, 0x00, 0x0F, 0x66
    };
    EXPECT_EQ(frame, expected);
}

TEST(UbxCfgCfg, LoadSavedRestoresEverySection)
{
    const auto frame = UBX_CFG_CFG::loadSaved();

    ASSERT_EQ(frame.size(), 20u);
    EXPECT_EQ(frame[4], 12);
    for (size_t i = 6; i < 14; i++)
        EXPECT_EQ(frame[i], 0) << "clearMask and saveMask must stay empty";
    EXPECT_EQ(frame[14], 0xFF);
    EXPECT_EQ(frame[15], 0xFF);
}

TEST(CfgRst, StartGnssFrame)
{
    const auto frame = UBX_CFG_RST::startGnss();
    EXPECT_TRUE(JimmyPaputto::UbxParser::checkFrame(frame));
    const std::vector<uint8_t> expected = {
        0xB5, 0x62, 0x06, 0x04, 0x04, 0x00, 0x00, 0x00, 0x09, 0x00, 0x17, 0x76
    };
    EXPECT_EQ(frame, expected);
}

namespace
{

void appendCfgKey(std::vector<uint8_t>& frame, uint32_t key,
    std::initializer_list<uint8_t> value)
{
    for (int shift = 0; shift < 32; shift += 8)
        frame.push_back(static_cast<uint8_t>(key >> shift));
    frame.insert(frame.end(), value);
}

// Header (sync, class, id, length) + version, layer, position
std::vector<uint8_t> valgetResponseHeader()
{
    return { 0xB5, 0x62, 0x06, 0x8B, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00 };
}

}  // namespace

TEST(CfgKeys, KeySizeFromKeyId)
{
    EXPECT_EQ(UbxCfgKeys::keySize(UbxCfgKeys::CFG_SPI_ENABLED), 1);  // L
    EXPECT_EQ(UbxCfgKeys::keySize(UbxCfgKeys::CFG_SPI_MAXFF), 1);    // U1
    EXPECT_EQ(UbxCfgKeys::keySize(UbxCfgKeys::CFG_RATE_MEAS), 2);    // U2
    EXPECT_EQ(UbxCfgKeys::keySize(UbxCfgKeys::CFG_UART1_BAUDRATE), 4);
    EXPECT_EQ(UbxCfgKeys::keySize(UbxCfgKeys::CFG_TP_DUTY_TP1), 8);  // R8
    EXPECT_EQ(UbxCfgKeys::keySize(0x00000001), 0);
    EXPECT_EQ(UbxCfgKeys::keySize(0x60000001), 0);
    EXPECT_EQ(UbxCfgKeys::keySize(0x70000001), 0);
}

// Startup verifies every written key with VALGET, so a response it cannot
// parse fails start().
TEST(CfgValget, DeserializesNavigationFilterKeys)
{
    auto frame = valgetResponseHeader();
    appendCfgKey(frame, UbxCfgKeys::CFG_NAVSPG_FIXMODE, {0x03});
    appendCfgKey(frame, UbxCfgKeys::CFG_NAVSPG_OUTFIL_PDOP, {0xFA, 0x00});
    appendCfgKey(frame, UbxCfgKeys::CFG_NAVSPG_OUTFIL_TDOP, {0xFA, 0x00});
    appendCfgKey(frame, UbxCfgKeys::CFG_NAVSPG_OUTFIL_PACC, {0x64, 0x00});
    appendCfgKey(frame, UbxCfgKeys::CFG_NAVSPG_OUTFIL_TACC, {0x5E, 0x01});

    UBX_CFG_VALGET msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x06, 0x8B)));
    const auto& data = msg.configData();
    ASSERT_EQ(data.size(), 5u);
    EXPECT_EQ(data[0].key, UbxCfgKeys::CFG_NAVSPG_FIXMODE);
    EXPECT_EQ(data[0].value, (std::vector<uint8_t>{0x03}));
    EXPECT_EQ(data[1].value, (std::vector<uint8_t>{0xFA, 0x00}));
    EXPECT_EQ(data[2].value, (std::vector<uint8_t>{0xFA, 0x00}));
    EXPECT_EQ(data[3].value, (std::vector<uint8_t>{0x64, 0x00}));
    EXPECT_EQ(data[4].key, UbxCfgKeys::CFG_NAVSPG_OUTFIL_TACC);
    EXPECT_EQ(data[4].value, (std::vector<uint8_t>{0x5E, 0x01}));
}

// Keys the library never names (e.g. a newer firmware's) still parse,
// because the value size comes from the key ID.
TEST(CfgValget, DeserializesKeysOutsideUbxCfgKeys)
{
    auto frame = valgetResponseHeader();
    appendCfgKey(frame, 0x10FF0001, {0x01});
    appendCfgKey(frame, 0x30FF0002, {0x34, 0x12});
    appendCfgKey(frame, 0x40FF0003, {0x78, 0x56, 0x34, 0x12});
    appendCfgKey(frame, 0x50FF0004, {1, 2, 3, 4, 5, 6, 7, 8});

    UBX_CFG_VALGET msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x06, 0x8B)));
    const auto& data = msg.configData();
    ASSERT_EQ(data.size(), 4u);
    EXPECT_EQ(data[0].value.size(), 1u);
    EXPECT_EQ(msg.getConfigValue(0x30FF0002),
        (std::vector<uint8_t>{0x34, 0x12}));
    EXPECT_EQ(msg.getConfigValue(0x40FF0003),
        (std::vector<uint8_t>{0x78, 0x56, 0x34, 0x12}));
    EXPECT_EQ(data[3].value, (std::vector<uint8_t>{1, 2, 3, 4, 5, 6, 7, 8}));
}

// A reserved size code leaves no way to find the next key, so the whole
// response is rejected and the previous one kept.
TEST(CfgValget, RejectsReservedSizeCode)
{
    auto good = valgetResponseHeader();
    appendCfgKey(good, UbxCfgKeys::CFG_RATE_MEAS, {0xE8, 0x03});
    auto bad = valgetResponseHeader();
    appendCfgKey(bad, UbxCfgKeys::CFG_SPI_ENABLED, {0x01});
    appendCfgKey(bad, 0x60FF0001, {0xAA});

    UBX_CFG_VALGET msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(good, 0x06, 0x8B)));
    EXPECT_FALSE(msg.deserialize(completeFrame(bad, 0x06, 0x8B)));
    ASSERT_EQ(msg.configData().size(), 1u);
    EXPECT_EQ(msg.configData()[0].key, UbxCfgKeys::CFG_RATE_MEAS);
}

TEST(CfgValget, RejectsTruncatedValue)
{
    auto frame = valgetResponseHeader();
    appendCfgKey(frame, UbxCfgKeys::CFG_UART1_BAUDRATE, {0x00, 0xC2, 0x01});

    UBX_CFG_VALGET msg;
    EXPECT_FALSE(msg.deserialize(completeFrame(frame, 0x06, 0x8B)));
    EXPECT_TRUE(msg.configData().empty());
}

// An empty response is not an error: verifying the keys then reports
// what is missing.
TEST(CfgValget, AcceptsResponseWithoutKeys)
{
    UBX_CFG_VALGET msg;
    EXPECT_TRUE(msg.deserialize(completeFrame(valgetResponseHeader(), 0x06, 0x8B)));
    EXPECT_TRUE(msg.configData().empty());
}

namespace
{

struct ReceivedMessage
{
    const char* name;
    EUbxMsg eUbxMsg;
    uint8_t classId;
    uint8_t msgId;
    std::vector<uint8_t> payload;  // the shortest valid payload
};

std::vector<uint8_t> frameWithPayload(const ReceivedMessage& m,
    std::span<const uint8_t> payload)
{
    std::vector<uint8_t> frame(6, 0);
    frame.insert(frame.end(), payload.begin(), payload.end());
    return completeFrame(frame, m.classId, m.msgId);
}

std::vector<uint8_t> payloadWithCount(std::size_t size, std::size_t countAt)
{
    std::vector<uint8_t> payload(size, 0);
    payload[countAt] = 1;
    return payload;
}

std::vector<ReceivedMessage> receivedMessages()
{
    std::vector<uint8_t> valget = { 0x01, 0x00, 0x00, 0x00 };
    appendCfgKey(valget, UbxCfgKeys::CFG_RATE_MEAS, {0xE8, 0x03});

    using enum EUbxMsg;
    return {
        { "ACK-ACK",      UBX_ACK_ACK,      0x05, 0x01, std::vector<uint8_t>(2) },
        { "ACK-NAK",      UBX_ACK_NAK,      0x05, 0x00, std::vector<uint8_t>(2) },
        { "CFG-VALGET",   UBX_CFG_VALGET,   0x06, 0x8B, valget },
        { "MON-RF",       UBX_MON_RF,       0x0A, 0x38, payloadWithCount(4 + 24, 1) },
        { "MON-SPAN",     UBX_MON_SPAN,     0x0A, 0x31, payloadWithCount(4 + 272, 1) },
        { "MON-SYS",      UBX_MON_SYS,      0x0A, 0x39, std::vector<uint8_t>(24) },
        { "MON-VER",      UBX_MON_VER,      0x0A, 0x04, std::vector<uint8_t>(40) },
        { "NAV-DOP",      UBX_NAV_DOP,      0x01, 0x04, std::vector<uint8_t>(18) },
        { "NAV-EOE",      UBX_NAV_EOE,      0x01, 0x61, std::vector<uint8_t>(4) },
        { "NAV-GEOFENCE", UBX_NAV_GEOFENCE, 0x01, 0x39, payloadWithCount(8 + 2, 6) },
        { "NAV-HPPOSLLH", UBX_NAV_HPPOSLLH, 0x01, 0x14, std::vector<uint8_t>(36) },
        { "NAV-PVT",      UBX_NAV_PVT,      0x01, 0x07, std::vector<uint8_t>(92) },
        { "NAV-SAT",      UBX_NAV_SAT,      0x01, 0x35, payloadWithCount(8 + 12, 5) },
        { "TIM-TM2",      UBX_TIM_TM2,      0x0D, 0x03, std::vector<uint8_t>(28) },
    };
}

}  // namespace

// Every message the receiver sends checks its payload size instead of
// reading past the frame, so the parser can drop a short frame.
TEST(UbxFactory, RejectsShortPayloads)
{
    UbxFactory factory;
    for (const auto& m : receivedMessages())
    {
        SCOPED_TRACE(m.name);
        EXPECT_NE(factory.create(m.eUbxMsg, frameWithPayload(m, m.payload)),
            nullptr);

        const std::span<const uint8_t> shorter(
            m.payload.data(), m.payload.size() - 1);
        EXPECT_EQ(factory.create(m.eUbxMsg, frameWithPayload(m, shorter)),
            nullptr);
        EXPECT_EQ(factory.create(m.eUbxMsg, frameWithPayload(m, {})), nullptr);
    }
}

// The length field has to match the frame, or the payload bounds are unknown.
TEST(UbxFactory, RejectsLengthFieldMismatch)
{
    UbxFactory factory;
    for (const auto& m : receivedMessages())
    {
        SCOPED_TRACE(m.name);
        auto frame = frameWithPayload(m, m.payload);
        frame.insert(frame.end() - 2, 0x00);
        EXPECT_EQ(factory.create(m.eUbxMsg, frame), nullptr);
    }
}

// The receiver never sends the messages the library only writes.
TEST(UbxFactory, IgnoresInputOnlyMessages)
{
    UbxFactory factory;
    const auto valset = UBX_CFG_VALSET::setU1(0x20640001, 0x04);
    EXPECT_EQ(factory.create(EUbxMsg::UBX_CFG_VALSET, valset), nullptr);
    EXPECT_EQ(factory.create(EUbxMsg::UBX_CFG_CFG,
        UBX_CFG_CFG::saveToFlash()), nullptr);
    EXPECT_EQ(factory.create(EUbxMsg::END_UBX, valset), nullptr);
}

class NavHpposllhTest : public ::testing::Test
{
protected:
    std::vector<uint8_t> buildHpposllhFrame()
    {
        std::vector<uint8_t> frame(6 + 36, 0);
        const uint32_t iTOW = 304245200;
        std::memcpy(&frame[10], &iTOW, 4);
        const int32_t lon = -1234567890;
        std::memcpy(&frame[14], &lon, 4);
        const int32_t lat = 523456789;
        std::memcpy(&frame[18], &lat, 4);
        const int32_t height = -12345;
        std::memcpy(&frame[22], &height, 4);
        const int32_t hMSL = 45678;
        std::memcpy(&frame[26], &hMSL, 4);
        frame[30] = static_cast<uint8_t>(-55);
        frame[31] = 99;
        frame[32] = static_cast<uint8_t>(-9);
        frame[33] = 5;
        const uint32_t hAcc = 123;
        std::memcpy(&frame[34], &hAcc, 4);
        const uint32_t vAcc = 4567;
        std::memcpy(&frame[38], &vAcc, 4);
        return completeFrame(frame, 0x01, 0x14);
    }
};

TEST_F(NavHpposllhTest, AddsHighPrecisionDigits)
{
    UBX_NAV_HPPOSLLH msg;
    ASSERT_TRUE(msg.deserialize(buildHpposllhFrame()));
    const auto position = msg.position();

    EXPECT_EQ(position.iTOW, 304245200u);
    EXPECT_FALSE(position.invalidLlh);
    EXPECT_NEAR(position.longitude, -123.456789055, 1e-12);
    EXPECT_NEAR(position.latitude, 52.345678999, 1e-12);
    EXPECT_NEAR(position.altitude, -12.3459, 1e-9);
    EXPECT_NEAR(position.altitudeMSL, 45.6785, 1e-9);
    EXPECT_FLOAT_EQ(position.horizontalAccuracy, 0.0123f);
    EXPECT_FLOAT_EQ(position.verticalAccuracy, 0.4567f);
}

TEST_F(NavHpposllhTest, ReadsInvalidLlhFlag)
{
    auto frame = buildHpposllhFrame();
    frame[9] = 0x01;
    UBX_NAV_HPPOSLLH msg;
    ASSERT_TRUE(msg.deserialize(completeFrame(frame, 0x01, 0x14)));

    EXPECT_TRUE(msg.position().invalidLlh);
}

TEST(NavPvtReject, KeepsPreviousStateOnShortFrame)
{
    std::vector<uint8_t> payload(92, 0);
    payload[23] = 12;  // numSV
    ReceivedMessage pvt { "NAV-PVT", EUbxMsg::UBX_NAV_PVT, 0x01, 0x07, payload };

    UBX_NAV_PVT msg;
    ASSERT_TRUE(msg.deserialize(frameWithPayload(pvt, payload)));
    payload[23] = 3;
    payload.pop_back();
    EXPECT_FALSE(msg.deserialize(frameWithPayload(pvt, payload)));
    EXPECT_EQ(msg.pvt().satellitesUsedInFix, 12);
}

TEST(NavSatReject, CountLargerThanPayload)
{
    std::vector<uint8_t> payload(8 + 12, 0);
    payload[5] = 2;  // numSvs claims two satellites, the payload holds one
    ReceivedMessage sat { "NAV-SAT", EUbxMsg::UBX_NAV_SAT, 0x01, 0x35, payload };

    UBX_NAV_SAT msg;
    EXPECT_FALSE(msg.deserialize(frameWithPayload(sat, payload)));
    EXPECT_TRUE(msg.satellites().empty());
}

TEST(NavGeofenceReject, MoreGeofencesThanSupported)
{
    std::vector<uint8_t> payload(8 + 5 * 2, 0);
    payload[5] = 0x01;  // Active
    payload[6] = 5;     // the receiver supports at most 4
    ReceivedMessage geo { "NAV-GEOFENCE", EUbxMsg::UBX_NAV_GEOFENCE, 0x01, 0x39, payload };

    UBX_NAV_GEOFENCE msg;
    EXPECT_FALSE(msg.deserialize(frameWithPayload(geo, payload)));
}
