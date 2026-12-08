/*
 * Jimmy Paputto 2025
 */

#include "ublox/NmeaForwarder.hpp"

#include "ublox/NmeaTime.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <map>
#include <optional>
#include <span>
#include <sstream>


namespace JimmyPaputto
{

namespace
{

const char* gnssIdToGsvTalkerId(EGnssId id)
{
    switch (id)
    {
        case EGnssId::GPS:
        case EGnssId::SBAS:    return "GP";
        case EGnssId::GLONASS: return "GL";
        case EGnssId::Galileo: return "GA";
        case EGnssId::BeiDou:  return "GB";
        case EGnssId::QZSS:    return "GQ";
        default:               return "GP";
    }
}

uint8_t gnssIdToNmeaSystemId(EGnssId id)
{
    switch (id)
    {
        case EGnssId::GPS:
        case EGnssId::SBAS:    return 1;
        case EGnssId::GLONASS: return 2;
        case EGnssId::Galileo: return 3;
        case EGnssId::BeiDou:  return 4;
        case EGnssId::QZSS:    return 5;
        default:               return 1;
    }
}

// NMEA 4.10 positioning mode of RMC: N no fix, A autonomous, D differential,
// F RTK float, R RTK fixed, E dead reckoning.
char rmcPositionMode(const PositionVelocityTime& pvt)
{
    if (pvt.fixStatus != EFixStatus::Active)
        return 'N';

    switch (pvt.fixQuality)
    {
        case EFixQuality::GpsFix2D3D:
        case EFixQuality::PpsFix:        return 'A';
        case EFixQuality::DGNSS:         return 'D';
        case EFixQuality::FloatRtk:      return 'F';
        case EFixQuality::FixedRTK:      return 'R';
        case EFixQuality::DeadReckoning: return 'E';
        default:                         return 'N';
    }
}

int satelliteToNmeaPrn(const SatelliteInfo& sat)
{
    switch (sat.gnssId)
    {
        case EGnssId::GLONASS: return sat.svId + 64;
        default:               return sat.svId;
    }
}

}  // anonymous namespace

NmeaForwarder::NmeaForwarder(const NavigationStore& navigationStore,
    Notifier& navigationNotifier)
:   GpsdForwarder(devicePath),
    navigationStore_(navigationStore),
    navigationNotifier_(navigationNotifier)
{
}

NmeaForwarder::~NmeaForwarder()
{
    stopAndJoin();
}

void NmeaForwarder::forward(std::stop_token stoken)
{
    uint64_t navigationCursor = 0;
    std::optional<uint32_t> lastSecond;

    while (!stoken.stop_requested())
    {
        // Emission is driven by the module's navigation epoch, never by a
        // free-running timer: a sleep_for() loop drifts against the 1 Hz
        // epoch and eventually hands gpsd a sentence describing the previous
        // second, which pairs it with the wrong PPS edge.
        if (!navigationNotifier_.waitForNewGeneration(navigationCursor, stoken))
            return;

        const auto nav = navigationStore_.navigation();

        // gpsd gets one epoch per second: the first one of each second.
        const uint32_t second = nav.pvt.iTOW / 1000;
        if (second == lastSecond)
            continue;
        lastSecond = second;

        const std::string combined = generateNmeaGGA(nav)
            + generateNmeaGSA(nav) + generateNmeaGSV(nav)
            + generateNmeaGST(nav) + generateNmeaRMC(nav)
            + generateNmeaZDA(nav);

        port_.write(std::span<const uint8_t>(
            reinterpret_cast<const uint8_t*>(combined.data()),
            combined.size()));
    }
}

std::string NmeaForwarder::generateNmeaGGA(const Navigation& navigation)
{
    std::ostringstream oss;
    
    std::string sentence = "GNGGA,";
    
    sentence += NmeaTime::time(navigation.pvt) + ",";

    const bool fix = navigation.pvt.fixStatus == EFixStatus::Active;
    sentence += fix ? formatPosition(navigation.pvt) : ",,,,";

    const int quality = fix ? static_cast<int>(navigation.pvt.fixQuality) : 0;
    sentence += std::to_string(quality) + ",";

    sentence += std::to_string(navigation.pvt.satellitesUsedInFix) + ",";

    oss.str("");
    // Two decimals, as in the receiver's own NMEA: one would turn its 99.99
    // for an unknown DOP into 100.0.
    oss << std::fixed << std::setprecision(2) << navigation.dop.horizontal;
    sentence += oss.str() + ",";

    if (fix)
    {
        oss.str("");
        oss << std::fixed << std::setprecision(1)
            << navigation.pvt.altitudeMSL;
        sentence += oss.str() + ",M,";

        const float geoidSep =
            navigation.pvt.altitude - navigation.pvt.altitudeMSL;
        oss.str("");
        oss << std::fixed << std::setprecision(1) << geoidSep;
        sentence += oss.str() + ",M,,";
    }
    else
    {
        sentence += ",,,,,";
    }

    const std::string checksum = calculateNmeaChecksum(sentence);
    return "$" + sentence + "*" + checksum + "\r\n";
}

std::string NmeaForwarder::generateNmeaRMC(const Navigation& navigation)
{
    std::ostringstream oss;

    std::string sentence = "GNRMC,";

    sentence += NmeaTime::time(navigation.pvt) + ",";

    const bool fix = navigation.pvt.fixStatus == EFixStatus::Active;
    sentence += fix ? "A," : "V,";

    if (fix)
    {
        sentence += formatPosition(navigation.pvt);

        constexpr float knotsConversionFactor = 1.94384f;
        const float speedKnots =
            navigation.pvt.speedOverGround * knotsConversionFactor;
        oss.str("");
        oss << std::fixed << std::setprecision(1) << speedKnots;
        sentence += oss.str() + ",";

        oss.str("");
        oss << std::fixed << std::setprecision(1) << navigation.pvt.heading;
        sentence += oss.str() + ",";
    }
    else
    {
        sentence += ",,,,,,";
    }

    // Magnetic variation stays empty. NMEA 4.10 adds the positioning mode and
    // the navigational status, which the receiver does not provide (V).
    sentence += NmeaTime::rmcDate(navigation.pvt) + ",,,"
        + rmcPositionMode(navigation.pvt) + ",V";

    const std::string checksum = calculateNmeaChecksum(sentence);
    return "$" + sentence + "*" + checksum + "\r\n";
}

std::string NmeaForwarder::generateNmeaGSA(const Navigation& navigation)
{
    // No fix until the fix status says so, as in GGA and RMC: right after a
    // start NAV-PVT can report a 2D or 3D fix type without a valid fix.
    int fixType = 1;
    if (navigation.pvt.fixStatus == EFixStatus::Active)
    {
        switch (navigation.pvt.fixType)
        {
            case EFixType::Fix2D: fixType = 2; break;
            case EFixType::Fix3D:
            case EFixType::GnssWithDeadReckoning: fixType = 3; break;
            default: fixType = 1; break;
        }
    }

    std::map<uint8_t, std::vector<int>> usedPrnsBySystem;

    for (const auto& sat : navigation.satellites)
    {
        if (!sat.usedInFix)
            continue;

        if (sat.gnssId == EGnssId::IMES)
            continue;

        const uint8_t sysId = gnssIdToNmeaSystemId(sat.gnssId);
        const int prn = satelliteToNmeaPrn(sat);
        usedPrnsBySystem[sysId].push_back(prn);
    }

    std::ostringstream ossPdop, ossHdop, ossVdop;
    ossPdop << std::fixed << std::setprecision(2) << navigation.dop.position;
    ossHdop << std::fixed << std::setprecision(2) << navigation.dop.horizontal;
    ossVdop << std::fixed << std::setprecision(2) << navigation.dop.vertical;

    std::string result;

    if (usedPrnsBySystem.empty())
    {
        std::string sentence = "GNGSA,A,"
            + std::to_string(fixType) + ",";

        for (int i = 0; i < 12; i++)
            sentence += ",";

        sentence += ossPdop.str() + ","
                  + ossHdop.str() + ","
                  + ossVdop.str() + ",1";

        result += "$" + sentence + "*"
               + calculateNmeaChecksum(sentence) + "\r\n";
    }
    else
    {
        for (const auto& [sysId, prns] : usedPrnsBySystem)
        {
            std::string sentence = "GNGSA,A,"
                + std::to_string(fixType) + ",";

            for (int i = 0; i < 12; i++)
            {
                if (i < static_cast<int>(prns.size()))
                    sentence += std::to_string(prns[i]);
                sentence += ",";
            }

            sentence += ossPdop.str() + ","
                      + ossHdop.str() + ","
                      + ossVdop.str() + ","
                      + std::to_string(sysId);

            result += "$" + sentence + "*"
                   + calculateNmeaChecksum(sentence) + "\r\n";
        }
    }

    return result;
}

std::string NmeaForwarder::generateNmeaGSV(const Navigation& navigation)
{
    std::map<uint8_t, std::vector<const SatelliteInfo*>> groups;

    for (const auto& sat : navigation.satellites)
    {
        if (sat.gnssId == EGnssId::IMES)
            continue;

        // NMEA elevation is 0 to 90. A satellite below the horizon is not in
        // view, and the receiver's own GSV leaves it out.
        if (sat.elevation < 0)
            continue;

        const uint8_t sysId = gnssIdToNmeaSystemId(sat.gnssId);
        groups[sysId].push_back(&sat);
    }

    std::string result;

    for (const auto& [sysId, sats] : groups)
    {
        if (sats.empty())
            continue;

        const char* talkerId = gnssIdToGsvTalkerId(sats[0]->gnssId);
        const int totalSvs = static_cast<int>(sats.size());
        const int totalMsgs = (totalSvs + 3) / 4;

        for (int msgNum = 1; msgNum <= totalMsgs; msgNum++)
        {
            std::string sentence = std::string(talkerId) + "GSV,"
                + std::to_string(totalMsgs) + ","
                + std::to_string(msgNum) + ","
                + std::to_string(totalSvs);

            const int startIdx = (msgNum - 1) * 4;
            const int endIdx = std::min(startIdx + 4, totalSvs);

            for (int i = startIdx; i < endIdx; i++)
            {
                const auto& sat = *sats[i];
                const int prn = satelliteToNmeaPrn(sat);

                std::ostringstream oss;
                oss << std::setfill('0') << std::setw(2) << prn;
                sentence += "," + oss.str();

                sentence += "," + std::to_string(
                    static_cast<int>(sat.elevation));

                oss.str("");
                // NAV-SAT gives 0 to 360, NMEA 000 to 359.
                oss << std::setfill('0') << std::setw(3)
                    << sat.azimuth % 360;
                sentence += "," + oss.str();

                sentence += ",";
                if (sat.cno > 0)
                {
                    oss.str("");
                    oss << std::setfill('0') << std::setw(2)
                        << static_cast<int>(sat.cno);
                    sentence += oss.str();
                }
            }

            const std::string checksum =
                calculateNmeaChecksum(sentence);
            result += "$" + sentence + "*" + checksum + "\r\n";
        }
    }

    return result;
}

std::string NmeaForwarder::generateNmeaGST(const Navigation& navigation)
{
    std::string sentence = "GNGST,";

    sentence += NmeaTime::time(navigation.pvt) + ",";

    // RMS, semi-major, semi-minor, orientation - not available from UBX-NAV-PVT
    sentence += ",,,,";

    // hAcc = sqrt(stdLat^2 + stdLon^2), assuming stdLat ≈ stdLon
    constexpr float invSqrt2 = 0.707107f;
    const float stdLatLon = navigation.pvt.horizontalAccuracy * invSqrt2;

    std::ostringstream oss;
    oss << std::fixed << std::setprecision(3) << stdLatLon;
    sentence += oss.str() + ",";

    oss.str("");
    oss << std::fixed << std::setprecision(3) << stdLatLon;
    sentence += oss.str() + ",";

    oss.str("");
    oss << std::fixed << std::setprecision(3) << navigation.pvt.verticalAccuracy;
    sentence += oss.str();

    const std::string checksum = calculateNmeaChecksum(sentence);
    return "$" + sentence + "*" + checksum + "\r\n";
}

std::string NmeaForwarder::calculateNmeaChecksum(const std::string& sentence)
{
    uint8_t checksum = 0;
    for (const char c : sentence)
        checksum ^= c;

    std::ostringstream oss;
    oss << std::hex << std::uppercase << std::setfill('0')
        << std::setw(2) << (int)checksum;
    return oss.str();
}

std::string NmeaForwarder::formatPosition(const PositionVelocityTime& pvt)
{
    return formatLatitude(pvt.latitude) + (pvt.latitude >= 0 ? ",N," : ",S,")
        + formatLongitude(pvt.longitude)
        + (pvt.longitude >= 0 ? ",E," : ",W,");
}

std::string NmeaForwarder::formatLatitude(const double lat)
{
    const double absLat = std::abs(lat);
    const int degrees = (int)absLat;
    const double minutes = (absLat - degrees) * 60.0;

    std::ostringstream oss;
    oss << std::setfill('0') << std::setw(2) << degrees;
    oss << std::fixed << std::setprecision(5) << std::setfill('0')
        << std::setw(8) << minutes;
    return oss.str();
}

std::string NmeaForwarder::formatLongitude(double lon)
{
    const double absLon = std::abs(lon);
    const int degrees = (int)absLon;
    const double minutes = (absLon - degrees) * 60.0;

    std::ostringstream oss;
    oss << std::setfill('0') << std::setw(3) << degrees;
    oss << std::fixed << std::setprecision(5) << std::setfill('0')
        << std::setw(8) << minutes;
    return oss.str();
}

std::string NmeaForwarder::generateNmeaZDA(const Navigation& navigation)
{
    std::string sentence = "GNZDA,";

    sentence += NmeaTime::time(navigation.pvt) + ",";
    sentence += NmeaTime::zdaDate(navigation.pvt) + ",";

    // Local zone hours and minutes (UTC = 00,00)
    sentence += "00,00";

    const std::string checksum = calculateNmeaChecksum(sentence);
    return "$" + sentence + "*" + checksum + "\r\n";
}

}  // JimmyPaputto
