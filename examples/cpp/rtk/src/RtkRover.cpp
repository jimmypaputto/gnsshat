/*
 * Jimmy Paputto 2026
 *
 * RTK Rover example (C++)
 *
 * Demonstrates configuring the GNSS module as an RTK Rover
 * with an integrated NTRIP client that receives RTCM3
 * corrections from a caster and applies them to the receiver.
 *
 * Usage: ./rtk-rover [--host HOST] [--port PORT]
 *                    [--mountpoint MP] [--user U] [--password P]
 */

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stop_token>
#include <string>
#include <thread>

#include <jimmypaputto/GnssHat.hpp>
#include <jimmypaputto/ntrip/NtripClient.hpp>

using namespace JimmyPaputto;


GnssConfig createConfig()
{
    return GnssConfig {
        .measurementRate_Hz = 1,
        .dynamicModel = EDynamicModel::Stationary,
        .timepulsePinConfig = TimepulsePinConfig {
            .active = true,
            .fixedPulse = TimepulsePinConfig::Pulse { 1, 0.1 },
            .pulseWhenNoFix = std::nullopt,
            .polarity = ETimepulsePinPolarity::RisingEdgeAtTopOfSecond
        },
        .geofencing = std::nullopt,
        .rtk = RtkConfig {
            .mode = ERtkMode::Rover,
            .corrections = ERtkCorrections::Full
        }
    };
}


/*
 * Correction application thread.
 *
 * Receives RTCM3 frames from the NTRIP client and forwards
 * them to the receiver via rtk()->rover()->applyCorrections().
 */
void correctionsThread(std::stop_token stoken, IGnssHat* hat,
                       NtripClient* client)
{
    auto* rtk = hat->rtk();
    if (!rtk)
    {
        fprintf(stderr, "RTK not available on this HAT\r\n");
        return;
    }

    while (!stoken.stop_requested())
    {
        if (!client->isConnected())
        {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            continue;
        }

        auto frames = client->receiveFrames();
        if (!frames.empty())
            rtk->rover()->applyCorrections(frames);
        else
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}


std::thread signalsHandler(IGnssHat& ubxHat)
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

auto main(int argc, char* argv[]) -> int
{
    // Defaults
    std::string host = "localhost";
    uint16_t port = 2101;
    std::string mountpoint = "GNSS_HAT";
    std::string user;
    std::string password;

    for (int i = 1; i < argc - 1; i += 2)
    {
        if (strcmp(argv[i], "--host") == 0)       host = argv[i + 1];
        else if (strcmp(argv[i], "--port") == 0)  port = static_cast<uint16_t>(atoi(argv[i + 1]));
        else if (strcmp(argv[i], "--mountpoint") == 0) mountpoint = argv[i + 1];
        else if (strcmp(argv[i], "--user") == 0)  user = argv[i + 1];
        else if (strcmp(argv[i], "--password") == 0) password = argv[i + 1];
    }

    std::unique_ptr<IGnssHat> ubxHat(IGnssHat::create());
    ubxHat->softResetUbloxSom_HotStart();
    const bool isStartupDone = ubxHat->start(createConfig());
    if (!isStartupDone)
    {
        printf("Failed to start GNSS\r\n");
        return -1;
    }
    printf("GNSS started as RTK Rover\r\n");

    NtripClient client(host, port, mountpoint, user, password);
    if (!client.connect())
    {
        printf("Failed to connect to NTRIP caster %s:%u/%s\r\n",
               host.c_str(), port, mountpoint.c_str());
        return -1;
    }

    // Before corrThread: it must inherit the blocked signals.
    auto signalsInterrupt = signalsHandler(*ubxHat);

    // Declared last, so it is stopped and joined before the client and the
    // HAT it uses are destroyed.
    std::jthread corrThread(correctionsThread, ubxHat.get(), &client);

    while (const auto nav = ubxHat->waitAndGetFreshNavigation())
    {
        const auto& pvt = nav->pvt;
        const std::string correctionAge = pvt.lastCorrectionAge
            ? Utils::correctionAge2string(*pvt.lastCorrectionAge)
            : "n/a";
        printf("[%s] %s (%s)  %.6f, %.6f  alt=%.1fm  sats=%d  "
            "correction age=%s\r\n",
            Utils::utcTimeFromGnss_ISO8601(pvt).c_str(),
            Utils::eFixQuality2string(pvt.fixQuality).c_str(),
            Utils::eFixType2string(pvt.fixType).c_str(),
            pvt.latitude, pvt.longitude,
            pvt.altitude, pvt.satellitesUsedInFix,
            correctionAge.c_str()
        );
    }

    signalsInterrupt.join();
    return 0;
}
