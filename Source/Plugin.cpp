#include "Plugin.h"
#include "WindowPlacement.h"
#include "SpriteImport.h"
#include "ResettableSlider.h"
#include "CharacterText.h"
#include "CharacterMenu.h"
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

using namespace juce;
namespace {
constexpr auto ink = 0xffe9edf2;
constexpr auto muted = 0xff929dac;
constexpr auto accent = 0xffa6f2cc;
double nowSeconds() { return Time::getMillisecondCounterHiRes() / 1000.0; }
}

class DancerWindow final : public Component, public FileDragAndDropTarget {
public:
    explicit DancerWindow(DanceProcessor& p) : processor(p) {
        setName("Dance Companion character");
        setOpaque(false);
        setWantsKeyboardFocus(false);
        addToDesktop(ComponentPeer::windowIsTemporary | ComponentPeer::windowIgnoresKeyPresses);
        restorePosition();
        applyingBounds = false;
    }
    ~DancerWindow() override { endDrag(); }
    void centre() {
        if (const auto* display = Desktop::getInstance().getDisplays().getPrimaryDisplay()) {
            const auto area = display->userBounds.toNearestInt();
            applyBounds(dance::visibleWindowBounds(getBounds().withPosition(
                area.getRight() - getWidth() - 70, area.getBottom() - getHeight() - 40), screenAreas()));
        }
    }
    void scheduleGreeting() { greetingTicks = 20; }
    bool isInterestedInFileDrag(const StringArray& files) override {
        return !files.isEmpty() && processor.get("clickThrough") < .5f;
    }
    void filesDropped(const StringArray& files, int, int) override {
        if (!isInterestedInFileDrag(files)) return;
        greetingTicks = 0;
        showReaction(dance::fileReaction(files, Random::getSystemRandom().nextInt(3)));
    }
    void update(double elapsed) {
        if (dragging && !ModifierKeys::getCurrentModifiersRealtime().isLeftButtonDown()) endDrag();
        if (!dragging) restorePosition();
        setAlwaysOnTop(processor.get("top") > .5f);
        setVisible(processor.get("overlay") > .5f && processor.displayVisible && processor.characterAllowedByHost());
        const bool ignore = processor.get("clickThrough") > .5f;
        if (ignore || !isVisible()) endDrag();
        if (processor.isCharacterHeld() && (ignore || !isVisible()
            || !ModifierKeys::getCurrentModifiersRealtime().isLeftButtonDown())) processor.setCharacterHeld(false);
        const bool holding = dragging && processor.isCharacterHeld() && isVisible() && !ignore;
        if (holdBpm.update(nowSeconds(), holding, processor.get("showHeldBpm") > .5f)) {
            if (!heldBpmText) heldBpmText = std::make_unique<dance::CharacterText>(String(), getPosition());
            juce::Rectangle<int> area;
            if (const auto* display = Desktop::getInstance().getDisplays().getDisplayForRect(getBounds()))
                area = display->userBounds.toNearestInt();
            const auto visibleCharacter = processor.characterContentBounds(getLocalBounds().toFloat(), true)
                .translated(static_cast<float>(getX()), static_cast<float>(getY())).getSmallestIntegerContainer();
            heldBpmText->updateHeldBpm(processor.displayBpm, visibleCharacter, area, processor.get("top") > .5f);
        } else heldBpmText.reset();
        if (!isVisible()) reaction.reset();
        else if (holding) reaction.reset();
        else {
            if (greetingTicks > 0 && --greetingTicks == 0) showReaction("Ready to sing?");
            if (reaction) {
                reaction->update(elapsed, processor.get("top") > .5f);
                if (reaction->expired()) reaction.reset();
            }
        }
        setInterceptsMouseClicks(!ignore, !ignore);
       #if JUCE_WINDOWS
        if (auto* peer = getPeer()) {
            const auto handle = static_cast<HWND>(peer->getNativeHandle());
            const auto flags = GetWindowLongPtrW(handle, GWL_EXSTYLE);
            const auto updated = ignore ? flags | WS_EX_TRANSPARENT : flags & ~LONG_PTR(WS_EX_TRANSPARENT);
            if (updated != flags) SetWindowLongPtrW(handle, GWL_EXSTYLE, updated);
        }
       #endif
        repaint();
    }
    void paint(Graphics& g) override { processor.drawCharacter(g, getLocalBounds().toFloat(), true); }
    void mouseDown(const MouseEvent& e) override {
        if (e.mods.isPopupMenu()) {
            PopupMenu menu;
            const auto bpm = processor.displayBpm;
            menu.addSectionHeader("BPM: " + (std::isfinite(bpm) && bpm > 0 ? String(bpm, 1) : String("---")));
            menu.addSubMenu("Sync mode", dance::syncModeMenu(processor));
            menu.addSubMenu("MOVE", dance::moveMenu(processor));
            menu.addItem(dance::heldBpmMenuItem, "Show BPM on hold", true, processor.get("showHeldBpm") > .5f);
            menu.addSeparator();
            menu.addItem(3, "View settings");
            menu.addItem(1, "Hide character");
            if (processor.standalone()) {
                menu.addSeparator();
                menu.addItem(4, "System tray mode", true, processor.get("trayOnClose") > .5f);
                menu.addItem(2, "Quit Dance Companion");
            }
            menu.showMenuAsync(PopupMenu::Options().withTargetComponent(this), [safe = Component::SafePointer<DancerWindow>(this)](int choice) {
                if (!safe) return;
                if (dance::applyCharacterMenuChoice(safe->processor, choice)) return;
                if (choice == 1) safe->processor.set("overlay", 0);
                else if (choice == 3) safe->processor.showSettings();
                else if (choice == 4 && safe->processor.standalone())
                    safe->processor.set("trayOnClose", safe->processor.get("trayOnClose") > .5f ? 0.0f : 1.0f);
                else if (choice == 2 && safe->processor.standalone())
                    if (auto* app = JUCEApplicationBase::getInstance()) app->systemRequestedQuit();
            });
        } else if (e.mods.isLeftButtonDown()) {
            dragging = true;
            holdBpm.begin(nowSeconds());
            processor.setCharacterHeld(true);
            for (auto id : {"positionX", "positionY"}) processor.state.getParameter(id)->beginChangeGesture();
            dragger.startDraggingComponent(this, e);
        }
    }
    void mouseDrag(const MouseEvent& e) override { if (!e.mods.isPopupMenu()) dragger.dragComponent(this, e, nullptr); }
    void mouseUp(const MouseEvent&) override { endDrag(); restorePosition(); processor.setCharacterHeld(false); }
    void moved() override {
        if (!applyingBounds) {
            savePosition();
            processor.updateHostDisplay(AudioProcessor::ChangeDetails{}.withNonParameterStateChanged(true));
        }
    }
private:
    void showReaction(const String& message) {
        if (message.isEmpty() || !isVisible()) return;
        reaction = std::make_unique<dance::CharacterText>(message, getBounds().getTopLeft() + Point<int>(getWidth() / 2, 10));
        reaction->setAlwaysOnTop(processor.get("top") > .5f);
    }
    void endDrag() {
        heldBpmText.reset(); holdBpm.reset();
        if (!dragging) return;
        dragging = false;
        processor.setCharacterHeld(false);
        for (auto id : {"positionX", "positionY"}) processor.state.getParameter(id)->endChangeGesture();
    }
    Array<juce::Rectangle<int>> screenAreas() const {
        Array<juce::Rectangle<int>> areas;
        for (const auto& display : Desktop::getInstance().getDisplays().displays)
            areas.add(display.userBounds.toNearestInt());
        return areas;
    }
    void savePosition() {
        if (roundToInt(processor.get("positionX")) != getX()) processor.set("positionX", static_cast<float>(getX()));
        if (roundToInt(processor.get("positionY")) != getY()) processor.set("positionY", static_cast<float>(getY()));
        const String position = String(getX()) + " " + String(getY());
        if (processor.state.state.getProperty("characterPosition").toString() != position)
            processor.state.state.setProperty("characterPosition", position, nullptr);
    }
    void applyBounds(juce::Rectangle<int> bounds) {
        const ScopedValueSetter<bool> guard(applyingBounds, true);
        if (getBounds() != bounds) setBounds(bounds);
        savePosition();
        lastPosition = processor.state.state.getProperty("characterPosition").toString();
        lastWidth = bounds.getWidth();
        lastAreas = screenAreas();
    }
    void restorePosition() {
        const int width = roundToInt(240 * processor.get("scale"));
        auto position = processor.state.state.getProperty("characterPosition").toString();
        const auto x = roundToInt(processor.get("positionX")), y = roundToInt(processor.get("positionY"));
        // The extra endpoint means automatic initial placement for old/fresh states.
        // Reading atomics here keeps host automation off native windows/audio threads.
        if (x != 1000001 && y != 1000001) position = String(x) + " " + String(y);
        const auto areas = screenAreas();
        // Do not feed desktop/DPI coordinate rounding back into native bounds every frame.
        // Only state loads, size changes, monitor changes and drag release need placement.
        if (position == lastPosition && width == lastWidth && areas == lastAreas) return;
        juce::Rectangle<int> bounds(0, 0, width, roundToInt(width * 1.22));
        if (auto point = dance::savedPosition(position))
            bounds.setPosition(*point);
        else if (const auto* display = Desktop::getInstance().getDisplays().getPrimaryDisplay()) {
            const auto area = display->userBounds.toNearestInt();
            bounds.setPosition(area.getRight() - bounds.getWidth() - 70, area.getBottom() - bounds.getHeight() - 40);
        }
        applyBounds(dance::visibleWindowBounds(bounds, areas));
    }
    DanceProcessor& processor;
    ComponentDragger dragger;
    std::unique_ptr<dance::CharacterText> reaction;
    std::unique_ptr<dance::CharacterText> heldBpmText;
    dance::HoldBpmState holdBpm;
    int greetingTicks = 20;
    bool applyingBounds = true, dragging = false;
    String lastPosition;
    int lastWidth = -1;
    Array<juce::Rectangle<int>> lastAreas;
};

