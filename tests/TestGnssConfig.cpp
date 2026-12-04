#include <gtest/gtest.h>

#include "ublox/GnssConfig.hpp"
#include "ublox/UbloxModule.hpp"


using namespace JimmyPaputto;

namespace
{

constexpr GnssConfig::Constellations gpsOnly {
    .gps = true, .galileo = false, .beidou = false,
    .glonass = false, .qzss = true, .sbas = true
};
constexpr GnssConfig::Constellations everything {};

// GPS, Galileo, BeiDou, GLONASS
constexpr GnssConfig::Constellations systems(const bool gps, const bool galileo,
    const bool beidou, const bool glonass)
{
    return {
        .gps = gps, .galileo = galileo, .beidou = beidou, .glonass = glonass,
        .qzss = gps, .sbas = gps
    };
}

const std::optional<RtkConfig> rover =
    RtkConfig{ .mode = ERtkMode::Rover, .base = std::nullopt };

// True when limit_Hz passes the check and the next rate does not.
bool hasRateLimit(const uint16_t limit_Hz, const EUbloxModule module,
    const std::optional<GnssConfig::Constellations>& constellations,
    const std::optional<RtkConfig>& rtk = std::nullopt)
{
    return checkMeasurementRate(limit_Hz, module, constellations, rtk)
        && !checkMeasurementRate(limit_Hz + 1, module, constellations, rtk);
}

}  // namespace

TEST(MeasurementRate, ValidRanges)
{
    EXPECT_TRUE(checkMeasurementRate(1, EUbloxModule::M9N, std::nullopt,
        std::nullopt));
    EXPECT_TRUE(checkMeasurementRate(10, EUbloxModule::M9N, std::nullopt,
        std::nullopt));
    EXPECT_TRUE(checkMeasurementRate(25, EUbloxModule::M9N, std::nullopt,
        std::nullopt));
}

TEST(MeasurementRate, InvalidValues)
{
    EXPECT_FALSE(checkMeasurementRate(0, EUbloxModule::M9N, std::nullopt,
        std::nullopt));
    EXPECT_FALSE(checkMeasurementRate(26, EUbloxModule::M9N, std::nullopt,
        std::nullopt));
    EXPECT_FALSE(checkMeasurementRate(100, EUbloxModule::M9N, std::nullopt,
        std::nullopt));
}

TEST(Constellations, NulloptMeansAllOfTheModule)
{
    EXPECT_TRUE(checkConstellations(EUbloxModule::M9N, std::nullopt));
    EXPECT_TRUE(checkConstellations(EUbloxModule::F9P, std::nullopt));
    EXPECT_TRUE(checkConstellations(EUbloxModule::F10T, std::nullopt));

    EXPECT_TRUE(createDefaultsConstellations(EUbloxModule::M9N).glonass);
    EXPECT_TRUE(createDefaultsConstellations(EUbloxModule::F9P).glonass);
    EXPECT_FALSE(createDefaultsConstellations(EUbloxModule::F10T).glonass);
    EXPECT_TRUE(createDefaultsConstellations(EUbloxModule::F10T).beidou);
}

TEST(Constellations, AnEmptyChoiceIsRejected)
{
    EXPECT_FALSE(checkConstellations(
        EUbloxModule::M9N, systems(false, false, false, false)));
}

TEST(Constellations, AnyOneOfTheMajorSystemsIsEnough)
{
    EXPECT_TRUE(checkConstellations(
        EUbloxModule::M9N, systems(true, false, false, false)));
    EXPECT_TRUE(checkConstellations(
        EUbloxModule::M9N, systems(false, true, false, false)));
    EXPECT_TRUE(checkConstellations(
        EUbloxModule::M9N, systems(false, false, true, false)));
    EXPECT_TRUE(checkConstellations(
        EUbloxModule::M9N, systems(false, false, false, true)));
}

TEST(Constellations, QzssAndSbasNeedGps)
{
    GnssConfig::Constellations constellations =
        systems(false, true, false, false);
    constellations.qzss = true;
    EXPECT_FALSE(checkConstellations(EUbloxModule::M9N, constellations));

    constellations.qzss = false;
    constellations.sbas = true;
    EXPECT_FALSE(checkConstellations(EUbloxModule::M9N, constellations));
}

