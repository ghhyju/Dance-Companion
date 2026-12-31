#pragma once
#include <juce_core/juce_core.h>
#include <atomic>

class SystemAudio final : private juce::Thread {
public:
    struct Reading { double bpm = 0, seconds = 0; float confidence = 0, level = 0; bool locked = false, running = false; juce::String message; };
    SystemAudio();
    ~SystemAudio() override;
    void setEnabled(bool);
    Reading reading() const;
private:
    void run() override;
    void capture();
    void message(const juce::String&);
    std::atomic<bool> enabled{false}, running{false}, locked{false};
    std::atomic<double> bpm{0}, seconds{0};
    std::atomic<float> confidence{0}, level{0};
    mutable juce::CriticalSection textLock;
    juce::String text = "PC audio off";
};
