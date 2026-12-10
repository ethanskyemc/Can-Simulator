// Circuit Canyon VehicleLab | Xl2515Driver.cpp | 0.1.0
// Initial SPI adapter for the Waveshare 16 MHz XL2515 Classical CAN controller.
#include "WaveshareCan.h"
#include <SPI.h>
#include <cstring>

namespace vl {
namespace {
constexpr uint8_t canStat = 0x0e, canCtrl = 0x0f, tec = 0x1c;
constexpr uint8_t cnf3 = 0x28, canInte = 0x2b, canIntf = 0x2c, eflg = 0x2d;
constexpr uint8_t txCtrl = 0x30, txId = 0x31, rx0Ctrl = 0x60, rx1Ctrl = 0x70;
constexpr uint8_t configMode = 0x80, listenMode = 0x60, oneShot = 0x08;
constexpr uint8_t txReq = 0x08, tx0If = 0x04, txErrorFlags = 0x70, busOff = 0x20;
}

void Xl2515Driver::begin() {
    pinMode(board::xlCs, OUTPUT);
    digitalWrite(board::xlCs, HIGH);
    pinMode(board::xlInt, INPUT_PULLUP);
    SPI.begin(board::xlSck, board::xlMiso, board::xlMosi, board::xlCs);
}

void Xl2515Driver::select() {
    SPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
    digitalWrite(board::xlCs, LOW);
}

void Xl2515Driver::release() {
    digitalWrite(board::xlCs, HIGH);
    SPI.endTransaction();
}

void Xl2515Driver::read(uint8_t address, uint8_t* bytes, size_t count) {
    select();
    SPI.transfer(0x03);
    SPI.transfer(address);
    for (size_t i = 0; i < count; ++i) bytes[i] = SPI.transfer(0);
    release();
}

uint8_t Xl2515Driver::read(uint8_t address) {
    uint8_t value = 0;
    read(address, &value, 1);
    return value;
}

void Xl2515Driver::write(uint8_t address, const uint8_t* bytes, size_t count) {
    select();
    SPI.transfer(0x02);
    SPI.transfer(address);
    for (size_t i = 0; i < count; ++i) SPI.transfer(bytes[i]);
    release();
}

void Xl2515Driver::write(uint8_t address, uint8_t value) {
    write(address, &value, 1);
}

void Xl2515Driver::modify(uint8_t address, uint8_t mask, uint8_t value) {
    select();
    SPI.transfer(0x05);
    SPI.transfer(address);
    SPI.transfer(mask);
    SPI.transfer(value);
    release();
}

bool Xl2515Driver::setMode(uint8_t control) {
    write(canCtrl, control);
    const auto start = micros();
    do {
        if ((read(canStat) & 0xe0) == (control & 0xe0)) return true;
    } while (static_cast<uint32_t>(micros() - start) < 2000);
    return false;
}

bool Xl2515Driver::configure(uint32_t bitrate, BusMode mode) {
    if (!supportedBitrate(bitrate)) return false;
    mode_ = BusMode::Off;
    ready_ = false;
    // RESET aborts any pending TX and holds the controller in configuration mode.
    select();
    SPI.transfer(0xc0);
    release();
    delayMicroseconds(20);
    if (!setMode(configMode)) return false;

    const uint32_t quanta = bitrate == 1000000 ? 8 : 16;
    const uint32_t divisor = bitrate * quanta;
    const uint8_t prescaler = (8000000 + divisor / 2) / divisor - 1;
    // 16 TQ: Sync/Prop/Phase1/Phase2 = 1/5/6/4. 8 TQ: 1/3/2/2.
    const uint8_t timing[] = {
        static_cast<uint8_t>(quanta == 8 ? 0x01 : 0x03),
        static_cast<uint8_t>(quanta == 8 ? 0x8a : 0xac), prescaler
    };
    write(cnf3, timing, sizeof(timing));
    uint8_t readback[3]{};
    read(cnf3, readback, sizeof(readback));
    if (std::memcmp(timing, readback, sizeof(timing)) != 0) return false;

    // RXM=00 uses zero masks for both formats while rejecting malformed
    // frames. BUKT enables RX rollover.
    const uint8_t masks[8]{};
    write(0x20, masks, sizeof(masks));
    write(rx0Ctrl, 0x04);
    write(rx1Ctrl, 0x00);
    write(canIntf, 0);
    write(canInte, 0x03);
    const uint8_t control = mode == BusMode::Off ? configMode :
                            mode == BusMode::Listen ? listenMode : oneShot;
    if (!setMode(control) || (read(canCtrl) & 0xe8) != control) {
        setMode(configMode);
        return false;
    }
    mode_ = mode;
    ready_ = true;
    return true;
}

bool Xl2515Driver::send(const Frame& frame) {
    if (!ready_ || mode_ != BusMode::Active || !validTx(frame) ||
        (read(eflg) & busOff) || (read(txCtrl) & txReq)) return false;
    uint8_t payload[13]{};
    if (frame.extended) {
        payload[0] = frame.id >> 21;
        payload[1] = ((frame.id >> 13) & 0xe0) | 0x08 | ((frame.id >> 16) & 0x03);
        payload[2] = frame.id >> 8;
        payload[3] = frame.id;
    } else {
        payload[0] = frame.id >> 3;
        payload[1] = (frame.id & 0x07) << 5;
    }
    payload[4] = frame.dlc | (frame.remote ? 0x40 : 0);
    if (!frame.remote) std::memcpy(payload + 5, frame.data, frame.dlc);
    modify(canIntf, tx0If, 0);
    write(txId, payload, 5 + (frame.remote ? 0 : frame.dlc));
    write(txCtrl, txReq);
    return true;
}

bool Xl2515Driver::receive(Frame& frame) {
    if (!ready_ || mode_ == BusMode::Off || digitalRead(board::xlInt) == HIGH) return false;
    const uint8_t pending = read(canIntf) & 0x03;
    if (!pending) return false;
    const bool first = pending & 1;
    uint8_t bytes[14]{};
    read(first ? rx0Ctrl : rx1Ctrl, bytes, sizeof(bytes));
    modify(canIntf, first ? 1 : 2, 0);

    frame = {};
    frame.extended = bytes[2] & 0x08;
    frame.id = (static_cast<uint32_t>(bytes[1]) << 3) | (bytes[2] >> 5);
    if (frame.extended) {
        frame.id = (frame.id << 18) | ((bytes[2] & 3UL) << 16) |
                   (static_cast<uint32_t>(bytes[3]) << 8) | bytes[4];
    }
    frame.remote = bytes[0] & 0x08;
    frame.dlc = bytes[5] & 0x0f;
    if (frame.dlc > 8) return false;
    if (!frame.remote) std::memcpy(frame.data, bytes + 6, frame.dlc);
    return filter_.matches(frame);
}

TxResult Xl2515Driver::pollTransmit() {
    const auto tx = read(txCtrl);
    if (tx & txReq) return TxResult::Pending;
    if (tx & txErrorFlags) return TxResult::Failed;
    return (read(canIntf) & tx0If) ? TxResult::Sent : TxResult::Failed;
}

BusStatus Xl2515Driver::status() {
    if (!ready_) return {BusState::Fault, 0, 0, overflows_};
    if (mode_ == BusMode::Off) return {BusState::Off, 0, 0, overflows_};
    auto mode = mode_ == BusMode::Active ? BusState::Active : BusState::Listen;
    uint8_t flags = read(eflg);
    if (flags & busOff) mode = BusState::BusOff;
    if (flags & 0xc0) {
        overflows_ += static_cast<bool>(flags & 0x80) + static_cast<bool>(flags & 0x40);
        modify(eflg, 0xc0, 0);
    }
    uint8_t errors[2]{};
    read(tec, errors, sizeof(errors));
    return {mode, errors[0], errors[1], overflows_};
}

void Xl2515Driver::recover() {
    // XL2515 clears TXBO automatically after the required bus idle sequences.
    // Cancel the pending buffer so it cannot transmit when the controller recovers.
    modify(txCtrl, txReq, 0);
}
}