TEST(Constellations, QzssAndSbasCanBeLeftOut)
{
    GnssConfig::Constellations constellations = everything;
    constellations.qzss = false;
    constellations.sbas = false;
    EXPECT_TRUE(checkConstellations(EUbloxModule::M9N, constellations));
}

TEST(Constellations, GlonassIsRejectedOnTheTimeHat)
{
    EXPECT_FALSE(checkConstellations(EUbloxModule::F10T, everything));
    EXPECT_TRUE(checkConstellations(EUbloxModule::F9P, everything));
    EXPECT_TRUE(checkConstellations(
        EUbloxModule::F10T, systems(true, true, true, false)));
}

TEST(MeasurementRateLimit, M9NRunsAt25HzWithAnyConstellations)
{
    EXPECT_TRUE(hasRateLimit(25, EUbloxModule::M9N, std::nullopt));
    EXPECT_TRUE(hasRateLimit(25, EUbloxModule::M9N, everything));
    EXPECT_TRUE(hasRateLimit(25, EUbloxModule::M9N, gpsOnly));
}

TEST(MeasurementRateLimit, F9PFollowsItsDataSheet)
{
    struct Row
    {
        GnssConfig::Constellations constellations;
        uint16_t rate_Hz;
        uint16_t rtkRate_Hz;
    };
    const Row rows[] = {
        { systems(true, true, true, true), 7, 7 },
        { systems(true, true, true, false), 8, 8 },
        { systems(true, true, false, false), 14, 14 },
        { systems(true, false, false, true), 20, 15 },
        { systems(true, false, true, false), 11, 10 },
        { systems(true, false, false, false), 25, 25 }
    };
    for (const auto& row : rows)
    {
        EXPECT_TRUE(hasRateLimit(row.rate_Hz, EUbloxModule::F9P,
            row.constellations));
        EXPECT_TRUE(hasRateLimit(row.rtkRate_Hz, EUbloxModule::F9P,
            row.constellations, rover));
    }
    EXPECT_TRUE(hasRateLimit(7, EUbloxModule::F9P, std::nullopt));
    EXPECT_TRUE(hasRateLimit(7, EUbloxModule::F9P, std::nullopt, rover));
}

TEST(MeasurementRateLimit, AnUnlistedCombinationHasTheLimitOfAllConstellations)
{
    EXPECT_TRUE(hasRateLimit(7, EUbloxModule::F9P,
        systems(false, false, false, true)));
    EXPECT_TRUE(hasRateLimit(7, EUbloxModule::F9P,
        systems(false, true, true, false), rover));
    EXPECT_TRUE(hasRateLimit(8, EUbloxModule::F10T,
        systems(false, true, false, false)));
}

TEST(MeasurementRateLimit, F10TFollowsItsDataSheet)
{
    EXPECT_TRUE(hasRateLimit(8, EUbloxModule::F10T, std::nullopt));
    EXPECT_TRUE(hasRateLimit(8, EUbloxModule::F10T,
        systems(true, true, true, false)));
    EXPECT_TRUE(hasRateLimit(8, EUbloxModule::F10T,
        systems(true, true, false, false)));
    EXPECT_TRUE(hasRateLimit(10, EUbloxModule::F10T,
        systems(true, false, false, false)));
}

TEST(MeasurementRateLimit, RateZeroIsRejected)
{
    EXPECT_FALSE(checkMeasurementRate(0, EUbloxModule::F9P, gpsOnly,
        std::nullopt));
}

TEST(GeofencingValidation, NulloptIsValid)
{
    EXPECT_TRUE(checkGeofencing(std::nullopt));
}

TEST(GeofencingValidation, EmptyGeofencesAreInvalid)
{
    GnssConfig::Geofencing gf { .geofences = {}, .confidenceLevel = 3, .pioPinPolarity = std::nullopt };
    EXPECT_FALSE(checkGeofencing(gf));
}

TEST(GeofencingValidation, TooHighConfidenceLevel)
{
    GnssConfig::Geofencing gf { .geofences = {}, .confidenceLevel = 6, .pioPinPolarity = std::nullopt };
    EXPECT_FALSE(checkGeofencing(gf));
}

