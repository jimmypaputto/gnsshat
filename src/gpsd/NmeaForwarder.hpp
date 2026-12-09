/*
 * Jimmy Paputto 2025
 */

#ifndef JIMMY_PAPUTTO_NMEA_FORWARDER_HPP_
#define JIMMY_PAPUTTO_NMEA_FORWARDER_HPP_

#include <cstdint>
#include <string>

#include "common/Notifier.hpp"
#include "gpsd/GpsdForwarder.hpp"
#include "ublox/Navigation.hpp"
#include "ublox/NavigationStore.hpp"


namespace JimmyPaputto
{

class NmeaForwarder final : public GpsdForwarder
{
public:
    static constexpr const char* devicePath = "/dev/jimmypaputto/gnss-nmea";

    NmeaForwarder(const NavigationStore& navigationStore,
        Notifier& navigationNotifier, std::string path = devicePath);
    ~NmeaForwarder() override;

    EGpsdProtocol protocol() const override { return EGpsdProtocol::Nmea; }

    static std::string generateNmeaGGA(const Navigation& navigation);
    static std::string generateNmeaRMC(const Navigation& navigation);
    static std::string generateNmeaGSA(const Navigation& navigation);
    static std::string generateNmeaGSV(const Navigation& navigation);
    static std::string generateNmeaGST(const Navigation& navigation);
    static std::string generateNmeaZDA(const Navigation& navigation);

private:
    void forward(std::stop_token stoken) override;

    static const char* gnssIdToGsvTalkerId(EGnssId id);
    static uint8_t gnssIdToNmeaSystemId(EGnssId id);
    static char rmcPositionMode(const PositionVelocityTime& pvt);
    static int satelliteToNmeaPrn(const SatelliteInfo& sat);
    static std::string calculateNmeaChecksum(const std::string& sentence);
    static std::string formatPosition(const PositionVelocityTime& pvt);
    static std::string formatLatitude(const double lat);
    static std::string formatLongitude(const double lon);

    const NavigationStore& navigationStore_;
    Notifier& navigationNotifier_;
};

}  // JimmyPaputto

#endif  // JIMMY_PAPUTTO_NMEA_FORWARDER_HPP_
