/*
 * Jimmy Paputto 2026
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <map>
#include <optional>
#include <span>
#include <vector>

#include "common/Notifier.hpp"
#include "ublox/GnssConfig.hpp"
#include "ublox/ICommDriver.hpp"
#include "ublox/NavigationStore.hpp"
#include "ublox/Startup.hpp"
#include "ublox/UbloxConfigRegistry.hpp"
#include "ublox/UbxCfgKeys.hpp"
#include "ublox/UbxParser.hpp"
#include "ublox/ubxmsg/UBX_CFG_VALGET.hpp"


using namespace JimmyPaputto;
using Clock = std::chrono::steady_clock;

namespace
{

std::vector<uint8_t> ubxFrame(uint8_t classId, uint8_t msgId,
    const std::vector<uint8_t>& payload)
{
    const auto length = static_cast<uint16_t>(payload.size());
    std::vector<uint8_t> frame {
        0xB5, 0x62, classId, msgId,
        static_cast<uint8_t>(length), static_cast<uint8_t>(length >> 8)
    };
    frame.insert(frame.end(), payload.begin(), payload.end());
    UbxParser::addChecksum(frame);
    return frame;
}

uint32_t readKey(std::span<const uint8_t> bytes, std::size_t offset)
{
    uint32_t key = 0;
    std::memcpy(&key, bytes.data() + offset, sizeof(key));
    return key;
}

// Answers CFG-VALGET and CFG-VALSET like the receiver does on SPI: the reply
// comes out on the reads that follow a command, not during the command.
class FakeReceiver final : public ICommDriver
{
public:
    struct Command
    {
        std::vector<uint8_t> frame;
        std::size_t transferSize;
        Clock::time_point sentAt;
        std::optional<Clock::time_point> firstReadAt;
    };

    std::map<uint32_t, std::vector<uint8_t>> values;
    bool rejectCommands = false;
    std::vector<Command> commands;

    void transmitReceive(std::span<const uint8_t> txBuff,
        std::vector<uint8_t>& rxBuff) override
    {
        commands.push_back({
            { txBuff.begin(), txBuff.end() }, rxBuff.size(), Clock::now(), {}
        });
        std::ranges::fill(rxBuff, 0xFF);
        answer(txBuff);
    }

    void getRxBuff(uint8_t* rxBuff, const uint32_t size) override
    {
        if (!commands.empty() && !commands.back().firstReadAt)
            commands.back().firstReadAt = Clock::now();

        const auto count = std::min<std::size_t>(size, pending_.size());
        std::memcpy(rxBuff, pending_.data(), count);
        std::memset(rxBuff + count, 0xFF, size - count);
        pending_.erase(pending_.begin(), pending_.begin() + count);
    }

private:
    void answer(std::span<const uint8_t> frame)
    {
        // Both messages carry 4 bytes ahead of their keys.
        constexpr std::size_t firstKey = 6 + 4;
        const std::size_t end = frame.size() - 2;
        const uint8_t classId = frame[2];
        const uint8_t msgId = frame[3];

        if (rejectCommands)
        {
            reply(ubxFrame(0x05, 0x00, { classId, msgId }));
            return;
        }

        if (classId == 0x06 && msgId == 0x8B)
        {
            std::vector<uint8_t> payload { 0x01, 0x00, 0x00, 0x00 };
            for (std::size_t offset = firstKey; offset + 4 <= end; offset += 4)
            {
                const auto& value = values[readKey(frame, offset)];
                payload.insert(payload.end(),
                    frame.begin() + offset, frame.begin() + offset + 4);
                payload.insert(payload.end(), value.begin(), value.end());
            }
            reply(ubxFrame(0x06, 0x8B, payload));
        }
        else if (classId == 0x06 && msgId == 0x8A)
        {
            for (std::size_t offset = firstKey; offset + 4 <= end; )
            {
                const auto key = readKey(frame, offset);
                const auto size = UbxCfgKeys::keySize(key);
                offset += 4;
                values[key].assign(
                    frame.begin() + offset, frame.begin() + offset + size);
                offset += size;
            }
        }
        reply(ubxFrame(0x05, 0x01, { classId, msgId }));
    }

    void reply(const std::vector<uint8_t>& frame)
    {
        pending_.insert(pending_.end(), frame.begin(), frame.end());
    }

    std::vector<uint8_t> pending_;
};

class TestableStartup final : public M9NStartup
{
public:
    using M9NStartup::M9NStartup;
    using StartupBase::awaitAck;
    using StartupBase::configure;
};

GnssConfig oneHertz()
{
    GnssConfig config{};
    config.measurementRate_Hz = 1;
    return config;
}

struct StartupHarness
{
    GnssConfig config = oneHertz();
    UbloxConfigRegistry configRegistry{config};
    NavigationStore navigationStore;
    Notifier timeMarkNotifier;
    UbxFrameQueue gpsdUbxFramesQueue;
    UbxParser parser{configRegistry, navigationStore, timeMarkNotifier,
        gpsdUbxFramesQueue};
    FakeReceiver receiver;
    TestableStartup startup{receiver, configRegistry, parser};
};

// Time from the VALSET leaving to the first read after it.
std::optional<std::chrono::nanoseconds> idleAfterValset(
    const FakeReceiver& receiver)
{
    for (const auto& command : receiver.commands)
        if (command.frame[3] == 0x8A && command.firstReadAt)
            return *command.firstReadAt - command.sentAt;
    return std::nullopt;
}

// The bytes the receiver was told to store under the key.
std::vector<uint8_t> storedValue(const FakeReceiver& receiver,
    const uint32_t key)
{
    const auto it = receiver.values.find(key);
    return it == receiver.values.end() ? std::vector<uint8_t>{} : it->second;
}

// Runs the M9N startup on the fake receiver with the given config.
class M9NStartupRun
{
public:
    explicit M9NStartupRun(const GnssConfig& config)
    :   configRegistry(config),
        parser(configRegistry, navigationStore, timeMarkNotifier,
            gpsdUbxFramesQueue),
        startup(receiver, configRegistry, parser)
    {
        result = startup.execute();
    }

    UbloxConfigRegistry configRegistry;
    NavigationStore navigationStore;
    Notifier timeMarkNotifier;
    UbxFrameQueue gpsdUbxFramesQueue;
    UbxParser parser;
    FakeReceiver receiver;
    M9NStartup startup;
    bool result;
};

// Runs the F9P startup on the fake receiver with the given config.
class F9PStartupRun
{
public:
    explicit F9PStartupRun(const GnssConfig& config)
    :   configRegistry(config),
        parser(configRegistry, navigationStore, timeMarkNotifier,
            gpsdUbxFramesQueue),
        startup(receiver, configRegistry, parser)
    {
        result = startup.execute();
    }

    UbloxConfigRegistry configRegistry;
    NavigationStore navigationStore;
    Notifier timeMarkNotifier;
    UbxFrameQueue gpsdUbxFramesQueue;
    UbxParser parser;
    FakeReceiver receiver;
    F9PStartup startup;
    bool result;
};

// The USB startups read from a SerialDriver, so the fake receiver is read here.
template<class UsbStartup>
class UsbStartupOnFakeReceiver final : public UsbStartup
{
public:
    using UsbStartup::UsbStartup;

protected:
    int pollRxData(uint8_t* rxBuff, uint32_t size, int) override
    {
        this->commDriver_.getRxBuff(rxBuff, size);
        return size;
    }
};

template<class UsbStartup>
class UsbStartupRun
{
public:
    explicit UsbStartupRun(const GnssConfig& config)
    :   configRegistry(config),
        parser(configRegistry, navigationStore, timeMarkNotifier,
            gpsdUbxFramesQueue),
        startup(receiver, configRegistry, parser)
    {
        result = startup.execute();
    }

    UbloxConfigRegistry configRegistry;
    NavigationStore navigationStore;
    Notifier timeMarkNotifier;
    UbxFrameQueue gpsdUbxFramesQueue;
    UbxParser parser;
    FakeReceiver receiver;
    UsbStartupOnFakeReceiver<UsbStartup> startup;
    bool result;
};

// The F10T startup talks to a UartDriver, so only what it prepares is looked at.
class PreparedF10TStartup final : public F10TStartup
{
public:
    using F10TStartup::F10TStartup;
    using StartupBase::constellationKeys_;
    using StartupBase::getExpectedValue;
};

GnssConfig rtkBase(const GnssConfig::Constellations& constellations)
{
    GnssConfig config = oneHertz();
    config.constellations = constellations;
    config.rtk = RtkConfig {
        .mode = ERtkMode::Base,
        .base = RtkBaseConfig { .mode = BaseConfig::SurveyIn { 60, 2.0 } }
    };
    return config;
}

}  // namespace


TEST(StartupConstellations, AreAllOnUnlessTheConfigChooses)
{
    M9NStartupRun run { oneHertz() };

    ASSERT_TRUE(run.result);
    for (const auto key : {
        UbxCfgKeys::CFG_SIGNAL_GPS_ENA, UbxCfgKeys::CFG_SIGNAL_SBAS_ENA,
        UbxCfgKeys::CFG_SIGNAL_GAL_ENA, UbxCfgKeys::CFG_SIGNAL_BDS_ENA,
        UbxCfgKeys::CFG_SIGNAL_QZSS_ENA, UbxCfgKeys::CFG_SIGNAL_GLO_ENA
    })
    {
        EXPECT_EQ(storedValue(run.receiver, key), std::vector<uint8_t>{ 1 })
            << std::hex << key;
    }
}

TEST(StartupConstellations, TurnsOffTheOnesLeftOut)
{
    GnssConfig config = oneHertz();
    config.constellations = GnssConfig::Constellations {
        .gps = true, .galileo = true, .beidou = false,
        .glonass = false, .qzss = false, .sbas = true
    };
    M9NStartupRun run { config };

    ASSERT_TRUE(run.result);
    const std::vector<uint8_t> on { 1 }, off { 0 };
    EXPECT_EQ(storedValue(run.receiver, UbxCfgKeys::CFG_SIGNAL_GPS_ENA), on);
    EXPECT_EQ(storedValue(run.receiver, UbxCfgKeys::CFG_SIGNAL_GAL_ENA), on);
    EXPECT_EQ(storedValue(run.receiver, UbxCfgKeys::CFG_SIGNAL_SBAS_ENA), on);
    EXPECT_EQ(storedValue(run.receiver, UbxCfgKeys::CFG_SIGNAL_BDS_ENA), off);
    EXPECT_EQ(storedValue(run.receiver, UbxCfgKeys::CFG_SIGNAL_GLO_ENA), off);
    EXPECT_EQ(storedValue(run.receiver, UbxCfgKeys::CFG_SIGNAL_QZSS_ENA), off);
}

TEST(StartupConstellations, RestoresASystemThatWasSavedAsOffInFlash)
{
    StartupHarness hat;
    hat.receiver.values[UbxCfgKeys::CFG_SIGNAL_GLO_ENA] = { 0 };
    M9NStartup startup { hat.receiver, hat.configRegistry, hat.parser };

    EXPECT_TRUE(startup.execute());

    EXPECT_EQ(storedValue(hat.receiver, UbxCfgKeys::CFG_SIGNAL_GLO_ENA),
        std::vector<uint8_t>{ 1 });
}

TEST(StartupConstellations, TheF10TDoesNotTouchGlonass)
{
    GnssConfig config = oneHertz();
    UbloxConfigRegistry configRegistry { config };
    NavigationStore store;
    Notifier timeMark;
    UbxFrameQueue gpsdUbxFramesQueue;
    UbxParser parser { configRegistry, store, timeMark, gpsdUbxFramesQueue };
    FakeReceiver receiver;
    PreparedF10TStartup startup { receiver, configRegistry, parser };

    EXPECT_EQ(startup.constellationKeys_.size(), 5u);
    EXPECT_TRUE(std::ranges::find(startup.constellationKeys_,
        UbxCfgKeys::CFG_SIGNAL_GLO_ENA) == startup.constellationKeys_.end());
    EXPECT_EQ(startup.getExpectedValue(UbxCfgKeys::CFG_SIGNAL_BDS_ENA),
        std::vector<uint8_t>{ 1 });
}

TEST(StartupConstellations, ABaseSendsRtcmOnlyForTheSystemsItUses)
{
    F9PStartupRun run { rtkBase({
        .gps = true, .galileo = false, .beidou = false,
        .glonass = true, .qzss = true, .sbas = true
    }) };

    ASSERT_TRUE(run.result);
    const std::vector<uint8_t> on { 1 }, off { 0 };
    EXPECT_EQ(storedValue(run.receiver,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1005_UART2), on);
    EXPECT_EQ(storedValue(run.receiver,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1077_UART2), on);
    EXPECT_EQ(storedValue(run.receiver,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1087_UART2), on);
    EXPECT_EQ(storedValue(run.receiver,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1230_UART2), on);
    EXPECT_EQ(storedValue(run.receiver,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1094_UART2), off);
    EXPECT_EQ(storedValue(run.receiver,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1097_UART2), off);
    EXPECT_EQ(storedValue(run.receiver,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1124_UART2), off);
    EXPECT_EQ(storedValue(run.receiver,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1127_UART2), off);
}

TEST(StartupConstellations, AllBaseMessagesAreSentByDefault)
{
    F9PStartupRun run { rtkBase({}) };

    ASSERT_TRUE(run.result);
    for (const auto key : {
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1005_UART2,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1077_UART2,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1087_UART2,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1097_UART2,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1127_UART2,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1230_UART2
    })
    {
        EXPECT_EQ(storedValue(run.receiver, key), std::vector<uint8_t>{ 1 })
            << std::hex << key;
    }
}

TEST(StartupRtkCorrections, FullSendsOnlyMsm7)
{
    GnssConfig config = rtkBase({});
    config.rtk->base->corrections = ERtkCorrections::Full;
    F9PStartupRun run { config };

    ASSERT_TRUE(run.result);
    const std::vector<uint8_t> on { 1 }, off { 0 };
    for (const auto key : {
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1077_UART2,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1087_UART2,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1097_UART2,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1127_UART2
    })
        EXPECT_EQ(storedValue(run.receiver, key), on) << std::hex << key;
    for (const auto key : {
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1074_UART2,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1084_UART2,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1094_UART2,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1124_UART2
    })
        EXPECT_EQ(storedValue(run.receiver, key), off) << std::hex << key;
}

TEST(StartupRtkCorrections, TinySendsOnlyMsm4)
{
    GnssConfig config = rtkBase({});
    config.rtk->base->corrections = ERtkCorrections::Tiny;
    F9PStartupRun run { config };

    ASSERT_TRUE(run.result);
    const std::vector<uint8_t> on { 1 }, off { 0 };
    for (const auto key : {
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1074_UART2,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1084_UART2,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1094_UART2,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1124_UART2
    })
        EXPECT_EQ(storedValue(run.receiver, key), on) << std::hex << key;
    for (const auto key : {
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1077_UART2,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1087_UART2,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1097_UART2,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1127_UART2
    })
        EXPECT_EQ(storedValue(run.receiver, key), off) << std::hex << key;
    EXPECT_EQ(storedValue(run.receiver,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1005_UART2), on);
    EXPECT_EQ(storedValue(run.receiver,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1230_UART2), on);
}

TEST(StartupConstellations, TheReceiverGetsTimeToRestartItsGnssSubsystem)
{
    StartupHarness hat;
    hat.receiver.values[UbxCfgKeys::CFG_SIGNAL_GAL_ENA] = { 0 };
    const std::array keys { UbxCfgKeys::CFG_SIGNAL_GAL_ENA };

    EXPECT_TRUE(hat.startup.configure(keys));

    // The VALSET, and the VALGET that verifies it.
    const auto& commands = hat.receiver.commands;
    ASSERT_EQ(commands.size(), 3u);
    EXPECT_EQ(commands[1].frame[3], 0x8A);
    EXPECT_GE(commands[2].sentAt - commands[1].sentAt,
        std::chrono::milliseconds(500));
}

TEST(StartupMessages, OnlyTheF9PSendsHighPrecisionPosition)
{
    M9NStartupRun m9n { oneHertz() };
    F9PStartupRun f9p { oneHertz() };

    ASSERT_TRUE(m9n.result);
    ASSERT_TRUE(f9p.result);
    EXPECT_TRUE(storedValue(m9n.receiver,
        UbxCfgKeys::CFG_MSGOUT_UBX_NAV_HPPOSLLH_SPI).empty());
    EXPECT_EQ(storedValue(f9p.receiver,
        UbxCfgKeys::CFG_MSGOUT_UBX_NAV_HPPOSLLH_SPI), std::vector<uint8_t>{ 1 });
}

TEST(Startup, SendsACommandInATransferOfItsOwnSize)
{
    StartupHarness hat;
    hat.receiver.values[UbxCfgKeys::CFG_RATE_MEAS] = { 0xE8, 0x03 };
    const auto poll = ubxmsg::UBX_CFG_VALGET::poll(UbxCfgKeys::CFG_RATE_MEAS);

    EXPECT_TRUE(hat.startup.awaitAck(poll, EUbxMsg::UBX_CFG_VALGET));

    ASSERT_EQ(hat.receiver.commands.size(), 1u);
    EXPECT_EQ(hat.receiver.commands[0].transferSize, poll.size());
}

TEST(Startup, LeavesTheBusIdleWhileTheSpiPortIsReconfigured)
{
    StartupHarness hat;
    hat.receiver.values[UbxCfgKeys::CFG_SPI_MAXFF] = { 50 };
    const std::array keys { UbxCfgKeys::CFG_SPI_MAXFF };

    EXPECT_TRUE(hat.startup.configure(keys));

    const auto idle = idleAfterValset(hat.receiver);
    ASSERT_TRUE(idle.has_value());
    EXPECT_GE(*idle, std::chrono::milliseconds(10));
    EXPECT_EQ(hat.receiver.values[UbxCfgKeys::CFG_SPI_MAXFF],
        std::vector<uint8_t>{ 63 });
}

TEST(Startup, FindsTheSpiSettingBehindOtherSettings)
{
    StartupHarness hat;
    hat.receiver.values[UbxCfgKeys::CFG_RATE_MEAS] = { 0xF4, 0x01 };
    hat.receiver.values[UbxCfgKeys::CFG_SPI_MAXFF] = { 50 };
    const std::array keys {
        UbxCfgKeys::CFG_RATE_MEAS, UbxCfgKeys::CFG_SPI_MAXFF
    };

    EXPECT_TRUE(hat.startup.configure(keys));

    const auto idle = idleAfterValset(hat.receiver);
    ASSERT_TRUE(idle.has_value());
    EXPECT_GE(*idle, std::chrono::milliseconds(10));
}

TEST(Startup, DoesNotWaitAfterOtherSettings)
{
    StartupHarness hat;
    hat.receiver.values[UbxCfgKeys::CFG_RATE_MEAS] = { 0xF4, 0x01 };
    const std::array keys { UbxCfgKeys::CFG_RATE_MEAS };

    EXPECT_TRUE(hat.startup.configure(keys));

    const auto idle = idleAfterValset(hat.receiver);
    ASSERT_TRUE(idle.has_value());
    EXPECT_LT(*idle, std::chrono::milliseconds(10));
}

TEST(Startup, StopsWaitingWhenTheReceiverRejectsTheCommand)
{
    StartupHarness hat;
    hat.receiver.rejectCommands = true;
    const auto poll = ubxmsg::UBX_CFG_VALGET::poll(UbxCfgKeys::CFG_RATE_MEAS);

    const auto start = Clock::now();
    EXPECT_FALSE(hat.startup.awaitAck(poll, EUbxMsg::UBX_CFG_VALGET));

    EXPECT_LT(Clock::now() - start, std::chrono::seconds(1));
}

TEST(StartupUsb, SendsTheMessagesOverUsbAndLeavesSpiAlone)
{
    UsbStartupRun<M9NUsbStartup> m9n { oneHertz() };
    UsbStartupRun<F9PUsbStartup> f9p { oneHertz() };

    ASSERT_TRUE(m9n.result);
    ASSERT_TRUE(f9p.result);
    const std::vector<uint8_t> on { 1 }, off { 0 };
    for (const auto key : {
        UbxCfgKeys::CFG_MSGOUT_UBX_NAV_PVT_USB,
        UbxCfgKeys::CFG_MSGOUT_UBX_NAV_EOE_USB
    })
    {
        EXPECT_EQ(storedValue(m9n.receiver, key), on) << std::hex << key;
        EXPECT_EQ(storedValue(f9p.receiver, key), on) << std::hex << key;
    }
    EXPECT_TRUE(storedValue(m9n.receiver,
        UbxCfgKeys::CFG_MSGOUT_UBX_NAV_HPPOSLLH_USB).empty());
    EXPECT_EQ(storedValue(f9p.receiver,
        UbxCfgKeys::CFG_MSGOUT_UBX_NAV_HPPOSLLH_USB), on);
    EXPECT_EQ(storedValue(f9p.receiver,
        UbxCfgKeys::CFG_USBOUTPROT_RTCM3X), off);
    EXPECT_TRUE(storedValue(f9p.receiver,
        UbxCfgKeys::CFG_MSGOUT_UBX_NAV_PVT_SPI).empty());
    EXPECT_TRUE(storedValue(f9p.receiver,
        UbxCfgKeys::CFG_TXREADY_ENABLED).empty());
}

TEST(StartupUsb, ChoosesTheConstellations)
{
    GnssConfig config = oneHertz();
    config.constellations = GnssConfig::Constellations {
        .gps = true, .galileo = true, .beidou = false,
        .glonass = false, .qzss = true, .sbas = true
    };
    UsbStartupRun<F9PUsbStartup> run { config };

    ASSERT_TRUE(run.result);
    const std::vector<uint8_t> on { 1 }, off { 0 };
    EXPECT_EQ(storedValue(run.receiver, UbxCfgKeys::CFG_SIGNAL_GAL_ENA), on);
    EXPECT_EQ(storedValue(run.receiver, UbxCfgKeys::CFG_SIGNAL_GLO_ENA), off);
}

TEST(StartupUsb, ABaseSendsTheChosenCorrectionsOverUsb)
{
    GnssConfig config = rtkBase({
        .gps = true, .galileo = true, .beidou = true,
        .glonass = false, .qzss = true, .sbas = true
    });
    config.rtk->base->corrections = ERtkCorrections::Tiny;
    UsbStartupRun<F9PUsbStartup> run { config };

    ASSERT_TRUE(run.result);
    const std::vector<uint8_t> on { 1 }, off { 0 };
    EXPECT_EQ(storedValue(run.receiver, UbxCfgKeys::CFG_USBOUTPROT_RTCM3X), on);
    EXPECT_EQ(storedValue(run.receiver,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1005_USB), on);
    EXPECT_EQ(storedValue(run.receiver,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1074_USB), on);
    EXPECT_EQ(storedValue(run.receiver,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1077_USB), off);
    EXPECT_EQ(storedValue(run.receiver,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1084_USB), off);
    EXPECT_EQ(storedValue(run.receiver,
        UbxCfgKeys::CFG_MSGOUT_RTCM_3X_TYPE1230_USB), off);
}

TEST(StartupUsb, ARoverAcceptsCorrectionsOverUsb)
{
    GnssConfig config = oneHertz();
    config.rtk = RtkConfig { .mode = ERtkMode::Rover, .base = std::nullopt };
    UsbStartupRun<F9PUsbStartup> run { config };

    ASSERT_TRUE(run.result);
    EXPECT_EQ(storedValue(run.receiver, UbxCfgKeys::CFG_USBINPROT_RTCM3X),
        std::vector<uint8_t>{ 1 });
}
