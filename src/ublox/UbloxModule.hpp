/*
 * Jimmy Paputto 2026
 */

#ifndef JIMMY_PAPUTTO_UBLOX_MODULE_HPP_
#define JIMMY_PAPUTTO_UBLOX_MODULE_HPP_

#include <cstdint>
#include <optional>

#include "ublox/GnssConfig.hpp"


namespace JimmyPaputto
{

enum class EUbloxModule : uint8_t
{
    M9N,
    F9P,
    F10T
};

GnssConfig::Constellations createDefaultsConstellations(EUbloxModule module);
bool checkConstellations(EUbloxModule module,
    const std::optional<GnssConfig::Constellations>& constellations);
bool checkMeasurementRate(uint16_t measurementRate, EUbloxModule module,
    std::optional<GnssConfig::Constellations> constellations,
    const std::optional<RtkConfig>& rtk);

}  // JimmyPaputto

#endif  // JIMMY_PAPUTTO_UBLOX_MODULE_HPP_
