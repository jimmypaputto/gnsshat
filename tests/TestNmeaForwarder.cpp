#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>

#include "ublox/NmeaForwarder.hpp"


using namespace JimmyPaputto;

namespace
{

std::string sentenceWithChecksum(const std::string& body)
{
    uint8_t checksum = 0;
    for (const char c : body)
        checksum ^= static_cast<uint8_t>(c);

    char hex[3];
    std::snprintf(hex, sizeof(hex), "%02X", checksum);
    return "$" + body + "*" + hex + "\r\n";
}

Navigation navigationWithFix()
{
    Navigation navigation = Navigation();
    navigation.pvt.fixStatus = EFixStatus::Active;
    navigation.pvt.fixQuality = EFixQuality::GpsFix2D3D;
    navigation.pvt.utc = { .hh = 12, .mm = 0, .ss = 4, .nano = 0,
        .valid = true, .fullyResolved = true, .confirmed = true,
        .accuracy = 20 };
    navigation.pvt.date = { .day = 2, .month = 12, .year = 2026,
        .valid = true, .confirmed = true };
    navigation.pvt.latitude = 52.229666667;
    navigation.pvt.longitude = 21.0122;
    navigation.pvt.altitude = 143.9;
    navigation.pvt.altitudeMSL = 110.5;
    navigation.pvt.speedOverGround = 0.1f;
    navigation.pvt.heading = 123.4f;
    navigation.pvt.satellitesUsedInFix = 12;
    navigation.dop.horizontal = 0.8f;
    return navigation;
}

Navigation navigationWithoutFix()
{
    Navigation navigation = navigationWithFix();
    navigation.pvt.fixStatus = EFixStatus::Void;
    navigation.pvt.satellitesUsedInFix = 3;
    navigation.dop.horizontal = 25.5f;
    return navigation;
}

}  // namespace


TEST(NmeaForwarder, GgaWithFixCarriesPositionAndAltitude)
{
    NmeaForwarder forwarder;

    EXPECT_EQ(forwarder.generateNmeaGGA(navigationWithFix()),
        sentenceWithChecksum("GNGGA,120004.00,5213.78000,N,02100.73200,E,"
            "1,12,0.8,110.5,M,33.4,M,,"));
}

TEST(NmeaForwarder, GgaWithoutFixHasEmptyPositionAndQualityZero)
{
    NmeaForwarder forwarder;

    EXPECT_EQ(forwarder.generateNmeaGGA(navigationWithoutFix()),
        sentenceWithChecksum("GNGGA,120004.00,,,,,0,3,25.5,,,,,,"));
}

TEST(NmeaForwarder, RmcWithFixCarriesPositionSpeedAndCourse)
{
    NmeaForwarder forwarder;

    EXPECT_EQ(forwarder.generateNmeaRMC(navigationWithFix(), true),
        sentenceWithChecksum("GNRMC,120004.00,A,5213.78000,N,02100.73200,E,"
            "0.2,123.4,021226,,,A,V"));
}

TEST(NmeaForwarder, RmcWithoutFixHasEmptyPositionSpeedAndCourse)
{
    NmeaForwarder forwarder;

    EXPECT_EQ(forwarder.generateNmeaRMC(navigationWithoutFix(), true),
        sentenceWithChecksum("GNRMC,120004.00,V,,,,,,,021226,,,N,V"));
}

TEST(NmeaForwarder, WithoutFixAndTimeOnlyTheStatusIsLeft)
{
    Navigation navigation = navigationWithoutFix();
    navigation.pvt.utc.valid = false;
    navigation.pvt.date.valid = false;
    NmeaForwarder forwarder;

    EXPECT_EQ(forwarder.generateNmeaRMC(navigation, true),
        sentenceWithChecksum("GNRMC,,V,,,,,,,,,,N,V"));
    EXPECT_EQ(forwarder.generateNmeaGGA(navigation),
        sentenceWithChecksum("GNGGA,,,,,,0,3,25.5,,,,,,"));
}

TEST(NmeaForwarder, RmcPositionModeFollowsFixQuality)
{
    const std::pair<EFixQuality, char> modes[] = {
        { EFixQuality::GpsFix2D3D, 'A' }, { EFixQuality::DGNSS, 'D' },
        { EFixQuality::FloatRtk, 'F' }, { EFixQuality::FixedRTK, 'R' },
        { EFixQuality::DeadReckoning, 'E' }, { EFixQuality::Invalid, 'N' } };
    NmeaForwarder forwarder;

    for (const auto& [quality, mode] : modes)
    {
        Navigation navigation = navigationWithFix();
        navigation.pvt.fixQuality = quality;
        const std::string rmc = forwarder.generateNmeaRMC(navigation, true);
        SCOPED_TRACE(rmc);
        EXPECT_NE(rmc.find(std::string(",021226,,,") + mode + ",V*"),
            std::string::npos);
    }
}

