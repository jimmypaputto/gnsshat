#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <stop_token>
#include <string>
#include <thread>

#include <unistd.h>

#include "AttachedReceiver.hpp"
#include "GnssHat.hpp"

using namespace JimmyPaputto;


namespace
{

bool hardwareTestsEnabled()
{
    return std::getenv("GNSSHAT_HW_TESTS") != nullptr;
}

bool supportsGeofencing(const std::string& product)
{
    return product != "L1/L5 GNSS TIME HAT";
}

GnssConfig configWithTwoGeofences()
{
    return GnssConfig {
        .measurementRate_Hz = 1,
        .dynamicModel = EDynamicModel::Stationary,
        .timepulsePinConfig = TimepulsePinConfig {
            .active = true,
            .fixedPulse = TimepulsePinConfig::Pulse { 1, 0.1 },
            .pulseWhenNoFix = std::nullopt,
            .polarity = ETimepulsePinPolarity::RisingEdgeAtTopOfSecond
        },
        .geofencing = GnssConfig::Geofencing {
            .geofences = {
                Geofence { .lat = 50.8673, .lon = 15.6038, .radius = 200 },
                Geofence { .lat = 51.3170, .lon = 15.6038, .radius = 200 }
            },
            .confidenceLevel = 3,
            .pioPinPolarity = std::nullopt
        }
    };
}

}  // namespace

// Requires a real HAT, so it only runs with GNSSHAT_HW_TESTS set.
TEST(HatLifecycle, NewInstanceStartsClean)
{
    if (!hardwareTestsEnabled())
        GTEST_SKIP() << "set GNSSHAT_HW_TESTS=1 to run on a real HAT";

    const std::string product = attachedReceiver();
    if (product.empty())
        GTEST_SKIP() << "no receiver attached";

    const bool geofencing = supportsGeofencing(product);
    auto config = configWithTwoGeofences();
    if (!geofencing)
        config.geofencing = std::nullopt;

    {
        std::unique_ptr<IGnssHat> hat(IGnssHat::create());
        ASSERT_TRUE(hat->start(config));
        ASSERT_FALSE(hat->swVersion().empty());
        if (geofencing)
        {
            ASSERT_EQ(hat->navigation().geofencing.cfg.geofences.size(), 2u);
        }
    }

    std::unique_ptr<IGnssHat> hat(IGnssHat::create());
    EXPECT_TRUE(hat->swVersion().empty())
        << "MON-VER leaked from the previous instance: " << hat->swVersion();
    EXPECT_TRUE(hat->hwVersion().empty());
    EXPECT_TRUE(hat->monVerExtensions().empty());
    EXPECT_TRUE(hat->navigation().geofencing.cfg.geofences.empty())
        << "geofences leaked from the previous instance";
}

// Requires a real HAT, so it only runs with GNSSHAT_HW_TESTS set.
TEST(HatLifecycle, SecondStartIsRejectedAndKeepsTheRunningOne)
{
    if (!hardwareTestsEnabled())
        GTEST_SKIP() << "set GNSSHAT_HW_TESTS=1 to run on a real HAT";

    const std::string product = attachedReceiver();
    if (product.empty())
        GTEST_SKIP() << "no receiver attached";

    auto config = configWithTwoGeofences();
    config.geofencing = std::nullopt;
    if (product == "L1/L5 GNSS RTK HAT")
        config.rtk = RtkConfig { .mode = ERtkMode::Rover };

    std::unique_ptr<IGnssHat> hat(IGnssHat::create());
    ASSERT_TRUE(hat->start(config));
    IRtk* const rtk = hat->rtk();

    EXPECT_FALSE(hat->start(config));
    EXPECT_EQ(hat->rtk(), rtk);
    EXPECT_TRUE(hat->waitAndGetFreshNavigation());
}

