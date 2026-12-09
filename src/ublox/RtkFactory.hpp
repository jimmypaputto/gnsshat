/*
 * Jimmy Paputto 2025
 */

#ifndef JP_RTK_FACTORY_HPP_
#define JP_RTK_FACTORY_HPP_

#include <stop_token>

#include "GnssConfig.hpp"
#include "Rtcm3Store.hpp"
#include "RTK.hpp"
#include "common/BlockingCalls.hpp"


namespace JimmyPaputto::RtkFactory
{

IRtk* create(Rtcm3Store& rtcm3Store, const GnssConfig& config,
    std::stop_token hatStop, BlockingCalls& blockingCalls);

}  // JimmyPaputto::RtkFactory

#endif  // JP_RTK_FACTORY_HPP_
