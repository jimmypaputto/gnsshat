/*
 * Jimmy Paputto 2026
 */

#ifndef JIMMY_PAPUTTO_TESTS_ATTACHED_RECEIVER_HPP_
#define JIMMY_PAPUTTO_TESTS_ATTACHED_RECEIVER_HPP_

#include <string>

#include "GnssHat.hpp"
#include "ublox/UsbDeviceScanner.hpp"


// The HAT product, "USB" for a receiver on USB, or an empty string.
inline std::string attachedReceiver()
{
    const std::string product = JimmyPaputto::Hat::detectProduct();
    if (!product.empty())
        return product;
    return JimmyPaputto::UsbDeviceScanner().scan().empty() ? "" : "USB";
}

#endif  // JIMMY_PAPUTTO_TESTS_ATTACHED_RECEIVER_HPP_