AudioProcessorValueTreeState::ParameterLayout DanceProcessor::layout(bool isStandalone) {
    AudioProcessorValueTreeState::ParameterLayout l;
    auto boolean = [&](const char* id, const char* name, bool value) { l.add(std::make_unique<AudioParameterBool>(ParameterID{id, 1}, name, value)); };
    auto real = [&](const char* id, const char* name, float low, float high, float value) { l.add(std::make_unique<AudioParameterFloat>(ParameterID{id, 1}, name, NormalisableRange<float>{low, high}, value)); };
    l.add(std::make_unique<AudioParameterInt>(ParameterID{"move", 1}, "Dance move", 0, 256, 0));
    boolean("mirror", "Mirror", false); boolean("sync", "Sync changes", true);
    boolean("visible", "Visible", true); boolean("overlay", "Desktop character", true);
    boolean("top", "Always on top", true); boolean("clickThrough", "Click through", false);
    boolean("manualPlay", "Local play", true); boolean("broadcast", "Send to desktop", false);
    boolean("follow", "Follow DAW", false);
    l.add(std::make_unique<AudioParameterChoice>(ParameterID{"clockSource", 1}, "Sync source", StringArray{"Manual BPM", "PC music", "DAW sync"}, isStandalone ? 1 : 2));
    real("bpm", "Local BPM", 20, 400, 120); real("speed", "Speed", .25f, 4, 2);
    real("blend", "Blend", 0, 1, 0); real("reflect", "Reflection", 0, 1, .25f);
    real("scale", "Character size", .5f, 3, 1);
    l.add(std::make_unique<AudioParameterInt>(ParameterID{"channel", 1}, "Link channel", 1, 8, 1));
    if (isStandalone) boolean("trayOnClose", "System tray mode", false);
    l.add(std::make_unique<AudioParameterInt>(ParameterID{"positionX", 1}, "Character X", -1000000, 1000001, 1000001));
    l.add(std::make_unique<AudioParameterInt>(ParameterID{"positionY", 1}, "Character Y", -1000000, 1000001, 1000001));
    if (isStandalone) boolean("receiveMove", "Follow MOVE", false);
    if (!isStandalone) boolean("onDesktop", "On desktop", true);
    boolean("showHeldBpm", "Show BPM on hold", true);
    return l;
}
void DanceProcessor::set(const String& id, float value) {
    if (auto* p = state.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(value));
}
void DanceProcessor::processBlock(AudioBuffer<float>& buffer, MidiBuffer& midi) {
    ScopedNoDenormals noDenormals;
    buffer.clear(); // A silent visual instrument: it never monitors a microphone.
    for (const auto metadata : midi) {
        const auto message = metadata.getMessage();
        if (message.isNoteOn()) midiActions.push(dance::decodeNote(message.getNoteNumber(), playableCount.load()));
    }
    midi.clear();
    if (standalone()) return;
    double bpm = hostBpm.load();
    bool playing = false, validPosition = false;
    if (auto* head = getPlayHead()) if (auto p = head->getPosition()) {
        playing = p->getIsPlaying();
        if (auto tempo = p->getBpm(); tempo && std::isfinite(*tempo) && *tempo > 0) bpm = std::clamp(*tempo, 20.0, 400.0);
        if (auto beats = p->getPpqPosition(); beats && std::isfinite(*beats)) { fallbackBeats = *beats; validPosition = true; }
    }
    hostBeats.store(fallbackBeats);
    hostBpm.store(bpm);
    hostPlaying.store(playing);
    hostPosition.store(validPosition);
    hostWall.store(nowSeconds());
    if (playing && sampleRate > 0) fallbackBeats += buffer.getNumSamples() / sampleRate * bpm / 60;
}
StringArray DanceProcessor::moves() const {
    StringArray values{"Freestyle"};
    if (sheet.isValid()) {
        for (const int row : playableRows) values.add(rowNames[row]);
    } else values.addArray(StringArray{"Waiting", "Bounce", "Wave", "Spin"});
    return values;
}
bool DanceProcessor::loadSheet(const File& file) {
    if (!dance::isSpriteFile(file)) { statusText = "Use a PNG, BMP, JPG or GIF sprite sheet"; return false; }
    if (!file.existsAsFile() || file.getSize() > 64 * 1024 * 1024) { statusText = "Image missing or larger than 64 MB"; return false; }
    auto txt = file.withFileExtension("txt");
    const bool defaultNames = !txt.existsAsFile();
    if (!defaultNames && txt.getSize() > 65536) { statusText = "Matching TXT is larger than 64 KB"; return false; }
    StringArray names;
    if (defaultNames) names = dance::defaultSpriteNames();
    else { names.addLines(txt.loadFileAsString()); names.trim(); names.removeEmptyStrings(); }
    if (names.isEmpty() || names.size() > 256) { statusText = "Use 1 to 256 animation rows"; return false; }
    auto asset = dance::loadSharedSprite(file);
    auto image = asset ? asset->image : Image{};
    if (!image.isValid() || image.getWidth() % 8 || image.getHeight() % names.size()
        || image.getWidth() < 8 || image.getHeight() < names.size()
        || static_cast<int64>(image.getWidth()) * image.getHeight() > 32 * 1024 * 1024) {
        statusText = defaultNames ? "No TXT: default names require 10 equal rows; provide a matching TXT for other layouts"
                                  : "Invalid sheet: 8 equal columns and one equal row per label";
        return false;
    }
    Array<int> rows;
    int waiting = -1, held = -1;
    for (int i = 0; i < names.size(); ++i) {
        if (names[i].equalsIgnoreCase("Held") || names[i].equalsIgnoreCase("Hold")) {
            if (held < 0) held = i;
        } else {
            if (waiting < 0 && (names[i].equalsIgnoreCase("Waiting") || names[i].equalsIgnoreCase("Idle")))
                waiting = rows.size();
            rows.add(i);
        }
    }
    if (rows.isEmpty()) { statusText = "Include at least one animation other than Held/Hold"; return false; }
    spriteFrames = {}; spriteAsset = std::move(asset);
    rowInkBounds = dance::spriteRowInkBounds(image, names.size());
    sheet = image; rowNames = names; playableRows = rows;
    waitingSelection = waiting; heldRow = held; motion.reset();
    playableCount.store(rows.size());
    statusText = file.getFileName() + (defaultNames ? " loaded / no TXT: using default 10-row names" : " loaded");
    return true;
}
void DanceProcessor::importSheet(const File& file) {
    if (loadSheet(file)) {
        loadedPath = file.getFullPathName(); state.state.setProperty("spritePath", loadedPath, nullptr);
        updateHostDisplay(AudioProcessor::ChangeDetails{}.withNonParameterStateChanged(true));
        if (dancer) dancer->scheduleGreeting();
    }
}
void DanceProcessor::resetCharacter() {
    spriteFrames = {}; spriteAsset.reset(); rowInkBounds.clear();
    sheet = {}; rowNames.clear(); loadedPath.clear(); playableCount.store(4); motion.reset();
    playableRows.clear(); waitingSelection = 0; heldRow = -1;
    state.state.setProperty("spritePath", String(), nullptr); statusText = "Built-in character";
}
void DanceProcessor::setCharacterHeld(bool held) {
    if (held && !characterHeld) heldBeats = 0;
    characterHeld = held;
}
void DanceProcessor::centreCharacter() { if (dancer) dancer->centre(); }
void DanceProcessor::timerCallback() {
    const double now = nowSeconds();
    const double dt = std::clamp(now - lastTick, 0.0, .25); lastTick = now;
    if (standalone() && !startupDefaultsApplied) {
        set("speed", 2); set("scale", 1); set("blend", 0); startupDefaultsApplied = true;
    }
    const int source = roundToInt(get("clockSource"));
    systemAudio.setEnabled(source == 1);
    clockText.clear();
    const String saved = state.state.getProperty("spritePath").toString();
    if (saved != loadedPath) {
        if (saved.isEmpty()) resetCharacter();
        else { loadedPath = saved; if (!loadSheet(File(saved))) {
            spriteFrames = {}; spriteAsset.reset(); rowInkBounds.clear();
            sheet = {}; rowNames.clear(); playableRows.clear(); waitingSelection = 0; heldRow = -1;
            playableCount.store(4); motion.reset();
        } }
    }
    midiActions.drain([this](dance::Note action) {
        if (action.move >= 0) { set("move", static_cast<float>(action.move)); set("mirror", action.mirror ? 1.0f : 0.0f); }
        if (action.visible >= 0) set("visible", static_cast<float>(action.visible));
    });
    double beats = localBeats, speed = get("speed");
    displayBpm = get("bpm"); displayPlaying = get("manualPlay") > .5f;
    if (source == 2 && !standalone()) {
        const double elapsed = std::max(0.0, now - hostWall.load());
        displayBpm = hostBpm.load(); displayPlaying = hostPlaying.load() && elapsed < .5;
        beats = hostBeats.load() + (displayPlaying ? elapsed * displayBpm / 60 : 0);
        clockText = displayPlaying ? "DAW sync" : "DAW stopped / waiting for host";
    } else {
        if (source == 1) {
            const auto audio = systemAudio.reading();
            displayBpm = audio.locked ? audio.bpm : 0;
            displayPlaying = displayPlaying && audio.running && audio.locked;
            clockText = !audio.running ? audio.message : (audio.locked
                ? "PC music: " + String(audio.bpm, 1) + " BPM (" + String(roundToInt(audio.confidence * 100)) + "%)"
                : (audio.level < .001f ? "PC music: waiting for sound / rhythm" : "PC music: analysing rhythm..."));
        } else clockText = source == 0 ? "Manual BPM" : "Waiting for DAW / using local BPM";
        if (displayPlaying) localBeats += dt * displayBpm / 60;
        beats = localBeats;
    }
    int selected = roundToInt(get("move"));
    bool sync = get("sync") > .5f;
    displayMirror = get("mirror") > .5f; displayVisible = get("visible") > .5f;
    const int channel = roundToInt(get("channel"));
    if (standalone() && source == 2) {
        if (boundChannel != channel) {
            receiver = std::make_unique<DatagramSocket>(false);
            boundChannel = receiver->bindToPort(49170 + channel, "127.0.0.1") ? channel : -1;
            remoteWall = 0;
        }
        if (boundChannel == channel) for (int i = 0; i < 32 && receiver->waitUntilReady(true, 0) == 1; ++i) {
            std::array<char, sizeof(dance::Packet) + 1> bytes{};
            const int size = receiver->read(bytes.data(), static_cast<int>(bytes.size()), false);
            dance::Packet packet;
            if (size != sizeof(packet)) continue;
            std::memcpy(&packet, bytes.data(), sizeof(packet));
            if (dance::valid(packet) && (now - remoteWall > .75 || packet.instance == remoteId)) {
                remote = packet; remoteId = packet.instance; remoteWall = now;
            }
        }
        if (now - remoteWall < .75 && remoteWall > 0) {
            displayBpm = remote.bpm; displayPlaying = (remote.flags & 1) != 0;
            beats = remote.beats + (displayPlaying ? (now - remoteWall) * remote.bpm / 60 : 0);
            speed = remote.speed;
            if (get("receiveMove") > .5f) selected = remote.move;
            displayMirror = (remote.flags & 2) != 0; displayVisible = (remote.flags & 4) != 0; sync = (remote.flags & 8) != 0;
            clockText = "Following DAW / channel " + String(channel);
        } else clockText = boundChannel == channel ? "Waiting for DAW / using local clock" : "Link channel busy / choose another channel";
    } else { receiver.reset(); boundChannel = -1; remoteWall = 0; }
    motion.update(beats, speed, selected, playableCount.load(), sync, displayPlaying, waitingSelection);
    displayRow = sheet.isValid() ? playableRows[motion.row] : motion.row;
    displayNextRow = sheet.isValid() ? playableRows[motion.nextRow] : motion.nextRow;
    idleBeats += dt * 2;
    displayPhase = dance::phase(displayPlaying ? beats : idleBeats, speed);
    if (!displayPlaying && waitingSelection < 0) displayPhase = 0;
    if (heldAnimation()) {
        heldBeats += dt * (displayBpm > 0 ? displayBpm : get("bpm")) / 60;
        displayPhase = dance::phase(heldBeats, speed);
        if (sheet.isValid()) displayRow = heldRow;
        displayNextRow = displayRow;
    }
    if (!standalone() && get("broadcast") > .5f && sender.waitUntilReady(false, 0) == 1) {
        dance::Packet packet;
        packet.instance = instanceId; packet.beats = beats; packet.bpm = displayBpm; packet.speed = speed; packet.move = selected;
        packet.flags = (displayPlaying ? 1u : 0u) | (displayMirror ? 2u : 0u) | (displayVisible ? 4u : 0u) | (sync ? 8u : 0u);
        sender.write("127.0.0.1", 49170 + channel, &packet, sizeof(packet));
    }
    if (!dancer && get("overlay") > .5f) dancer = std::make_unique<DancerWindow>(*this);
    if (dancer) dancer->update(dt);
}
void DanceProcessor::getStateInformation(MemoryBlock& destination) {
    if (auto xml = state.copyState().createXml()) copyXmlToBinary(*xml, destination);
}
void DanceProcessor::setStateInformation(const void* data, int size) {
    if (auto xml = getXmlFromBinary(data, size); xml && xml->hasTagName(state.state.getType())) {
        auto restored = ValueTree::fromXml(*xml);
        const bool legacy = !restored.getChildWithProperty("id", "clockSource").isValid();
        const bool legacyFollow = static_cast<float>(restored.getChildWithProperty("id", "follow").getProperty("value", 0)) > .5f;
        for (auto id : {"positionX", "positionY"}) {
            if (!restored.getChildWithProperty("id", id).isValid()) {
                const auto point = dance::savedPosition(restored.getProperty("characterPosition").toString());
                ValueTree parameter("PARAM"); parameter.setProperty("id", id, nullptr);
                parameter.setProperty("value", point ? (String(id) == "positionX" ? point->x : point->y) : 1000001, nullptr);
                restored.addChild(parameter, -1, nullptr);
            }
        }
        if (standalone() && !restored.getChildWithProperty("id", "trayOnClose").isValid()) {
            ValueTree parameter("PARAM"); parameter.setProperty("id", "trayOnClose", nullptr);
            parameter.setProperty("value", restored.getChildWithProperty("id", "minimiseOnClose").getProperty("value", 0), nullptr);
            restored.addChild(parameter, -1, nullptr);
        }
        if (standalone() && !restored.getChildWithProperty("id", "receiveMove").isValid()) {
            ValueTree parameter("PARAM"); parameter.setProperty("id", "receiveMove", nullptr);
            parameter.setProperty("value", 0, nullptr); restored.addChild(parameter, -1, nullptr);
        }
        if (!standalone() && !restored.getChildWithProperty("id", "onDesktop").isValid()) {
            ValueTree parameter("PARAM"); parameter.setProperty("id", "onDesktop", nullptr);
            parameter.setProperty("value", 1, nullptr); restored.addChild(parameter, -1, nullptr);
        }
        if (!restored.getChildWithProperty("id", "showHeldBpm").isValid()) {
            ValueTree parameter("PARAM"); parameter.setProperty("id", "showHeldBpm", nullptr);
            parameter.setProperty("value", 1, nullptr); restored.addChild(parameter, -1, nullptr);
        }
        state.replaceState(restored);
        if (legacy) set("clockSource", !standalone() || legacyFollow ? 2.0f : 1.0f);
        if (standalone() && !startupDefaultsApplied) {
            set("speed", 2); set("scale", 1); set("blend", 0); startupDefaultsApplied = true;
        }
    }
}

