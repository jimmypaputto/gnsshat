/*
 * Jimmy Paputto 2024
 */

#include "GnssHat.hpp"

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <fstream>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <type_traits>

#include "common/BlockingCalls.hpp"
#include "common/ThreadingSignals.hpp"
#include "gpsd/NmeaForwarder.hpp"
#include "gpsd/UbxForwarder.hpp"
#include "gpsd/UbxFrameQueue.hpp"
#include "ublox/GnssConfig.hpp"
#include "ublox/NavigationStore.hpp"
#include "ublox/RtkFactory.hpp"
#include "ublox/Run.hpp"
#include "ublox/SpiDriver.hpp"
#include "ublox/Timepulse.hpp"
#include "ublox/TxReady.hpp"
#include "ublox/UartDriver.hpp"
#include "ublox/Ublox.hpp"
#include "ublox/UbloxProbe.hpp"
#include "ublox/UsbDeviceScanner.hpp"
#include "ublox/UsbDriver.hpp"
#include "ublox/ubxmsg/UBX_CFG_CFG.hpp"
#include "ublox/ubxmsg/UBX_CFG_RST.hpp"


namespace JimmyPaputto
{

template<typename RunStrategy>
struct RequiresRtcm3Store : std::false_type {};

template<>
struct RequiresRtcm3Store<F9PRun> : std::true_type {};

template<>
struct RequiresRtcm3Store<F9PUsbRun> : std::true_type {};

template<typename RunStrategy>
std::enable_if_t<
    !RequiresRtcm3Store<RunStrategy>::value, 
    std::unique_ptr<IRunStrategy>
> createRunStrategy(
    ICommDriver& commDriver, 
    UbxParser& ubxParser, 
    Notifier& txReadyNotifier, 
    Notifier& navigationNotifier)
{
    if constexpr (std::is_same_v<RunStrategy, M9NRun>)
    {
        return std::make_unique<M9NRun>(
            commDriver, ubxParser, txReadyNotifier, navigationNotifier
        );
    }
    else if constexpr (std::is_same_v<RunStrategy, F10TRun>)
    {
        return std::make_unique<F10TRun>(
            commDriver, ubxParser, navigationNotifier
        );
    }
    else if constexpr (std::is_same_v<RunStrategy, UbxUsbRun>)
    {
        return std::make_unique<UbxUsbRun>(
            commDriver, ubxParser, navigationNotifier
        );
    }
}

template<typename RunStrategy>
std::enable_if_t<
    RequiresRtcm3Store<RunStrategy>::value, 
    std::unique_ptr<IRunStrategy>
> createRunStrategy(
    ICommDriver& commDriver, 
    UbxParser& ubxParser, 
    Notifier& txReadyNotifier, 
    Notifier& navigationNotifier,
    Rtcm3Store& rtcm3Store,
    const GnssConfig& config)
{
    if constexpr (std::is_same_v<RunStrategy, F9PRun>)
    {
        return std::make_unique<F9PRun>(
            commDriver, ubxParser, txReadyNotifier, navigationNotifier,
            rtcm3Store, config
        );
    }
    else
    {
        return std::make_unique<F9PUsbRun>(
            commDriver, ubxParser, navigationNotifier, rtcm3Store, config
        );
    }
}

class GnssHat : public IGnssHat
{
public:
    explicit GnssHat(
        std::unique_ptr<ICommDriver>&& commDriver
    );
    ~GnssHat() override;

    template<class StartupStrategy, class RunStrategy>
    bool start(const GnssConfig& config);
    std::optional<Navigation> waitAndGetFreshNavigation(
        std::stop_token stop) override;
    Navigation navigation() const override;
    bool enableTimepulse() override;
    void disableTimepulse() override;
    bool startForwardForGpsd(EGpsdProtocol protocol) override;
    void stopForwardForGpsd() override;
    void joinForwardForGpsd() override;
    std::string getGpsdDevicePath() const override;
    void hardResetUbloxSom_ColdStart() const override;
    void softResetUbloxSom_HotStart() override;
    bool timepulse(std::stop_token stop) override;

    std::optional<TimeMark> timeMark() const override;
    std::optional<TimeMark> waitAndGetFreshTimeMark(
        std::stop_token stop) override;

    EWaitResult waitForEvent(EHatEvent event,
        std::chrono::milliseconds timeout) override;
    void shutdown() override;

    SystemHealth systemHealth() const override;
    std::string swVersion() const override
    {
        return navigationStore_.swVersion();
    }
    std::string hwVersion() const override
    {
        return navigationStore_.hwVersion();
    }
    std::vector<std::string> monVerExtensions() const override
    {
        return navigationStore_.monVerExtensions();
    }

protected:
    EWaitResult waitFor(Notifier& notifier, std::chrono::milliseconds timeout);
    virtual void warnTimepulseNotEnabled() const;
    // First step of every destructor in the hierarchy, before any member is
    // destroyed.
    void shutdownAndWaitForBlockingCalls();
    void stopUbloxThread();
    virtual std::optional<std::reference_wrapper<Rtcm3Store>> rtcm3Store();

