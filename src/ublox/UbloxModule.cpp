/*
 * Jimmy Paputto 2026
 */

#include "ublox/UbloxModule.hpp"

#include <array>
#include <cstdio>
#include <span>


namespace JimmyPaputto
{

namespace
{

constexpr uint8_t sysGps     = 1 << 0;
constexpr uint8_t sysGalileo = 1 << 1;
constexpr uint8_t sysBeidou  = 1 << 2;
constexpr uint8_t sysGlonass = 1 << 3;

struct RateLimit
{
    uint8_t systems;
    uint16_t rate_Hz;
};

// NEO-M9N-00B data sheet (UBX-19014285 R08), tables 1 and 2
constexpr std::array<RateLimit, 1> m9nRateLimits {{
    { sysGps | sysGalileo | sysBeidou | sysGlonass, 25 }
}};

// NEO-F9P-15B data sheet (UBX-22021920 R04), table 2
constexpr std::array<RateLimit, 6> f9pRateLimits {{
    { sysGps | sysGalileo | sysBeidou | sysGlonass, 7 },
    { sysGps | sysGalileo | sysBeidou, 8 },
    { sysGps | sysGalileo, 14 },
    { sysGps | sysGlonass, 20 },
    { sysGps | sysBeidou, 11 },
    { sysGps, 25 }
}};

constexpr std::array<RateLimit, 6> f9pRtkRateLimits {{
    { sysGps | sysGalileo | sysBeidou | sysGlonass, 7 },
    { sysGps | sysGalileo | sysBeidou, 8 },
    { sysGps | sysGalileo, 14 },
    { sysGps | sysGlonass, 15 },
    { sysGps | sysBeidou, 10 },
    { sysGps, 25 }
}};

// NEO-F10T data sheet (UBX-22022576 R06), table 3
constexpr std::array<RateLimit, 4> f10tRateLimits {{
    { sysGps | sysGalileo | sysBeidou, 8 },
    { sysGps | sysGalileo, 8 },
    { sysGps | sysBeidou, 8 },
    { sysGps, 10 }
}};

uint8_t majorSystems(const GnssConfig::Constellations& constellations)
{
    return (constellations.gps ? sysGps : 0)
        | (constellations.galileo ? sysGalileo : 0)
        | (constellations.beidou ? sysBeidou : 0)
        | (constellations.glonass ? sysGlonass : 0);
}

}  // namespace

GnssConfig::Constellations createDefaultsConstellations(
    const EUbloxModule module)
{
    GnssConfig::Constellations constellations{};
    constellations.glonass = module != EUbloxModule::F10T;
    return constellations;
}

bool checkConstellations(const EUbloxModule module,
    const std::optional<GnssConfig::Constellations>& constellations)
{
    if (!constellations.has_value())
    {
        return true;
    }

    if (majorSystems(*constellations) == 0)
    {
        fprintf(
            stderr,
            "[GnssConfig] No constellation enabled, at least one of GPS, "
            "Galileo, BeiDou and GLONASS is needed\r\n"
        );
        return false;
    }

    if ((constellations->qzss || constellations->sbas) && !constellations->gps)
    {
        fprintf(
            stderr,
            "[GnssConfig] QZSS and SBAS need GPS - disable them too\r\n"
        );
        return false;
    }

    if (constellations->glonass && module == EUbloxModule::F10T)
    {
        fprintf(
            stderr,
            "[GnssConfig] GLONASS is not supported on this HAT - disable it\r\n"
        );
        return false;
    }

    return true;
}

bool checkMeasurementRate(const uint16_t measurementRate,
    const EUbloxModule module,
    std::optional<GnssConfig::Constellations> constellations,
    const std::optional<RtkConfig>& rtk)
{
    if (constellations == std::nullopt)
        constellations = createDefaultsConstellations(module);

    std::span<const RateLimit> rateLimits = m9nRateLimits;
    if (module == EUbloxModule::F9P)
        rateLimits = rtk.has_value() ? f9pRtkRateLimits : f9pRateLimits;
    else if (module == EUbloxModule::F10T)
        rateLimits = f10tRateLimits;

    const auto systems = majorSystems(*constellations);
    uint16_t limit_Hz = rateLimits.front().rate_Hz;
    for (const auto& rateLimit : rateLimits)
    {
        if (rateLimit.systems == systems)
            limit_Hz = rateLimit.rate_Hz;
    }

    if (measurementRate < 1 || measurementRate > limit_Hz)
    {
        fprintf(
            stderr,
            "[GnssConfig] Invalid measurement rate: %d, "
            "should be 1 - %d Hz with these constellations%s\r\n",
            measurementRate,
            limit_Hz,
            rtk.has_value() ? " and RTK" : ""
        );
        return false;
    }
    return true;
}

}  // JimmyPaputto
