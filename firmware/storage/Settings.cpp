// Circuit Canyon VehicleLab | Settings.cpp | 0.1.0
// Initial validated LittleFS settings and per-device AP password storage.
#include "Settings.h"
#include "../diagnostics/Diagnostics.h"
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <esp_system.h>
#include <cstring>

namespace vl {
namespace {
constexpr char settingsPath[] = "/settings.json";
constexpr char passwordPath[] = "/ap.key";

bool replaceFile(const char* path, const String& data) {
    const String temp = String(path) + ".tmp";
    auto file = LittleFS.open(temp, "w");
    if (!file) return false;
    const bool written = file.print(data) == data.length();
    file.close();
    if (written && LittleFS.rename(temp, path)) return true;
    LittleFS.remove(temp);
    return false;
}
}

bool loadSettings(Settings& settings) {
    auto file = LittleFS.open(settingsPath, "r");
    if (!file || file.size() > 384) return false;
    JsonDocument doc;
    if (deserializeJson(doc, file, DeserializationOption::NestingLimit(4)) ||
        (doc["version"] != 1 && doc["version"] != 2) || !doc["channels"].is<JsonArray>() ||
        doc["channels"].size() != 2) return false;
    Settings candidate{};
    for (unsigned i = 0; i < 2; ++i) {
        const auto raw = doc["channels"][i];
        if (!raw["bitrate"].is<uint32_t>() || !raw["enabled"].is<bool>() ||
            !supportedBitrate(raw["bitrate"].as<uint32_t>())) return false;
        candidate.channels[i] = {raw["bitrate"].as<uint32_t>(), raw["enabled"].as<bool>()};
    }
    if (doc["version"] == 2) {
        const auto diagnostic = doc["diagnostic"];
        const char* vin = diagnostic["vin"] | "";
        if (!validVin(vin) || !diagnostic["padded"].is<bool>() ||
            !diagnostic["pad_byte"].is<uint8_t>()) return false;
        std::memcpy(candidate.vin, vin, sizeof(candidate.vin));
        candidate.diagnosticPadding = {diagnostic["padded"].as<bool>(),
                                       diagnostic["pad_byte"].as<uint8_t>()};
    }
    settings = candidate;
    return true;
}

bool saveSettings(const Settings& settings) {
    JsonDocument doc;
    doc["version"] = 2;
    auto diagnostic = doc["diagnostic"].to<JsonObject>();
    diagnostic["vin"] = settings.vin[0] ? settings.vin : generic::vin;
    diagnostic["padded"] = settings.diagnosticPadding.enabled;
    diagnostic["pad_byte"] = settings.diagnosticPadding.byte;
    auto channels = doc["channels"].to<JsonArray>();
    for (const auto& channel : settings.channels) {
        auto item = channels.add<JsonObject>();
        item["bitrate"] = channel.bitrate;
        item["enabled"] = channel.enabled;
    }
    String json;
    serializeJson(doc, json);
    return replaceFile(settingsPath, json);
}

String apPassword() {
    auto file = LittleFS.open(passwordPath, "r");
    if (file && file.size() == 16) {
        String stored = file.readString();
        bool valid = stored.length() == 16;
        for (unsigned i = 0; valid && i < 16; ++i) {
            const char c = stored[i];
            valid = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        }
        if (valid) return stored;
    }
    file.close();
    char key[17];
    snprintf(key, sizeof(key), "%08lx%08lx", static_cast<unsigned long>(esp_random()),
             static_cast<unsigned long>(esp_random()));
    if (!replaceFile(passwordPath, key)) Serial.println("AP password could not be saved");
    return key;
}
}
