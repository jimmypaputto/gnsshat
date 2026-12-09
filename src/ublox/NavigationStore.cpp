/*
 * Jimmy Paputto 2026
 */

#include "ublox/NavigationStore.hpp"

#include "ublox/ubxmsg/UBX_MON_SPAN.hpp"
#include "ublox/ubxmsg/UBX_NAV_SAT.hpp"


namespace JimmyPaputto
{

namespace
{

void reserveCapacity(Navigation& navigation)
{
    navigation.satellites.reserve(ubxmsg::UBX_NAV_SAT::maxNumberOfSatellites);
    navigation.rfBlocks.reserve(RfBlock::maxNumberOfRfBlocks);
    navigation.rfBlocksSpectrumData.reserve(
        RfBlockSpectrumData::maxNumberOfRfBlocks);
}

std::vector<RfBlockSpectrumData> reservedSpectrumBlocks()
{
    std::vector<RfBlockSpectrumData> blocks(
        RfBlockSpectrumData::maxNumberOfRfBlocks);
    for (auto& block : blocks)
        block.data.reserve(ubxmsg::UBX_MON_SPAN::spectrumSize);
    return blocks;
}

void copySpectra(const std::vector<RfBlockSpectrumData>& from,
    std::vector<RfBlockSpectrumData>& to,
    std::vector<RfBlockSpectrumData>& spareBlocks)
{
    while (to.size() < from.size() && !spareBlocks.empty())
    {
        to.push_back(std::move(spareBlocks.back()));
        spareBlocks.pop_back();
    }
    while (to.size() > from.size())
    {
        spareBlocks.push_back(std::move(to.back()));
        to.pop_back();
    }
    to = from;
}

}  // namespace

NavigationStore::NavigationStore()
:   epochInProgress_(),
    spareEpochSpectrumBlocks_(reservedSpectrumBlocks()),
    navigation_(),
    sparePublishedSpectrumBlocks_(reservedSpectrumBlocks())
{
    reserveCapacity(epochInProgress_);
    reserveCapacity(navigation_);
}

void NavigationStore::dop(const DilutionOverPrecision& dop)
{
    epochInProgress_.dop = dop;
}

void NavigationStore::pvt(const PositionVelocityTime& pvt)
{
    epochInProgress_.pvt = pvt;
}

void NavigationStore::highPrecisionPosition(
    const HighPrecisionPosition& highPrecisionPosition)
{
    highPrecisionPosition_ = highPrecisionPosition;
}

void NavigationStore::geofencingCfg(const Geofencing::Cfg& cfg)
{
    std::scoped_lock lock(mutex_);
    navigation_.geofencing.cfg = cfg;
}

void NavigationStore::geofencingNav(const Geofencing::Nav& nav)
{
    epochInProgress_.geofencing.nav = nav;
}

void NavigationStore::rfBlocks(const std::vector<RfBlock>& rfBlocks)
{
    epochInProgress_.rfBlocks = rfBlocks;
}

void NavigationStore::rfBlocksSpectrumData(
    const std::vector<RfBlockSpectrumData>& rfBlocksSpectrumData)
{
    copySpectra(rfBlocksSpectrumData, epochInProgress_.rfBlocksSpectrumData,
        spareEpochSpectrumBlocks_);
}

void NavigationStore::satellites(const std::vector<SatelliteInfo>& satellites)
{
    epochInProgress_.satellites = satellites;
}

void NavigationStore::commitEpoch()
{
    std::scoped_lock lock(mutex_);
    navigation_.dop = epochInProgress_.dop;
    navigation_.pvt = epochInProgress_.pvt;
    navigation_.geofencing.nav = epochInProgress_.geofencing.nav;
    navigation_.rfBlocks = epochInProgress_.rfBlocks;
    copySpectra(epochInProgress_.rfBlocksSpectrumData,
        navigation_.rfBlocksSpectrumData, sparePublishedSpectrumBlocks_);
    navigation_.satellites = epochInProgress_.satellites;

    if (!highPrecisionPosition_.has_value())
        return;
    const auto& position = highPrecisionPosition_.value();
    if (position.iTOW != navigation_.pvt.iTOW || position.invalidLlh)
        return;

    navigation_.pvt.latitude = position.latitude;
    navigation_.pvt.longitude = position.longitude;
    navigation_.pvt.altitude = position.altitude;
    navigation_.pvt.altitudeMSL = position.altitudeMSL;
    navigation_.pvt.horizontalAccuracy = position.horizontalAccuracy;
    navigation_.pvt.verticalAccuracy = position.verticalAccuracy;
}

void NavigationStore::monVer(const std::string& swVersion,
    const std::string& hwVersion, const std::vector<std::string>& extensions)
{
    std::scoped_lock lock(mutex_);
    swVersion_ = swVersion;
    hwVersion_ = hwVersion;
    monVerExtensions_ = extensions;
}

std::string NavigationStore::swVersion() const
{
    std::scoped_lock lock(mutex_);
    return swVersion_;
}

std::string NavigationStore::hwVersion() const
{
    std::scoped_lock lock(mutex_);
    return hwVersion_;
}

std::vector<std::string> NavigationStore::monVerExtensions() const
{
    std::scoped_lock lock(mutex_);
    return monVerExtensions_;
}

void NavigationStore::systemHealth(const SystemHealth& systemHealth)
{
    std::scoped_lock lock(mutex_);
    systemHealth_ = systemHealth;
}

SystemHealth NavigationStore::systemHealth() const
{
    std::scoped_lock lock(mutex_);
    return systemHealth_;
}

void NavigationStore::timeMark(const TimeMark& timeMark)
{
    std::scoped_lock lock(mutex_);
    timeMark_ = timeMark;
}

std::optional<TimeMark> NavigationStore::timeMark() const
{
    std::scoped_lock lock(mutex_);
    return timeMark_;
}

Navigation NavigationStore::navigation() const
{
    std::scoped_lock lock(mutex_);
    return navigation_;
}

}  // JimmyPaputto
