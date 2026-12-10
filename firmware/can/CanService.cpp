// Circuit Canyon VehicleLab | CanService.cpp | 0.1.0
// 0.2.0 - Added diagnostic service, fault-aware state and confirmed ISO-TP sends.
#include "CanService.h"
#include "../hardware/WaveshareCan.h"
#include <atomic>
#include <cstring>
#include <esp_timer.h>

namespace vl {
namespace {
TwaiDriver twai;
Xl2515Driver xl2515;
ICanDriver* const drivers[] = {&twai, &xl2515};
struct Command {
    Action action;
    uint32_t ticket = 0;
    Settings settings{};
    VehicleState vehicle{};
    DiagCommand diagnostic{};
};
struct Reply { Result result; uint32_t ticket; };
struct Port {
    ChannelMetrics stats{};
    Frame pending{};
    uint64_t submittedUs = 0;
    bool inFlight = false;
    bool modeReady = false;
    Ecu diagnostic = Ecu::Count;
};
QueueHandle_t commands = nullptr;
QueueHandle_t replies = nullptr;
QueueHandle_t monitor = nullptr;
std::atomic<bool> emergencyStop{false};
std::atomic<bool> taskReady{false};
portMUX_TYPE snapshotMux = portMUX_INITIALIZER_UNLOCKED;
Snapshot shared{};
DiagnosticStatus sharedDiagnostics{};
DiagnosticLog sharedLog{};

class Service {
public:
    explicit Service(Settings initial) : settings_(initial) {}
    void run();

private:
    bool setModes(const Settings& config, bool active);
    void stop();
    Result apply(const Command& cmd, uint64_t now);
    void pollPort(unsigned index, uint64_t now);
    bool submit(const Frame& frame, uint64_t now);
    void capture(Frame frame, uint64_t now);
    void publish(uint64_t now);
    void finish(Port& port, bool sent, uint64_t now);

