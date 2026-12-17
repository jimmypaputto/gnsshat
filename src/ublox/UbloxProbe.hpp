/*
 * Jimmy Paputto 2026
 */

#ifndef JIMMY_PAPUTTO_UBLOX_PROBE_HPP_
#define JIMMY_PAPUTTO_UBLOX_PROBE_HPP_

#include <string>
#include <vector>

#include "ublox/GnssConfig.hpp"


namespace JimmyPaputto
{

struct UbloxIdentity
{
    EUbloxModule ubloxSom{EUbloxModule::Unknown};
    std::string swVersion;
    std::string hwVersion;
    std::vector<std::string> extensions;
};

class UbloxProbe
{
public:
    static UbloxIdentity identify(const std::string& devicePath,
        int timeoutMs = 1000);

    static EUbloxModule ubloxSomFromMonVer(const std::string& swVersion,
        const std::vector<std::string>& extensions);
};

}  // JimmyPaputto

#endif  // JIMMY_PAPUTTO_UBLOX_PROBE_HPP_
