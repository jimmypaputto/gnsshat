/*
 * Jimmy Paputto 2026
 */

#ifndef JIMMY_PAPUTTO_USB_DEVICE_SCANNER_HPP_
#define JIMMY_PAPUTTO_USB_DEVICE_SCANNER_HPP_

#include <string>
#include <vector>


namespace JimmyPaputto
{

struct UsbGnssDevice
{
    std::string devicePath{};
    std::string byPathAlias{};
    std::string product{};
};

class UsbDeviceScanner
{
public:
    explicit UsbDeviceScanner(std::string sysfsTtyRoot = "/sys/class/tty",
        std::string devRoot = "/dev",
        std::string serialByPathRoot = "/dev/serial/by-path");

    std::vector<UsbGnssDevice> scan() const;

    static constexpr const char* ubloxVendorId = "1546";

private:
    std::string sysfsTtyRoot_;
    std::string devRoot_;
    std::string serialByPathRoot_;
};

}  // JimmyPaputto

#endif  // JIMMY_PAPUTTO_USB_DEVICE_SCANNER_HPP_
