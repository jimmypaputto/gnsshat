/*
 * Jimmy Paputto 2025
 */

#include "RTK.hpp"
#include "RtkFactory.hpp"


namespace JimmyPaputto
{

class Base : public IBase
{
public:
    explicit Base(Rtcm3Store& rtcm3Store, std::stop_token hatStop,
        BlockingCalls& blockingCalls);
    ~Base() override = default;

    std::vector<std::vector<uint8_t>> getCorrections() const override;
    std::optional<std::vector<std::vector<uint8_t>>>
        waitAndGetFreshCorrections(std::stop_token stop) const override;
    std::vector<uint8_t> getRtcm3Frame(const uint16_t id) const override;

private:
    Rtcm3Store& rtcm3Store_;
    std::stop_token hatStop_;
    BlockingCalls& blockingCalls_;
};

class Rover : public IRover
{
public:
    explicit Rover(Rtcm3Store& rtcm3Store);
    ~Rover() override = default;

    void applyCorrections(
        const std::vector<std::vector<uint8_t>>& corrections) override;

private:
    Rtcm3Store& rtcm3Store_;
};

class Rtk : public IRtk
{
public:
    Rtk(Rtcm3Store& rtcm3Store, const GnssConfig& config,
        std::stop_token hatStop, BlockingCalls& blockingCalls);
    ~Rtk() override = default;

    IBase* base() override;
    IRover* rover() override;

private:
    std::unique_ptr<IBase> base_;
    std::unique_ptr<IRover> rover_;
};

IRtk* RtkFactory::create(Rtcm3Store& rtcm3Store, const GnssConfig& config,
    std::stop_token hatStop, BlockingCalls& blockingCalls)
{
    return new Rtk(rtcm3Store, config, hatStop, blockingCalls);
}

Base::Base(Rtcm3Store& rtcm3Store, std::stop_token hatStop,
    BlockingCalls& blockingCalls)
:   rtcm3Store_(rtcm3Store),
    hatStop_(hatStop),
    blockingCalls_(blockingCalls)
{
}

std::vector<std::vector<uint8_t>> Base::getCorrections() const
{
    return rtcm3Store_.corrections();
}

std::optional<std::vector<std::vector<uint8_t>>>
    Base::waitAndGetFreshCorrections(std::stop_token stop) const
{
    BlockingCalls::Call call(blockingCalls_);
    if (!rtcm3Store_.waitForCorrections(hatStop_, stop))
        return std::nullopt;
    return rtcm3Store_.corrections();
}

std::vector<uint8_t> Base::getRtcm3Frame(const uint16_t id) const
{
    return rtcm3Store_.getFrame(id);
}

Rover::Rover(Rtcm3Store& rtcm3Store)
:   rtcm3Store_(rtcm3Store)
{
}

void Rover::applyCorrections(
    const std::vector<std::vector<uint8_t>>& corrections)
{
    rtcm3Store_.updateFramesAndNotify(corrections);
}

Rtk::Rtk(Rtcm3Store& rtcm3Store, const GnssConfig& config,
    std::stop_token hatStop, BlockingCalls& blockingCalls)
:   base_(nullptr),
    rover_(nullptr)
{
    if (config.rtk == std::nullopt)
        return;

    if (config.rtk->mode == ERtkMode::Base)
    {
        base_ = std::make_unique<Base>(rtcm3Store, hatStop, blockingCalls);
    }
    else if (config.rtk->mode == ERtkMode::Rover)
    {
        rover_ = std::make_unique<Rover>(rtcm3Store);
    }
}

IBase* Rtk::base()
{
    return base_ != nullptr ? base_.get() : nullptr;
}

IRover* Rtk::rover()
{
    return rover_ != nullptr ? rover_.get() : nullptr;
}

}  // JimmyPaputto