TEST(GeofencingValidation, MaxConfidenceLevelIsValid)
{
    std::vector<Geofence> fences(1, { .lat = 45.0f, .lon = 12.0f, .radius = 500.0f });
    GnssConfig::Geofencing gf { .geofences = fences, .confidenceLevel = 5, .pioPinPolarity = std::nullopt };
    EXPECT_TRUE(checkGeofencing(gf));
}

TEST(GeofencingValidation, TooManyGeofences)
{
    std::vector<Geofence> fences(5, { .lat = 0, .lon = 0, .radius = 100 });
    GnssConfig::Geofencing gf { .geofences = fences, .confidenceLevel = 3, .pioPinPolarity = std::nullopt };
    EXPECT_FALSE(checkGeofencing(gf));
}

TEST(GeofencingValidation, FourGeofencesAreValid)
{
    std::vector<Geofence> fences(4, { .lat = 45.0f, .lon = 12.0f, .radius = 500.0f });
    GnssConfig::Geofencing gf { .geofences = fences, .confidenceLevel = 3, .pioPinPolarity = std::nullopt };
    EXPECT_TRUE(checkGeofencing(gf));
}

TEST(GeofencingValidation, InvalidLatitude)
{
    GnssConfig::Geofencing gf {
        .geofences = {{ .lat = 91.0f, .lon = 0, .radius = 100 }},
        .confidenceLevel = 3,
        .pioPinPolarity = std::nullopt
    };
    EXPECT_FALSE(checkGeofencing(gf));

    gf.geofences[0].lat = -91.0f;
    EXPECT_FALSE(checkGeofencing(gf));
}

TEST(GeofencingValidation, InvalidLongitude)
{
    GnssConfig::Geofencing gf {
        .geofences = {{ .lat = 0, .lon = 181.0f, .radius = 100 }},
        .confidenceLevel = 3,
        .pioPinPolarity = std::nullopt
    };
    EXPECT_FALSE(checkGeofencing(gf));

    gf.geofences[0].lon = -181.0f;
    EXPECT_FALSE(checkGeofencing(gf));
}

TEST(GeofencingValidation, ZeroRadius)
{
    GnssConfig::Geofencing gf {
        .geofences = {{ .lat = 45.0f, .lon = 12.0f, .radius = 0.0f }},
        .confidenceLevel = 3,
        .pioPinPolarity = std::nullopt
    };
    EXPECT_FALSE(checkGeofencing(gf));
}

TEST(GeofencingValidation, NegativeRadius)
{
    GnssConfig::Geofencing gf {
        .geofences = {{ .lat = 45.0f, .lon = 12.0f, .radius = -10.0f }},
        .confidenceLevel = 3,
        .pioPinPolarity = std::nullopt
    };
    EXPECT_FALSE(checkGeofencing(gf));
}

TEST(GeofencingValidation, BoundaryCoordinates)
{
    GnssConfig::Geofencing gf {
        .geofences = {{ .lat = 90.0f, .lon = 180.0f, .radius = 1.0f }},
        .confidenceLevel = 0,
        .pioPinPolarity = std::nullopt
    };
    EXPECT_TRUE(checkGeofencing(gf));

    gf.geofences[0] = { .lat = -90.0f, .lon = -180.0f, .radius = 0.01f };
    EXPECT_TRUE(checkGeofencing(gf));
}

TEST(TimepulseValidation, InactiveByDefault)
{
    GnssConfig config;
    EXPECT_FALSE(config.timepulsePinConfig.active);
}

TEST(TimepulseValidation, InactiveIsAlwaysValid)
{
    TimepulsePinConfig cfg {
        .active = false,
        .fixedPulse = { .frequency = 1, .pulseWidth = 1.5f },
        .pulseWhenNoFix = std::nullopt,
        .polarity = ETimepulsePinPolarity::RisingEdgeAtTopOfSecond
    };
    EXPECT_TRUE(checkTimepulsePinConfig(cfg));
}