juce::Rectangle<float> DanceProcessor::characterContentBounds(juce::Rectangle<float> area, bool reflected) const {
    const auto main = area.withTrimmedBottom(reflected ? area.getHeight() * .22f : 0.0f).reduced(14);
    if (sheet.isValid() && !rowNames.isEmpty()) {
        const int width = sheet.getWidth() / 8, height = sheet.getHeight() / rowNames.size();
        const auto frame = RectanglePlacement(RectanglePlacement::centred).appliedTo(
            juce::Rectangle<float>(0, 0, static_cast<float>(width), static_cast<float>(height)), main);
        auto ink = rowInkBounds.isEmpty() ? juce::Rectangle<int>(0, 0, width, height)
            : rowInkBounds[std::clamp(displayRow, 0, rowInkBounds.size() - 1)];
        if (!heldAnimation() && get("blend") > 0 && !rowInkBounds.isEmpty())
            ink = ink.getUnion(rowInkBounds[std::clamp(displayNextRow, 0, rowInkBounds.size() - 1)]);
        if (displayMirror && !heldAnimation()) ink.setX(width - ink.getRight());
        return {frame.getX() + ink.getX() * frame.getWidth() / width,
                frame.getY() + ink.getY() * frame.getHeight() / height,
                ink.getWidth() * frame.getWidth() / width, ink.getHeight() * frame.getHeight() / height};
    }
    const float unit = std::min(main.getWidth(), main.getHeight()) / 180;
    const float t = static_cast<float>(displayPhase * MathConstants<double>::twoPi);
    const float bounce = std::sin(t * 2) * (displayRow == 0 ? 3.0f : 12.0f);
    auto bounds = juce::Rectangle<float>(-78 * unit, -87 * unit, 156 * unit, 152 * unit)
        .translated(main.getCentreX(), main.getCentreY() + bounce * unit);
    if (displayRow == 3) bounds = bounds.transformedBy(AffineTransform::rotation(std::sin(t) * .3f, main.getCentreX(), main.getCentreY()));
    return bounds;
}
void DanceProcessor::drawCharacter(Graphics& g, juce::Rectangle<float> area, bool reflected) {
    // Layered-window paint contexts may retain the transparent clear brush.
    // PNG drawImage uses that brush's opacity, unlike the vector mascot's setColour calls.
    Graphics::ScopedSaveState paintState(g);
    g.setOpacity(1);
    const auto main = area.withTrimmedBottom(reflected ? area.getHeight() * .22f : 0.0f).reduced(14);
    auto draw = [&](Graphics& graphics, juce::Rectangle<float> box) {
        Graphics::ScopedSaveState save(graphics);
        if (displayMirror && !heldAnimation()) graphics.addTransform(AffineTransform::scale(-1, 1, box.getCentreX(), box.getCentreY()));
        if (sheet.isValid()) {
            const int w = sheet.getWidth() / 8, h = sheet.getHeight() / rowNames.size();
            const auto bounds = RectanglePlacement(RectanglePlacement::centred).appliedTo(juce::Rectangle<float>(0, 0, static_cast<float>(w), static_cast<float>(h)), box);
            const auto image = spriteFrames.render(sheet, rowNames.size(), displayRow, displayNextRow, displayPhase, heldAnimation() ? .7f : get("blend"));
            graphics.drawImage(image, bounds);
            return;
        }
        const float unit = std::min(box.getWidth(), box.getHeight()) / 180;
        const float t = static_cast<float>(displayPhase * MathConstants<double>::twoPi);
        const float bounce = std::sin(t * 2) * (displayRow == 0 ? 3.0f : 12.0f);
        graphics.addTransform(AffineTransform::scale(unit).followedBy(AffineTransform::translation(box.getCentreX(), box.getCentreY() + bounce * unit)));
        if (displayRow == 3) graphics.addTransform(AffineTransform::rotation(std::sin(t) * .3f, box.getCentreX(), box.getCentreY()));
        graphics.setColour(Colour(0xff31384a)); graphics.fillEllipse(-53, 52, 106, 13);
        graphics.setColour(Colour(0xff607a90)); graphics.fillRoundedRectangle(-37, 28, 24, 32, 11); graphics.fillRoundedRectangle(13, 28, 24, 32, 11);
        graphics.setColour(Colour(accent)); graphics.fillRoundedRectangle(-60, -59, 120, 108, 37);
        graphics.fillEllipse(-58, -87, 31, 55); graphics.fillEllipse(27, -87, 31, 55);
        const float arm = characterHeld ? -20.0f + std::sin(t * 2) * 5 : (displayRow == 2 ? std::sin(t * 2) * 20 : std::sin(t) * 7);
        graphics.fillEllipse(-78, -9 + arm, 28, 46); graphics.fillEllipse(50, -9 - arm, 28, 46);
        graphics.setColour(Colour(0xff253544)); graphics.fillEllipse(-29, -25, 11, 16); graphics.fillEllipse(18, -25, 11, 16);
        graphics.drawRoundedRectangle(-9, -4, 18, 10, 5, 2.5f);
        graphics.setColour(Colour(0xfff2b2b6)); graphics.fillEllipse(-43, -6, 18, 9); graphics.fillEllipse(25, -6, 18, 9);
    };
    draw(g, main);
    if (reflected && get("reflect") > 0) {
        Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(area.withTop(main.getBottom()).toNearestInt());
        Image reflection(Image::ARGB, std::max(1, roundToInt(main.getWidth())), std::max(1, roundToInt(main.getHeight() * .35f)), true, SoftwareImageType());
        {
            Graphics rg(reflection);
            rg.addTransform(AffineTransform(1, 0, -main.getX(), 0, -.35f, main.getBottom() * .35f));
            draw(rg, main);
        }
        dance::fadeReflection(reflection, get("reflect") * .45f);
        g.drawImageAt(reflection, roundToInt(main.getX()), roundToInt(main.getBottom()));
    }
}

