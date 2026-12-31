#include "DanceCore.h"
#include "MidiActions.h"
#include <vector>
#include <iostream>
#include <limits>
#include <stdexcept>
void check(bool value, const char* name) { if (!value) throw std::runtime_error(name); }
int main() {
    try {
        check(dance::phase(-1, 1) == .75, "negative preroll wraps");
        check(dance::phase(4, 1) == 0, "one cycle is four quarter notes");
        auto f = dance::frame(.99, .5f);
        check(f.first == 7 && f.second == 0 && f.mix > .8f, "last frame blends to first");
        check(dance::frame(.99, 0).mix == 0, "zero blend has no division");
        dance::Motion m;
        m.update(0, 1, 2, 9, true, true);
        check(m.row == 1, "initial selection");
        m.update(1, 1, 4, 9, true, true);
        check(m.row == 1, "sync queues midcycle change");
        check(m.nextRow == 3, "queued row is available for last-frame blending");
        m.update(4, 1, 4, 9, true, true);
        check(m.row == 3, "sync commits on boundary");
        m.reset(); m.update(0, 1, 0, 9, true, true);
        const auto queuedFreestyle = m.nextRow;
        m.update(3.99, 1, 0, 9, true, true);
        check(m.nextRow == queuedFreestyle, "Freestyle preview remains stable during cycle");
        m.update(4, 1, 0, 9, true, true);
        check(m.row == queuedFreestyle, "Freestyle boundary uses exactly the previewed next row");
        m.update(4.2, 1, 9, 1, false, true);
        check(m.row == 0, "new smaller sheet clamps selection");
        bool seen[2]{};
        for (int i = 0; i < 32; ++i) {
            m.update(i * 4, 1, 0, 2, true, true, -1);
            seen[m.row] = true;
        }
        check(seen[0] && seen[1], "Freestyle includes both ordinary rows without Waiting");
        for (int i = 0; i < 16; ++i) {
            m.update(i * 4, 1, 0, 3, true, true, 1);
            check(m.row != 1, "Freestyle skips Waiting at any position");
        }
        check(dance::decodeNote(61, 9).move == 2, "note selects stepping");
        check(dance::decodeNote(46, 9).mirror, "mirrored note");
        check(dance::decodeNote(53, 9).visible == 0, "hide note");
        dance::MidiActions events;
        std::vector<int> order;
        events.push(dance::decodeNote(53, 4));
        events.push(dance::decodeNote(46, 4));
        events.push(dance::decodeNote(54, 4));
        events.drain([&](dance::Note n) { order.push_back(n.move >= 0 ? (n.mirror ? -n.move : n.move) : 100 + n.visible); });
        check(order == std::vector<int>({100, -2, 101}), "MIDI queue preserves mixed control order");
        events.drain([&](dance::Note) { throw std::runtime_error("MIDI actions replayed"); });
        for (int i = 0; i < 6000; ++i) events.push({i % 4, (i % 2) != 0, -1});
        events.push({-1, false, 0});
        events.push({2, true, -1});
        int lastMove = -1, lastVisible = -1; bool lastMirror = false;
        events.drain([&](dance::Note n) {
            if (n.move >= 0) { lastMove = n.move; lastMirror = n.mirror; }
            if (n.visible >= 0) lastVisible = n.visible;
        });
        check(lastMove == 2 && lastMirror && lastVisible == 0, "MIDI overload preserves final move mirror and visibility");
        events.push({1, false, 1});
        events.drain([&](dance::Note n) { if (n.move >= 0) lastMove = n.move; if (n.visible >= 0) lastVisible = n.visible; });
        check(lastMove == 1 && lastVisible == 1, "MIDI queue recovers after overflow and wraps");
        dance::Packet p;
        check(dance::valid(p), "default packet");
        p.beats = std::numeric_limits<double>::quiet_NaN();
        check(!dance::valid(p), "reject network NaN");
        p = {}; p.flags = 0x100;
        check(!dance::valid(p), "reject unknown protocol flags");
        std::cout << "Timing, transition, note mapping, and packet checks passed\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