    std::unique_ptr<ICommDriver> commDriver_;
    NavigationStore navigationStore_;
    UbxFrameQueue gpsdUbxFramesQueue_;
    std::unique_ptr<IUbloxConfigRegistry> configRegistry_;
    std::unique_ptr<UbxParser> ubxParser_;
    std::unique_ptr<IRunStrategy> runStrategy_;
    std::unique_ptr<IStartupStrategy> startupStrategy_;
    std::unique_ptr<Ublox> ublox_;
    std::unique_ptr<TxReadyInterrupt> txReady_;
    std::unique_ptr<Timepulse> timepulse_;
    // Shared so that joinForwardForGpsd() keeps the forwarder alive while
    // another thread stops or replaces it.
    std::shared_ptr<GpsdForwarder> gpsdForwarder_;
    mutable std::mutex gpsdForwarderMtx_;
    Notifier txReadyNotifier_;
    Notifier timepulseNotifier_;
    Notifier navigationNotifier_;
    Notifier timeMarkNotifier_;
    GnssConfig config_;

    std::stop_source stopSource_;
    BlockingCalls blockingCalls_;
    std::jthread ubloxThread_;
    std::atomic<bool> timepulseEnabled_{false};
};

class GnssL1Hat : public GnssHat
{
public:
    explicit GnssL1Hat()
    :   GnssHat(std::make_unique<SpiDriver>())
    {}

    ~GnssL1Hat() override = default;

    bool start(const GnssConfig& config) override
    {
        return GnssHat::start<M9NStartup, M9NRun>(config);
    }

    std::string_view name() const override
    {
        return "L1 GNSS HAT";
    }

    IRtk* rtk() override
    {
        return nullptr;
    }
};

class GnssL1L5TimeHat : public GnssHat
{
public:
    explicit GnssL1L5TimeHat()
    :   GnssHat(std::make_unique<UartDriver>())
    {}

    ~GnssL1L5TimeHat() override
    {
        shutdownAndWaitForBlockingCalls();
        stopUbloxThread();
        gpsdForwarder_.reset();
    }

    bool start(const GnssConfig& config) override
    {
        return GnssHat::start<F10TStartup, F10TRun>(config);
    }

    std::string_view name() const override
    {
        return "L1/L5 GNSS TIME HAT";
    }

    IRtk* rtk() override
    {
        return nullptr;
    }

    std::optional<TimeMark> timeMark() const override
    {
        return navigationStore_.timeMark();
    }
    std::optional<TimeMark> waitAndGetFreshTimeMark(
        std::stop_token stop) override
    {
        BlockingCalls::Call call(blockingCalls_);
        if (!timeMarkNotifier_.wait(stopSource_.get_token(), stop))
            return std::nullopt;
        return navigationStore_.timeMark();
    }
    EWaitResult waitForEvent(EHatEvent event,
        std::chrono::milliseconds timeout) override
    {
        if (event != EHatEvent::TimeMark)
            return GnssHat::waitForEvent(event, timeout);

        BlockingCalls::Call call(blockingCalls_);
        return waitFor(timeMarkNotifier_, timeout);
    }

    SystemHealth systemHealth() const override
    {
        return navigationStore_.systemHealth();
    }
};

class GnssL1L5TRtkHat : public GnssHat
{
public:
    explicit GnssL1L5TRtkHat()
    :   GnssHat(std::make_unique<SpiDriver>()),
        rtcm3Store_(rtkCorrectionsNotifier_),
        rtk_(nullptr)
    {}

    ~GnssL1L5TRtkHat() override
    {
        shutdownAndWaitForBlockingCalls();
        stopUbloxThread();
        txReady_.reset();
        runStrategy_.reset();
    }

    bool start(const GnssConfig& config) override
    {
        const bool started = GnssHat::start<F9PStartup, F9PRun>(config);
        if (started)
        {
            rtk_ = std::unique_ptr<IRtk>(RtkFactory::create(rtcm3Store_,
                config, stopSource_.get_token(), blockingCalls_));
        }
        return started;
    }

    std::string_view name() const override
    {
        return "L1/L5 GNSS RTK HAT";
    }

    IRtk* rtk() override
    {
        return rtk_.get();
    }

    EWaitResult waitForEvent(EHatEvent event,
        std::chrono::milliseconds timeout) override
    {
        if (event != EHatEvent::RtkCorrections)
            return GnssHat::waitForEvent(event, timeout);

        BlockingCalls::Call call(blockingCalls_);
        return waitFor(rtkCorrectionsNotifier_, timeout);
    }

