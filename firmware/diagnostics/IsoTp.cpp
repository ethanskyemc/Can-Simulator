// Circuit Canyon VehicleLab | IsoTp.cpp | 0.2.0
// Added flow control, deadlines, sequence handling and confirmed segment pacing.
#include "IsoTp.h"
#include <algorithm>

namespace vl {
namespace {
constexpr uint64_t transportTimeout = 1000000;
constexpr uint8_t receiveBlockSize = 4;
constexpr uint8_t receiveStMin = 1;
}

void IsoTp::clearRx() {
    rx_.size = offsetRx_ = blocksRx_ = 0;
    sequenceRx_ = 1;
    rxDeadline_ = 0;
    flowReply_ = idle;
}

void IsoTp::clearTx() {
    tx_.size = offsetTx_ = blocksTx_ = blockSize_ = waits_ = 0;
    sequenceTx_ = 1;
    txDeadline_ = txEarliest_ = separationUs_ = 0;
    awaitFlow_ = false;
}

void IsoTp::reset() {
    clearRx();
    clearTx();
    inFlight_ = idle;
}

void IsoTp::tick(uint64_t now) {
    if (inFlight_ != idle) return;
    if (rxDeadline_ && now >= rxDeadline_) clearRx();
    if (txDeadline_ && now >= txDeadline_) clearTx();
}

bool IsoTp::receive(const Frame& frame, bool functional, uint64_t now, DiagnosticPdu& received) {
    if (frame.extended || frame.remote || frame.fd || !frame.dlc || frame.dlc > 8 ||
        (!functional && frame.id != address_.physical)) return false;
    tick(now);
    const auto kind = frame.data[0] >> 4;
    const auto pci = frame.data[0] & 0x0f;
    if (kind == 0) {
        if (!pci || pci > frame.dlc - 1) return false;
        // SF takes precedence over an incomplete request to this endpoint.
        if (!functional) clearRx();
        received.size = pci;
        std::copy_n(frame.data + 1, pci, received.bytes.begin());
        return true;
    }
    if (functional) return false;
    if (kind == 3) {
        if (!awaitFlow_ || frame.dlc < 3) return false;
        if (pci == 1 && waits_ < 3) {
            ++waits_;
            txDeadline_ = now + transportTimeout;
        } else if (pci == 0) {
            const auto stMin = frame.data[2];
            if (stMin <= 0x7f) separationUs_ = stMin * 1000U;
            else if (stMin >= 0xf1 && stMin <= 0xf9) separationUs_ = (stMin - 0xf0) * 100U;
            else separationUs_ = 127000;
            blockSize_ = blocksTx_ = frame.data[1];
            waits_ = 0;
            awaitFlow_ = false;
            txEarliest_ = now + separationUs_;
            txDeadline_ = now + transportTimeout;
        } else clearTx();
        return false;
    }
    if (kind == 1) {
        if (frame.dlc != 8) return false;
        clearRx();
        const unsigned total = (pci << 8) | frame.data[1];
        if (total <= 7) return false;
        if (total > rx_.bytes.size()) {
            flowReply_ = 2;
            rxDeadline_ = now + transportTimeout;
            return false;
        }
        rx_.size = total;
        offsetRx_ = 6;
        blocksRx_ = receiveBlockSize;
        std::copy_n(frame.data + 2, 6, rx_.bytes.begin());
        flowReply_ = 0;
        rxDeadline_ = now + transportTimeout;
        return false;
    }
    if (kind != 2 || !rx_.size || flowReply_ != idle) return false;
    const unsigned count = std::min<unsigned>(7, rx_.size - offsetRx_);
    if (pci != sequenceRx_ || frame.dlc < 1 + count) {
        clearRx();
        return false;
    }
    std::copy_n(frame.data + 1, count, rx_.bytes.begin() + offsetRx_);
    offsetRx_ += count;
    sequenceRx_ = (sequenceRx_ + 1) & 0x0f;
    if (offsetRx_ == rx_.size) {
        received = rx_;
        clearRx();
        return true;
    }
    if (--blocksRx_ == 0) {
        blocksRx_ = receiveBlockSize;
        flowReply_ = 0;
    }
    rxDeadline_ = now + transportTimeout;
    return false;
}

bool IsoTp::reply(const DiagnosticPdu& payload, uint64_t now) {
    if (busy() || !payload.size || payload.size > payload.bytes.size()) return false;
    tx_ = payload;
    txDeadline_ = now + transportTimeout;
    return true;
}

bool IsoTp::nextFrame(uint8_t channel, IsoTpPadding padding, uint64_t now, Frame& frame) const {
    if (inFlight_ != idle) return false;
    if (flowReply_ == idle && (!busy() || awaitFlow_ || now < txEarliest_)) return false;
    frame = {};
    frame.channel = channel;
    frame.id = address_.response;
    frame.transmit = true;
    std::fill_n(frame.data, 8, padding.byte);
    if (flowReply_ != idle) {
        frame.data[0] = 0x30 | flowReply_;
        frame.data[1] = flowReply_ == 0 ? receiveBlockSize : 0;
        frame.data[2] = flowReply_ == 0 ? receiveStMin : 0;
        frame.dlc = 3;
    } else if (tx_.size <= 7) {
        frame.data[0] = tx_.size;
        std::copy_n(tx_.bytes.begin(), tx_.size, frame.data + 1);
        frame.dlc = tx_.size + 1;
    } else if (offsetTx_ == 0) {
        frame.data[0] = 0x10;
        frame.data[1] = tx_.size;
        std::copy_n(tx_.bytes.begin(), 6, frame.data + 2);
        frame.dlc = 8;
    } else {
        const unsigned count = std::min<unsigned>(7, tx_.size - offsetTx_);
        frame.data[0] = 0x20 | sequenceTx_;
        std::copy_n(tx_.bytes.begin() + offsetTx_, count, frame.data + 1);
        frame.dlc = count + 1;
    }
    if (padding.enabled) frame.dlc = 8;
    return true;
}

void IsoTp::confirmed(bool sent, uint64_t now) {
    const auto kind = inFlight_;
    inFlight_ = idle;
    if (kind == 3) {
        if (!sent || flowReply_ != 0) clearRx();
        else {
            flowReply_ = idle;
            // The 1 ms separation applies between consecutive frames.
            rxDeadline_ = now + transportTimeout;
        }
        return;
    }
    if (kind == idle) return;
    if (!sent || kind == 0) {
        clearTx();
        return;
    }
    if (kind == 1) {
        offsetTx_ = 6;
        awaitFlow_ = true;
    } else {
        offsetTx_ += std::min<unsigned>(7, tx_.size - offsetTx_);
        if (offsetTx_ == tx_.size) {
            clearTx();
            return;
        }
        sequenceTx_ = (sequenceTx_ + 1) & 0x0f;
        if (blockSize_ && --blocksTx_ == 0) awaitFlow_ = true;
        txEarliest_ = now + separationUs_;
    }
    txDeadline_ = now + transportTimeout;
}
}
