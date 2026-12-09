#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

#include "GnssHat.h"
#include "GnssHat.hpp"


using namespace JimmyPaputto;

struct jp_gnss_hat
{
    IGnssHat* instance;
};

namespace
{

class FakeHat final : public IGnssHat
{
public:
    explicit FakeHat(const Navigation& navigation)
    :   navigation_(navigation)
    {
    }

    bool start(const GnssConfig&) override { return false; }
    std::string_view name() const override { return "Fake HAT"; }
    Navigation navigation() const override { return navigation_; }
    std::optional<Navigation> waitAndGetFreshNavigation(
        std::stop_token) override
    {
        return navigation_;
    }
    void hardResetUbloxSom_ColdStart() const override {}
    void softResetUbloxSom_HotStart() override {}
    IRtk* rtk() override { return nullptr; }
    bool startForwardForGpsd(EGpsdProtocol) override { return false; }
    void stopForwardForGpsd() override {}
    void joinForwardForGpsd() override {}
    std::string getGpsdDevicePath() const override { return {}; }
    bool enableTimepulse() override { return false; }
    void disableTimepulse() override {}
    bool timepulse(std::stop_token) override { return false; }
    std::optional<TimeMark> timeMark() const override { return std::nullopt; }
    std::optional<TimeMark> waitAndGetFreshTimeMark(std::stop_token) override
    {
        return std::nullopt;
    }
    SystemHealth systemHealth() const override { return {}; }
    std::string swVersion() const override { return {}; }
    std::string hwVersion() const override { return {}; }
    std::vector<std::string> monVerExtensions() const override { return {}; }
    EWaitResult waitForEvent(EHatEvent, std::chrono::milliseconds) override
    {
        return EWaitResult::Stopped;
    }
    void shutdown() override {}

private:
    Navigation navigation_;
};

}  // namespace


TEST(CApi, CorrectionsWithoutHatAreNull)
{
    EXPECT_EQ(jp_gnss_rtk_base_get_corrections(nullptr), nullptr);
    EXPECT_EQ(jp_gnss_rtk_base_wait_and_get_fresh_corrections(nullptr),
        nullptr);
    jp_gnss_rtk_corrections_free(nullptr);
}

TEST(CApi, HatWithoutRtkHasNoBaseOrRover)
{
    FakeHat fake { Navigation() };
    jp_gnss_hat hat { &fake };

    EXPECT_FALSE(jp_gnss_hat_has_rtk(&hat));
    EXPECT_FALSE(jp_gnss_rtk_has_base(&hat));
    EXPECT_FALSE(jp_gnss_rtk_has_rover(&hat));
    EXPECT_EQ(jp_gnss_rtk_base_get_corrections(&hat), nullptr);
    EXPECT_EQ(jp_gnss_rtk_base_get_rtcm3_frame(&hat, 1005), nullptr);

    const uint8_t data[] = { 0xD3, 0x00, 0x00 };
    const jp_gnss_rtcm3_frame_t frame { const_cast<uint8_t*>(data), 3 };
    EXPECT_FALSE(jp_gnss_rtk_rover_apply_corrections(&hat, &frame, 1));
}

TEST(CApi, ConfigInitSendsFullCorrections)
{
    jp_gnss_gnss_config_t config;
    std::memset(&config, 0xFF, sizeof(config));
    jp_gnss_gnss_config_init(&config);

    EXPECT_EQ(config.rtk.base.corrections, JP_GNSS_RTK_CORRECTIONS_FULL);
}

TEST(CApi, CorrectionsDefaultToFullInCpp)
{
    EXPECT_EQ(RtkBaseConfig().corrections, ERtkCorrections::Full);
    EXPECT_EQ(
        RtkBaseConfig { .mode = BaseConfig::SurveyIn{} }.corrections,
        ERtkCorrections::Full);
}

TEST(CApi, ConfigInitLeavesTimepulseInactive)
{
    jp_gnss_gnss_config_t config;
    jp_gnss_gnss_config_init(&config);

    EXPECT_FALSE(config.timepulse_pin_config.active);
    EXPECT_EQ(config.timepulse_pin_config.fixed_pulse.frequency, 1u);
    EXPECT_FLOAT_EQ(config.timepulse_pin_config.fixed_pulse.pulse_width, 0.1f);
    EXPECT_EQ(config.timepulse_pin_config.polarity,
        JP_GNSS_TIMEPULSE_POLARITY_RISING_EDGE);
}

TEST(CApi, ConfigInitUsesAllConstellations)
{
    jp_gnss_gnss_config_t config;
    jp_gnss_gnss_config_init(&config);

    EXPECT_FALSE(config.has_constellations);
    EXPECT_TRUE(config.constellations.gps);
    EXPECT_TRUE(config.constellations.galileo);
    EXPECT_TRUE(config.constellations.beidou);
    EXPECT_TRUE(config.constellations.glonass);
    EXPECT_TRUE(config.constellations.qzss);
    EXPECT_TRUE(config.constellations.sbas);
}

