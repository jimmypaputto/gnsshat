/*
 * Jimmy Paputto 2025
 */

#include <csignal>
#include <cstdio>
#include <memory>
#include <string_view>
#include <thread>

#include <jimmypaputto/GnssHat.hpp>


std::thread signalsHandler(JimmyPaputto::IGnssHat& ubxHat)
{
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);

    // Blocks the signals in the calling thread (main); the new thread
    // inherits the mask. Library threads block them on their own.
    pthread_sigmask(SIG_BLOCK, &signals, nullptr);

    return std::thread([&ubxHat, signals] {
        int s;
        sigwait(&signals, &s);
        ubxHat.shutdown();
    });
}

auto main(int argc, char** argv) -> int
{
    // Under systemd stdout is a socket -> glibc fully buffers it and the
    // startup lines reach journald only at exit, with misleading timestamps.
    setvbuf(stdout, nullptr, _IOLBF, 0);

    // UBX for gpsd by default; NMEA only for readers that cannot decode UBX.
    auto protocol = JimmyPaputto::EGpsdProtocol::Ubx;
    if (argc == 2 && std::string_view(argv[1]) == "--nmea")
        protocol = JimmyPaputto::EGpsdProtocol::Nmea;
    else if (argc > 1)
    {
        fprintf(stderr, "Usage: %s [--nmea]\n", argv[0]);
        return 2;
    }
    const char* protocolName =
        protocol == JimmyPaputto::EGpsdProtocol::Ubx ? "UBX" : "NMEA";

    std::unique_ptr<JimmyPaputto::IGnssHat> ubxHat(
        JimmyPaputto::IGnssHat::create());

    JimmyPaputto::GnssConfig config;
    config.measurementRate_Hz = 1;
    config.dynamicModel = JimmyPaputto::EDynamicModel::Portable;
    config.timepulsePinConfig = JimmyPaputto::TimepulsePinConfig {
        .active = true,
        .fixedPulse = { .frequency = 1, .pulseWidth = 0.1f },
        .pulseWhenNoFix = std::nullopt,
        .polarity = JimmyPaputto::ETimepulsePinPolarity::RisingEdgeAtTopOfSecond
    };
    config.geofencing = std::nullopt;

    ubxHat->softResetUbloxSom_HotStart();

    printf("Starting GNSS module...\n");
    const bool isStartupDone = ubxHat->start(config);
    if (!isStartupDone)
    {
        printf("Failed to start GNSS module\n");
        return 1;
    }

    printf("Startup done succesfully\r\n");

    printf("Creating virtual serial port for gpsd...\r\n");
    if (!ubxHat->startForwardForGpsd(protocol))
    {
        printf("Failed to start %s forwarding\r\n", protocolName);
        return 1;
    }

    printf("%s forwarding started!\r\n", protocolName);
    printf("Virtual serial port: %s\r\n", ubxHat->getGpsdDevicePath().c_str());
    printf("To use with gpsd and PPS, run in another terminal:\r\n");
    printf("\tsudo gpsd -N -b -D5 %s\r\n", ubxHat->getGpsdDevicePath().c_str());
    printf("\tsudo gpsd -N -b -D5 -S 2222 %s /dev/pps0  # With PPS support\r\n",
        ubxHat->getGpsdDevicePath().c_str());
    printf("\tcgps  # To view gpsd data\r\n");
    printf("\tgpsmon  # To monitor gpsd and PPS\r\n");
    printf("Daemon is running... Press Ctrl+C to stop\r\n");

    auto signalsInterrupt = signalsHandler(*ubxHat);

    // Ctrl+C and systemctl stop end it: shutdown() stops the forwarding.
    ubxHat->joinForwardForGpsd();

    signalsInterrupt.join();

    // The destructor removes the virtual device and releases the HAT
    printf("\nDaemon stopped\r\n");
    return 0;
}
