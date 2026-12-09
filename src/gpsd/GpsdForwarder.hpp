/*
 * Jimmy Paputto 2026
 */

#ifndef JIMMY_PAPUTTO_GPSD_FORWARDER_HPP_
#define JIMMY_PAPUTTO_GPSD_FORWARDER_HPP_

#include <atomic>
#include <stop_token>
#include <string>
#include <thread>

#include "gpsd/EGpsdProtocol.hpp"
#include "gpsd/VirtualSerialPort.hpp"


namespace JimmyPaputto
{

class GpsdForwarder
{
public:
    virtual ~GpsdForwarder() = default;
    GpsdForwarder(const GpsdForwarder&) = delete;
    GpsdForwarder& operator=(const GpsdForwarder&) = delete;

    virtual EGpsdProtocol protocol() const = 0;

    virtual bool start();
    virtual void stop();
    void join();

    bool isRunning() const;
    const std::string& devicePath() const { return devicePath_; }

protected:
    explicit GpsdForwarder(std::string devicePath);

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