// Requires a real HAT, so it only runs with GNSSHAT_HW_TESTS set.
TEST(CApi, ShutdownMakesWaitsReturnFalse)
{
    if (std::getenv("GNSSHAT_HW_TESTS") == nullptr)
        GTEST_SKIP() << "set GNSSHAT_HW_TESTS=1 to run on a real HAT";

    const std::string product = JimmyPaputto::Hat::detectProduct();
    if (product.empty())
        GTEST_SKIP() << "no HAT detected";

    jp_gnss_hat_t* hat = jp_gnss_hat_create();
    jp_gnss_hat_shutdown(hat);

    jp_gnss_navigation_t navigation;
    EXPECT_FALSE(jp_gnss_hat_wait_and_get_fresh_navigation(hat, &navigation));
    if (product == "L1/L5 GNSS TIME HAT")
    {
        jp_gnss_time_mark_t timeMark;
        EXPECT_FALSE(jp_gnss_hat_wait_and_get_fresh_time_mark(hat, &timeMark));
    }
    EXPECT_FALSE(jp_gnss_hat_timepulse(hat));

    jp_gnss_hat_destroy(hat);
}

// Requires a real HAT, so it only runs with GNSSHAT_HW_TESTS set.
TEST(CApi, DestroyWakesBlockedWait)
{
    if (std::getenv("GNSSHAT_HW_TESTS") == nullptr)
        GTEST_SKIP() << "set GNSSHAT_HW_TESTS=1 to run on a real HAT";

    if (JimmyPaputto::Hat::detectProduct().empty())
        GTEST_SKIP() << "no HAT detected";

    jp_gnss_hat_t* hat = jp_gnss_hat_create();

    // Not started, so the wait blocks until the handle is destroyed.
    std::atomic<int> result{-1};
    std::thread waiter([hat, &result] {
        jp_gnss_navigation_t navigation;
        result = jp_gnss_hat_wait_and_get_fresh_navigation(hat, &navigation);
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    EXPECT_EQ(result.load(), -1);

    jp_gnss_hat_destroy(hat);
    waiter.join();
    EXPECT_EQ(result.load(), 0);
}

TEST(CApi, WaitForEventWithoutHatIsStopped)
{
    EXPECT_EQ(
        jp_gnss_hat_wait_for_event(nullptr, JP_GNSS_HAT_EVENT_NAVIGATION, 1),
        JP_GNSS_WAIT_STOPPED
    );
}

// Requires a real HAT, so it only runs with GNSSHAT_HW_TESTS set.
TEST(CApi, WaitForEventTimesOutThenStops)
{
    if (std::getenv("GNSSHAT_HW_TESTS") == nullptr)
        GTEST_SKIP() << "set GNSSHAT_HW_TESTS=1 to run on a real HAT";

    if (JimmyPaputto::Hat::detectProduct().empty())
        GTEST_SKIP() << "no HAT detected";

    jp_gnss_hat_t* hat = jp_gnss_hat_create();

    // Not started, so no epoch arrives.
    EXPECT_EQ(
        jp_gnss_hat_wait_for_event(hat, JP_GNSS_HAT_EVENT_NAVIGATION, 20),
        JP_GNSS_WAIT_TIMEOUT
    );

    jp_gnss_hat_shutdown(hat);
    EXPECT_EQ(
        jp_gnss_hat_wait_for_event(hat, JP_GNSS_HAT_EVENT_NAVIGATION, 20),
        JP_GNSS_WAIT_STOPPED
    );

    jp_gnss_hat_destroy(hat);
}

TEST(CApi, NavigationCarriesNedVelocityAndCorrectionAge)
{
    Navigation navigation = Navigation();
    navigation.pvt.velocityNorth = -1.25f;
    navigation.pvt.velocityEast = 0.5f;
    navigation.pvt.velocityDown = 0.02f;
    navigation.pvt.lastCorrectionAge = ECorrectionAge::From5To10s;
    FakeHat fake(navigation);
    jp_gnss_hat hat { &fake };

    jp_gnss_navigation_t converted;
    ASSERT_TRUE(jp_gnss_hat_get_navigation(&hat, &converted));

    EXPECT_FLOAT_EQ(converted.pvt.velocity_north, -1.25f);
    EXPECT_FLOAT_EQ(converted.pvt.velocity_east, 0.5f);
    EXPECT_FLOAT_EQ(converted.pvt.velocity_down, 0.02f);
    EXPECT_EQ(converted.pvt.last_correction_age,
        JP_GNSS_CORRECTION_AGE_FROM_5_TO_10_S);
    EXPECT_STREQ(
        jp_gnss_correction_age_to_string(converted.pvt.last_correction_age),
        "5-10 s");
}

TEST(CApi, NavigationCarriesEverySatellite)
{
    Navigation navigation = Navigation();
    for (int i = 0; i < UBLOX_MAX_SATELLITES; i++)
    {
        navigation.satellites.push_back(SatelliteInfo {
            .gnssId = i < 200 ? EGnssId::GPS : EGnssId::GLONASS,
            .svId = static_cast<uint8_t>(i % 200 + 1)
        });
    }
    FakeHat fake(navigation);
    jp_gnss_hat hat { &fake };

    jp_gnss_navigation_t converted;
    ASSERT_TRUE(jp_gnss_hat_get_navigation(&hat, &converted));

    ASSERT_EQ(converted.num_satellites, UBLOX_MAX_SATELLITES);
    EXPECT_EQ(converted.satellites[64].sv_id, 65);
    EXPECT_EQ(converted.satellites[UBLOX_MAX_SATELLITES - 1].gnss_id,
        JP_GNSS_GNSS_ID_GLONASS);
    EXPECT_EQ(converted.satellites[UBLOX_MAX_SATELLITES - 1].sv_id, 55);
}