// Requires a real HAT, so it only runs with GNSSHAT_HW_TESTS set.
TEST(HatLifecycle, DeleteWakesBlockedThreads)
{
    if (!hardwareTestsEnabled())
        GTEST_SKIP() << "set GNSSHAT_HW_TESTS=1 to run on a real HAT";

    if (attachedReceiver().empty())
        GTEST_SKIP() << "no receiver attached";

    IGnssHat* hat = IGnssHat::create();
    // gpsd forwarding needs root for /dev/jimmypaputto; without it only the
    // navigation wait is covered.
    const bool forwarding = hat->startForwardForGpsd();

    // The receiver is not started, so no epoch arrives and both calls block
    // until the HAT is deleted. The threads must not touch it afterwards.
    std::atomic<int> woken{0};
    std::thread navigationWaiter([hat, &woken] {
        if (!hat->waitAndGetFreshNavigation())
            ++woken;
    });
    std::thread gpsdJoiner;
    if (forwarding)
    {
        gpsdJoiner = std::thread([hat, &woken] {
            hat->joinForwardForGpsd();
            ++woken;
        });
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    EXPECT_EQ(woken.load(), 0);

    delete hat;
    navigationWaiter.join();
    if (gpsdJoiner.joinable())
        gpsdJoiner.join();

    EXPECT_EQ(woken.load(), forwarding ? 2 : 1);
}

// Requires a real HAT, so it only runs with GNSSHAT_HW_TESTS set.
TEST(HatLifecycle, StopTokenEndsOnlyItsOwnWait)
{
    if (!hardwareTestsEnabled())
        GTEST_SKIP() << "set GNSSHAT_HW_TESTS=1 to run on a real HAT";

    if (attachedReceiver().empty())
        GTEST_SKIP() << "no receiver attached";

    std::unique_ptr<IGnssHat> hat(IGnssHat::create());
    EXPECT_FALSE(hat->timepulse()) << "timepulse is not enabled";

    // Not started, so no epoch arrives and only the token ends the waits.
    std::atomic<bool> firstStopped{false};
    std::jthread first([&](std::stop_token stop) {
        firstStopped = !hat->waitAndGetFreshNavigation(stop);
    });
    std::atomic<bool> secondReturned{false};
    std::jthread second([&](std::stop_token stop) {
        EXPECT_FALSE(hat->waitAndGetFreshNavigation(stop));
        secondReturned = true;
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    first.request_stop();
    first.join();
    EXPECT_TRUE(firstStopped);

    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    EXPECT_FALSE(secondReturned) << "a stopped token must not end other waits";
    second.request_stop();
    second.join();
    EXPECT_TRUE(secondReturned);
}

// Requires a real HAT, so it only runs with GNSSHAT_HW_TESTS set.
TEST(HatLifecycle, ShutdownEndsWaitsPermanently)
{
    if (!hardwareTestsEnabled())
        GTEST_SKIP() << "set GNSSHAT_HW_TESTS=1 to run on a real HAT";

    if (attachedReceiver().empty())
        GTEST_SKIP() << "no receiver attached";

    std::unique_ptr<IGnssHat> hat(IGnssHat::create());

    // Not started, so no epoch arrives and only shutdown() ends the wait.
    std::atomic<bool> stopped{false};
    std::thread waiter([&] {
        stopped = !hat->waitAndGetFreshNavigation();
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    EXPECT_FALSE(stopped);
    hat->shutdown();
    waiter.join();

    EXPECT_TRUE(stopped);
    hat->shutdown();
    EXPECT_FALSE(hat->waitAndGetFreshNavigation()) << "the stop is permanent";
    EXPECT_FALSE(hat->start(GnssConfig{}));
}

// Requires a real HAT and root for /dev/jimmypaputto, so it only runs with
// GNSSHAT_HW_TESTS set.
TEST(HatLifecycle, ShutdownEndsGpsdJoin)
{
    if (!hardwareTestsEnabled())
        GTEST_SKIP() << "set GNSSHAT_HW_TESTS=1 to run on a real HAT";

    if (attachedReceiver().empty())
        GTEST_SKIP() << "no receiver attached";

    std::unique_ptr<IGnssHat> hat(IGnssHat::create());
    if (!hat->startForwardForGpsd())
        GTEST_SKIP() << "gpsd forwarding needs root";

    const std::string devicePath = hat->getGpsdDevicePath();
    ASSERT_FALSE(devicePath.empty());

    std::atomic<bool> joined{false};
    std::thread joiner([&] {
        hat->joinForwardForGpsd();
        joined = true;
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    EXPECT_FALSE(joined);
    hat->shutdown();
    joiner.join();

    EXPECT_TRUE(joined);
    EXPECT_TRUE(hat->getGpsdDevicePath().empty());
    EXPECT_NE(::access(devicePath.c_str(), F_OK), 0)
        << devicePath << " left behind";
    EXPECT_FALSE(hat->startForwardForGpsd()) << "the stop is permanent";
}

// Requires a real HAT, so it only runs with GNSSHAT_HW_TESTS set.
TEST(HatLifecycle, WaitForEventTimesOutThenStops)
{
    if (!hardwareTestsEnabled())
        GTEST_SKIP() << "set GNSSHAT_HW_TESTS=1 to run on a real HAT";

    const std::string product = attachedReceiver();
    if (product.empty())
        GTEST_SKIP() << "no receiver attached";

    using namespace std::chrono_literals;
    std::unique_ptr<IGnssHat> hat(IGnssHat::create());

    // Not started, so no epoch arrives.
    EXPECT_EQ(hat->waitForEvent(EHatEvent::Navigation, 20ms),
        EWaitResult::Timeout);
    EXPECT_EQ(hat->waitForEvent(EHatEvent::Timepulse, 20ms),
        EWaitResult::Stopped) << "timepulse is not enabled";
    if (product != "L1/L5 GNSS TIME HAT")
    {
        EXPECT_EQ(hat->waitForEvent(EHatEvent::TimeMark, 20ms),
            EWaitResult::Stopped) << "no time mark input";
    }

    hat->shutdown();
    EXPECT_EQ(hat->waitForEvent(EHatEvent::Navigation, 20ms),
        EWaitResult::Stopped);
}

// Requires a real HAT, so it only runs with GNSSHAT_HW_TESTS set.
TEST(HatLifecycle, EnableTimepulseFailsWhenTheLineIsTaken)
{
    if (!hardwareTestsEnabled())
        GTEST_SKIP() << "set GNSSHAT_HW_TESTS=1 to run on a real HAT";

    if (Hat::detectProduct().empty())
        GTEST_SKIP() << "no HAT detected";

    std::unique_ptr<IGnssHat> first(IGnssHat::create());
    std::unique_ptr<IGnssHat> second(IGnssHat::create());
    ASSERT_TRUE(first->enableTimepulse());
    EXPECT_FALSE(second->enableTimepulse());
    EXPECT_FALSE(second->timepulse()) << "the failed enable left it disabled";
}
