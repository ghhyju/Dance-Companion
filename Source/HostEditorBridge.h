#pragma once
#include <juce_audio_processors_headless/juce_audio_processors_headless.h>

class HostEditorBridge final : public juce::VST3ClientExtensions {
public:
    ~HostEditorBridge() override;
    void setIComponentHandler(Steinberg::FUnknown*) override;
    bool requestEditor();
private:
    juce::CriticalSection lock;
    Steinberg::FUnknown* handler = nullptr;
};
