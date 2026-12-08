/*
 * Jimmy Paputto 2026
 */

#ifndef JIMMY_PAPUTTO_GPSD_FORWARDER_HPP_
#define JIMMY_PAPUTTO_GPSD_FORWARDER_HPP_

#include <atomic>
#include <stop_token>
#include <string>
#include <thread>

#include "EGpsdProtocol.hpp"
#include "ublox/VirtualSerialPort.hpp"


namespace JimmyPaputto
{

// Feeds a virtual serial port from a background thread. Subclasses supply
// the thread body and must call stopAndJoin() first in their destructors,
// while the members that body uses are still alive.
class GpsdForwarder
{
public:
    virtual ~GpsdForwarder() = default;
    GpsdForwarder(const GpsdForwarder&) = delete;
    GpsdForwarder& operator=(const GpsdForwarder&) = delete;

    virtual EGpsdProtocol protocol() const = 0;

    // Creates the device and starts forwarding to it. Once only.
    bool start();
    // Stops forwarding and removes the device.
    void stop();
    // Blocks until forwarding is stopped. One joiner at a time; stop() and
    // isRunning() may run alongside it.
    void join();

    bool isRunning() const;
    const std::string& devicePath() const { return devicePath_; }

protected:
    explicit GpsdForwarder(std::string devicePath);

    // Writes to port_ until `stoken` is stopped.
    virtual void forward(std::stop_token stoken) = 0;
    void stopAndJoin();

    VirtualSerialPort port_;

private:
    const std::string devicePath_;
    std::jthread thread_;
    std::atomic<bool> running_{false};
};

}  // JimmyPaputto

#endif  // JIMMY_PAPUTTO_GPSD_FORWARDER_HPP_
