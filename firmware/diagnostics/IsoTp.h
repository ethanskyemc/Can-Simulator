// Circuit Canyon VehicleLab | IsoTp.h | 0.2.0
// Added bounded Classical CAN ISO-TP transport for 11-bit diagnostic endpoints.
#pragma once
#include "../hardware/ICanDriver.h"
#include <array>

namespace vl {
struct DiagnosticPdu {
    std::array<uint8_t, 64> bytes{};
    uint8_t size = 0;
};

struct IsoTpAddress {
    uint32_t physical;
    uint32_t response;
};

struct IsoTpPadding {
    bool enabled = true;
    uint8_t byte = 0;
};

class IsoTp {
public:
    explicit IsoTp(IsoTpAddress address) : address_(address) {}
    void reset();
    void tick(uint64_t now);
    bool receive(const Frame& frame, bool functional, uint64_t now, DiagnosticPdu& received);
    bool reply(const DiagnosticPdu& payload, uint64_t now);
    bool busy() const { return tx_.size != 0; }
    bool nextFrame(uint8_t channel, IsoTpPadding padding, uint64_t now, Frame& frame) const;
    void submitted(const Frame& frame) { inFlight_ = frame.data[0] >> 4; }
    void confirmed(bool sent, uint64_t now);

private:
    static constexpr uint8_t idle = 0xff;
    IsoTpAddress address_;
    DiagnosticPdu rx_{}, tx_{};
    uint64_t rxDeadline_ = 0, txDeadline_ = 0, txEarliest_ = 0;
    uint32_t separationUs_ = 0;
    uint8_t offsetRx_ = 0, offsetTx_ = 0, sequenceRx_ = 1, sequenceTx_ = 1;
    uint8_t blocksRx_ = 0, blockSize_ = 0, blocksTx_ = 0, waits_ = 0;
    uint8_t flowReply_ = idle, inFlight_ = idle;
    bool awaitFlow_ = false;
    void clearRx();
    void clearTx();
};
}
