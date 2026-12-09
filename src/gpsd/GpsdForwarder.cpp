/*
 * Jimmy Paputto 2026
 */

#include "gpsd/GpsdForwarder.hpp"

#include <cstdio>
#include <utility>

#include "common/ThreadingSignals.hpp"


namespace JimmyPaputto
{

GpsdForwarder::GpsdForwarder(std::string devicePath)
:   devicePath_(std::move(devicePath))
{
}

bool GpsdForwarder::start()
{
    if (thread_.joinable())
    {
        fprintf(stderr, "[GpsdForwarder] %s was started already\r\n",
            devicePath_.c_str());
        return false;
    }

    if (!port_.open(devicePath_))
        return false;

    thread_ = createSignalFreeThread([this](std::stop_token stoken) {
        forward(stoken);
    });
    running_.store(true);
    return true;
}

void GpsdForwarder::stop()
{
    thread_.request_stop();
    running_.store(false);
    port_.unlink();
}

void GpsdForwarder::join()
{
    if (thread_.joinable())
        thread_.join();
    running_.store(false);
}

bool GpsdForwarder::isRunning() const
{
    return running_.load();
}

void GpsdForwarder::stopAndJoin()
{
    GpsdForwarder::stop();
    join();
}

}  // JimmyPaputto
