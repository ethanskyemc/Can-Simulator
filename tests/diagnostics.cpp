#include "diagnostics/Diagnostics.h"
#include "can/GenericProfile.h"
#include <algorithm>
#include <cassert>
#include <cstring>
#include <initializer_list>
#include <iostream>
#include <string>

using namespace vl;

static Frame incoming(uint32_t id, std::initializer_list<uint8_t> bytes) {
    Frame frame;
    frame.channel = 1;
    frame.id = id;
    frame.dlc = bytes.size();
    std::copy(bytes.begin(), bytes.end(), frame.data);
    return frame;
}

static void expect(const Frame& frame, uint32_t id, std::initializer_list<uint8_t> bytes) {
    assert(frame.id == id && frame.dlc >= bytes.size() && frame.channel == 1 && frame.transmit);
    assert(std::equal(bytes.begin(), bytes.end(), frame.data));
}

static Frame next(Diagnostics& diagnostics, uint64_t now) {
    Frame frame;
    Ecu ecu{};
    assert(diagnostics.next(now, frame, ecu));
    diagnostics.submitted(ecu, frame);
    diagnostics.confirmed(ecu, frame, true, now);
    return frame;
}

static void noReply(Diagnostics& diagnostics, uint64_t now) {
    Frame frame;
    Ecu ecu{};
    assert(!diagnostics.next(now, frame, ecu));
}

static void testTransport() {
    IsoTp tp({0x7e0, 0x7e8});
    DiagnosticPdu request, reply;
    Frame wire;
    const IsoTpPadding noPad{false, 0};
    assert(tp.receive(incoming(0x7e0, {2, 1, 12}), false, 0, request));
    assert(request.size == 2 && request.bytes[1] == 12);
    assert(!tp.receive(incoming(0x7df, {3, 1, 12}), true, 0, request));

    reply.size = 20;
    for (unsigned i = 0; i < reply.size; ++i) reply.bytes[i] = i;
    assert(tp.reply(reply, 0));
    assert(tp.nextFrame(1, noPad, 0, wire));
    expect(wire, 0x7e8, {0x10, 20, 0, 1, 2, 3, 4, 5});
    tp.submitted(wire);
    assert(!tp.nextFrame(1, noPad, 0, wire));
    tp.confirmed(true, 500);
    assert(!tp.receive(incoming(0x7df, {0x30, 1, 5}), true, 1000, request));
    assert(!tp.nextFrame(1, noPad, 6000, wire));
    tp.receive(incoming(0x7e0, {0x31, 0, 0}), false, 8000, request);
    assert(!tp.nextFrame(1, noPad, 8000, wire));
    tp.receive(incoming(0x7e0, {0x30, 1, 5}), false, 9000, request);
    assert(!tp.nextFrame(1, noPad, 13999, wire));
    assert(tp.nextFrame(1, noPad, 14000, wire));
    expect(wire, 0x7e8, {0x21, 6, 7, 8, 9, 10, 11, 12});
    tp.submitted(wire);
    tp.confirmed(true, 14100);
    assert(!tp.nextFrame(1, noPad, 20000, wire));
    tp.receive(incoming(0x7e0, {0x30, 0, 0xf9}), false, 22000, request);
    assert(!tp.nextFrame(1, noPad, 22899, wire));
    assert(tp.nextFrame(1, noPad, 22900, wire));
    expect(wire, 0x7e8, {0x22, 13, 14, 15, 16, 17, 18, 19});
    tp.submitted(wire);
    tp.confirmed(true, 23000);
    assert(!tp.busy());

    uint64_t now = 25000;
    auto first = incoming(0x7e0, {0x10, 37, 0, 1, 2, 3, 4, 5});
    assert(!tp.receive(first, false, now, request));
    assert(tp.nextFrame(1, noPad, now, wire) && wire.dlc == 3);
    expect(wire, 0x7e8, {0x30, 4, 1});
    tp.submitted(wire);
    tp.confirmed(true, ++now);
    now += 1000;
    assert(!tp.receive(incoming(0x7e0, {0x22, 6, 7, 8, 9, 10, 11, 12}), false, now, request));
    assert(!tp.receive(incoming(0x7e0, {0x21, 6, 7, 8, 9, 10, 11, 12}), false, now, request));
    assert(!tp.receive(first, false, now, request));
    assert(tp.nextFrame(1, noPad, now, wire));
    tp.submitted(wire);
    tp.confirmed(true, ++now);
    for (unsigned seq = 1; seq <= 4; ++seq) {
        Frame cf = incoming(0x7e0, {0, 0, 0, 0, 0, 0, 0, 0});
        cf.data[0] = 0x20 | seq;
        for (unsigned i = 1; i < 8; ++i) cf.data[i] = 5 + (seq - 1) * 7 + i;
        now += 1000;
        assert(!tp.receive(cf, false, now, request));
    }
    assert(tp.nextFrame(1, noPad, now, wire));
    expect(wire, 0x7e8, {0x30, 4, 1});
    tp.submitted(wire);
    tp.confirmed(true, ++now);
    assert(tp.receive(incoming(0x7e0, {0x25, 34, 35, 36}), false, now + 1000, request));
    assert(request.size == 37);
    for (unsigned i = 0; i < request.size; ++i) assert(request.bytes[i] == i);

    now += 3000;
    tp.receive(incoming(0x7e0, {0x10, 65, 0, 0, 0, 0, 0, 0}), false, now, request);
    assert(tp.nextFrame(1, noPad, now, wire));
    expect(wire, 0x7e8, {0x32, 0, 0});
    tp.submitted(wire);
    tp.confirmed(true, ++now);
    assert(tp.reply(reply, now));
    assert(tp.nextFrame(1, noPad, now, wire));
    tp.submitted(wire);
    tp.confirmed(true, ++now);
    tp.tick(now + 1000000);
    assert(!tp.busy());
    assert(tp.reply(reply, now));
    assert(tp.nextFrame(1, noPad, now, wire));
    tp.submitted(wire);
    tp.confirmed(false, ++now);
    assert(!tp.busy());
    std::cout << "ISO-TP: SF/FF/CF/FC, block pacing, WAIT, sequence rejection, timeout, overflow, TX failure\n";
}