class DanceEditor final : public AudioProcessorEditor, public FileDragAndDropTarget, private Timer {
public:
    explicit DanceEditor(DanceProcessor& p) : AudioProcessorEditor(p), processor(p) {
        setLookAndFeel(&look);
        setSize(760, 540);
        getLookAndFeel().setColour(Slider::thumbColourId, Colour(accent));
        getLookAndFeel().setColour(ToggleButton::tickColourId, Colour(accent));
        addAndMakeVisible(move);
        // Parameter-driven updates avoid overwriting a pending asynchronous menu choice.
        // Use raw move values: the number of sprite rows changes independently of the 0..256 parameter range.
        moveAttachment = std::make_unique<ParameterAttachment>(*p.state.getParameter("move"), [this](float value) {
            if (move.getNumItems() > 0)
                move.setSelectedId(std::clamp(roundToInt(value) + 1, 1, move.getNumItems()), dontSendNotification);
        });
        move.onChange = [this] {
            if (move.getSelectedId() > 0)
                moveAttachment->setValueAsCompleteGesture(static_cast<float>(move.getSelectedId() - 1));
        };
        addAndMakeVisible(source);
        source.addItemList(StringArray{"Manual BPM", "PC music (auto BPM)", "DAW sync"}, 1);
        sourceAttachment = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment>(p.state, "clockSource", source);
        addSlider(bpm, "bpm"); addSlider(speed, "speed"); addSlider(blend, "blend"); addSlider(scale, "scale"); addSlider(reflect, "reflect"); addSlider(channel, "channel");
        addToggle(play, "manualPlay", "Animate"); addToggle(mirror, "mirror", "Mirror"); addToggle(sync, "sync", "Sync changes");
        addToggle(overlay, "overlay", "Desktop character"); addToggle(top, "top", "Always on top"); addToggle(clickThrough, "clickThrough", "Click through");
        addToggle(showHeldBpm, "showHeldBpm", "Show BPM on hold");
        if (!p.standalone()) addToggle(link, "broadcast", "Send to desktop app");
        if (!p.standalone()) {
            addToggle(onDesktop, "onDesktop", "On desktop");
            onDesktop.setTooltip("Keep the character visible when the DAW is minimised.");
        }
        if (p.standalone()) {
            addToggle(trayMode, "trayOnClose", "System tray mode");
            addToggle(receiveMove, "receiveMove", "Follow MOVE");
            receiveMove.setTooltip("Receive dance selections from the linked plugin. Off: choose moves in this app.");
        }
        for (auto* b : {&load, &builtin, &centre}) addAndMakeVisible(b);
        load.setButtonText("Load image + TXT"); builtin.setButtonText("Built-in character"); centre.setButtonText("Reposition");
        load.onClick = [this] {
            chooser = std::make_unique<FileChooser>("Load an 8-column sprite sheet", File(), "*.png;*.bmp;*.jpg;*.jpeg;*.gif");
            chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                [safe = Component::SafePointer<DanceEditor>(this)](const FileChooser& c) { if (safe && c.getResult().existsAsFile()) safe->processor.importSheet(c.getResult()); });
        };
        builtin.onClick = [this] { processor.resetCharacter(); };
        centre.onClick = [this] { processor.centreCharacter(); };
        bpm.setNumDecimalPlacesToDisplay(1); speed.setNumDecimalPlacesToDisplay(2); blend.setNumDecimalPlacesToDisplay(2);
        scale.setNumDecimalPlacesToDisplay(2); reflect.setNumDecimalPlacesToDisplay(2);
        timerCallback();
        startTimerHz(20);
    }
    ~DanceEditor() override { processor.setCharacterHeld(false); setLookAndFeel(nullptr); }
    bool isInterestedInFileDrag(const StringArray& files) override {
        return files.size() == 1 && dance::isSpriteFile(File(files[0]));
    }
    void filesDropped(const StringArray& files, int, int) override {
        if (isInterestedInFileDrag(files)) { processor.setCharacterHeld(false); processor.importSheet(File(files[0])); }
    }
    void mouseDown(const MouseEvent& e) override {
        if (e.mods.isLeftButtonDown() && juce::Rectangle<float>(28, 112, 264, 310).contains(e.position)) processor.setCharacterHeld(true);
    }
    void mouseUp(const MouseEvent&) override { processor.setCharacterHeld(false); }
    void paint(Graphics& g) override {
        g.fillAll(Colour(0xff151a22));
        g.setColour(Colour(ink)); g.setFont(FontOptions(27, Font::bold)); g.drawText("Dance Companion", 28, 23, 480, 36, Justification::left);
        g.setColour(Colour(muted)); g.setFont(FontOptions(13));
        g.drawText(processor.standalone() ? "DESKTOP / music-reactive companion" : "VST3 / music + transport + MIDI", 30, 65, 390, 22, Justification::left);
        g.setColour(Colour(0xff202733)); g.fillRoundedRectangle(28, 112, 264, 310, 18);
        processor.drawCharacter(g, juce::Rectangle<float>(38, 116, 244, 290), false);
        g.setColour(Colour(accent)); g.setFont(FontOptions(16, Font::bold));
        g.drawText((processor.displayBpm > 0 ? String(processor.displayBpm, 1) : String("---")) + " BPM / " + (processor.displayPlaying ? "PLAYING" : "WAITING"), 40, 390, 240, 24, Justification::centred);
        g.setColour(Colour(muted)); g.setFont(FontOptions(13));
        const char* labels[]{"MOVE", "LOCAL BPM", "SPEED", "BLEND", "SIZE", "REFLECTION", "LINK CHANNEL"};
        const int ys[]{111, 172, 220, 268, 316, 364, 412};
        for (int i = 0; i < 7; ++i) g.drawText(labels[i], 320, ys[i], 120, 18, Justification::left);
        g.drawFittedText(processor.status(), 30, 482, 700, 30, Justification::left, 2);
        g.setFont(FontOptions(11)); g.drawText("Notes 59+: moves / 48 downward: mirrored / 53: hide / 54: show", 30, 512, 700, 18, Justification::left);
    }
    void resized() override {
        source.setBounds(450, 60, 285, 26);
        showHeldBpm.setBounds(540, 24, 200, 28);
        trayMode.setBounds(30, 87, 260, 22);
        onDesktop.setBounds(30, 87, 260, 22);
        move.setBounds(320, 134, 240, 28);
        Slider* sliders[]{&bpm, &speed, &blend, &scale, &reflect, &channel};
        for (int i = 0; i < 6; ++i) sliders[i]->setBounds(432, 168 + i * 48, 290, 28);
        play.setBounds(576, 128, 150, 28);
        mirror.setBounds(320, 448, 100, 26); sync.setBounds(427, 448, 150, 26);
        overlay.setBounds(32, 428, 180, 26); top.setBounds(32, 452, 150, 26); clickThrough.setBounds(185, 452, 125, 26);
        link.setBounds(560, 448, 185, 26);
        receiveMove.setBounds(580, 448, 155, 26);
        load.setBounds(320, 87, 160, 24); builtin.setBounds(488, 87, 155, 24); centre.setBounds(650, 87, 85, 24);
    }
