/*
 * Jimmy Paputto 2026
 */

#ifndef JIMMY_PAPUTTO_NMEA_TIME_HPP_
#define JIMMY_PAPUTTO_NMEA_TIME_HPP_

#include <chrono>
#include <cstdio>
#include <string>

#include "ublox/PositionVelocityTime.hpp"


// Time and date fields of the NMEA sentences, at the 1/100 s resolution of
// NMEA. NAV-PVT gives the epoch time as hh:mm:ss plus a signed nano, so
// rounding can carry into the next second and on into the date. It has to
// round, not truncate: the epoch at the top of the second can have a nano a
// few ns below zero, and gpsd pairs the PPS edge with the whole second of the
// time it reads.
namespace JimmyPaputto::NmeaTime
{

using Centiseconds = std::chrono::duration<int64_t, std::centi>;

struct Rounded
{
    std::chrono::year_month_day date;
    std::chrono::hh_mm_ss<Centiseconds> time;
};

inline Rounded round(const PositionVelocityTime& pvt)
{
    using namespace std::chrono;
    const year_month_day date{year{pvt.date.year}, month{pvt.date.month},
        day{pvt.date.day}};
    // Without a valid date only the time of day is used, on any day.
    const sys_days epochDay = pvt.date.valid && date.ok() ? sys_days{date}
        : sys_days{};
    const auto exact = epochDay + hours{pvt.utc.hh} + minutes{pvt.utc.mm}
        + seconds{pvt.utc.ss} + nanoseconds{pvt.utc.nano};
    const auto rounded = std::chrono::round<Centiseconds>(exact);
    const auto roundedDay = floor<days>(rounded);
    return { year_month_day{roundedDay},
        hh_mm_ss<Centiseconds>{rounded - roundedDay} };
}

// hhmmss.ss; empty without a valid time and date. gpsd cannot use a time of
// day before RMC or ZDA has given it a year, and a stream of sentences with a
// time but no date makes it misplace the end of the epoch for good: it then
// reports a fix after nearly every sentence.
inline std::string time(const PositionVelocityTime& pvt)
{
    if (!pvt.utc.valid || !pvt.date.valid)
        return "";

    const auto rounded = round(pvt).time;
    char buffer[16];
    snprintf(buffer, sizeof(buffer), "%02d%02d%02d.%02d",
        static_cast<int>(rounded.hours().count()),
        static_cast<int>(rounded.minutes().count()),
        static_cast<int>(rounded.seconds().count()),
        static_cast<int>(rounded.subseconds().count()));
    return buffer;
}

// ddmmyy, as in RMC; empty without a valid date and time.
inline std::string rmcDate(const PositionVelocityTime& pvt)
{
    if (!pvt.date.valid || !pvt.utc.valid)
        return "";

    const auto date = round(pvt).date;
    char buffer[16];
    snprintf(buffer, sizeof(buffer), "%02u%02u%02d",
        static_cast<unsigned>(date.day()),
        static_cast<unsigned>(date.month()),
        static_cast<int>(date.year()) % 100);
    return buffer;
}

// dd,mm,yyyy, as in ZDA; three empty fields without a valid date and time.
inline std::string zdaDate(const PositionVelocityTime& pvt)
{
    if (!pvt.date.valid || !pvt.utc.valid)
        return ",,";

    const auto date = round(pvt).date;
    char buffer[16];
    snprintf(buffer, sizeof(buffer), "%02u,%02u,%04d",
        static_cast<unsigned>(date.day()),
        static_cast<unsigned>(date.month()),
        static_cast<int>(date.year()));
    return buffer;
}

}  // JimmyPaputto::NmeaTime

#endif  // JIMMY_PAPUTTO_NMEA_TIME_HPP_