TEST(TimepulseValidation, ValidPulseWidth)
{
    TimepulsePinConfig cfg {
        .active = true,
        .fixedPulse = { .frequency = 1, .pulseWidth = 0.5f },
        .pulseWhenNoFix = std::nullopt,
        .polarity = ETimepulsePinPolarity::RisingEdgeAtTopOfSecond
    };
    EXPECT_TRUE(checkTimepulsePinConfig(cfg));
}

TEST(TimepulseValidation, PulseWidthTooHigh)
{
    TimepulsePinConfig cfg {
        .active = true,
        .fixedPulse = { .frequency = 1, .pulseWidth = 1.0f },
        .pulseWhenNoFix = std::nullopt,
        .polarity = ETimepulsePinPolarity::RisingEdgeAtTopOfSecond
    };
    EXPECT_FALSE(checkTimepulsePinConfig(cfg));
}

TEST(TimepulseValidation, PulseWidthNegative)
{
    TimepulsePinConfig cfg {
        .active = true,
        .fixedPulse = { .frequency = 1, .pulseWidth = -0.1f },
        .pulseWhenNoFix = std::nullopt,
        .polarity = ETimepulsePinPolarity::RisingEdgeAtTopOfSecond
    };
    EXPECT_FALSE(checkTimepulsePinConfig(cfg));
}

TEST(TimepulseValidation, PulseWhenNoFixValid)
{
    TimepulsePinConfig cfg {
        .active = true,
        .fixedPulse = { .frequency = 1, .pulseWidth = 0.5f },
        .pulseWhenNoFix = TimepulsePinConfig::Pulse { .frequency = 1, .pulseWidth = 0.3f },
        .polarity = ETimepulsePinPolarity::RisingEdgeAtTopOfSecond
    };
    EXPECT_TRUE(checkTimepulsePinConfig(cfg));
}

TEST(TimepulseValidation, PulseWhenNoFixInvalid)
{
    TimepulsePinConfig cfg {
        .active = true,
        .fixedPulse = { .frequency = 1, .pulseWidth = 0.5f },
        .pulseWhenNoFix = TimepulsePinConfig::Pulse { .frequency = 1, .pulseWidth = 1.0f },
        .polarity = ETimepulsePinPolarity::RisingEdgeAtTopOfSecond
    };
    EXPECT_FALSE(checkTimepulsePinConfig(cfg));
}

TEST(TimepulseValidation, ZeroPulseWidthIsValid)
{
    TimepulsePinConfig cfg {
        .active = true,
        .fixedPulse = { .frequency = 10, .pulseWidth = 0.0f },
        .pulseWhenNoFix = std::nullopt,
        .polarity = ETimepulsePinPolarity::FallingEdgeAtTopOfSecond
    };
    EXPECT_TRUE(checkTimepulsePinConfig(cfg));
}

TEST(TimingValidation, NulloptIsValid)
{
    EXPECT_TRUE(checkTiming(std::nullopt));
}

TEST(TimingValidation, BothDisabledFails)
{
    TimingConfig cfg {
        .enableTimeMark = false,
        .timeBase = std::nullopt
    };
    EXPECT_FALSE(checkTiming(cfg));
}

TEST(TimingValidation, EnableTimeMarkOnlyIsValid)
{
    TimingConfig cfg {
        .enableTimeMark = true,
        .timeBase = std::nullopt
    };
    EXPECT_TRUE(checkTiming(cfg));
}

TEST(TimingValidation, SurveyInValid)
{
    BaseConfig cfg {
        .mode = BaseConfig::SurveyIn {
            .minimumObservationTime_s = 120,
            .requiredPositionAccuracy_m = 50.0
        }
    };
    EXPECT_TRUE(checkBaseConfig(cfg));
}

TEST(TimingValidation, SurveyInZeroTimeFails)
{
    BaseConfig cfg {
        .mode = BaseConfig::SurveyIn {
            .minimumObservationTime_s = 0,
            .requiredPositionAccuracy_m = 50.0
        }
    };
    EXPECT_FALSE(checkBaseConfig(cfg));
}

TEST(TimingValidation, SurveyInZeroAccuracyFails)
{
    BaseConfig cfg {
        .mode = BaseConfig::SurveyIn {
            .minimumObservationTime_s = 120,
            .requiredPositionAccuracy_m = 0.0
        }
    };
    EXPECT_FALSE(checkBaseConfig(cfg));
}

