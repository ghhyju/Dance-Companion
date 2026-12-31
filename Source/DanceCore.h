#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace dance {
inline double phase(double beats, double speed) {
    const auto cycles = beats * speed / 4.0;
    return cycles - std::floor(cycles);
}
struct Frame { int first = 0, second = 1; float mix = 0; };
inline Frame frame(double p, float blend) {
    p -= std::floor(p);
    const auto x = p * 8.0;
    const int i = static_cast<int>(x);
    const auto amount = std::clamp(blend, 0.0f, 1.0f);
    const float t = static_cast<float>(x - i);
    return {i % 8, (i + 1) % 8, amount > 0 && t > 1 - amount ? (t - (1 - amount)) / amount : 0};
}
class Motion {
public:
    int row = 0, nextRow = 0;
    void reset() { lastCycle = 0; initial = true; row = nextRow = 0; lastRequested = -1; }
    void update(double beats, double speed, int requested, int playableRows, bool sync, bool playing, int waiting = 0) {
        playableRows = std::max(1, playableRows);
        const double cycle = std::floor(beats * speed / 4.0);
        const bool boundary = initial || cycle != lastCycle;
        if (!playing) {
            if (waiting >= 0) row = waiting;
            else if (requested > 0) row = requested - 1;
            row = std::clamp(row, 0, playableRows - 1);
            nextRow = row;
        }
        else {
            const int target = requested > 0 ? std::clamp(requested - 1, 0, playableRows - 1) : -1;
            if (initial) row = target >= 0 ? target : choose(playableRows, waiting);
            else if (target >= 0 && (!sync || boundary)) row = target;
            else if (target < 0 && boundary) row = std::clamp(nextRow, 0, playableRows - 1);
            if (target >= 0) nextRow = target;
            else if (boundary || lastRequested != 0) nextRow = choose(playableRows, waiting);
        }
        row = std::clamp(row, 0, playableRows - 1);
        lastCycle = cycle;
        initial = !playing;
        lastRequested = requested;
    }
private:
    double lastCycle = 0;
    bool initial = true;
    uint32_t random = 0x44504331;
    int lastRequested = -1;
    int choose(int count, int waiting) {
        random = random * 1664525u + 1013904223u;
        const bool skip = waiting >= 0 && waiting < count && count > 1;
        int choice = static_cast<int>(random % static_cast<unsigned>(count - (skip ? 1 : 0)));
        if (skip && choice >= waiting) ++choice;
        return choice;
    }
};
struct Note { int move = -1; bool mirror = false; int visible = -1; };
inline Note decodeNote(int note, int playableRows) {
    if (note == 53) return {-1, false, 0};
    if (note == 54) return {-1, false, 1};
    if (note >= 59 && note <= 59 + playableRows) return {note - 59, false, -1};
    if (note <= 48 && note >= 48 - playableRows) return {48 - note, true, -1};
    return {};
}
// Same-machine protocol, fixed size, versioned and range checked before use.
struct Packet {
    uint32_t magic = 0x44435031;
    uint32_t version = 1;
    uint64_t instance = 0;
    double beats = 0, bpm = 120, speed = 1;
    int32_t move = 0;
    uint32_t flags = 0;
};
static_assert(sizeof(Packet) == 48);
inline bool valid(const Packet& p) {
    return p.magic == 0x44435031 && p.version == 1 && std::isfinite(p.beats)
        && std::abs(p.beats) < 1.0e9 && std::isfinite(p.bpm) && p.bpm >= 20 && p.bpm <= 400
        && std::isfinite(p.speed) && p.speed >= .25 && p.speed <= 4
        && p.move >= 0 && p.move <= 256 && (p.flags & ~15u) == 0;
}
}
