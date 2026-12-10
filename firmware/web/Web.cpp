// Circuit Canyon VehicleLab | Web.cpp | 0.1.0
// 0.2.0 - Added cluster icon serving and Phase 2 diagnostic routes.
#include "Web.h"
#include "DiagnosticApi.h"
#include "../can/CanService.h"
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <esp_http_server.h>
#include <esp_timer.h>
#include <lwip/sockets.h>
#include <atomic>
#include <cstring>
#include <type_traits>

namespace vl {
namespace {
constexpr size_t maxRequest = 768;
constexpr size_t maxSockets = 8;
constexpr size_t maxFramesPerBatch = 32;
httpd_handle_t server = nullptr;
std::atomic<bool> broadcastQueued{false};

struct ApiError {
    const char* status;
    const char* message;
};

constexpr ApiError badRequest{"400 Bad Request", "Invalid request"};
constexpr ApiError forbidden{"403 Forbidden", "Use the local VehicleLab address"};
constexpr ApiError mediaType{"415 Unsupported Media Type", "Use application/json"};

esp_err_t reply(httpd_req_t* request, const JsonDocument& doc) {
    String output;
    serializeJson(doc, output);
    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_send(request, output.c_str(), output.length());
}

esp_err_t error(httpd_req_t* request, ApiError why) {
    JsonDocument doc;
    doc["error"] = why.message;
    httpd_resp_set_status(request, why.status);
    return reply(request, doc);
}

bool isLocalBrowser(httpd_req_t* request) {
    char host[48]{};
    if (httpd_req_get_hdr_value_str(request, "Host", host, sizeof(host)) != ESP_OK) return false;
    if (strcasecmp(host, "vehiclelab.local") != 0 && strcmp(host, "192.168.4.1") != 0 &&
        strcasecmp(host, "vehiclelab.local:80") != 0 && strcmp(host, "192.168.4.1:80") != 0) return false;
    if (httpd_req_get_hdr_value_len(request, "Origin") == 0) return true;
    char origin[64]{};
    if (httpd_req_get_hdr_value_str(request, "Origin", origin, sizeof(origin)) != ESP_OK) return false;
    return strncasecmp(origin, "http://", 7) == 0 && strcasecmp(origin + 7, host) == 0;
}

bool getBody(httpd_req_t* request, JsonDocument& doc) {
    const size_t length = request->content_len;
    if (!length || length > maxRequest) return false;
    char body[maxRequest + 1];
    size_t received = 0;
    while (received < length) {
        const int n = httpd_req_recv(request, body + received, length - received);
        if (n <= 0) return false;
        received += n;
    }
    body[length] = 0;
    return !deserializeJson(doc, static_cast<const char*>(body), length,
                            DeserializationOption::NestingLimit(5)) && doc.is<JsonObject>();
}

template<typename T>
auto vehicleValue(T value) {
    if constexpr (std::is_enum_v<T>) return static_cast<uint8_t>(value);
    else return value;
}

void vehicleJson(JsonObject obj, const VehicleState& state) {
#define VL_WRITE(type, name, initial, minimum, maximum) \
    obj[#name] = vehicleValue(state.name);
    VL_VEHICLE_FIELDS(VL_WRITE)
#undef VL_WRITE
}

template<typename T>
bool readField(JsonVariantConst value, T& field, double low, double high) {
    if constexpr (std::is_same_v<T, bool>) {
        if (!value.is<bool>()) return false;
        field = value.as<bool>();
    } else {
        if (!value.is<double>() || value.is<bool>()) return false;
        const double number = value.as<double>();
        if (!std::isfinite(number) || number < low || number > high) return false;
        if constexpr (std::is_enum_v<T>) {
            if (std::floor(number) != number) return false;
        }
        field = static_cast<T>(number);
    }
    return true;
}

bool vehiclePatch(JsonObjectConst patch, VehicleState& state) {
    if (patch.isNull() || patch.size() == 0) return false;
    for (const auto& pair : patch) {
        const char* key = pair.key().c_str();
        const auto value = pair.value();
#define VL_READ(type, name, initial, minimum, maximum) \
        if (std::strcmp(key, #name) == 0) { \
            if (!readField(value, state.name, minimum, maximum)) return false; \
            continue; \
        }
        VL_VEHICLE_FIELDS(VL_READ)
#undef VL_READ
        return false;
    }
    return true;
}

const char* stateName(BusState state) {
    switch (state) {
        case BusState::Off: return "off";
        case BusState::Listen: return "listen";
        case BusState::Active: return "active";
        case BusState::BusOff: return "bus-off";
        case BusState::Recovering: return "recovering";
        case BusState::Fault: return "fault";
    }
    return "fault";
}

void settingsJson(JsonObject output, const Settings& settings) {
    output["version"] = 1;
    auto channels = output["channels"].to<JsonArray>();
    for (const auto& channel : settings.channels) {
        auto obj = channels.add<JsonObject>();
        obj["bitrate"] = channel.bitrate;
        obj["enabled"] = channel.enabled;
    }
}

bool readSettings(JsonObjectConst input, Settings& settings) {
    if (input.size() != 1 || !input["channels"].is<JsonArrayConst>() ||
        input["channels"].size() != 2) return false;
    for (unsigned i = 0; i < 2; ++i) {
        const auto obj = input["channels"][i].as<JsonObjectConst>();
        if (obj.size() != 2 || !obj["bitrate"].is<uint32_t>() ||
            !obj["enabled"].is<bool>() || !supportedBitrate(obj["bitrate"].as<uint32_t>())) return false;
        settings.channels[i] = {obj["bitrate"].as<uint32_t>(), obj["enabled"].as<bool>()};
    }
    return true;
}

void metricsJson(JsonObject output, const Snapshot& snap) {
    output["armed"] = snap.armed;
    output["monitor_dropped"] = snap.monitorDropped;
    auto list = output["channels"].to<JsonArray>();
    for (unsigned i = 0; i < 2; ++i) {
        const auto& stats = snap.channels[i];
        auto item = list.add<JsonObject>();
        item["channel"] = i + 1;
        item["controller"] = i == 0 ? "TWAI" : "XL2515";
        item["can_fd"] = false;
        item["state"] = stateName(stats.driver.state);
        item["bitrate"] = snap.settings.channels[i].bitrate;
        item["enabled"] = snap.settings.channels[i].enabled;
        item["tx"] = stats.sent;
        item["rx"] = stats.received;
        item["tx_failed"] = stats.failed;
        item["tx_busy"] = stats.busy;
        item["tx_error_counter"] = stats.driver.txErrors;
        item["rx_error_counter"] = stats.driver.rxErrors;
        item["rx_overflows"] = stats.driver.rxOverflows;
        item["deadlines_missed"] = stats.deadlinesMissed;
        item["bus_off_events"] = stats.busOffEvents;
    }
}

ApiError commandError(Result result) {
    switch (result) {
        case Result::Busy: return {"409 Conflict", "Stop simulation before changing CAN settings"};
        case Result::Disabled: return {"409 Conflict", "Enable at least one CAN channel"};
        case Result::Hardware: return {"503 Service Unavailable", "A CAN controller did not reach the requested mode"};
        case Result::Timeout: return {"503 Service Unavailable", "CAN control timed out"};
        case Result::Invalid: return {"409 Conflict", "The diagnostic action could not be applied. Check ECU memory or selection."};
        default: return {"500 Internal Server Error", "Unexpected CAN control result"};
    }
}

esp_err_t rest(httpd_req_t* request) {
    const char* path = request->uri;
    JsonDocument out;
    const auto snap = snapshot();
    if (request->method == HTTP_GET) {
        if (!std::strcmp(path, "/api/v1/state")) vehicleJson(out.to<JsonObject>(), snap.vehicle);
        else if (!std::strcmp(path, "/api/v1/config")) {
            settingsJson(out.to<JsonObject>(), snap.settings);
            auto list = out["supported_bitrates"].to<JsonArray>();
            for (auto rate : bitrates) list.add(rate);
        } else if (!std::strcmp(path, "/api/v1/diagnostics")) writeDiagnostics(out, snap);
        else if (!std::strcmp(path, "/api/v1/diagnostics/log")) writeDiagnosticLog(out);
        else if (!std::strcmp(path, "/api/v1/can/status")) metricsJson(out.to<JsonObject>(), snap);
        else if (!std::strcmp(path, "/api/v1/system/status")) {
            out["firmware"] = "0.2.0";
            out["heap_free_bytes"] = ESP.getFreeHeap();
            out["can_stack_minimum_bytes"] = snap.stackMinimum;
            out["uptime_ms"] = esp_timer_get_time() / 1000;
        } else if (!std::strcmp(path, "/api/v1/profiles")) {
            auto profile = out.to<JsonArray>().add<JsonObject>();
            profile["id"] = "generic_ice";
            profile["name"] = generic::name;
            profile["version"] = generic::version;
            profile["confidence"] = "Synthetic";
            profile["dbc"] = "/generic_ice.dbc";
        } else return error(request, {"404 Not Found", "Unknown API endpoint"});
        return reply(request, out);
    }

    if (!isLocalBrowser(request)) return error(request, forbidden);
    char type[45]{};
    if (httpd_req_get_hdr_value_str(request, "Content-Type", type, sizeof(type)) != ESP_OK ||
        strcasecmp(type, "application/json") != 0) return error(request, mediaType);
    JsonDocument input;
    if (!getBody(request, input)) return error(request, badRequest);
    if (!std::strcmp(path, "/api/v1/state")) {
        auto next = snap.manual;
        if (!vehiclePatch(input.as<JsonObjectConst>(), next)) return error(request, badRequest);
        const auto result = setVehicle(next);
        if (result != Result::Ok) return error(request, commandError(result));
        vehicleJson(out.to<JsonObject>(), snapshot().vehicle);
    } else if (!std::strcmp(path, "/api/v1/config")) {
        Settings config = snap.settings;
        if (!readSettings(input.as<JsonObjectConst>(), config)) return error(request, badRequest);
        const auto result = controlCan(Action::Configure, config);
        if (result != Result::Ok) return error(request, commandError(result));
        if (!saveSettings(config)) return error(request,
            {"507 Insufficient Storage", "Settings are active but could not be saved"});
        settingsJson(out.to<JsonObject>(), config);
    } else if (!std::strcmp(path, "/api/v1/diagnostics")) {
        DiagCommand command;
        if (!readDiagnosticCommand(input.as<JsonObjectConst>(), command)) return error(request, badRequest);
        const auto result = controlDiagnostics(command);
        if (result != Result::Ok) return error(request, commandError(result));
        const auto updated = snapshot();
        if (command.action == DiagAction::Options && !saveSettings(updated.settings)) {
            return error(request, {"507 Insufficient Storage", "Transport options changed but could not be saved"});
        }
        writeDiagnostics(out, updated);
    } else if (!std::strcmp(path, "/api/v1/can/start") || !std::strcmp(path, "/api/v1/can/stop")) {
        if (input.size() != 0) return error(request, badRequest);
        const auto action = !std::strcmp(path, "/api/v1/can/start") ? Action::Start : Action::Stop;
        const auto result = controlCan(action);
        if (result != Result::Ok) return error(request, commandError(result));
        metricsJson(out.to<JsonObject>(), snapshot());
    } else return error(request, {"404 Not Found", "Unknown API endpoint"});
    return reply(request, out);
}

esp_err_t asset(httpd_req_t* request) {
    const char* path = request->uri;
    const char* mime = "text/plain";
    if (!std::strcmp(path, "/")) { path = "/index.html"; mime = "text/html"; }
    else if (!std::strcmp(path, "/app.css")) mime = "text/css";
    else if (!std::strcmp(path, "/app.js") || !std::strcmp(path, "/diagnostics.js")) mime = "application/javascript";
    else if (!std::strcmp(path, "/generic_ice.dbc")) {
        httpd_resp_set_hdr(request, "Content-Disposition", "attachment; filename=generic_ice.dbc");
    } else if (std::strncmp(path, "/icons/", 7) == 0) {
        // Serve only flat image names in the public icon directory.
        const char* name = path + 7;
        const size_t nameLength = std::strspn(name, "abcdefghijklmnopqrstuvwxyz0123456789-");
        if (nameLength != 0 && nameLength <= 32) {
            const char* extension = name + nameLength;
            if (!std::strcmp(extension, ".svg")) mime = "image/svg+xml";
            if (!std::strcmp(extension, ".png")) mime = "image/png";
            if (!std::strcmp(extension, ".webp")) mime = "image/webp";
        }
        if (mime[0] != 'i') return error(request, {"404 Not Found", "Unknown resource"});
    } else return error(request, {"404 Not Found", "Unknown resource"});
    auto file = LittleFS.open(path, "r");
    if (!file) return error(request, {"503 Service Unavailable", "Web assets missing. Upload the LittleFS image."});
    httpd_resp_set_type(request, mime);
    httpd_resp_set_hdr(request, "Cache-Control", "no-cache");
    httpd_resp_set_hdr(request, "X-Content-Type-Options", "nosniff");
    char buffer[768];
    while (file.available()) {
        const size_t count = file.readBytes(buffer, sizeof(buffer));
        if (!count || httpd_resp_send_chunk(request, buffer, count) != ESP_OK) return ESP_FAIL;
    }
    return httpd_resp_send_chunk(request, nullptr, 0);
}

esp_err_t sendWs(httpd_req_t* request, const JsonDocument& doc) {
    String serialized;
    serializeJson(doc, serialized);
    httpd_ws_frame_t frame{};
    frame.type = HTTPD_WS_TYPE_TEXT;
    frame.payload = reinterpret_cast<uint8_t*>(const_cast<char*>(serialized.c_str()));
    frame.len = serialized.length();
    return httpd_ws_send_frame(request, &frame);
}

int sendWsNonBlocking(httpd_handle_t, int fd, const char* data, size_t size, int flags) {
    const auto sent = send(fd, data, size, flags | MSG_DONTWAIT);
    return sent == static_cast<ssize_t>(size) ? sent : HTTPD_SOCK_ERR_FAIL;
}

esp_err_t websocket(httpd_req_t* request) {
    if (request->method == HTTP_GET) {
        if (!isLocalBrowser(request) ||
            httpd_ws_get_fd_info(request->handle, httpd_req_to_sockfd(request)) !=
                HTTPD_WS_CLIENT_WEBSOCKET) return ESP_FAIL;
        // Close a stalled viewer instead of blocking control behind its TCP window.
        return httpd_sess_set_send_override(request->handle, httpd_req_to_sockfd(request),
                                            sendWsNonBlocking);
    }

    httpd_ws_frame_t frame{};
    if (httpd_ws_recv_frame(request, &frame, 0) != ESP_OK ||
        frame.type != HTTPD_WS_TYPE_TEXT || !frame.final || !frame.len ||
        frame.len > maxRequest) return ESP_FAIL;
    char buffer[maxRequest + 1]{};
    frame.payload = reinterpret_cast<uint8_t*>(buffer);
    if (httpd_ws_recv_frame(request, &frame, frame.len) != ESP_OK) return ESP_FAIL;
    JsonDocument input;
    JsonDocument replyDoc;
    replyDoc["type"] = "ack";
    if (deserializeJson(input, buffer, frame.len, DeserializationOption::NestingLimit(5))) {
        replyDoc["error"] = badRequest.message;
        return sendWs(request, replyDoc);
    }
    if (input["id"].is<uint32_t>()) replyDoc["id"] = input["id"].as<uint32_t>();
    const auto type = input["type"] | "";
    if (!std::strcmp(type, "state.patch")) {
        auto next = snapshot().manual;
        if (!vehiclePatch(input["state"].as<JsonObjectConst>(), next)) replyDoc["error"] = badRequest.message;
        else {
            const auto result = setVehicle(next);
            if (result != Result::Ok) replyDoc["error"] = commandError(result).message;
            const auto updated = snapshot();
            vehicleJson(replyDoc["state"].to<JsonObject>(), updated.vehicle);
            vehicleJson(replyDoc["manual"].to<JsonObject>(), updated.manual);
        }
    } else if (!std::strcmp(type, "can.start") || !std::strcmp(type, "can.stop")) {
        const auto result = controlCan(!std::strcmp(type, "can.start") ? Action::Start : Action::Stop);
        if (result != Result::Ok) replyDoc["error"] = commandError(result).message;
        metricsJson(replyDoc["can"].to<JsonObject>(), snapshot());
    } else replyDoc["error"] = "Unknown WebSocket command";
    return sendWs(request, replyDoc);
}

void addFrame(JsonArray array, const Frame& frame) {
    static constexpr char hex[] = "0123456789ABCDEF";
    char bytes[17]{};
    if (!frame.remote) {
        for (unsigned i = 0; i < frame.dlc; ++i) {
            bytes[2 * i] = hex[frame.data[i] >> 4];
            bytes[2 * i + 1] = hex[frame.data[i] & 15];
        }
    }
    auto row = array.add<JsonArray>();
    row.add(frame.timestampUs);
    row.add(frame.channel);
    row.add(frame.id);
    row.add((frame.transmit ? 1 : 0) | (frame.extended ? 2 : 0) | (frame.remote ? 4 : 0));
    row.add(frame.dlc);
    row.add(String(bytes));
}

void broadcast(void*) {
    int sockets[maxSockets];
    size_t count = maxSockets;
    if (httpd_get_client_list(server, &count, sockets) != ESP_OK) count = 0;
    size_t clients = 0;
    for (size_t i = 0; i < count; ++i) {
        if (httpd_ws_get_fd_info(server, sockets[i]) == HTTPD_WS_CLIENT_WEBSOCKET) {
            sockets[clients++] = sockets[i];
        }
    }
    Frame incoming;
    if (!clients) {
        for (unsigned i = 0; i < 128 && takeMonitorFrame(incoming); ++i) {}
        broadcastQueued.store(false);
        return;
    }
    const auto snap = snapshot();
    JsonDocument doc;
    doc["type"] = "update";
    vehicleJson(doc["state"].to<JsonObject>(), snap.vehicle);
    vehicleJson(doc["manual"].to<JsonObject>(), snap.manual);
    metricsJson(doc["can"].to<JsonObject>(), snap);
    auto array = doc["frames"].to<JsonArray>();
    for (unsigned i = 0; i < maxFramesPerBatch && takeMonitorFrame(incoming); ++i) {
        addFrame(array, incoming);
    }
    String payload;
    serializeJson(doc, payload);
    httpd_ws_frame_t frame{};
    frame.type = HTTPD_WS_TYPE_TEXT;
    frame.payload = reinterpret_cast<uint8_t*>(const_cast<char*>(payload.c_str()));
    frame.len = payload.length();
    for (size_t i = 0; i < clients; ++i) {
        if (httpd_ws_send_frame_async(server, sockets[i], &frame) != ESP_OK) {
            httpd_sess_trigger_close(server, sockets[i]);
        }
    }
    broadcastQueued.store(false);
}

void streamTask(void*) {
    for (;;) {
        if (!broadcastQueued.exchange(true) && httpd_queue_work(server, broadcast, nullptr) != ESP_OK) {
            broadcastQueued.store(false);
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

bool route(const char* uri, httpd_method_t method, esp_err_t (*handler)(httpd_req_t*), bool ws = false) {
    httpd_uri_t entry{};
    entry.uri = uri;
    entry.method = method;
    entry.handler = handler;
    entry.is_websocket = ws;
    return httpd_register_uri_handler(server, &entry) == ESP_OK;
}
}

bool startWeb() {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = 5;
    config.max_open_sockets = maxSockets;
    config.lru_purge_enable = true;
    config.recv_wait_timeout = 1;
    config.send_wait_timeout = 1;
    config.stack_size = 8192;
    config.uri_match_fn = httpd_uri_match_wildcard;
    if (httpd_start(&server, &config) != ESP_OK) return false;
    if (route("/api/v1/ws", HTTP_GET, websocket, true) &&
        route("/api/v1/*", HTTP_GET, rest) && route("/api/v1/*", HTTP_POST, rest) &&
        route("/*", HTTP_GET, asset) &&
        xTaskCreate(streamTask, "web-stream", 3072, nullptr, 2, nullptr) == pdPASS) return true;
    httpd_stop(server);
    server = nullptr;
    return false;
}
}
