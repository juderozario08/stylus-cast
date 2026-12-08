#pragma once

#include "stylus_cast/jitter_buffer.hpp"
#include "stylus_cast/protocol.hpp"
#include "stylus_cast/stroke_smoother.hpp"

#include <cstdint>
#include <string>

namespace stylus_cast {

struct ServerConfig {
    uint16_t    udpPort             = DEFAULT_PORT;
    uint16_t    beaconPort          = DEFAULT_BEACON_PORT;
    uint32_t    displayIndex        = 0;
    double      aspect              = 0.0; // 0 = native display aspect ratio
    uint32_t    allowedClient       = 0;   // network-order IPv4; 0 = any
    int64_t     delayUs             = JitterBuffer::AUTO_DELAY;
    int         smoothing           = StrokeSmoother::DEFAULT_LEVEL;
    std::string tracePath;
    std::string logPath; // empty = console
    bool        listDisplays        = false;
    bool        showStats           = false;
    bool        verbose             = false;
    bool        dryRun              = false;
    bool        promptAccessibility = false;
    bool        usbEnabled          = true;
    bool        udpEnabled          = true;
};

enum class ParseResult : uint8_t { Run, Help, Error };

// Prints a message to stderr on Error and the usage text on Help.
ParseResult parseArguments(int argc, const char* const* argv, ServerConfig& config);

} // namespace stylus_cast