TEST(TimingValidation, SurveyInNegativeAccuracyFails)
{
    BaseConfig cfg {
        .mode = BaseConfig::SurveyIn {
            .minimumObservationTime_s = 120,
            .requiredPositionAccuracy_m = -1.0
        }
    };
    EXPECT_FALSE(checkBaseConfig(cfg));
}

TEST(TimingValidation, FixedPositionLlaValid)
{
    BaseConfig cfg {
        .mode = BaseConfig::FixedPosition {
            .position = BaseConfig::FixedPosition::Lla {
                .latitude_deg = 52.232222,
                .longitude_deg = 21.008055,
                .height_m = 110.0
            },
            .positionAccuracy_m = 0.5
        }
    };
    EXPECT_TRUE(checkBaseConfig(cfg));
}

TEST(TimingValidation, FixedPositionEcefValid)
{
    BaseConfig cfg {
        .mode = BaseConfig::FixedPosition {
            .position = BaseConfig::FixedPosition::Ecef {
                .x_m = 3656215.987,
                .y_m = 1409547.654,
                .z_m = 5049982.321
            },
            .positionAccuracy_m = 0.5
        }
    };
    EXPECT_TRUE(checkBaseConfig(cfg));
}

TEST(TimingValidation, FixedPositionZeroAccuracyFails)
{
    BaseConfig cfg {
        .mode = BaseConfig::FixedPosition {
            .position = BaseConfig::FixedPosition::Ecef {
                .x_m = 3656215.987,
                .y_m = 1409547.654,
                .z_m = 5049982.321
            },
            .positionAccuracy_m = 0.0
        }
    };
    EXPECT_FALSE(checkBaseConfig(cfg));
}

TEST(TimingValidation, FixedPositionNegativeAccuracyFails)
{
    BaseConfig cfg {
        .mode = BaseConfig::FixedPosition {
            .position = BaseConfig::FixedPosition::Lla {
                .latitude_deg = 50.0,
                .longitude_deg = 20.0,
                .height_m = 100.0
            },
            .positionAccuracy_m = -0.1
        }
    };
    EXPECT_FALSE(checkBaseConfig(cfg));
}

TEST(TimingValidation, LlaLatitudeOutOfRangeFails)
{
    BaseConfig cfg {
        .mode = BaseConfig::FixedPosition {
            .position = BaseConfig::FixedPosition::Lla {
                .latitude_deg = 91.0,
                .longitude_deg = 21.0,
                .height_m = 110.0
            },
            .positionAccuracy_m = 0.5
        }
    };
    EXPECT_FALSE(checkBaseConfig(cfg));

    cfg.mode = BaseConfig::FixedPosition {
        .position = BaseConfig::FixedPosition::Lla {
            .latitude_deg = -91.0,
            .longitude_deg = 21.0,
            .height_m = 110.0
        },
        .positionAccuracy_m = 0.5
    };
    EXPECT_FALSE(checkBaseConfig(cfg));
}

TEST(TimingValidation, LlaLongitudeOutOfRangeFails)
{
    BaseConfig cfg {
        .mode = BaseConfig::FixedPosition {
            .position = BaseConfig::FixedPosition::Lla {
                .latitude_deg = 52.0,
                .longitude_deg = 181.0,
                .height_m = 110.0
            },
            .positionAccuracy_m = 0.5
        }
    };
    EXPECT_FALSE(checkBaseConfig(cfg));

    cfg.mode = BaseConfig::FixedPosition {
        .position = BaseConfig::FixedPosition::Lla {
            .latitude_deg = 52.0,
            .longitude_deg = -181.0,
            .height_m = 110.0
        },
        .positionAccuracy_m = 0.5
    };
    EXPECT_FALSE(checkBaseConfig(cfg));
}

