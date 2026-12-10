#include "DbcVectors.h"
#include "can/MessageScheduler.h"
#include "diagnostics/Obd2.h"
#include <array>
#include <cassert>
#include <cstring>
#include <iostream>
#include <vector>

using namespace vl;

static void testDbc() {
    const auto state = vectors::sample();
    for (const auto& test : vectors::cases) {
        const auto& message = generic::messages[test.index];
        const auto frame = encode(message, state, test.sequence);
        assert(frame.id == message.id && frame.extended == message.extended);
        assert(frame.channel == message.channel && frame.transmit && frame.dlc == 8);
        assert(std::memcmp(test.bytes, frame.data, 8) == 0);
    }
    const auto engine = encode(generic::messages[0], state, 0);
    assert(engine.id == 0x100 && engine.data[0] == 0xe0 && engine.data[1] == 0x2e);
    const auto extended = encode(generic::messages[8], state, 1);
    assert(extended.extended && extended.id > 0x7ff && extended.channel == 2);
    std::cout << "DBC: " << std::size(vectors::cases)
              << " cantools vectors, both endian formats, signed values, mux, counter and sum8\n";
}

static void testObd() {
    auto state = vectors::sample();
    struct PidCase { uint8_t id; uint8_t length; std::array<uint8_t, 4> data; };
    const PidCase pids[] = {
        {0x00, 4, {0x98, 0x18, 0x80, 0x01}},
        {0x01, 4, {0x00, 0x00, 0x00, 0x00}},
        {0x04, 1, {51}},
        {0x05, 1, {130}},
        {0x0c, 2, {0x2e, 0xe0}},
        {0x0d, 1, {100}},
        {0x11, 1, {64}},
        {0x20, 4, {0x00, 0x02, 0x00, 0x01}},
        {0x2f, 1, {128}},
        {0x40, 4, {0x40, 0x80, 0x00, 0x10}},
        {0x42, 2, {0x37, 0x2d}},
        {0x49, 1, {107}},
        {0x5c, 1, {125}}
    };
    for (const auto& test : pids) {
        uint8_t bytes[4]{};
        assert(encodeObdPid(test.id, state, bytes, PidSet::Current) == test.length);
        assert(std::memcmp(test.data.data(), bytes, sizeof(bytes)) == 0);
    }
    uint8_t bytes[4]{};
    state.mil = true;
    assert(encodeObdPid(1, state, bytes, PidSet::Current) == 4 && bytes[0] == 0x80);
    state.rpm = 6900;
    assert(encodeObdPid(0x0c, state, bytes, PidSet::Current) == 2);
    const auto engine = encode(generic::messages[0], state, 0);
    assert(engine.data[0] == bytes[1] && engine.data[1] == bytes[0]);
    assert(encodeObdPid(0x99, state, bytes, PidSet::Current) == 0);
    assert(encodeObdPid(0x0c, state, bytes, PidSet::Transmission) == 0);
    assert(encodeObdPid(1, state, bytes, PidSet::Freeze) == 0);
    std::cout << "OBD-II: all Mode 01 encodings, ECU-specific bitmaps and RPM parity\n";
}

static void testScheduler() {
    const uint64_t origin = (1ULL << 32) - 2000;
    MessageScheduler schedule;
    VehicleState state;
    std::vector<Frame> batch;
    const auto send = [&](const Frame& frame) { batch.push_back(frame); return true; };
    schedule.start(origin);
    size_t channelTraffic[2]{};
    for (uint64_t elapsed = 0; elapsed < 1000000; elapsed += 1000) {
        batch.clear();
        schedule.run(origin + elapsed, state, send);
        bool used[2]{};
        for (const auto& frame : batch) {
            const auto& messages = generic::messages;
            bool found = false;
            for (const auto& message : messages) {
                if (message.id != frame.id || message.channel != frame.channel) continue;
                assert(elapsed % (message.periodMs * 1000) == message.phaseMs * 1000ULL);
                found = true;
            }
            assert(found && !used[frame.channel - 1]);
            used[frame.channel - 1] = true;
            ++channelTraffic[frame.channel - 1];
        }
    }
    assert(channelTraffic[0] == 276 && channelTraffic[1] == 24);
    assert(schedule.missed(0) == 0 && schedule.missed(1) == 0);
    batch.clear();
    schedule.run(origin + 5000000, state, send);
    assert(batch.size() <= std::size(generic::messages) && schedule.missed(0) > 0 && schedule.missed(1) > 0);
    batch.clear();
    schedule.run(origin + 5000000, state, send);
    assert(batch.empty());

    schedule.start(origin);
    schedule.run(origin, state, [](const Frame&) { return false; });
    schedule.run(origin + 10000, state, send);
    assert(batch.front().id == 0x100 && batch.front().data[6] == 0);
    std::cout << "Scheduler: periods, phase offsets, independent channels, missed deadlines and no catch-up bursts\n";
}

static void testFilters() {
    AcceptanceFilter filter{0x300, 0x700, AcceptanceFilter::Standard};
    Frame frame{};
    frame.id = 0x345;
    assert(filter.matches(frame));
    frame.extended = true;
    assert(!filter.matches(frame));
    frame.extended = false;
    frame.id = 0x445;
    assert(!filter.matches(frame));
    for (auto rate : bitrates) assert(supportedBitrate(rate));
    assert(!supportedBitrate(0) && !supportedBitrate(123456));
    std::cout << "CAN types: acceptance mask, format selection and rate validation\n";
}

int main() {
    testDbc();
    testObd();
    testScheduler();
    testFilters();
}