private:
    void addSlider(ResettableSlider& s, const char* id) {
        addAndMakeVisible(s); s.setSliderStyle(Slider::LinearHorizontal); s.setTextBoxStyle(Slider::TextBoxRight, false, 70, 24);
        s.bind(*processor.state.getParameter(id));
        sliderAttachments.push_back(std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(processor.state, id, s));
    }
    void addToggle(ToggleButton& b, const char* id, const char* text) {
        b.setButtonText(text); addAndMakeVisible(b);
        buttonAttachments.push_back(std::make_unique<AudioProcessorValueTreeState::ButtonAttachment>(processor.state, id, b));
    }
    void timerCallback() override {
        // The host embeds the native VST3 editor peer after createEditor returns.
        // Our fallback settings window has no foreign native parent to observe.
        if (auto* peer = getPeer()) processor.observeHostEditor(peer->getNativeHandle());
        const int clock = roundToInt(processor.get("clockSource"));
        bpm.setEnabled(clock == 0 || (clock == 2 && processor.standalone()));
        play.setEnabled(clock != 2 || processor.standalone());
        const auto names = processor.moves();
        if (names != previousNames) {
            previousNames = names;
            move.clear(dontSendNotification);
            for (int i = 0; i < names.size(); ++i) move.addItem(names[i], i + 1);
            moveAttachment->sendInitialUpdate();
        }
        repaint();
    }
    DanceProcessor& processor;
    SettingsLookAndFeel look;
    ComboBox move, source;
    std::unique_ptr<ParameterAttachment> moveAttachment;
    std::unique_ptr<AudioProcessorValueTreeState::ComboBoxAttachment> sourceAttachment;
    ResettableSlider bpm, speed, blend, scale, reflect, channel;
    ToggleButton play, mirror, sync, overlay, top, clickThrough, link, trayMode, receiveMove, onDesktop, showHeldBpm;
    TextButton load, builtin, centre;
    StringArray previousNames;
    std::unique_ptr<FileChooser> chooser;
    std::vector<std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment>> sliderAttachments;
    std::vector<std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment>> buttonAttachments;
};
class SettingsWindow final : public DocumentWindow {
public:
    explicit SettingsWindow(DanceProcessor& processor)
        : DocumentWindow("Dance Companion settings", Colour(0xff151a22), DocumentWindow::closeButton) {
        setUsingNativeTitleBar(true);
        setContentOwned(new DanceEditor(processor), true);
        setResizable(false, false);
        centreWithSize(getWidth(), getHeight());
    }
    void closeButtonPressed() override { setVisible(false); }
};