TEST(TimingValidation, LlaBoundaryCoordinatesValid)
{
    BaseConfig cfg {
        .mode = BaseConfig::FixedPosition {
            .position = BaseConfig::FixedPosition::Lla {
                .latitude_deg = 90.0,
                .longitude_deg = 180.0,
                .height_m = 0.0
            },
            .positionAccuracy_m = 1.0
        }
    };
    EXPECT_TRUE(checkBaseConfig(cfg));

    cfg.mode = BaseConfig::FixedPosition {
        .position = BaseConfig::FixedPosition::Lla {
            .latitude_deg = -90.0,
            .longitude_deg = -180.0,
            .height_m = -10.0
        },
        .positionAccuracy_m = 0.01
    };
    EXPECT_TRUE(checkBaseConfig(cfg));
}

// --- RTK ----------------------------------------------------------------

TEST(RtkValidation, NulloptIsValid)
{
    EXPECT_TRUE(checkRtk(std::nullopt));
}

TEST(RtkValidation, RoverIsValid)
{
    RtkConfig cfg { .mode = ERtkMode::Rover };
    EXPECT_TRUE(checkRtk(cfg));
}

TEST(RtkValidation, RoverWithBaseFails)
{
    RtkConfig cfg {
        .mode = ERtkMode::Rover,
        .base = BaseConfig {
            .mode = BaseConfig::SurveyIn {
                .minimumObservationTime_s = 120,
                .requiredPositionAccuracy_m = 2.0
            }
        }
    };
    EXPECT_FALSE(checkRtk(cfg));
}

TEST(RtkValidation, BaseWithoutBaseConfigFails)
{
    RtkConfig cfg { .mode = ERtkMode::Base, .base = std::nullopt };
    EXPECT_FALSE(checkRtk(cfg));
}

TEST(RtkValidation, UnknownModeFails)
{
    RtkConfig cfg { .mode = static_cast<ERtkMode>(2) };
    EXPECT_FALSE(checkRtk(cfg));
}

TEST(RtkValidation, SurveyInValid)
{
    RtkConfig cfg {
        .mode = ERtkMode::Base,
        .base = BaseConfig {
            .mode = BaseConfig::SurveyIn {
                .minimumObservationTime_s = 120,
                .requiredPositionAccuracy_m = 2.0
            }
        }
    };
    EXPECT_TRUE(checkRtk(cfg));
}

TEST(RtkValidation, SurveyInZeroTimeFails)
{
    RtkConfig cfg {
        .mode = ERtkMode::Base,
        .base = BaseConfig {
            .mode = BaseConfig::SurveyIn {
                .minimumObservationTime_s = 0,
                .requiredPositionAccuracy_m = 2.0
            }
        }
    };
    EXPECT_FALSE(checkRtk(cfg));
}

TEST(RtkValidation, SurveyInNonPositiveAccuracyFails)
{
    RtkConfig cfg {
        .mode = ERtkMode::Base,
        .base = BaseConfig {
            .mode = BaseConfig::SurveyIn {
                .minimumObservationTime_s = 120,
                .requiredPositionAccuracy_m = 0.0
            }
        }
    };
    EXPECT_FALSE(checkRtk(cfg));

    cfg.base->mode = BaseConfig::SurveyIn {
        .minimumObservationTime_s = 120,
        .requiredPositionAccuracy_m = -1.0
    };
    EXPECT_FALSE(checkRtk(cfg));
}

TEST(RtkValidation, FixedPositionLlaValid)
{
    RtkConfig cfg {
        .mode = ERtkMode::Base,
        .base = BaseConfig {
            .mode = BaseConfig::FixedPosition {
                .position = BaseConfig::FixedPosition::Lla {
                    .latitude_deg = 52.232222,
                    .longitude_deg = 21.008055,
                    .height_m = 110.0
                },
                .positionAccuracy_m = 0.05
            }
        }
    };
    EXPECT_TRUE(checkRtk(cfg));
}

TEST(RtkValidation, FixedPositionEcefValid)
{
    RtkConfig cfg {
        .mode = ERtkMode::Base,
        .base = BaseConfig {
            .mode = BaseConfig::FixedPosition {
                .position = BaseConfig::FixedPosition::Ecef {
                    .x_m = 3656215.987,
                    .y_m = 1409547.654,
                    .z_m = 5049982.321
                },
                .positionAccuracy_m = 0.05
            }
        }
    };
    EXPECT_TRUE(checkRtk(cfg));
}

