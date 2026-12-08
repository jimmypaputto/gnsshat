/*
 * Jimmy Paputto 2025
 */

#ifndef JIMMY_PAPUTTO_NMEA_FORWARDER_HPP_
#define JIMMY_PAPUTTO_NMEA_FORWARDER_HPP_

#include <atomic>
#include <optional>
#include <string>
#include <thread>
#include <memory>
#include <pty.h>
#include <unistd.h>
#include <fcntl.h>
#include <termios.h>
#include <sys/stat.h>

#include "Navigation.hpp"
#include "NavigationStore.hpp"
#include "common/Notifier.hpp"


namespace JimmyPaputto
{

class NmeaForwarder
{
public:
    explicit NmeaForwarder();
    ~NmeaForwarder();

    bool createVirtualTty();
    void startForwarding(const NavigationStore& navigationStore,
        Notifier& navigationNotifier);
    void stopForwarding();
    // One joiner at a time; stopForwarding() and isRunning() may run alongside it.
    void joinForwarding();

    std::string getDevicePath() const { return devicePath_; }
    bool isRunning() const;

    std::string generateNmeaGGA(const Navigation& navigation);
    // courseFresh false leaves the course empty, as the receiver's own NMEA
    // does while it holds the heading of motion.
    std::string generateNmeaRMC(const Navigation& navigation, bool courseFresh);
    std::string generateNmeaGSA(const Navigation& navigation);
    std::string generateNmeaGSV(const Navigation& navigation);
    std::string generateNmeaGST(const Navigation& navigation);
    std::string generateNmeaZDA(const Navigation& navigation);

    // Whether the heading of motion of `current` is a course measured in that
    // epoch. Standing still, the receiver keeps the last heading unchanged, so
    // the same value as one second earlier means a stale course. This is only
    // decided at 1 Hz, when `previous` is the epoch right before: at a higher
    // rate the forwarder does not see every epoch, so the course counts as
    // fresh, as it does after a skipped epoch. Without `previous` it is not.
    static bool isCourseFresh(
        const std::optional<PositionVelocityTime>& previous,
        const PositionVelocityTime& current);

private:
    void forwardingThread(const NavigationStore& navigationStore,
        Notifier& navigationNotifier, std::stop_token stoken);
    std::string calculateNmeaChecksum(const std::string& sentence);
    std::string formatPosition(const PositionVelocityTime& pvt);
    std::string formatLatitude(const double lat);
    std::string formatLongitude(const double lon);

    int masterFd_;
    int slaveFd_;
    std::string devicePath_;
    std::string ptyPath_;
    std::jthread forwardingThread_;
    std::atomic<bool> running_{false};
};

}  // JimmyPaputto

#endif  // JIMMY_PAPUTTO_NMEA_FORWARDER_HPP_
