/*
 * Jimmy Paputto 2026
 */

#ifndef UBX_NAV_EOE_HPP_
#define UBX_NAV_EOE_HPP_

#include "IUbxMsg.hpp"

#include "common/Utils.hpp"


namespace JimmyPaputto::ubxmsg
{

// End of epoch: the module sends it after all NAV messages of an epoch.
class UBX_NAV_EOE: public IUbxMsg
{
public:
    explicit UBX_NAV_EOE() = default;

    std::vector<uint8_t> serialize() const override
    {
        return {};
    }

    bool deserialize(std::span<const uint8_t> serialized) override
    {
        if (payloadLength(serialized) < 4)
            return false;

        iTOW_ = readLE<uint32_t>(serialized, 6);
        return true;
    }

    uint32_t iTOW() const
    {
        return iTOW_;
    }

private:
    uint32_t iTOW_ = 0;
};

}  // JimmyPaputto::ubxmsg

#endif  // UBX_NAV_EOE_HPP_
