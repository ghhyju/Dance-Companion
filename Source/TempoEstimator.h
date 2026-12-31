#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace dance {
// Streaming onset-envelope autocorrelation, 100 envelope samples per second.
// Tempo only: this is not a beat-phase or downbeat detector.
class TempoEstimator {
public:
    void reset(double rate) {
        sampleRate = rate; hop = std::max(1, static_cast<int>(std::round(rate / 100)));
        envelopeRate = rate / hop;
        lowCoefficient = 1 - std::exp(-6.283185307179586 * 180 / rate);
        midCoefficient = 1 - std::exp(-6.283185307179586 * 2200 / rate);
        low = mid = fullEnergy = 0; energy = {}; previous = {}; count = written = sinceAnalysis = 0;
        history.fill(0); level = 0; bpm = confidence = 0; quiet = 0; age = 0; locked = false;
    }
    void push(float sample) {
        const double x = std::isfinite(sample) ? std::clamp<double>(sample, -4, 4) : 0;
        low += lowCoefficient * (x - low); mid += midCoefficient * (x - mid);
        const double middle = mid - low, high = x - mid;
        energy[0] += low * low; energy[1] += middle * middle; energy[2] += high * high;
        fullEnergy += x * x;
        if (++count < hop) return;
        const double rms = std::sqrt(fullEnergy / hop); fullEnergy = 0;
        level = static_cast<float>(rms); age += 1 / envelopeRate;
        quiet = rms < .001 ? quiet + 1 / envelopeRate : 0;
        float onset = 0;
        for (int band = 0; band < 3; ++band) {
            const auto value = std::log1p(100 * std::sqrt(energy[band] / hop));
            onset += static_cast<float>(std::max(0.0, value - previous[band]));
            previous[band] = value; energy[band] = 0;
        }
        history[written % history.size()] = rms >= .001 ? onset : 0;
        ++written; count = 0;
        if (quiet > 1.5) { locked = false; confidence = 0; bpm = 0; written = 0; history.fill(0); }
        if (++sinceAnalysis >= 50) { sinceAnalysis = 0; analyse(); }
    }
    double tempo() const { return bpm; }
    float certainty() const { return confidence; }
    float rms() const { return level; }
    bool hasTempo() const { return locked && quiet < 1.5; }
    double seconds() const { return age; }
private:
    void analyse() {
        const int n = std::min(static_cast<int>(history.size()), written);
        if (n < 450 || quiet > 1.5) return;
        std::vector<double> values(static_cast<size_t>(n));
        double mean = 0, peak = 0;
        for (int i = 0; i < n; ++i) { const double v = history[(written - n + i) % history.size()]; values[i] = v; mean += v; peak = std::max(peak, v); }
        mean /= n;
        if (peak < .02 || mean < .0005) return;
        for (auto& v : values) v = std::max(0.0, v - mean * .5);
        // Spread an onset across 50 ms so a non-integer beat period is not
        // unfairly scored below its integer-aligned half-tempo harmonic.
        const auto original = values;
        for (int i = 2; i < n - 2; ++i)
            values[i] = (original[i-2] + 2*original[i-1] + 3*original[i] + 2*original[i+1] + original[i+2]) / 9;
        double smoothedMean = 0;
        for (auto v : values) smoothedMean += v;
        smoothedMean /= n;
        for (auto& v : values) v -= smoothedMean;
        const int minLag = static_cast<int>(envelopeRate * 60 / 200);
        const int maxLag = static_cast<int>(envelopeRate * 60 / 60);
        auto correlate = [&](int lag) {
            if (lag <= 0 || lag >= n / 2) return 0.0;
            double cross = 0, aa = 0, bb = 0;
            for (int i = lag; i < n; ++i) { const auto a = values[i], b = values[i-lag]; cross += a*b; aa += a*a; bb += b*b; }
            return aa * bb > 1e-12 ? cross / std::sqrt(aa * bb) : 0.0;
        };
        double best = 0, bestCorrelation = 0; int bestLag = 0;
        for (int lag = minLag; lag <= maxLag; ++lag) {
            const double correlation = correlate(lag);
            // Penalise half-tempo solutions when an equally strong shorter period exists.
            const double score = correlation + .15 * correlate(lag * 2) - .2 * correlate(lag / 2);
            if (score > best) { best = score; bestLag = lag; bestCorrelation = correlation; }
        }
        if (bestLag == 0 || bestCorrelation < .32) { confidence *= .8f; if (confidence < .2f) locked = false; return; }
        const double left = correlate(bestLag - 1), right = correlate(bestLag + 1);
        const double denominator = left - 2 * bestCorrelation + right;
        const double delta = std::abs(denominator) > 1e-6 ? std::clamp(.5 * (left - right) / denominator, -.5, .5) : 0;
        const double candidate = std::clamp(envelopeRate * 60 / (bestLag + delta), 60.0, 200.0);
        bpm = locked && std::abs(candidate - bpm) < 4 ? bpm * .7 + candidate * .3 : candidate;
        confidence = static_cast<float>(std::clamp(bestCorrelation, 0.0, 1.0)); locked = true;
    }
    std::array<float, 1400> history{};
    std::array<double, 3> energy{}, previous{};
    double sampleRate = 48000, envelopeRate = 100, lowCoefficient = .02, midCoefficient = .2;
    double low = 0, mid = 0, fullEnergy = 0, bpm = 0, quiet = 0, age = 0;
    int hop = 480, count = 0, written = 0, sinceAnalysis = 0;
    float level = 0, confidence = 0;
    bool locked = false;
};
}
