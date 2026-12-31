#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "DanceCore.h"
#include "SystemAudio.h"
#include "SpriteRendering.h"
#include "HostEditorBridge.h"
#include "MidiActions.h"
#include "HostWindowState.h"
#include "SpriteImport.h"

class DancerWindow;
class SettingsWindow;
class DanceProcessor final : public juce::AudioProcessor, private juce::Timer {
public:
    DanceProcessor();
    ~DanceProcessor() override;
    juce::AudioProcessorValueTreeState state;
    static juce::AudioProcessorValueTreeState::ParameterLayout layout(bool isStandalone = false);
    const juce::String getName() const override { return "Dance Companion"; }
    void prepareToPlay(double rate, int) override { sampleRate = rate; }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& b) const override { return b.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    juce::VST3ClientExtensions* getVST3ClientExtensions() override { return &hostEditor; }
    void showSettings();
    void observeHostEditor(void* handle) { if (!standalone()) hostWindow.observeEditor(handle); }
    bool characterAllowedByHost() const { return standalone() || get("onDesktop") > .5f || !hostWindow.isMinimised(); }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    void set(const juce::String& id, float value);
    float get(const juce::String& id) const { return state.getRawParameterValue(id)->load(); }
    bool standalone() const { return wrapperType == wrapperType_Standalone; }
    void importSheet(const juce::File&);
    void resetCharacter();
    void drawCharacter(juce::Graphics&, juce::Rectangle<float>, bool reflected);
    juce::Rectangle<float> characterContentBounds(juce::Rectangle<float>, bool reflected) const;
    juce::StringArray moves() const;
    juce::String status() const { return clockText.isEmpty() ? statusText : clockText + " / " + statusText; }
    SystemAudio::Reading audioReading() const { return systemAudio.reading(); }
    void centreCharacter();
    // Message-thread interaction state; never saved as a DAW parameter.
    void setCharacterHeld(bool);
    bool isCharacterHeld() const { return characterHeld; }
    double displayBpm = 120, displayPhase = 0;
    bool displayPlaying = false, displayMirror = false, displayVisible = true;
    int displayRow = 0, displayNextRow = 0;
private:
    void timerCallback() override;
    bool loadSheet(const juce::File&);
    std::unique_ptr<DancerWindow> dancer;
    std::unique_ptr<SettingsWindow> settingsWindow;
    juce::Component::SafePointer<juce::AudioProcessorEditor> settingsEditor;
    HostEditorBridge hostEditor;
    HostWindowState hostWindow;
    std::shared_ptr<const dance::SpriteAsset> spriteAsset;
    juce::Image sheet;
    juce::StringArray rowNames;
    juce::Array<juce::Rectangle<int>> rowInkBounds;
    juce::Array<int> playableRows;
    int waitingSelection = 0, heldRow = -1;
    bool heldAnimation() const { return characterHeld && (!sheet.isValid() || heldRow >= 0); }
    juce::String loadedPath, statusText = "Ready", clockText;
    SystemAudio systemAudio;
    bool startupDefaultsApplied = false;
    dance::Motion motion;
    dance::SpriteFrameCache spriteFrames;
    bool characterHeld = false;
    double heldBeats = 0, idleBeats = 0;
    std::atomic<double> hostBeats{0}, hostBpm{120}, hostWall{0};
    std::atomic<bool> hostPlaying{false}, hostPosition{false};
    dance::MidiActions midiActions;
    std::atomic<int> playableCount{4};
    double sampleRate = 44100, fallbackBeats = 0, localBeats = 0, lastTick = 0;
    juce::DatagramSocket sender{false};
    std::unique_ptr<juce::DatagramSocket> receiver;
    int boundChannel = -1;
    uint64_t instanceId = static_cast<uint64_t>(juce::Random::getSystemRandom().nextInt64()), remoteId = 0;
    double remoteWall = 0;
    dance::Packet remote;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DanceProcessor)
};