DanceProcessor::DanceProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", AudioChannelSet::stereo(), true)), state(*this, nullptr, "DanceState", layout(standalone())) {
    lastTick = nowSeconds();
    startTimerHz(30);
}
DanceProcessor::~DanceProcessor() { stopTimer(); settingsWindow.reset(); dancer.reset(); }

void DanceProcessor::showSettings() {
    auto bringForward = [](Component& component) {
        auto* top = component.getTopLevelComponent();
        if (auto* window = dynamic_cast<ResizableWindow*>(top)) window->setMinimised(false);
        top->setVisible(true);
        top->toFront(true);
    };
    if (standalone() && settingsEditor != nullptr) { bringForward(*settingsEditor); return; }
    if (!standalone() && hostEditor.requestEditor()) return;
    if (settingsEditor != nullptr && settingsEditor->isShowing()) { bringForward(*settingsEditor); return; }
    if (!settingsWindow) settingsWindow = std::make_unique<SettingsWindow>(*this);
    bringForward(*settingsWindow);
}
AudioProcessorEditor* DanceProcessor::createEditor() {
    settingsWindow.reset(); // A host-created editor replaces the fallback window.
    auto* editor = new DanceEditor(*this);
    settingsEditor = editor;
    return editor;
}
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DanceProcessor(); }