TEST(NmeaForwarder, NoTimeWithoutValidDate)
{
    Navigation navigation = navigationWithFix();
    navigation.pvt.date.valid = false;
    NmeaForwarder forwarder;

    EXPECT_EQ(forwarder.generateNmeaRMC(navigation, true),
        sentenceWithChecksum("GNRMC,,A,5213.78000,N,02100.73200,E,"
            "0.2,123.4,,,,A,V"));
    EXPECT_EQ(forwarder.generateNmeaGGA(navigation),
        sentenceWithChecksum("GNGGA,,5213.78000,N,02100.73200,E,"
            "1,12,0.8,110.5,M,33.4,M,,"));
    EXPECT_EQ(forwarder.generateNmeaZDA(navigation),
        sentenceWithChecksum("GNZDA,,,,,00,00"));
}

TEST(NmeaForwarder, RmcLeavesAStaleCourseEmpty)
{
    NmeaForwarder forwarder;

    EXPECT_EQ(forwarder.generateNmeaRMC(navigationWithFix(), false),
        sentenceWithChecksum("GNRMC,120004.00,A,5213.78000,N,02100.73200,E,"
            "0.2,,021226,,,A,V"));
}

TEST(NmeaForwarder, CourseIsFreshWhenTheHeadingChangedWithinASecond)
{
    PositionVelocityTime previous{};
    previous.iTOW = 302'400'000;
    previous.heading = 271.8f;
    PositionVelocityTime current = previous;
    current.iTOW = previous.iTOW + 1000;

    EXPECT_FALSE(NmeaForwarder::isCourseFresh(std::nullopt, current));
    EXPECT_FALSE(NmeaForwarder::isCourseFresh(previous, current));

    current.heading = 271.9f;
    EXPECT_TRUE(NmeaForwarder::isCourseFresh(previous, current));
}

TEST(NmeaForwarder, CourseIsPassedOnWhenThePreviousEpochIsNotOneSecondBefore)
{
    PositionVelocityTime previous{};
    previous.iTOW = 302'400'000;
    previous.heading = 35.05f;
    PositionVelocityTime current = previous;

    current.iTOW = previous.iTOW + 100;   // above 1 Hz
    EXPECT_TRUE(NmeaForwarder::isCourseFresh(previous, current));

    current.iTOW = previous.iTOW + 2000;  // an epoch skipped at 1 Hz
    EXPECT_TRUE(NmeaForwarder::isCourseFresh(previous, current));
}

TEST(NmeaForwarder, CourseFreshnessCrossesTheEndOfTheWeek)
{
    PositionVelocityTime previous{};
    previous.iTOW = 604'799'000;
    previous.heading = 90.0f;
    PositionVelocityTime current = previous;
    current.iTOW = 0;

    EXPECT_FALSE(NmeaForwarder::isCourseFresh(previous, current));
}

TEST(NmeaForwarder, GsaHasNoFixTypeWithoutAFix)
{
    Navigation navigation = navigationWithFix();
    navigation.pvt.fixType = EFixType::Fix3D;
    navigation.satellites = { SatelliteInfo{ .gnssId = EGnssId::GPS,
        .svId = 10, .cno = 30, .elevation = 45, .azimuth = 90,
        .usedInFix = true } };
    NmeaForwarder forwarder;

    EXPECT_EQ(forwarder.generateNmeaGSA(navigation).rfind("$GNGSA,A,3,10,", 0),
        0u);

    navigation.pvt.fixStatus = EFixStatus::Void;
    EXPECT_EQ(forwarder.generateNmeaGSA(navigation).rfind("$GNGSA,A,1,10,", 0),
        0u);
}

TEST(NmeaForwarder, GsvKeepsAzimuthBelow360AndLeavesOutSatellitesBelowHorizon)
{
    Navigation navigation = navigationWithFix();
    navigation.satellites = {
        SatelliteInfo{ .gnssId = EGnssId::GPS, .svId = 10, .cno = 30,
            .elevation = 45, .azimuth = 360 },
        SatelliteInfo{ .gnssId = EGnssId::GLONASS, .svId = 24, .cno = 0,
            .elevation = -1, .azimuth = 358 } };
    NmeaForwarder forwarder;

    EXPECT_EQ(forwarder.generateNmeaGSV(navigation),
        sentenceWithChecksum("GPGSV,1,1,1,10,45,000,30"));
}
