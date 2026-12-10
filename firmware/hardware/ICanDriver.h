// Circuit Canyon VehicleLab | ICanDriver.h | 0.1.0
// Initial Classical CAN driver contract and common frame representation.
#pragma once
#include <cstdint>

namespace vl {
enum class BusMode : uint8_t { Off, Listen, Active };
enum class BusState : uint8_t { Off, Listen, Active, BusOff, Recovering, Fault };
enum class TxResult : uint8_t { Pending, Sent, Failed };

struct Frame {
    uint64_t timestampUs = 0;
    uint32_t id = 0;
    uint8_t channel = 0;
    uint8_t dlc = 0;
    uint8_t data[8]{};
    bool extended = false;
    bool remote = false;
    bool transmit = false;
    bool fd = false;
    bool bitrateSwitch = false;
};

struct AcceptanceFilter {
    uint32_t id = 0;
    uint32_t mask = 0;
    enum Format : uint8_t { Either, Standard, Extended } format = Either;

    bool matches(const Frame& frame) const {
        if (format != Either && frame.extended != (format == Extended)) return false;
        return ((frame.id ^ id) & mask) == 0;
    }
};

struct BusStatus {
    BusState state = BusState::Off;
    uint32_t txErrors = 0;
    uint32_t rxErrors = 0;
    uint32_t rxOverflows = 0;
};

struct Capabilities {
    bool listenOnly = true;
    bool extended = true;
    bool remote = true;
    bool canFd = false;
};

constexpr uint32_t bitrates[] = {33333, 50000, 83333, 100000, 125000, 250000, 500000, 1000000};
inline bool supportedBitrate(uint32_t rate) {
    for (auto candidate : bitrates) if (rate == candidate) return true;
    return false;
}

class ICanDriver {
public:
    virtual ~ICanDriver() = default;
    virtual bool configure(uint32_t bitrate, BusMode mode) = 0;
    virtual bool send(const Frame& frame) = 0;
    virtual bool receive(Frame& frame) = 0;
    virtual TxResult pollTransmit() = 0;
    virtual BusStatus status() = 0;
    virtual void recover() = 0;
    virtual Capabilities capabilities() const { return {}; }

    void setFilter(AcceptanceFilter filter) { filter_ = filter; }

protected:
    AcceptanceFilter filter_{};

    static bool validTx(const Frame& frame) {
        return !frame.fd && !frame.bitrateSwitch && frame.dlc <= 8 &&
               frame.id <= (frame.extended ? 0x1fffffffU : 0x7ffU);
    }
};
}
