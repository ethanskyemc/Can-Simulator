// Circuit Canyon VehicleLab | TwaiDriver.cpp | 0.1.0
// Initial ESP32-S3 TWAI adapter with single-shot TX and passive RX isolation.
#include "WaveshareCan.h"
#include <driver/twai.h>
#include <rom/gpio.h>
#include <soc/gpio_sig_map.h>
#include <cstring>

namespace vl {
namespace {
twai_timing_config_t timing(uint32_t bitrate) {
    // APB 80 MHz, 20 time quanta, 80% sample point.
    auto brp = static_cast<uint32_t>((4000000ULL + bitrate / 2) / bitrate);
    return {brp, 15, 4, 3, false};
}

void recessiveTxPin() {
    gpio_set_level(board::twaiTx, 1);
    gpio_set_direction(board::twaiTx, GPIO_MODE_OUTPUT);
    gpio_matrix_out(board::twaiTx, SIG_GPIO_OUT_IDX, false, false);
}
}

bool TwaiDriver::configure(uint32_t bitrate, BusMode mode) {
    if (!supportedBitrate(bitrate)) return false;
    recessiveTxPin();
    mode_ = BusMode::Off;
    if (installed_) {
        twai_status_info_t state{};
        if (twai_get_status_info(&state) != ESP_OK) return false;
        if (state.state == TWAI_STATE_RUNNING && twai_stop() != ESP_OK) return false;
        if (state.state == TWAI_STATE_RECOVERING || twai_driver_uninstall() != ESP_OK) return false;
        previousOverflows_ += state.rx_missed_count + state.rx_overrun_count;
        installed_ = false;
    }
    if (mode == BusMode::Off) return true;

    twai_general_config_t general = TWAI_GENERAL_CONFIG_DEFAULT(board::twaiTx, board::twaiRx,
        mode == BusMode::Active ? TWAI_MODE_NORMAL : TWAI_MODE_LISTEN_ONLY);
    general.tx_queue_len = 0;
    general.rx_queue_len = 48;
    general.alerts_enabled = TWAI_ALERT_TX_SUCCESS | TWAI_ALERT_TX_FAILED;
    auto rate = timing(bitrate);
    twai_filter_config_t filter = TWAI_FILTER_CONFIG_ACCEPT_ALL();
    if (twai_driver_install(&general, &rate, &filter) != ESP_OK) return false;
    installed_ = true;
    // Disconnect the physical output in listen-only to cover the S3 RX error erratum.
    if (mode == BusMode::Listen) recessiveTxPin();
    if (twai_start() != ESP_OK) {
        recessiveTxPin();
        return false;
    }
    mode_ = mode;
    return true;
}

bool TwaiDriver::send(const Frame& frame) {
    if (mode_ != BusMode::Active || !validTx(frame)) return false;
    twai_message_t message{};
    message.identifier = frame.id;
    message.data_length_code = frame.dlc;
    message.extd = frame.extended;
    message.rtr = frame.remote;
    message.ss = true;
    if (!frame.remote) std::memcpy(message.data, frame.data, frame.dlc);
    uint32_t stale = 0;
    twai_read_alerts(&stale, 0);
    return twai_transmit(&message, 0) == ESP_OK;
}

bool TwaiDriver::receive(Frame& frame) {
    twai_message_t message{};
    if (mode_ == BusMode::Off || twai_receive(&message, 0) != ESP_OK) return false;
    frame = {};
    frame.id = message.identifier;
    frame.extended = message.extd;
    frame.remote = message.rtr;
    frame.dlc = message.data_length_code;
    if (frame.dlc > 8) return false;
    if (!frame.remote) std::memcpy(frame.data, message.data, frame.dlc);
    return filter_.matches(frame);
}

TxResult TwaiDriver::pollTransmit() {
    uint32_t alerts = 0;
    if (twai_read_alerts(&alerts, 0) == ESP_OK) {
        if (alerts & TWAI_ALERT_TX_SUCCESS) return TxResult::Sent;
        if (alerts & TWAI_ALERT_TX_FAILED) return TxResult::Failed;
    }
    return TxResult::Pending;
}

BusStatus TwaiDriver::status() {
    BusStatus result{};
    result.rxOverflows = previousOverflows_;
    if (!installed_) return result;

    twai_status_info_t info{};
    if (twai_get_status_info(&info) != ESP_OK) {
        result.state = BusState::Fault;
        return result;
    }
    result.txErrors = info.tx_error_counter;
    result.rxErrors = info.rx_error_counter;
    result.rxOverflows += info.rx_missed_count + info.rx_overrun_count;
    switch (info.state) {
        case TWAI_STATE_RUNNING:
            result.state = mode_ == BusMode::Active ? BusState::Active : BusState::Listen;
            break;
        case TWAI_STATE_BUS_OFF: result.state = BusState::BusOff; break;
        case TWAI_STATE_RECOVERING: result.state = BusState::Recovering; break;
        case TWAI_STATE_STOPPED:
            result.state = mode_ == BusMode::Active ? BusState::Recovering : BusState::Off;
            break;
        default: result.state = BusState::Fault; break;
    }
    return result;
}

void TwaiDriver::recover() {
    if (!installed_ || mode_ != BusMode::Active) return;
    twai_status_info_t info{};
    if (twai_get_status_info(&info) != ESP_OK) return;
    if (info.state == TWAI_STATE_BUS_OFF) twai_initiate_recovery();
    if (info.state == TWAI_STATE_STOPPED) twai_start();
}
}