    Settings settings_;
    Port ports_[2]{};
    MessageScheduler scheduler_{};
    bool armed_ = false;
    Diagnostics diagnostics_{};
    VehicleState manual_{};
    Frame delayedEngine_{};
    uint64_t releaseEngineUs_ = 0;
    uint32_t monitorDropped_ = 0;
};

bool Service::setModes(const Settings& config, bool active) {
    bool allReady = true;
    for (unsigned i = 0; i < 2; ++i) {
        auto& port = ports_[i];
        if (port.inFlight) ++port.stats.failed;
        port.inFlight = false;
        const auto& channel = config.channels[i];
        const auto mode = !channel.enabled ? BusMode::Off : active ? BusMode::Active : BusMode::Listen;
        port.modeReady = drivers[i]->configure(channel.bitrate, mode);
        if (!port.modeReady) allReady = false;
        port.stats.driver = drivers[i]->status();
        if (!port.modeReady && port.stats.driver.state != BusState::Recovering) {
            port.stats.driver.state = BusState::Fault;
        }
    }
    return allReady;
}

void Service::stop() {
    armed_ = false;
    diagnostics_.resetTransport();
    releaseEngineUs_ = 0;
    setModes(settings_, false);
}

Result Service::apply(const Command& cmd, uint64_t now) {
    switch (cmd.action) {
        case Action::Stop:
            // The emergency latch has already disarmed hardware, even if the HTTP caller timed out.
            return ports_[0].modeReady && ports_[1].modeReady ? Result::Ok : Result::Hardware;
        case Action::Start:
            if (armed_) return Result::Ok;
            if (!settings_.channels[0].enabled && !settings_.channels[1].enabled) return Result::Disabled;
            if (!setModes(settings_, true)) {
                stop();
                return Result::Hardware;
            }
            scheduler_.start(now);
            armed_ = true;
            return Result::Ok;
        case Action::Configure:
            if (armed_) return Result::Busy;
            if (!setModes(cmd.settings, false)) {
                setModes(settings_, false);
                return Result::Hardware;
            }
            settings_ = cmd.settings;
            return Result::Ok;
        case Action::Vehicle:
            manual_ = cmd.vehicle;
            return Result::Ok;
        case Action::Diagnostic:
            if (cmd.diagnostic.action == DiagAction::Options && armed_) return Result::Busy;
            if (!diagnostics_.command(cmd.diagnostic, manual_, now)) return Result::Invalid;
            if (cmd.diagnostic.action == DiagAction::Options) {
                std::memcpy(settings_.vin, cmd.diagnostic.vin, sizeof(settings_.vin));
                settings_.diagnosticPadding = cmd.diagnostic.padding;
            }
            if (cmd.diagnostic.action == DiagAction::Fault || cmd.diagnostic.action == DiagAction::Link) {
                releaseEngineUs_ = 0;
            }
            return Result::Ok;
    }
    return Result::Hardware;
}

void Service::capture(Frame frame, uint64_t now) {
    frame.timestampUs = now;
    if (xQueueSend(monitor, &frame, 0) != pdTRUE) ++monitorDropped_;
}

bool Service::submit(const Frame& frame, uint64_t now) {
    const unsigned index = frame.channel - 1;
    auto& port = ports_[index];
    if (!armed_ || !settings_.channels[index].enabled ||
        port.stats.driver.state != BusState::Active) return false;
    if (port.inFlight) {
        ++port.stats.busy;
        return false;
    }
    if (!drivers[index]->send(frame)) {
        ++port.stats.failed;
        return false;
    }
    port.inFlight = true;
    port.diagnostic = Ecu::Count;
    port.pending = frame;
    port.submittedUs = now;
    return true;
}

void Service::finish(Port& port, bool sent, uint64_t now) {
    if (sent) {
        ++port.stats.sent;
        capture(port.pending, now);
    } else ++port.stats.failed;
    if (port.diagnostic != Ecu::Count) {
        diagnostics_.confirmed(port.diagnostic, port.pending, sent, now);
        port.diagnostic = Ecu::Count;
    }
    port.inFlight = false;
}

void Service::pollPort(unsigned index, uint64_t now) {
    auto& port = ports_[index];
    auto& driver = *drivers[index];
    if (!settings_.channels[index].enabled) return;
    if (!port.modeReady) return;
    const auto status = driver.status();
    if (status.state == BusState::BusOff && port.stats.driver.state != BusState::BusOff) {
        ++port.stats.busOffEvents;
    }
    port.stats.driver = status;
    if (port.inFlight) {
        auto result = driver.pollTransmit();
        if (result == TxResult::Sent) {
            finish(port, true, now);
        } else if (result == TxResult::Failed || status.state != BusState::Active) {
            finish(port, false, now);
        } else if (now - port.submittedUs >= 25000) {
            finish(port, false, now);
            port.modeReady = driver.configure(settings_.channels[index].bitrate,
                                              armed_ ? BusMode::Active : BusMode::Listen);
            if (!port.modeReady) port.stats.driver.state = BusState::Fault;
            return;
        }
    }
    if (armed_ && (status.state == BusState::BusOff || status.state == BusState::Recovering)) {
        driver.recover();
    }

    Frame frame;
    for (unsigned i = 0; i < 16 && driver.receive(frame); ++i) {
        frame.channel = index + 1;
        ++port.stats.received;
        capture(frame, now);
        if (armed_) diagnostics_.ingest(frame, manual_, now);
    }
}

void Service::publish(uint64_t now) {
    const auto stack = uxTaskGetStackHighWaterMark(nullptr);
    const auto effective = diagnostics_.effective(manual_, now);
    portENTER_CRITICAL(&snapshotMux);
    shared.settings = settings_;
    shared.manual = manual_;
    shared.vehicle = effective;
    sharedDiagnostics = diagnostics_.status();
    sharedLog = diagnostics_.log();
    shared.armed = armed_;
    shared.monitorDropped = monitorDropped_;
    shared.stackMinimum = stack;
    for (unsigned i = 0; i < 2; ++i) {
        shared.channels[i] = ports_[i].stats;
        shared.channels[i].deadlinesMissed = scheduler_.missed(i);
    }
    portEXIT_CRITICAL(&snapshotMux);
}

void Service::run() {
    xl2515.begin();
    if (settings_.vin[0]) {
        DiagCommand options{DiagAction::Options};
        std::memcpy(options.vin, settings_.vin, sizeof(options.vin));
        options.padding = settings_.diagnosticPadding;
        diagnostics_.command(options, manual_, esp_timer_get_time());
    }
    stop();
    publish(esp_timer_get_time());
    taskReady.store(true);
    uint64_t nextPublish = 0;
    for (;;) {
        const uint64_t now = esp_timer_get_time();
        diagnostics_.updateLinks(now);
        Command cmd{};
        const bool hasCommand = xQueueReceive(commands, &cmd, 0) == pdTRUE;
        if (emergencyStop.exchange(false) || (hasCommand && cmd.action == Action::Stop)) stop();
        if (hasCommand) {
            const Reply reply{apply(cmd, now), cmd.ticket};
            publish(now);
            xQueueOverwrite(replies, &reply);
        }

        for (unsigned i = 0; i < 2; ++i) pollPort(i, now);
        if (armed_) {
            auto& port = ports_[generic::obdChannel - 1];
            Frame diagnostic;
            Ecu ecu{};
            if (!port.inFlight && diagnostics_.next(now, diagnostic, ecu) && submit(diagnostic, now)) {
                port.diagnostic = ecu;
                diagnostics_.submitted(ecu, diagnostic);
            }
            const auto state = diagnostics_.effective(manual_, now);
            scheduler_.run(now, state, [&](Frame frame) {
                uint64_t release = now;
                if (!diagnostics_.broadcastOnline(frame) ||
                    !diagnostics_.shapeEngine(frame, release, now)) return false;
                if (release != now) {
                    if (releaseEngineUs_) {
                        ++port.stats.busy;
                        return false;
                    }
                    delayedEngine_ = frame;
                    releaseEngineUs_ = release;
                    return true;
                }
                return submit(frame, now);
            });
            if (releaseEngineUs_ && now >= releaseEngineUs_) {
                if (now - releaseEngineUs_ > 25000) {
                    releaseEngineUs_ = 0;
                    ++port.stats.failed;
                } else if (!port.inFlight) {
                    releaseEngineUs_ = 0;
                    if (diagnostics_.broadcastOnline(delayedEngine_)) submit(delayedEngine_, now);
                }
            }
        } else if (!ports_[0].modeReady && twai.status().state == BusState::Off) {
            // A stop during TWAI recovery disconnects TX immediately. Restore
            // listen-only once the controller can be uninstalled safely.
            const auto& channel = settings_.channels[0];
            ports_[0].modeReady = twai.configure(channel.bitrate,
                                                channel.enabled ? BusMode::Listen : BusMode::Off);
        }

        if (now >= nextPublish) {
            publish(now);
            nextPublish = now + 20000;
        }
        vTaskDelay(1);
    }
}

void task(void*) {
    Service service(shared.settings);
    service.run();
}
}

bool startCanTask(const Settings& settings) {
    shared.settings = settings;
    commands = xQueueCreate(1, sizeof(Command));
    replies = xQueueCreate(1, sizeof(Reply));
    monitor = xQueueCreate(128, sizeof(Frame));
    if (!commands || !replies || !monitor) return false;
    return xTaskCreatePinnedToCore(task, "CAN", 6144, nullptr, 6, nullptr, 1) == pdPASS;
}

Snapshot snapshot() {
    portENTER_CRITICAL(&snapshotMux);
    const Snapshot copy = shared;
    portEXIT_CRITICAL(&snapshotMux);
    return copy;
}

DiagnosticStatus diagnosticStatus() {
    portENTER_CRITICAL(&snapshotMux);
    const auto result = sharedDiagnostics;
    portEXIT_CRITICAL(&snapshotMux);
    return result;
}

DiagnosticLog diagnosticLog() {
    portENTER_CRITICAL(&snapshotMux);
    const auto result = sharedLog;
    portEXIT_CRITICAL(&snapshotMux);
    return result;
}

namespace {
Result sendCommand(Command cmd) {
    // HTTP and WebSocket handlers call this from the same server task.
    static uint32_t ticket = 0;
    if (!taskReady.load()) return Result::Hardware;
    if (cmd.action == Action::Stop) emergencyStop.store(true);
    cmd.ticket = ++ticket;
    if (xQueueSend(commands, &cmd, 0) != pdTRUE) return Result::Busy;
    const uint64_t deadline = esp_timer_get_time() + 200000;
    while (static_cast<uint64_t>(esp_timer_get_time()) < deadline) {
        Reply reply{};
        if (xQueueReceive(replies, &reply, pdMS_TO_TICKS(10)) == pdTRUE && reply.ticket == cmd.ticket) {
            return reply.result;
        }
    }
    // A delayed Start may have been dequeued around timeout. Cancel queued work
    // and disarm on the next CAN task iteration in either case.
    xQueueReset(commands);
    if (cmd.action == Action::Start || cmd.action == Action::Stop) emergencyStop.store(true);
    return Result::Timeout;
}

}

Result controlCan(Action action, const Settings& settings) {
    Command command{action};
    command.settings = settings;
    return sendCommand(command);
}

Result setVehicle(const VehicleState& state) {
    Command command{Action::Vehicle};
    command.vehicle = state;
    return sendCommand(command);
}

Result controlDiagnostics(const DiagCommand& value) {
    Command command{Action::Diagnostic};
    command.diagnostic = value;
    return sendCommand(command);
}

bool takeMonitorFrame(Frame& frame) {
    return monitor && xQueueReceive(monitor, &frame, 0) == pdTRUE;
}
}
