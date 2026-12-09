/*
 * Jimmy Paputto 2022
 */

#include "UbxFactory.hpp"


namespace JimmyPaputto
{

UbxFactory::UbxFactory()
{
    using enum EUbxMsg;
    messages_[to_underlying(UBX_ACK_ACK)] = &ackAck_;
    messages_[to_underlying(UBX_ACK_NAK)] = &ackNak_;
    messages_[to_underlying(UBX_CFG_VALGET)] = &cfgValget_;
    messages_[to_underlying(UBX_MON_RF)] = &monRf_;
    messages_[to_underlying(UBX_MON_SPAN)] = &monSpan_;
    messages_[to_underlying(UBX_MON_VER)] = &monVer_;
    messages_[to_underlying(UBX_MON_SYS)] = &monSys_;
    messages_[to_underlying(UBX_NAV_DOP)] = &navDop_;
    messages_[to_underlying(UBX_NAV_EOE)] = &navEoe_;
    messages_[to_underlying(UBX_NAV_GEOFENCE)] = &navGeofence_;
    messages_[to_underlying(UBX_NAV_HPPOSLLH)] = &navHpposllh_;
    messages_[to_underlying(UBX_NAV_PVT)] = &navPvt_;
    messages_[to_underlying(UBX_NAV_SAT)] = &navSat_;
    messages_[to_underlying(UBX_TIM_TM2)] = &timTm2_;
}

ubxmsg::IUbxMsg* UbxFactory::create(const EUbxMsg& eUbxMsg,
    std::span<const uint8_t> frame)
{
    if (eUbxMsg == EUbxMsg::END_UBX)
        return nullptr;

    auto* ubxMsg = messages_[to_underlying(eUbxMsg)];
    if (!ubxMsg || !ubxMsg->deserialize(frame))
        return nullptr;

    return ubxMsg;
}

}  // JimmyPaputto
