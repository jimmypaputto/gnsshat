/*
 * Jimmy Paputto 2024
 */

#ifndef GNSS_HAT_HPP_
#define GNSS_HAT_HPP_

#include "Version.hpp"
#include "EGpsdProtocol.hpp"
#include "EHatEvents.hpp"

#include <chrono>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>

#include "ublox/GnssConfig.hpp"
#include "ublox/Navigation.hpp"
#include "ublox/RTK.hpp"
#include "ublox/SystemHealth.hpp"
#include "ublox/TimeMark.hpp"

#include "ntrip/NtripCaster.hpp"
#include "ntrip/NtripClient.hpp"
#include "ntrip/NtripServer.hpp"

namespace JimmyPaputto
{

// The library never installs signal handlers and never uses signals
// internally. Its internal threads block all asynchronous signals, so signals
// are delivered only to application threads.
class IGnssHat
{
public:
    virtual bool start(const GnssConfig& config) = 0;

    virtual std::string_view name() const = 0;

    virtual Navigation navigation() const = 0;
    // Blocks until the next navigation epoch. Returns std::nullopt once the
    // wait is stopped: by `stop`, by shutdown(), or by the destruction of this
    // instance.
    virtual std::optional<Navigation> waitAndGetFreshNavigation(
        std::stop_token stop = {}) = 0;

    virtual void hardResetUbloxSom_ColdStart() const = 0;
    virtual void softResetUbloxSom_HotStart() = 0;

    virtual IRtk* rtk() = 0;

    // Creates the virtual serial port for gpsd and starts writing to it: the
    // receiver's UBX frames on /dev/jimmypaputto/gnss, or NMEA sentences on
    // /dev/jimmypaputto/gnss-nmea. One protocol at a time per instance; the
    // device carries data only while a reader has it open. Needs root.
    virtual bool startForwardForGpsd(
        EGpsdProtocol protocol = EGpsdProtocol::Ubx) = 0;
    // Stops forwarding and removes the device.
    virtual void stopForwardForGpsd() = 0;
    // Blocks until gpsd forwarding is stopped: by stopForwardForGpsd(), by
    // shutdown(), or by the destruction of this instance.
    // Useful to park the main thread of a gpsd-only daemon; cleanup does not
    // need it, because destruction stops the forwarder.
    // At most one call may be in progress per instance. Stopping forwarding
    // and reading its device path from another thread are allowed. Repeated
    // joins without restarting forwarding return immediately.
    virtual void joinForwardForGpsd() = 0;
    virtual std::string getGpsdDevicePath() const = 0;

    // Returns false if GPIO 5 is taken, e.g. by the kernel PPS driver.
    virtual bool enableTimepulse() = 0;
    virtual void disableTimepulse() = 0;
    // Blocks until the next timepulse. Returns false when the timepulse is
    // not enabled or the wait is stopped, as in waitAndGetFreshNavigation().
    virtual bool timepulse(std::stop_token stop = {}) = 0;

    virtual std::optional<TimeMark> timeMark() const = 0;
    // Blocks until the next time mark event. Returns std::nullopt when the
    // HAT has no time mark input or the wait is stopped, as in
    // waitAndGetFreshNavigation().
    virtual std::optional<TimeMark> waitAndGetFreshTimeMark(
        std::stop_token stop = {}) = 0;

    virtual SystemHealth systemHealth() const = 0;
    virtual std::string swVersion() const = 0;
    virtual std::string hwVersion() const = 0;
    virtual std::vector<std::string> monVerExtensions() const = 0;

    // Blocks until the next `event` like the waits above, but for at most
    // `timeout`, for code that has work to do between waits, e.g. a language
    // binding running signal handlers. Ready: read the data with navigation(),
    // timeMark() or rtk()->base()->getCorrections(). Stopped: the event will
    // never come, in the same cases in which the waits above return
    // std::nullopt / false.
    virtual EWaitResult waitForEvent(EHatEvent event,
        std::chrono::milliseconds timeout) = 0;

    // Stops every wait of this instance and gpsd forwarding for good: the
    // waits return std::nullopt / false now and later, joinForwardForGpsd()
    // returns, and start() and startForwardForGpsd() fail. Idempotent.
    // Thread-safe, but NOT async-signal-safe: never call it from a signal
    // handler; call it from a normal thread, e.g. one waiting in sigwait().
    // Releases nothing: join the threads that use the instance, then delete
    // it. Create a new instance to start again.
    virtual void shutdown() = 0;

    // Never returns nullptr: an unknown or missing HAT terminates the process.
    // Use Hat::detectProduct() first to fail gracefully.
    static IGnssHat* create();

    // Deleting stops the waits, wakes joinForwardForGpsd() and waits until
    // blocked calls have returned. No thread may start a new call once
    // deletion has begun.
    virtual ~IGnssHat() = default;
};

namespace Hat
{
// Reads /proc/device-tree/hat/<field>. Returns empty string if the field
// is missing or the HAT EEPROM device-tree entry is not present. Does NOT
// touch hardware.
std::string readEepromField(const std::string& field);

// Convenience: returns the HAT product name (e.g. "L1/L5 GNSS RTK HAT"),
// or an empty string if no HAT is detected.
std::string detectProduct();
}

namespace Utils
{

std::string eBand2string(const EGnssBand e);
std::string eFixQuality2string(const EFixQuality e);
std::string eFixStatus2string(const EFixStatus e);
std::string eFixType2string(const EFixType e);
std::string correctionAge2string(const ECorrectionAge e);
std::string jammingState2string(const EJammingState e);
std::string antennaStatus2string(const EAntennaStatus e);
std::string antennaPower2string(const EAntennaPower e);
std::string geofencingStatus2string(const EGeofencingStatus e);
std::string geofenceStatus2string(const EGeofenceStatus e);
std::string gnssId2string(const EGnssId e);
std::string svQuality2string(const ESvQuality e);
std::string timeMarkMode2string(const ETimeMarkMode e);
std::string timeMarkRun2string(const ETimeMarkRun e);
std::string timeMarkTimeBase2string(const ETimeMarkTimeBase e);

std::string utcTimeFromGnss_ISO8601(const PositionVelocityTime& pvt);

}  // Utils

}  // JimmyPaputto

#endif  // GNSS_HAT_HPP_
