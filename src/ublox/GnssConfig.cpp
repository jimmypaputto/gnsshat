/*
 * Jimmy Paputto 2023
 */

#include "ublox/GnssConfig.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <span>
#include <string>

#include "common/Utils.hpp"


namespace JimmyPaputto
{

namespace
{

// The systems that the data sheets list in their rate tables. QZSS and SBAS
// are in there with GPS, so they make no difference.
constexpr uint8_t sysGps     = 1 << 0;
constexpr uint8_t sysGalileo = 1 << 1;
constexpr uint8_t sysBeidou  = 1 << 2;
constexpr uint8_t sysGlonass = 1 << 3;

struct RateLimit
{
    uint8_t systems;
    uint16_t pvt_Hz;
    uint16_t rtk_Hz;
};

// NEO-M9N-00B data sheet (UBX-19014285 R08), tables 1 and 2.
constexpr std::array<RateLimit, 1> m9nRateLimits {{
    { sysGps | sysGalileo | sysBeidou | sysGlonass, 25, 25 },
}};

// NEO-F9P-15B data sheet (UBX-22021920 R04), table 2.
constexpr std::array<RateLimit, 6> f9pRateLimits {{
    { sysGps | sysGalileo | sysBeidou | sysGlonass, 7, 7 },
    { sysGps | sysGalileo | sysBeidou, 8, 8 },
    { sysGps | sysGalileo, 14, 14 },
    { sysGps | sysGlonass, 20, 15 },
    { sysGps | sysBeidou, 11, 10 },
    { sysGps, 25, 25 },
}};

// NEO-F10T data sheet (UBX-22022576 R06), table 3.
constexpr std::array<RateLimit, 4> f10tRateLimits {{
    { sysGps | sysGalileo | sysBeidou, 8, 8 },
    { sysGps | sysGalileo, 8, 8 },
    { sysGps | sysBeidou, 8, 8 },
    { sysGps, 10, 10 },
}};

std::span<const RateLimit> rateLimits(const EUbloxModule module)
{
    switch (module)
    {
        case EUbloxModule::M9N:  return m9nRateLimits;
        case EUbloxModule::F9P:  return f9pRateLimits;
        case EUbloxModule::F10T: return f10tRateLimits;
    }
    return {};
}

const char* moduleName(const EUbloxModule module)
{
    switch (module)
    {
        case EUbloxModule::M9N:  return "NEO-M9N";
        case EUbloxModule::F9P:  return "NEO-F9P";
        case EUbloxModule::F10T: return "NEO-F10T";
    }
    return "module";
}

uint8_t majorSystems(const GnssConfig::Constellations& constellations)
{
    return (constellations.gps ? sysGps : 0)
        | (constellations.galileo ? sysGalileo : 0)
        | (constellations.beidou ? sysBeidou : 0)
        | (constellations.glonass ? sysGlonass : 0);
}

std::string names(const GnssConfig::Constellations& constellations)
{
    std::string result;
    const auto add = [&result](const bool used, const char* name) {
        if (!used)
            return;
        if (!result.empty())
            result += '+';
        result += name;
    };
    add(constellations.gps, "GPS");
    add(constellations.galileo, "Galileo");
    add(constellations.beidou, "BeiDou");
    add(constellations.glonass, "GLONASS");
    return result;
}

}  // namespace

bool checkMeasurementRate(const uint16_t measurementRate)
{
    if (measurementRate > 25 || measurementRate < 1)
    {
        fprintf(
            stderr,
            "[GnssConfig] Invalid measurement rate: %d, "
            "should be 1 - 25 Hz\r\n",
            measurementRate
        );
        return false;
    }
    return true;
}

GnssConfig::Constellations constellationsInUse(const EUbloxModule module,
    const std::optional<GnssConfig::Constellations>& constellations)
{
    if (constellations.has_value())
        return *constellations;

    GnssConfig::Constellations all{};
    all.glonass = module != EUbloxModule::F10T;
    return all;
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

uint16_t maxMeasurementRate_Hz(const EUbloxModule module,
    const GnssConfig& config)
{
    const auto systems = majorSystems(
        constellationsInUse(module, config.constellations)
    );

    // Fewer systems are less work, so a combination missing from the table
    // can run as fast as the fastest listed one that contains it.
    uint16_t limit_Hz = 0;
    for (const auto& row : rateLimits(module))
    {
        if ((row.systems & systems) != systems)
            continue;
        limit_Hz = std::max(
            limit_Hz, config.rtk.has_value() ? row.rtk_Hz : row.pvt_Hz
        );
    }
    return limit_Hz;
}

bool checkMeasurementRate(const EUbloxModule module, const GnssConfig& config)
{
    if (!checkMeasurementRate(config.measurementRate_Hz))
    {
        return false;
    }

    const auto limit_Hz = maxMeasurementRate_Hz(module, config);
    if (config.measurementRate_Hz > limit_Hz)
    {
        const auto inUse = constellationsInUse(module, config.constellations);
        fprintf(
            stderr,
            "[GnssConfig] Invalid measurement rate: %u Hz, %s with %s%s "
            "allows up to %u Hz\r\n",
            static_cast<unsigned>(config.measurementRate_Hz),
            moduleName(module),
            names(inUse).c_str(),
            config.rtk.has_value() ? " and RTK" : "",
            static_cast<unsigned>(limit_Hz)
        );
        return false;
    }
    return true;
}

bool checkGeofencing(const std::optional<GnssConfig::Geofencing>& geofencing)
{
    if (!geofencing.has_value())
    {
        return true;
    }

    if (geofencing->confidenceLevel > 5)
    {
        fprintf(
            stderr,
            "[GnssConfig] Invalid confidence level: %d, "
            "should be 0 (lowest) - 5 (highest)\r\n",
            geofencing->confidenceLevel
        );
        return false;
    }

    if (geofencing->geofences.empty())
    {
        fprintf(
            stderr,
            "[GnssConfig] Geofencing enabled but no geofences defined, "
            "use std::nullopt to disable geofencing\r\n"
        );
        return false;
    }

    if (geofencing->geofences.size() > 4)
    {
        fprintf(
            stderr,
            "[GnssConfig] Invalid number of geofences: %d, should be 0 - 4\r\n",
            static_cast<int>(geofencing->geofences.size())
        );
        return false;
    }

    for (const auto& geofence : geofencing->geofences)
    {
        if (geofence.lat > 90 || geofence.lat < -90)
        {
            fprintf(
                stderr,
                "[GnssConfig] Invalid geofence latitude: %f, "
                "should be -90.0 - 90.0\r\n",
                geofence.lat
            );
            return false;
        }

        if (geofence.lon > 180 || geofence.lon < -180)
        {
            fprintf(
                stderr,
                "[GnssConfig] Invalid geofence longitude: %f, "
                "should be -180.0 - 180.0\r\n",
                geofence.lon
            );
            return false;
        }

        if (geofence.radius <= 0.0)
        {
            fprintf(
                stderr,
                "[GnssConfig] Invalid radius: %.2f, should be >0.00\r\n",
                geofence.radius
            );
            return false;
        }
    }

    return true;
}

bool checkTiming(const std::optional<TimingConfig>& timing)
{
    if (!timing.has_value())
    {
        return true;
    }

    if (!timing->enableTimeMark && !timing->timeBase.has_value())
    {
        fprintf(
            stderr,
            "[GnssConfig] TimingConfig provided but neither enableTimeMark "
            "nor timeBase is set - use nullopt instead\r\n"
        );
        return false;
    }

    if (timing->timeBase.has_value())
    {
        return checkBaseConfig(timing->timeBase.value());
    }

    return true;
}

bool checkRtk(const std::optional<RtkConfig>& rtk)
{
    if (!rtk.has_value())
    {
        return true;
    }

    switch (rtk->mode)
    {
        case ERtkMode::Base:
            if (!rtk->base.has_value())
            {
                fprintf(
                    stderr,
                    "[GnssConfig] RTK base mode requires a base config "
                    "(survey-in or fixed position)\r\n"
                );
                return false;
            }
            return checkBaseConfig(rtk->base.value());

        case ERtkMode::Rover:
            if (rtk->base.has_value())
            {
                fprintf(
                    stderr,
                    "[GnssConfig] RTK rover mode does not take a base config "
                    "- use nullopt instead\r\n"
                );
                return false;
            }
            return true;
    }

    fprintf(
        stderr,
        "[GnssConfig] Invalid RTK mode: %u, should be 0 (Base) or 1 (Rover)\r\n",
        static_cast<unsigned>(rtk->mode)
    );
    return false;
}

bool checkTimepulsePinConfig(const TimepulsePinConfig& timepulsePinConfig)
{
    if (!timepulsePinConfig.active)
    {
        return true;
    }

    const auto& fixedPulse = timepulsePinConfig.fixedPulse;
    if (fixedPulse.pulseWidth < 0.0 || fixedPulse.pulseWidth >= 1)
    {
        fprintf(
            stderr,
            "[GnssConfig] Invalid timepulse pulse width: %.2f, "
            "should be 0.0 - 0.99\r\n",
            fixedPulse.pulseWidth
        );
        return false;
    }

    if (!timepulsePinConfig.pulseWhenNoFix.has_value())
    {
        return true;
    }
    const auto& pulseWhenNoFix = *timepulsePinConfig.pulseWhenNoFix;
    if (pulseWhenNoFix.pulseWidth < 0.0 || pulseWhenNoFix.pulseWidth >= 1)
    {
        fprintf(
            stderr,
            "[GnssConfig] Invalid timepulse pulse width when no fix: %.2f, "
            "should be 0.0 - 0.99\r\n",
            pulseWhenNoFix.pulseWidth
        );
        return false;
    }

    return true;
}

bool checkNavigationFilters(
    const std::optional<GnssConfig::NavigationFilters>& filters)
{
    if (!filters.has_value())
    {
        return true;
    }

    if (filters->minSvs.has_value())
    {
        const auto v = *filters->minSvs;
        if (v < 3 || v > 32)
        {
            fprintf(
                stderr,
                "[GnssConfig] Invalid navigation filter minSvs: %u, "
                "should be 3 - 32\r\n",
                static_cast<unsigned>(v)
            );
            return false;
        }
    }

    if (filters->maxSvs.has_value())
    {
        const auto v = *filters->maxSvs;
        if (v < 3 || v > 32)
        {
            fprintf(
                stderr,
                "[GnssConfig] Invalid navigation filter maxSvs: %u, "
                "should be 3 - 32\r\n",
                static_cast<unsigned>(v)
            );
            return false;
        }
    }

    if (filters->minSvs.has_value() && filters->maxSvs.has_value())
    {
        if (*filters->maxSvs < *filters->minSvs)
        {
            fprintf(
                stderr,
                "[GnssConfig] Navigation filter maxSvs (%u) must be >= "
                "minSvs (%u)\r\n",
                static_cast<unsigned>(*filters->maxSvs),
                static_cast<unsigned>(*filters->minSvs)
            );
            return false;
        }
    }

    if (filters->minCno_dBHz.has_value() && *filters->minCno_dBHz > 63)
    {
        fprintf(
            stderr,
            "[GnssConfig] Invalid navigation filter minCno: %u dBHz, "
            "should be 0 - 63\r\n",
            static_cast<unsigned>(*filters->minCno_dBHz)
        );
        return false;
    }

    if (filters->cnoThrs_dBHz.has_value() && *filters->cnoThrs_dBHz > 63)
    {
        fprintf(
            stderr,
            "[GnssConfig] Invalid navigation filter cnoThrs: %u dBHz, "
            "should be 0 - 63\r\n",
            static_cast<unsigned>(*filters->cnoThrs_dBHz)
        );
        return false;
    }

    if (filters->minElev_deg.has_value())
    {
        const auto v = *filters->minElev_deg;
        if (v < -90 || v > 90)
        {
            fprintf(
                stderr,
                "[GnssConfig] Invalid navigation filter minElev: %d deg, "
                "should be -90 - 90\r\n",
                static_cast<int>(v)
            );
            return false;
        }
    }

    if (filters->fixMode.has_value())
    {
        using FixMode = GnssConfig::NavigationFilters::FixMode;
        const auto v = *filters->fixMode;
        if (v != FixMode::Only2D && v != FixMode::Only3D
            && v != FixMode::Auto)
        {
            fprintf(
                stderr,
                "[GnssConfig] Invalid navigation filter fixMode: %u, "
                "should be 1 (2D), 2 (3D) or 3 (Auto)\r\n",
                static_cast<unsigned>(v)
            );
            return false;
        }
    }

    // OUTFIL_PDOP / _TDOP carry a 0.1 DOP unit. u-blox accepts 0 to mean
    // "disabled" so we allow the full U2 range; we still reject obviously
    // nonsensical values above 9999 (999.9 DOP) to catch unit-mix-ups.
    if (filters->pdopMask_x10.has_value() && *filters->pdopMask_x10 > 9999)
    {
        fprintf(
            stderr,
            "[GnssConfig] Invalid navigation filter pdopMask_x10: %u, "
            "should be 0 - 9999 (0.1 DOP units)\r\n",
            static_cast<unsigned>(*filters->pdopMask_x10)
        );
        return false;
    }
    if (filters->tdopMask_x10.has_value() && *filters->tdopMask_x10 > 9999)
    {
        fprintf(
            stderr,
            "[GnssConfig] Invalid navigation filter tdopMask_x10: %u, "
            "should be 0 - 9999 (0.1 DOP units)\r\n",
            static_cast<unsigned>(*filters->tdopMask_x10)
        );
        return false;
    }

    // OUTFIL_PACC / _TACC are U2 metres; full range accepted (0 disables).

    return true;
}

}  // JimmyPaputto
