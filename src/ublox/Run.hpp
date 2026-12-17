/*
 * Jimmy Paputto 2025
 */

#ifndef JIMMY_PAPUTTO_RUN_HPP_
#define JIMMY_PAPUTTO_RUN_HPP_

#include <thread>

#include "ublox/ICommDriver.hpp"
#include "ublox/Rtcm3Parser.hpp"
#include "ublox/UbxParser.hpp"
#include "ublox/UbxRtcmDemux.hpp"


namespace JimmyPaputto
{

class IRunStrategy
{
public:
    virtual ~IRunStrategy() = default;

    virtual void execute(std::stop_token stoken) = 0;
};

class RunBase
{
public:
    RunBase(ICommDriver& commDriver, UbxParser& ubxParser);
    virtual ~RunBase() = default;

protected:
    ICommDriver& commDriver_;
    UbxParser& ubxParser_;

    static constexpr uint32_t runRxBuffSize = 8192;
    std::vector<uint8_t> runRxBuff_;
    uint32_t runRxBuffOffset_;
};

class M9NRun : public IRunStrategy, public RunBase
{
public:
    M9NRun(ICommDriver& commDriver, UbxParser& ubxParser,
        Notifier& txReadyNotifier, Notifier& navigationNotifier);
    ~M9NRun() override = default;

    void execute(std::stop_token stoken) override;

private:
    Notifier& txReadyNotifier_;
    Notifier& navigationNotifier_;
    bool moreDataPending_ = false;
};

class F10TRun : public IRunStrategy, public RunBase
{
public:
    F10TRun(ICommDriver& commDriver, UbxParser& ubxParser,
        Notifier& navigationNotifier);
    ~F10TRun() override = default;

    void execute(std::stop_token stoken) override;

private:
    Notifier& navigationNotifier_;
};

class F9PRun : public M9NRun
{
public:
    F9PRun(ICommDriver& commDriver, UbxParser& ubxParser,
        Notifier& txReadyNotifier, Notifier& navigationNotifier,
        Rtcm3Store& rtcm3Store, const GnssConfig& config);

    ~F9PRun() override;

private:
    void executeUartBase();
    void executeUartRover(std::stop_token stoken);

    std::unique_ptr<ICommDriver> uartDriver_;
    Rtcm3Parser rtcm3Parser_;
    Rtcm3Store& rtcm3Store_;
    std::jthread uart_;

    static constexpr uint32_t uartBuffSize = 2048;
    std::vector<uint8_t> uartBuff_;
    uint32_t uartBuffOffset_;

    std::vector<uint8_t> unfinishedFrameBuff_;
    std::vector<std::vector<uint8_t>> roverFrames_;
};

class UbxUsbRun : public IRunStrategy, public RunBase
{
public:
    UbxUsbRun(ICommDriver& commDriver, UbxParser& ubxParser,
        Notifier& navigationNotifier);
    ~UbxUsbRun() override = default;

    void execute(std::stop_token stoken) override;

protected:
    bool readAndShouldParse();

    Notifier& navigationNotifier_;
};

class F9PUsbRun : public UbxUsbRun
{
public:
    F9PUsbRun(ICommDriver& commDriver, UbxParser& ubxParser,
        Notifier& navigationNotifier, Rtcm3Store& rtcm3Store,
        const GnssConfig& config);

    ~F9PUsbRun() override;

    void execute(std::stop_token stoken) override;

private:
    void executeUsbRover(std::stop_token stoken);

    Rtcm3Parser rtcm3Parser_;
    Rtcm3Store& rtcm3Store_;
    std::jthread rover_;
    bool base_{false};
    UbxRtcmDemux::Frames demuxed_;
    std::vector<uint8_t> rtcm3UnfinishedBuff_;
    std::vector<std::vector<uint8_t>> roverFrames_;
};

}  // JimmyPaputto

#endif // JIMMY_PAPUTTO_RUN_HPP_
