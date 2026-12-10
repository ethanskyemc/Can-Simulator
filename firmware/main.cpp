// Circuit Canyon VehicleLab | main.cpp | 0.1.0
// Initial Arduino startup, protected access point and service lifecycle.
#include <Arduino.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <WiFi.h>
#include "can/CanService.h"
#include "web/Web.h"

namespace {
String password;
char ssid[24]{};
}

void setup() {
    Serial.begin(115200);
    vl::Settings settings;
    const bool filesystemMounted = LittleFS.begin(false);
    if (filesystemMounted) vl::loadSettings(settings);
    else Serial.println("LittleFS unavailable. Upload the filesystem image.");
    if (!vl::startCanTask(settings)) Serial.println("Could not start CAN task");

    WiFi.mode(WIFI_AP);
    const auto mac = ESP.getEfuseMac();
    snprintf(ssid, sizeof(ssid), "VehicleLab-%04X", static_cast<unsigned>((mac >> 32) & 0xffff));
    password = vl::apPassword();
    if (!WiFi.softAP(ssid, password.c_str(), 1, false, 4)) {
        Serial.println("Could not start the VehicleLab access point");
        password.clear();
        return;
    }
    if (MDNS.begin("vehiclelab")) MDNS.addService("http", "tcp", 80);
    if (!vl::startWeb()) Serial.println("Could not start the embedded web server");
}

void loop() {
    // Repeat credentials only with a local USB serial connection, allowing the
    // monitor to attach after boot. No credential is disclosed by the web API.
    if (Serial && !password.isEmpty()) {
        Serial.printf("VehicleLab Wi-Fi: %s | password: %s | http://192.168.4.1/\n",
                      ssid, password.c_str());
    }
    delay(10000);
}
