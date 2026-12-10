// Circuit Canyon VehicleLab | Settings.h | 0.1.0
// Initial versioned two-channel settings and persistent access-point secret.
#pragma once
#include "../can/GenericProfile.h"
#include "../diagnostics/IsoTp.h"
#include <Arduino.h>

namespace vl {
struct ChannelConfig {
    uint32_t bitrate;
    bool enabled = true;
};

struct Settings {
    ChannelConfig channels[2]{{generic::defaultBitrates[0]}, {generic::defaultBitrates[1]}};
    char vin[18]{};
    IsoTpPadding diagnosticPadding{};
};

bool loadSettings(Settings& settings);
bool saveSettings(const Settings& settings);
String apPassword();
}