static void testDiagnostics() {
    Diagnostics diagnostics;
    VehicleState state;
    state.rpm = 3000;
    state.coolant_c = 90;
    uint64_t now = 10000;
    const auto query = [&](uint32_t id, std::initializer_list<uint8_t> data) {
        now += 10000;
        diagnostics.ingest(incoming(id, data), state, now);
    };
    query(0x7df, {2, 1, 12});
    expect(next(diagnostics, now), 0x7e8, {4, 0x41, 12, 0x2e, 0xe0});
    auto invalid = incoming(0x7e0, {2, 1, 12});
    invalid.channel = 2;
    diagnostics.ingest(invalid, state, now);
    invalid.channel = 1;
    invalid.extended = true;
    diagnostics.ingest(invalid, state, now);
    invalid.extended = false;
    invalid.remote = true;
    diagnostics.ingest(invalid, state, now);
    invalid.remote = false;
    invalid.fd = true;
    diagnostics.ingest(invalid, state, now);
    invalid.fd = false;
    invalid.dlc = 2;
    diagnostics.ingest(invalid, state, now);
    noReply(diagnostics, now);
    query(0x7e1, {2, 1, 13});
    expect(next(diagnostics, now), 0x7e9, {3, 0x41, 13, 0});
    query(0x7df, {2, 9, 2});
    auto first = next(diagnostics, now);
    expect(first, 0x7e8, {0x10, 20, 0x49, 2, 1, 'V', 'L', 'A'});
    query(0x7df, {0x30, 0, 0});
    noReply(diagnostics, now);
    query(0x7e1, {0x30, 0, 0});
    noReply(diagnostics, now);
    query(0x7e0, {0x30, 0, 0});
    auto second = next(diagnostics, now);
    auto third = next(diagnostics, now + 1000);
    assert(second.data[0] == 0x21 && third.data[0] == 0x22);
    std::string vin{first.data + 5, first.data + 8};
    vin.append(second.data + 1, second.data + 8);
    vin.append(third.data + 1, third.data + 8);
    assert(vin == generic::vin && validVin(vin.c_str()));
    assert(!validVin("VLAOENCH0S0000001"));
    noReply(diagnostics, now);

    uint16_t code;
    assert(parseDtc("U0101", code) && code == 0xc101);
    char text[6];
    formatDtc(code, text);
    assert(std::string(text) == "U0101");
    assert(!parseDtc("P0000", code) && !parseDtc("PZ300", code));
    const auto command = [&](DiagCommand cmd) { assert(diagnostics.command(cmd, state, ++now)); };
    command({DiagAction::Add, Ecu::ECM, 0x0300, Stored | Permanent});
    command({DiagAction::Add, Ecu::ECM, 0x0118, Pending});
    command({DiagAction::Readiness, Ecu::ECM, 0, readinessContinuous, readinessOther});
    state.rpm = 4500;
    query(0x7e0, {3, 2, 12, 0});
    expect(next(diagnostics, now), 0x7e8, {5, 0x42, 12, 0, 0x2e, 0xe0});
    query(0x7e0, {3, 2, 2, 0});
    expect(next(diagnostics, now), 0x7e8, {5, 0x42, 2, 0, 3, 0});
    query(0x7e0, {1, 3});
    expect(next(diagnostics, now), 0x7e8, {4, 0x43, 1, 3, 0});
    query(0x7e0, {1, 7});
    expect(next(diagnostics, now), 0x7e8, {4, 0x47, 1, 1, 0x18});
    query(0x7e0, {2, 1, 1});
    expect(next(diagnostics, now), 0x7e8, {6, 0x41, 1, 0x81, 7, 0x21, 0});
    query(0x7e0, {2, 6, 0});
    expect(next(diagnostics, now), 0x7e8, {6, 0x46, 0, 0, 0, 0, 1});
    query(0x7e0, {2, 6, 0x21});
    expect(next(diagnostics, now), 0x7e8, {0x10, 10, 0x46, 0x21, 0x80, 0x24, 0, 100});
    query(0x7e0, {0x30, 0, 0});
    expect(next(diagnostics, now), 0x7e8, {0x21, 0, 0, 0, 200});
    state.mil = true;
    query(0x7df, {1, 4});
    expect(next(diagnostics, now), 0x7e8, {1, 0x44});
    expect(next(diagnostics, now), 0x7e9, {1, 0x44});
    assert(!state.mil && !diagnostics.effective(state, now).mil);
    query(0x7e0, {2, 1, 1});
    expect(next(diagnostics, now), 0x7e8, {6, 0x41, 1, 0, 0x77, 0x21, 0x21});
    query(0x7e0, {1, 0x0a});
    expect(next(diagnostics, now), 0x7e8, {4, 0x4a, 1, 3, 0});
    query(0x7e0, {1, 3});
    expect(next(diagnostics, now), 0x7e8, {2, 0x43, 0});
    query(0x7e0, {1, 7});
    expect(next(diagnostics, now), 0x7e8, {2, 0x47, 0});
    query(0x7e0, {3, 2, 2, 0});
    expect(next(diagnostics, now), 0x7e8, {5, 0x42, 2, 0, 0, 0});
    query(0x7e0, {3, 2, 12, 0});
    noReply(diagnostics, now);

    command({DiagAction::Fault, Ecu::ECM, 0, 0, static_cast<uint8_t>(Fault::CoolantCircuit), true});
    assert(diagnostics.effective(state, now).coolant_c == -40 && state.coolant_c == 90);
    assert(diagnostics.status().ecus[0].freeze.vehicle.coolant_c == -40);
    query(0x7e0, {2, 1, 5});
    expect(next(diagnostics, now), 0x7e8, {3, 0x41, 5, 0});
    command({DiagAction::Fault, Ecu::ECM, 0, 0, static_cast<uint8_t>(Fault::FrozenEngine), true});
    state.rpm = 5000;
    Frame engine;
    engine.id = 0x100;
    engine.channel = 1;
    uint64_t release = now;
    assert(diagnostics.shapeEngine(engine, release, now));
    assert((engine.data[1] << 8 | engine.data[0]) == 18000);
    const auto checksum = engine.data[7];
    command({DiagAction::Fault, Ecu::ECM, 0, 0, static_cast<uint8_t>(Fault::BadChecksum), true});
    assert(diagnostics.shapeEngine(engine, release, now) && engine.data[7] == (checksum ^ 0xff));
    command({DiagAction::Link, Ecu::ECM, 0, static_cast<uint8_t>(LinkMode::Offline)});
    assert(!diagnostics.broadcastOnline(engine));
    query(0x7e0, {2, 1, 12});
    noReply(diagnostics, now);
    query(0x7e1, {2, 1, 13});
    expect(next(diagnostics, now), 0x7e9, {3, 0x41, 13, 0});
    command({DiagAction::Add, Ecu::TCM, 0x0700, Stored});
    command({DiagAction::Add, Ecu::TCM, 0x0701, Stored});
    command({DiagAction::Add, Ecu::TCM, 0x0702, Stored});
    query(0x7e1, {1, 3});
    expect(next(diagnostics, now), 0x7e9, {0x10, 8, 0x43, 3, 7, 0, 7, 1});
    query(0x7e1, {0x30, 0, 0});
    expect(next(diagnostics, now), 0x7e9, {0x21, 7, 2});
    query(0x7e1, {1, 4});
    expect(next(diagnostics, now), 0x7e9, {1, 0x44});
    assert(diagnostics.status().ecus[0].freeze.code == 0x0118);
    assert(!diagnostics.status().ecus[1].freeze.code);

    DiagCommand options{DiagAction::Options};
    std::memcpy(options.vin, "TEST0000000000001", sizeof(options.vin));
    options.padding = {true, 0xaa};
    command(options);
    command({DiagAction::Link, Ecu::ECM, 0, static_cast<uint8_t>(LinkMode::Online)});
    query(0x7e0, {2, 9, 2});
    expect(next(diagnostics, now), 0x7e8, {0x10, 20, 0x49, 2, 1, 'T', 'E', 'S'});
    diagnostics.resetTransport();
    query(0x7e0, {2, 1, 5});
    expect(next(diagnostics, now), 0x7e8, {3, 0x41, 5, 0, 0xaa, 0xaa, 0xaa, 0xaa});
    options.padding.enabled = false;
    command(options);
    query(0x7e0, {2, 1, 5});
    assert(next(diagnostics, now).dlc == 4);
    assert(diagnostics.log().count == diagnostics.log().entries.size());
    std::cout << "Diagnostics: VIN, eight services, ECM/TCM, freeze frame, readiness, Mode 04, faults and logs\n";
}

int main() {
    testTransport();
    testDiagnostics();
}
