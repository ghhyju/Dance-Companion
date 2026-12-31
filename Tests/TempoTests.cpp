#include "TempoEstimator.h"
#include <iostream>
#include <stdexcept>

void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void feedBeat(dance::TempoEstimator& detector, double tempo, double rate, double seconds, bool musicBed = false) {
    const int samples = static_cast<int>(rate * seconds);
    for (int i = 0; i < samples; ++i) {
        const double t = i / rate, within = std::fmod(t, 60 / tempo);
        const double kick = within < .09 ? .6 * std::exp(-within * 45) * std::sin(6.283185307179586 * 90 * within) : 0;
        const double offbeat = std::fmod(t + 30 / tempo, 60 / tempo);
        const double hat = musicBed && offbeat < .025 ? .025 * std::exp(-offbeat * 150) * std::sin(6.283185307179586 * 5000 * offbeat) : 0;
        const double bed = musicBed ? .015 * std::sin(6.283185307179586 * 220 * t) : 0;
        detector.push(static_cast<float>(kick + hat + bed));
    }
}
int main() {
    try {
        for (double tempo : {75.0, 90.0, 120.0, 150.0, 174.0}) {
            dance::TempoEstimator detector; detector.reset(48000); feedBeat(detector, tempo, 48000, 12);
            std::cout << tempo << " BPM => " << detector.tempo() << " confidence " << detector.certainty() << '\n';
            check(detector.hasTempo() && std::abs(detector.tempo() - tempo) < 2, "regular rhythm tempo accuracy");
        }
        dance::TempoEstimator detector; detector.reset(44100); feedBeat(detector, 128, 44100, 12);
        check(detector.hasTempo() && std::abs(detector.tempo() - 128) < 2, "44.1k tempo accuracy");
        for (int i = 0; i < 44100 * 3; ++i) detector.push(0);
        check(!detector.hasTempo(), "silence clears tempo lock");
        feedBeat(detector, 150, 44100, 12, true);
        check(detector.hasTempo() && std::abs(detector.tempo() - 150) < 2, "new rhythm with offbeat hats and sustained tone");
        detector.reset(48000);
        for (int i = 0; i < 48000 * 8; ++i) detector.push(static_cast<float>(.1 * std::sin(i * 6.283185307179586 * 440 / 48000)));
        check(!detector.hasTempo(), "steady tone has no tempo lock");
        detector.reset(48000);
        for (int i = 0; i < 48000 * 8; ++i) detector.push(0);
        check(!detector.hasTempo(), "silence has no tempo lock");
        detector.reset(48000);
        uint32_t random = 19;
        for (int i = 0; i < 48000 * 12; ++i) {
            random = random * 1664525u + 1013904223u;
            detector.push((static_cast<float>(random >> 8) / 16777216.0f - .5f) * .1f);
        }
        check(!detector.hasTempo(), "aperiodic noise has no tempo lock");
        std::cout << "Tempo and silence checks passed\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