    SystemHealth systemHealth() const override
    {
        return navigationStore_.systemHealth();
    }

    std::optional<std::reference_wrapper<Rtcm3Store>> rtcm3Store() override
    {
        return std::ref(rtcm3Store_);
    }

private:
    Notifier rtkCorrectionsNotifier_;
    Rtcm3Store rtcm3Store_;
    std::unique_ptr<IRtk> rtk_;
};

class GnssUsb : public GnssHat
{
public:
    explicit GnssUsb(const std::string& devicePath)
    :   GnssHat(std::make_unique<UsbDriver>(devicePath))
    {}

    ~GnssUsb() override = default;

    bool start(const GnssConfig& config) override
    {
        return GnssHat::start<M9NUsbStartup, UbxUsbRun>(config);
    }

    std::string_view name() const override
    {
        return "u-blox USB GNSS receiver";
    }

    IRtk* rtk() override
    {
        return nullptr;
    }

    bool enableTimepulse() override
    {
        warnTimepulseNotEnabled();
        return false;
    }

    void hardResetUbloxSom_ColdStart() const override
    {
        sendReset(ubxmsg::UBX_CFG_RST::coldStartGnssOnly());
    }

    void softResetUbloxSom_HotStart() override
    {
        sendReset(ubxmsg::UBX_CFG_RST::hotStartGnssOnly());
    }

protected:
    void warnTimepulseNotEnabled() const override
    {
        fprintf(
            stderr,
            "[GNSS] Timepulse needs GPIO 5 of the HAT header and is not "
            "available over USB\r\n"
        );
    }

private:
    void sendReset(const std::vector<uint8_t>& frame) const
    {
        std::vector<uint8_t> rxBuffer;
        commDriver_->transmitReceive(ubxmsg::UBX_CFG_CFG::loadSaved(), rxBuffer);
        commDriver_->transmitReceive(frame, rxBuffer);
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    }
};

class GnssUsbRtk : public GnssUsb
{
public:
    explicit GnssUsbRtk(const std::string& devicePath)
    :   GnssUsb(devicePath),
        rtcm3Store_(rtkCorrectionsNotifier_),
        rtk_(nullptr)
    {}

    ~GnssUsbRtk() override
    {
        shutdownAndWaitForBlockingCalls();
        stopUbloxThread();
        runStrategy_.reset();
    }

    bool start(const GnssConfig& config) override
    {
        const bool started = GnssHat::start<F9PUsbStartup, F9PUsbRun>(config);
        if (started)
        {
            rtk_ = std::unique_ptr<IRtk>(RtkFactory::create(rtcm3Store_,
                config, stopSource_.get_token(), blockingCalls_));
        }
        return started;
    }

    std::string_view name() const override
    {
        return "u-blox USB GNSS RTK receiver";
    }

    IRtk* rtk() override
    {
        return rtk_.get();
    }

    EWaitResult waitForEvent(EHatEvent event,
        std::chrono::milliseconds timeout) override
    {
        if (event != EHatEvent::RtkCorrections)
            return GnssHat::waitForEvent(event, timeout);

        BlockingCalls::Call call(blockingCalls_);
        return waitFor(rtkCorrectionsNotifier_, timeout);
    }

    SystemHealth systemHealth() const override
    {
        return navigationStore_.systemHealth();
    }

    std::optional<std::reference_wrapper<Rtcm3Store>> rtcm3Store() override
    {
        return std::ref(rtcm3Store_);
    }

private:
    Notifier rtkCorrectionsNotifier_;
    Rtcm3Store rtcm3Store_;
    std::unique_ptr<IRtk> rtk_;
};

static std::string readHatProduct()
{
    return Hat::detectProduct();
}

namespace Hat
{
    std::string readEepromField(const std::string& field)
    {
        const std::string path = "/proc/device-tree/hat/" + field;
        std::ifstream file(path);
        if (!file.is_open())
            return {};
        std::string value;
        std::getline(file, value, '\0');
        return value;
    }