TEST(RtkValidation, FixedPositionNonPositiveAccuracyFails)
{
    RtkConfig cfg {
        .mode = ERtkMode::Base,
        .base = BaseConfig {
            .mode = BaseConfig::FixedPosition {
                .position = BaseConfig::FixedPosition::Ecef {
                    .x_m = 3656215.987,
                    .y_m = 1409547.654,
                    .z_m = 5049982.321
                },
                .positionAccuracy_m = 0.0
            }
        }
    };
    EXPECT_FALSE(checkRtk(cfg));
}

TEST(RtkValidation, LlaOutOfRangeFails)
{
    RtkConfig cfg {
        .mode = ERtkMode::Base,
        .base = BaseConfig {
            .mode = BaseConfig::FixedPosition {
                .position = BaseConfig::FixedPosition::Lla {
                    .latitude_deg = 91.0,
                    .longitude_deg = 21.0,
                    .height_m = 110.0
                },
                .positionAccuracy_m = 0.05
            }
        }
    };
    EXPECT_FALSE(checkRtk(cfg));

    cfg.base->mode = BaseConfig::FixedPosition {
        .position = BaseConfig::FixedPosition::Lla {
            .latitude_deg = 52.0,
            .longitude_deg = -181.0,
            .height_m = 110.0
        },
        .positionAccuracy_m = 0.05
    };
    EXPECT_FALSE(checkRtk(cfg));
}

// --- NavigationFilters --------------------------------------------------

TEST(NavigationFilters, NulloptIsValid)
{
    EXPECT_TRUE(checkNavigationFilters(std::nullopt));
}

TEST(NavigationFilters, AllFieldsUnsetIsValid)
{
    GnssConfig::NavigationFilters f{};
    EXPECT_TRUE(checkNavigationFilters(f));
}

TEST(NavigationFilters, MinElevValidRanges)
{
    GnssConfig::NavigationFilters f{};
    f.minElev_deg = 0;    EXPECT_TRUE(checkNavigationFilters(f));
    f.minElev_deg = 10;   EXPECT_TRUE(checkNavigationFilters(f));
    f.minElev_deg = 90;   EXPECT_TRUE(checkNavigationFilters(f));
    f.minElev_deg = -90;  EXPECT_TRUE(checkNavigationFilters(f));
}

TEST(NavigationFilters, MinElevOutOfRange)
{
    GnssConfig::NavigationFilters f{};
    f.minElev_deg = 91;   EXPECT_FALSE(checkNavigationFilters(f));
    f.minElev_deg = -91;  EXPECT_FALSE(checkNavigationFilters(f));
}

TEST(NavigationFilters, MinCnoValidRanges)
{
    GnssConfig::NavigationFilters f{};
    f.minCno_dBHz = 0;   EXPECT_TRUE(checkNavigationFilters(f));
    f.minCno_dBHz = 30;  EXPECT_TRUE(checkNavigationFilters(f));
    f.minCno_dBHz = 63;  EXPECT_TRUE(checkNavigationFilters(f));
}

TEST(NavigationFilters, MinCnoOutOfRange)
{
    GnssConfig::NavigationFilters f{};
    f.minCno_dBHz = 64;   EXPECT_FALSE(checkNavigationFilters(f));
    f.minCno_dBHz = 200;  EXPECT_FALSE(checkNavigationFilters(f));
}

TEST(NavigationFilters, CnoThrsOutOfRange)
{
    GnssConfig::NavigationFilters f{};
    f.cnoThrs_dBHz = 64;  EXPECT_FALSE(checkNavigationFilters(f));
}

TEST(NavigationFilters, MinSvsValidRanges)
{
    GnssConfig::NavigationFilters f{};
    f.minSvs = 3;   EXPECT_TRUE(checkNavigationFilters(f));
    f.minSvs = 10;  EXPECT_TRUE(checkNavigationFilters(f));
    f.minSvs = 32;  EXPECT_TRUE(checkNavigationFilters(f));
}

