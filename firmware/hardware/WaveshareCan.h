// Circuit Canyon VehicleLab | WaveshareCan.h | 0.1.0
// Initial Waveshare dual-controller pinout and driver declarations.
#pragma once
#include "ICanDriver.h"
#include <Arduino.h>

namespace vl {
namespace board {
constexpr gpio_num_t twaiTx = GPIO_NUM_15;
constexpr gpio_num_t twaiRx = GPIO_NUM_16;
constexpr int xlCs = 17;
constexpr int xlInt = 18;
constexpr int xlSck = 21;
constexpr int xlMosi = 41;
constexpr int xlMiso = 42;
}

class TwaiDriver final : public ICanDriver {
public:
    bool configure(uint32_t bitrate, BusMode mode) override;
    bool send(const Frame& frame) override;
    bool receive(Frame& frame) override;
    TxResult pollTransmit() override;
    BusStatus status() override;
    void recover() override;

private:
    bool installed_ = false;
    BusMode mode_ = BusMode::Off;
    uint32_t previousOverflows_ = 0;
};

class Xl2515Driver final : public ICanDriver {
public:
    void begin();
    bool configure(uint32_t bitrate, BusMode mode) override;
    bool send(const Frame& frame) override;
    bool receive(Frame& frame) override;
    TxResult pollTransmit() override;
    BusStatus status() override;
    void recover() override;

private:
    void select();
    void release();
    void read(uint8_t address, uint8_t* bytes, size_t count);
    uint8_t read(uint8_t address);
    void write(uint8_t address, const uint8_t* bytes, size_t count);
    void write(uint8_t address, uint8_t value);
    void modify(uint8_t address, uint8_t mask, uint8_t value);
    bool setMode(uint8_t control);

    BusMode mode_ = BusMode::Off;
    uint32_t overflows_ = 0;
    bool ready_ = false;
};
}