    std::string detectProduct()
    {
        return readEepromField("product");
    }
}  // namespace Hat

namespace
{

[[noreturn]] void reportSeveralUsbReceivers(
    const std::vector<UsbGnssDevice>& usbDevices)
{
    fprintf(
        stderr,
        "[GNSS] No HAT and %zu u-blox receivers on USB, cannot choose one, "
        "FATAL\r\n",
        usbDevices.size()
    );
    for (const auto& device : usbDevices)
    {
        fprintf(
            stderr,
            "[GNSS]   %s %s\r\n",
            device.devicePath.c_str(),
            device.byPathAlias.c_str()
        );
    }
    std::terminate();
}

IGnssHat* createUsb(const std::string& devicePath)
{
    const auto identity = UbloxProbe::identify(devicePath);
    if (EUbloxModule::F9P == identity.ubloxSom)
        return new GnssUsbRtk(devicePath);
    if (EUbloxModule::M9N == identity.ubloxSom)
        return new GnssUsb(devicePath);

    fprintf(
        stderr,
        "[GNSS] Unsupported u-blox receiver %s on %s, FATAL\r\n",
        Utils::ubloxModule2string(identity.ubloxSom).c_str(),
        devicePath.c_str()
    );
    std::terminate();
}

}  // namespace

IGnssHat* IGnssHat::create()
{
    const std::string GnssL1HatProduct = "L1 GNSS HAT";
    const std::string GnssL1L5TimeHatProduct = "L1/L5 GNSS TIME HAT";
    const std::string GnssL1L5RtkHatProduct = "L1/L5 GNSS RTK HAT";
    const std::string hatProduct = readHatProduct();

    if (GnssL1HatProduct == hatProduct)
        return new GnssL1Hat();
    if (GnssL1L5TimeHatProduct == hatProduct)
        return new GnssL1L5TimeHat();
    if (GnssL1L5RtkHatProduct == hatProduct)
        return new GnssL1L5TRtkHat();

    if (hatProduct.empty())
    {
        const auto usbDevices = UsbDeviceScanner().scan();
        if (usbDevices.size() > 1)
            reportSeveralUsbReceivers(usbDevices);
        if (usbDevices.size() == 1)
            return createUsb(usbDevices.front().devicePath);
    }

    fprintf(stderr, "[GNSS] Unknown HAT '%s', FATAL\r\n", hatProduct.c_str());
    std::terminate();
}

GnssHat::GnssHat(std::unique_ptr<ICommDriver>&& commDriver)
:   commDriver_(std::move(commDriver)),
    configRegistry_(nullptr),
    ubxParser_(nullptr),
    startupStrategy_(nullptr),
    ublox_(nullptr),
    txReady_(nullptr),
    timepulse_(nullptr),
    gpsdForwarder_(nullptr)
{
}

GnssHat::~GnssHat()
{
    shutdownAndWaitForBlockingCalls();
    stopUbloxThread();
    txReady_.reset();
    timepulse_.reset();
    gpsdForwarder_.reset();
}

template<class StartupStrategy>
constexpr EUbloxModule ubloxModule()
{
    if constexpr (std::is_same_v<StartupStrategy, F10TStartup>)
        return EUbloxModule::F10T;
    else if constexpr (std::is_same_v<StartupStrategy, F9PStartup> ||
        std::is_same_v<StartupStrategy, F9PUsbStartup>)
        return EUbloxModule::F9P;
    else
        return EUbloxModule::M9N;
}

template<class StartupStrategy>
bool validateConfig(const GnssConfig& config)
{
    constexpr auto ubloxSom = ubloxModule<StartupStrategy>();
    if (!checkConstellations(ubloxSom, config.constellations))
        return false;
    if (!checkMeasurementRate(config.measurementRate_Hz, ubloxSom,
            config.constellations, config.rtk))
        return false;
    if (!checkTimepulsePinConfig(config.timepulsePinConfig))
        return false;
    if (!checkNavigationFilters(config.navigationFilters))
        return false;

    if constexpr (ubloxSom == EUbloxModule::M9N ||
        ubloxSom == EUbloxModule::F9P)
    {
        if (config.timing.has_value())
        {
            fprintf(
                stderr,
                "[GnssConfig] Timing is not supported on this HAT - "
                "use L1/L5 GNSS TIME HAT\r\n"
            );
            return false;
        }

        if constexpr (ubloxSom == EUbloxModule::M9N)
        {
            if (config.rtk.has_value())
            {
                fprintf(
                    stderr,
                    "[GnssConfig] RTK is not supported on this HAT - "
                    "use L1/L5 GNSS RTK HAT\r\n"
                );
                return false;
            }
        }
        else
        {
            if (!checkRtk(config.rtk))
                return false;
        }

        return checkGeofencing(config.geofencing);
    }
    else if constexpr (ubloxSom == EUbloxModule::F10T)
    {
        if (config.geofencing.has_value())
        {
            fprintf(
                stderr,
                "[GnssConfig] F10T does not support geofencing - "
                "must be nullopt\r\n"
            );
            return false;
        }
        if (config.rtk.has_value())
        {
            fprintf(
                stderr,
                "[GnssConfig] F10T does not support RTK - "
                "must be nullopt\r\n"
            );
            return false;
        }
        return checkTiming(config.timing);
    }

    return false;
}

template<class StartupStrategy, class RunStrategy>
bool GnssHat::start(const GnssConfig& config)
{
    if (ubloxThread_.joinable())
    {
        fprintf(stderr, "[GNSS] HAT already started; create a new instance "
            "to change the config\r\n");
        return false;
    }
    if (stopSource_.stop_requested())
    {
        fprintf(stderr, "[GNSS] HAT is shut down; create a new instance\r\n");
        return false;
    }
    if (!validateConfig<StartupStrategy>(config))
    {
        fprintf(stderr, "[GNSS] Invalid config\r\n");
        return false;
    }

    config_ = config;
    // A line opened before start() listens for the edge of the old polarity.
    if (timepulseEnabled_.load())
    {
        disableTimepulse();
        enableTimepulse();
    }
    configRegistry_ = std::make_unique<UbloxConfigRegistry>(config_);
    ubxParser_ = std::make_unique<UbxParser>(
        *configRegistry_, navigationStore_, timeMarkNotifier_, gpsdUbxFramesQueue_
    );
    startupStrategy_ = std::make_unique<StartupStrategy>(
        *commDriver_, *configRegistry_, *ubxParser_
    );
    if constexpr (RequiresRtcm3Store<RunStrategy>::value)
    {
        runStrategy_ = createRunStrategy<RunStrategy>(
            *commDriver_, *ubxParser_, txReadyNotifier_, navigationNotifier_,
            rtcm3Store()->get(), config
        );
    }
    else
    {
        runStrategy_ = createRunStrategy<RunStrategy>(
            *commDriver_, *ubxParser_, txReadyNotifier_, navigationNotifier_
        );
    }
    ublox_ = std::make_unique<Ublox>(
        *commDriver_, *configRegistry_, *ubxParser_, *startupStrategy_,
        *runStrategy_, navigationNotifier_
    );

    const bool isStartupDone = ublox_->startup();
    if (!isStartupDone)
    {
        fprintf(stderr, "[GNSS] Startup failed, check your hat\r\n");
        return false;
    }

    Geofencing::Cfg geofencingCfg{};
    if (config.geofencing.has_value())
    {
        const auto& geo = config.geofencing.value();
        geofencingCfg.confidenceLevel = geo.confidenceLevel;
        geofencingCfg.geofences = geo.geofences;
        geofencingCfg.pioEnabled = geo.pioPinPolarity.has_value();
        geofencingCfg.pinPolarity = geo.pioPinPolarity.value_or(
            EPioPinPolarity::LowMeansInside);
        geofencingCfg.pioPinNumber = geofencingPioPin;
    }
    navigationStore_.geofencingCfg(geofencingCfg);

    constexpr bool hasTxReadyPin = std::is_same_v<RunStrategy, M9NRun>
        || std::is_same_v<RunStrategy, F9PRun>;
    if constexpr (hasTxReadyPin)
    {
        try
        {
            txReady_ = std::make_unique<TxReadyInterrupt>(
                txReadyNotifier_, config.measurementRate_Hz
            );
        }
        catch (const std::runtime_error& e)
        {
            fprintf(stderr, "[GNSS] TX-READY interrupt: %s\r\n", e.what());
            return false;
        }
        txReady_->run();
    }

    ubloxThread_ = createSignalFreeThread([this](std::stop_token stoken){
        while (!stoken.stop_requested())
        {
            ublox_->run(stoken);
        }
    });

    return true;
}

std::optional<Navigation> GnssHat::waitAndGetFreshNavigation(
    std::stop_token stop)
{
    BlockingCalls::Call call(blockingCalls_);
    if (!navigationNotifier_.wait(stopSource_.get_token(), stop))
        return std::nullopt;

    return navigationStore_.navigation();
}

Navigation GnssHat::navigation() const
{
    return navigationStore_.navigation();
}

bool GnssHat::enableTimepulse()
{
    if (timepulseEnabled_.load())
    {
        fprintf(stderr, "[GNSS] Timepulse already enabled\r\n");
        return true;
    }

    try
    {
        timepulse_ = std::make_unique<Timepulse>(
            timepulseNotifier_, config_.timepulsePinConfig.polarity
        );
    }
    catch (const std::runtime_error&)
    {
        return false;
    }
    timepulse_->run();
    timepulseEnabled_.store(true);
    return true;
}

void GnssHat::disableTimepulse()
{
    if (!timepulseEnabled_.load())
        return;

    timepulseEnabled_.store(false);
    timepulse_.reset();
}

void GnssHat::hardResetUbloxSom_ColdStart() const
{
    constexpr auto timeForUbloxToWakeUp = std::chrono::milliseconds(1000);
    Ublox::powerOffUbloxSom();
    std::this_thread::sleep_for(timeForUbloxToWakeUp);
    Ublox::powerOnUbloxSom();
    std::this_thread::sleep_for(timeForUbloxToWakeUp);
}

void GnssHat::softResetUbloxSom_HotStart()
{
    const auto txBuffer = ubxmsg::UBX_CFG_RST::hotStart();
    std::vector<uint8_t> rxBuffer(txBuffer.size());
    commDriver_->transmitReceive(txBuffer, rxBuffer);
    // The receiver is deaf while it reboots; give it time so the first
    // startup poll does not go into the void.
    std::this_thread::sleep_for(std::chrono::milliseconds(1000));
}

void GnssHat::warnTimepulseNotEnabled() const
{
    fprintf(
        stderr,
        "[GNSS] Timepulse not enabled. Call enableTimepulse() first.\r\n"
    );
}

bool GnssHat::timepulse(std::stop_token stop)
{
    BlockingCalls::Call call(blockingCalls_);
    if (!timepulseEnabled_.load())
    {
        warnTimepulseNotEnabled();
        return false;
    }
    return timepulseNotifier_.wait(stopSource_.get_token(), stop);
}

std::optional<TimeMark> GnssHat::timeMark() const
{
    fprintf(stderr,
        "[GNSS] TimeMark is not supported on %.*s. "
        "Use L1/L5 GNSS TIME HAT.\r\n",
        static_cast<int>(name().size()), name().data());
    return std::nullopt;
}

SystemHealth GnssHat::systemHealth() const
{
    fprintf(stderr,
        "[GNSS] SystemHealth (UBX-MON-SYS) is not supported on %.*s. "
        "Use L1/L5 GNSS TIME HAT or L1/L5 GNSS RTK HAT.\r\n",
        static_cast<int>(name().size()), name().data());
    return SystemHealth{};
}

std::optional<TimeMark> GnssHat::waitAndGetFreshTimeMark(std::stop_token)
{
    fprintf(stderr,
        "[GNSS] TimeMark is not supported on %.*s. "
        "Use L1/L5 GNSS TIME HAT.\r\n",
        static_cast<int>(name().size()), name().data());
    return std::nullopt;
}

bool GnssHat::startForwardForGpsd(EGpsdProtocol protocol)
{
    std::lock_guard lock(gpsdForwarderMtx_);
    if (stopSource_.stop_requested())
    {
        fprintf(stderr, "[GNSS] HAT is shutting down, not forwarding\r\n");
        return false;
    }

    if (gpsdForwarder_ && gpsdForwarder_->isRunning())
    {
        if (gpsdForwarder_->protocol() == protocol)
        {
            fprintf(stderr, "[GNSS] gpsd forwarding already active\r\n");
            return true;
        }
        fprintf(stderr, "[GNSS] gpsd forwarding already active on %s; "
            "stop it before switching the protocol\r\n",
            gpsdForwarder_->devicePath().c_str());
        return false;
    }

    std::shared_ptr<GpsdForwarder> forwarder;
    switch (protocol)
    {
        case EGpsdProtocol::Ubx:
            forwarder = std::make_shared<UbxForwarder>(gpsdUbxFramesQueue_);
            break;
        case EGpsdProtocol::Nmea:
            forwarder = std::make_shared<NmeaForwarder>(
                navigationStore_, navigationNotifier_);
            break;
        default:
            fprintf(stderr, "[GNSS] Unknown gpsd protocol %d\r\n",
                static_cast<int>(protocol));
            return false;
    }

    if (!forwarder->start())
    {
        fprintf(stderr, "[GNSS] Failed to create virtual TTY for gpsd\r\n");
        return false;
    }

    gpsdForwarder_ = std::move(forwarder);
    return true;
}

void GnssHat::stopForwardForGpsd()
{
    std::lock_guard lock(gpsdForwarderMtx_);
    if (gpsdForwarder_)
        gpsdForwarder_->stop();
}

void GnssHat::joinForwardForGpsd()
{
    BlockingCalls::Call call(blockingCalls_);
    std::shared_ptr<GpsdForwarder> forwarder;
    {
        std::lock_guard lock(gpsdForwarderMtx_);
        forwarder = gpsdForwarder_;
    }
    if (!forwarder)
        return;

    forwarder->join();

    std::lock_guard lock(gpsdForwarderMtx_);
    if (gpsdForwarder_ == forwarder)
    {
        gpsdForwarder_.reset();
        printf("[GNSS] GPSD forwarding stopped\n");
    }
}

std::string GnssHat::getGpsdDevicePath() const
{
    std::lock_guard lock(gpsdForwarderMtx_);
    if (gpsdForwarder_ && gpsdForwarder_->isRunning())
        return gpsdForwarder_->devicePath();
    return "";
}

EWaitResult GnssHat::waitFor(Notifier& notifier,
    std::chrono::milliseconds timeout)
{
    switch (notifier.waitFor(stopSource_.get_token(), timeout))
    {
        case Notifier::EWaitFor::Notified: return EWaitResult::Ready;
        case Notifier::EWaitFor::TimedOut: return EWaitResult::Timeout;
        case Notifier::EWaitFor::Stopped:  return EWaitResult::Stopped;
    }
    return EWaitResult::Stopped;
}

EWaitResult GnssHat::waitForEvent(EHatEvent event,
    std::chrono::milliseconds timeout)
{
    BlockingCalls::Call call(blockingCalls_);
    switch (event)
    {
        case EHatEvent::Navigation:
            return waitFor(navigationNotifier_, timeout);
        case EHatEvent::Timepulse:
            if (!timepulseEnabled_.load())
            {
                warnTimepulseNotEnabled();
                return EWaitResult::Stopped;
            }
            return waitFor(timepulseNotifier_, timeout);
        case EHatEvent::TimeMark:
            // Only the TIME HAT has a time mark input; this reports that.
            waitAndGetFreshTimeMark({});
            return EWaitResult::Stopped;
        case EHatEvent::RtkCorrections:
            fprintf(stderr,
                "[GNSS] RTK corrections are not supported on %.*s. "
                "Use L1/L5 GNSS RTK HAT.\r\n",
                static_cast<int>(name().size()), name().data());
            return EWaitResult::Stopped;
    }
    return EWaitResult::Stopped;
}

void GnssHat::shutdown()
{
    stopSource_.request_stop();
    stopForwardForGpsd();
}

void GnssHat::shutdownAndWaitForBlockingCalls()
{
    shutdown();
    blockingCalls_.waitUntilNone();
}

void GnssHat::stopUbloxThread()
{
    ubloxThread_.request_stop();
    if (ubloxThread_.joinable())
        ubloxThread_.join();
}

std::optional<std::reference_wrapper<Rtcm3Store>> GnssHat::rtcm3Store()
{
    return std::nullopt;
}

namespace Utils
{

std::string eFixQuality2string(const EFixQuality e)
{
    switch (e)
    {
    case EFixQuality::Invalid:
        return "Invalid";
    case EFixQuality::GpsFix2D3D:
        return "GpsFix2D3D";
    case EFixQuality::DGNSS:
        return "DGNSS";
    case EFixQuality::PpsFix:
        return "PpsFix";
    case EFixQuality::FixedRTK:
        return "FixedRTK";
    case EFixQuality::FloatRtk:
        return "FloatRtk";
    case EFixQuality::DeadReckoning:
        return "DeadReckoning";
    default:
        return "Unknown";
    }
}

std::string eFixStatus2string(const EFixStatus e)
{
    switch (e)
    {
    case EFixStatus::Void:
        return "Void";
    case EFixStatus::Active:
        return "Active";
    default:
        return "Unknown";
    }
}

std::string eFixType2string(const EFixType e)
{
    switch (e)
    {
    case EFixType::NoFix:
        return "NoFix";
    case EFixType::DeadReckoningOnly:
        return "DeadReckoningOnly";
    case EFixType::Fix2D:
        return "Fix2D";
    case EFixType::Fix3D:
        return "Fix3D";
    case EFixType::GnssWithDeadReckoning:
        return "GnssWithDeadReckoning";
    case EFixType::TimeOnlyFix:
        return "TimeOnlyFix";
    default:
        return "Unknown";
    }
}

std::string correctionAge2string(const ECorrectionAge e)
{
    switch (e)
    {
    case ECorrectionAge::NotAvailable:
        return "Not available";
    case ECorrectionAge::Under1s:
        return "0-1 s";
    case ECorrectionAge::From1To2s:
        return "1-2 s";
    case ECorrectionAge::From2To5s:
        return "2-5 s";
    case ECorrectionAge::From5To10s:
        return "5-10 s";
    case ECorrectionAge::From10To15s:
        return "10-15 s";
    case ECorrectionAge::From15To20s:
        return "15-20 s";
    case ECorrectionAge::From20To30s:
        return "20-30 s";
    case ECorrectionAge::From30To45s:
        return "30-45 s";
    case ECorrectionAge::From45To60s:
        return "45-60 s";
    case ECorrectionAge::From60To90s:
        return "60-90 s";
    case ECorrectionAge::From90To120s:
        return "90-120 s";
    case ECorrectionAge::AtLeast120s:
        return "120 s or more";
    default:
        return "Unknown";
    }
}

std::string jammingState2string(const EJammingState e)
{
    switch (e)
    {
    case EJammingState::Unknown:
        return "Unknown";
    case EJammingState::Ok_NoSignificantJamming:
        return "Ok_NoSignificantJamming";
    case EJammingState::Warning_InterferenceVisibleButFixOk:
        return "Warning_InterferenceVisibleButFixOk";
    case EJammingState::Critical_InterferenceVisibleAndNoFix:
        return "Critical_InterferenceVisibleAndNoFix";
    default:
        return "Unknown";
    }
}

std::string antennaStatus2string(const EAntennaStatus e)
{
    switch (e)
    {
    case EAntennaStatus::Init:
        return "Init";
    case EAntennaStatus::DontKnow:
        return "DontKnow";
    case EAntennaStatus::Ok:
        return "Ok";
    case EAntennaStatus::Short:
        return "Short";
    case EAntennaStatus::Open:
        return "Open";
    default:
        return "Unknown";
    }
}

std::string antennaPower2string(const EAntennaPower e)
{
    switch (e)
    {
    case EAntennaPower::Off:
        return "Off";
    case EAntennaPower::On:
        return "On";
    case EAntennaPower::DontKnow:
        return "DontKnow";
    default:
        return "Unknown";
    }
}

std::string eBand2string(const EGnssBand e)
{
    switch (e)
    {
    case EGnssBand::UNKNOWN:
        return "Unknown";
    case EGnssBand::L1:
        return "L1";
    case EGnssBand::L2:
        return "L2";
    case EGnssBand::L3:
        return "L3";
    case EGnssBand::L5:
        return "L5";
    case EGnssBand::L2orL5:
        return "L2 or L5";
    default:
        return "Unknown";
    }
}

std::string geofencingStatus2string(const EGeofencingStatus e)
{
    switch (e)
    {
    case EGeofencingStatus::NotAvailable:
        return "NotAvailable";
    case EGeofencingStatus::Active:
        return "Active";
    default:
        return "Unknown";
    }
}

std::string geofenceStatus2string(const EGeofenceStatus e)
{
    switch (e)
    {
    case EGeofenceStatus::Unknown:
        return "Unknown";
    case EGeofenceStatus::Inside:
        return "Inside";
    case EGeofenceStatus::Outside:
        return "Outside";
    default:
        return "Unknown";
    }
}

std::string gnssId2string(const EGnssId e)
{
    switch (e)
    {
    case EGnssId::GPS:
        return "GPS";
    case EGnssId::SBAS:
        return "SBAS";
    case EGnssId::Galileo:
        return "Galileo";
    case EGnssId::BeiDou:
        return "BeiDou";
    case EGnssId::IMES:
        return "IMES";
    case EGnssId::QZSS:
        return "QZSS";
    case EGnssId::GLONASS:
        return "GLONASS";
    default:
        return "Unknown";
    }
}

std::string svQuality2string(const ESvQuality e)
{
    switch (e)
    {
    case ESvQuality::NoSignal:
        return "No signal";
    case ESvQuality::Searching:
        return "Searching";
    case ESvQuality::SignalAcquired:
        return "Signal acquired";
    case ESvQuality::SignalDetectedButUnusable:
        return "Signal detected but unusable";
    case ESvQuality::CodeLockedAndTimeSynchronized:
        return "Code locked and time synchronized";
    case ESvQuality::CodeAndCarrierLocked1:
        return "Code and carrier locked (1)";
    case ESvQuality::CodeAndCarrierLocked2:
        return "Code and carrier locked (2)";
    case ESvQuality::CodeAndCarrierLocked3:
        return "Code and carrier locked (3)";
    default:
        return "Unknown";
    }
}

std::string timeMarkMode2string(const ETimeMarkMode e)
{
    switch (e)
    {
    case ETimeMarkMode::Single:
        return "Single";
    case ETimeMarkMode::Running:
        return "Running";
    default:
        return "Unknown";
    }
}

std::string timeMarkRun2string(const ETimeMarkRun e)
{
    switch (e)
    {
    case ETimeMarkRun::Armed:
        return "Armed";
    case ETimeMarkRun::Stopped:
        return "Stopped";
    default:
        return "Unknown";
    }
}

std::string timeMarkTimeBase2string(const ETimeMarkTimeBase e)
{
    switch (e)
    {
    case ETimeMarkTimeBase::ReceiverTime:
        return "Receiver";
    case ETimeMarkTimeBase::GnssTime:
        return "GNSS";
    case ETimeMarkTimeBase::UTC:
        return "UTC";
    default:
        return "Unknown";
    }
}

std::string ubloxModule2string(const EUbloxModule e)
{
    switch (e)
    {
    case EUbloxModule::M9N:
        return "NEO-M9N";
    case EUbloxModule::F9P:
        return "NEO-F9P";
    case EUbloxModule::F10T:
        return "NEO-F10T";
    default:
        return "Unknown";
    }
}

std::string utcTimeFromGnss_ISO8601(const PositionVelocityTime& pvt)
{
    char buffer[32];
    snprintf(
        buffer, 
        sizeof(buffer),
        "%04d-%02d-%02dT%02d:%02d:%02dZ",
        pvt.date.year,
        pvt.date.month,
        pvt.date.day,
        pvt.utc.hh,
        pvt.utc.mm,
        pvt.utc.ss
    );
    return std::string(buffer);
}

}  // Utils

}  // JimmyPaputto