TEST(NavigationFilters, MinSvsOutOfRange)
{
    GnssConfig::NavigationFilters f{};
    f.minSvs = 2;   EXPECT_FALSE(checkNavigationFilters(f));
    f.minSvs = 33;  EXPECT_FALSE(checkNavigationFilters(f));
}

TEST(NavigationFilters, MaxSvsMustNotBeLessThanMinSvs)
{
    GnssConfig::NavigationFilters f{};
    f.minSvs = 10;
    f.maxSvs = 8;
    EXPECT_FALSE(checkNavigationFilters(f));

    f.maxSvs = 10;
    EXPECT_TRUE(checkNavigationFilters(f));

    f.maxSvs = 20;
    EXPECT_TRUE(checkNavigationFilters(f));
}

TEST(NavigationFilters, CombinedFieldsValid)
{
    GnssConfig::NavigationFilters f{};
    f.minSvs = 4;
    f.maxSvs = 16;
    f.minCno_dBHz = 10;
    f.minElev_deg = 15;
    f.nCnoThrs = 3;
    f.cnoThrs_dBHz = 20;
    f.fixMode = GnssConfig::NavigationFilters::FixMode::Auto;
    f.pdopMask_x10 = 250;
    f.tdopMask_x10 = 250;
    f.pAccMask_m   = 100;
    f.tAccMask_m   = 300;
    EXPECT_TRUE(checkNavigationFilters(f));
}

TEST(NavigationFilters, FixModeAcceptsKnownValues)
{
    using FixMode = GnssConfig::NavigationFilters::FixMode;
    GnssConfig::NavigationFilters f{};
    f.fixMode = FixMode::Only2D;  EXPECT_TRUE(checkNavigationFilters(f));
    f.fixMode = FixMode::Only3D;  EXPECT_TRUE(checkNavigationFilters(f));
    f.fixMode = FixMode::Auto;    EXPECT_TRUE(checkNavigationFilters(f));
}

TEST(NavigationFilters, FixModeRejectsUnknownValues)
{
    using FixMode = GnssConfig::NavigationFilters::FixMode;
    GnssConfig::NavigationFilters f{};
    f.fixMode = static_cast<FixMode>(0);
    EXPECT_FALSE(checkNavigationFilters(f));
    f.fixMode = static_cast<FixMode>(4);
    EXPECT_FALSE(checkNavigationFilters(f));
    f.fixMode = static_cast<FixMode>(255);
    EXPECT_FALSE(checkNavigationFilters(f));
}

TEST(NavigationFilters, PdopTdopMaskAcceptRange)
{
    GnssConfig::NavigationFilters f{};
    f.pdopMask_x10 = 0;    EXPECT_TRUE(checkNavigationFilters(f));
    f.pdopMask_x10 = 250;  EXPECT_TRUE(checkNavigationFilters(f));
    f.pdopMask_x10 = 9999; EXPECT_TRUE(checkNavigationFilters(f));

    f.pdopMask_x10 = 0;
    f.tdopMask_x10 = 9999; EXPECT_TRUE(checkNavigationFilters(f));
}

TEST(NavigationFilters, PdopMaskRejectsOutOfRange)
{
    GnssConfig::NavigationFilters f{};
    f.pdopMask_x10 = 10000; EXPECT_FALSE(checkNavigationFilters(f));
}

TEST(NavigationFilters, TdopMaskRejectsOutOfRange)
{
    GnssConfig::NavigationFilters f{};
    f.tdopMask_x10 = 10000; EXPECT_FALSE(checkNavigationFilters(f));
}

TEST(NavigationFilters, AccuracyMasksFullRangeAccepted)
{
    GnssConfig::NavigationFilters f{};
    f.pAccMask_m = 0;     EXPECT_TRUE(checkNavigationFilters(f));
    f.pAccMask_m = 100;   EXPECT_TRUE(checkNavigationFilters(f));
    f.pAccMask_m = 65535; EXPECT_TRUE(checkNavigationFilters(f));

    f.tAccMask_m = 0;     EXPECT_TRUE(checkNavigationFilters(f));
    f.tAccMask_m = 300;   EXPECT_TRUE(checkNavigationFilters(f));
    f.tAccMask_m = 65535; EXPECT_TRUE(checkNavigationFilters(f));
}
