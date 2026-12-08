/*
 * Jimmy Paputto 2026
 */

#include <gtest/gtest.h>

#include "ublox/NmeaTime.hpp"

using namespace JimmyPaputto;

namespace
{

PositionVelocityTime epoch(uint16_t year, uint8_t month, uint8_t day,
    uint8_t hh, uint8_t mm, uint8_t ss, int32_t nano)
{
    PositionVelocityTime pvt{};
    pvt.date = { .day = day, .month = month, .year = year, .valid = true,
        .confirmed = true };
    pvt.utc.hh = hh;
    pvt.utc.mm = mm;
    pvt.utc.ss = ss;
    pvt.utc.nano = nano;
    pvt.utc.valid = true;
    return pvt;
}

}  // namespace

TEST(NmeaTime, TenthsOfA10HzEpoch)
{
    const auto pvt = epoch(2026, 12, 2, 12, 0, 4, 900'000'123);

    EXPECT_EQ(NmeaTime::time(pvt), "120004.90");
    EXPECT_EQ(NmeaTime::rmcDate(pvt), "021226");
    EXPECT_EQ(NmeaTime::zdaDate(pvt), "02,12,2026");
}

// gpsd takes the whole second of this time for the PPS edge it pairs it
// with: truncating 12:00:04.99999995 to 120004.99 would name the wrong one.
TEST(NmeaTime, NanoJustBelowZeroStaysOnItsSecond)
{
    const auto pvt = epoch(2026, 12, 2, 12, 0, 5, -50);

    EXPECT_EQ(NmeaTime::time(pvt), "120005.00");
}

TEST(NmeaTime, RoundingCarriesIntoTheNextMinute)
{
    const auto pvt = epoch(2026, 12, 2, 12, 59, 59, 999'000'000);

    EXPECT_EQ(NmeaTime::time(pvt), "130000.00");
}

TEST(NmeaTime, RoundingCarriesIntoTheNextYear)
{
    const auto pvt = epoch(2026, 12, 31, 23, 59, 59, 999'000'000);

    EXPECT_EQ(NmeaTime::time(pvt), "000000.00");
    EXPECT_EQ(NmeaTime::rmcDate(pvt), "010127");
    EXPECT_EQ(NmeaTime::zdaDate(pvt), "01,01,2027");
}

TEST(NmeaTime, NegativeNanoAtMidnightBelongsToThePreviousDay)
{
    const auto pvt = epoch(2027, 1, 1, 0, 0, 0, -200'000'000);

    EXPECT_EQ(NmeaTime::time(pvt), "235959.80");
    EXPECT_EQ(NmeaTime::rmcDate(pvt), "311226");
    EXPECT_EQ(NmeaTime::zdaDate(pvt), "31,12,2026");
}

TEST(NmeaTime, NoTimeWithoutValidDate)
{
    auto pvt = epoch(0, 0, 0, 23, 59, 59, 999'000'000);
    pvt.date.valid = false;

    EXPECT_EQ(NmeaTime::time(pvt), "");
    EXPECT_EQ(NmeaTime::rmcDate(pvt), "");
    EXPECT_EQ(NmeaTime::zdaDate(pvt), ",,");
}

TEST(NmeaTime, NoFieldsWithoutValidTime)
{
    auto pvt = epoch(2026, 12, 2, 12, 0, 4, 0);
    pvt.utc.valid = false;

    EXPECT_EQ(NmeaTime::time(pvt), "");
    EXPECT_EQ(NmeaTime::rmcDate(pvt), "");
    EXPECT_EQ(NmeaTime::zdaDate(pvt), ",,");
}
