#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>

namespace dance {
inline juce::String fileReaction(const juce::StringArray& files, int choice) {
    if (files.isEmpty()) return {};
    if (choice == 0) return "Ooh, what's this?";
    return juce::File(files[0]).getFileName().replaceCharacters("\r\n\t", "   ").substring(0, 120);
}
inline juce::String heldBpmMessage(double bpm) {
    if (!std::isfinite(bpm) || bpm <= 0) return "BPM: ---";
    const auto rounded = std::round(bpm * 10) / 10;
    return juce::String(rounded, rounded == std::floor(rounded) ? 0 : 1) + " BPM";
}
class HoldBpmState {
public:
    void begin(double now) { pressedAt = now; }
    bool update(double now, bool held, bool enabled = true) {
        if (!held || !enabled) { reset(); return false; }
        if (pressedAt < 0) pressedAt = now;
        return now - pressedAt >= .12;
    }
    void reset() { pressedAt = -1; }
private:
    double pressedAt = -1;
};
inline juce::Rectangle<int> heldBpmBounds(juce::Rectangle<int> character, juce::Rectangle<int> screen) {
    constexpr int width = 160, height = 32, gap = 4;
    const auto centreX = character.getCentreX();
    auto above = juce::Rectangle<int>(centreX - width / 2, character.getY() - gap - height, width, height);
    if (screen.isEmpty()) return above;
    const auto clampX = [&](juce::Rectangle<int> r) {
        return r.withX(std::clamp(r.getX(), screen.getX(), std::max(screen.getX(), screen.getRight() - width)));
    };
    if (above.getY() >= screen.getY() && above.getBottom() <= screen.getBottom()) return clampX(above);
    auto below = above.withY(character.getBottom() + gap);
    if (below.getY() >= screen.getY() && below.getBottom() <= screen.getBottom()) return clampX(below);
    const auto y = std::clamp(character.getCentreY() - height / 2, screen.getY(), std::max(screen.getY(), screen.getBottom() - height));
    auto right = juce::Rectangle<int>(character.getRight() + gap, y, width, height);
    if (screen.contains(right)) return right;
    auto left = right.withX(character.getX() - gap - width);
    if (screen.contains(left)) return left;
    // If the character fills the monitor, prefer separation over covering it.
    return clampX(above);
}

class CharacterText final : public juce::Component {
public:
    CharacterText(juce::String message, juce::Point<int> origin) : text(std::move(message)), anchor(origin) {
        setName("Dance Companion reaction text");
        setOpaque(false); setWantsKeyboardFocus(false); setInterceptsMouseClicks(false, false);
        addToDesktop(juce::ComponentPeer::windowIsTemporary | juce::ComponentPeer::windowIgnoresKeyPresses
                     | juce::ComponentPeer::windowIgnoresMouseClicks);
        update(0, false);
    }
    // A separate peer avoids resizing or repositioning the character window.
    void update(double elapsed, bool top) {
        if (!heldDisplay) age += std::max(0.0, elapsed);
        setAlwaysOnTop(top);
        if (heldDisplay) setBounds(heldBounds);
        else setBounds(anchor.x - 180, anchor.y - juce::roundToInt(std::max(0.0, age - .4) * (500.0 / 24.0)), 360, 32);
        setVisible(!expired()); repaint();
    }
    void updateHeldBpm(double bpm, juce::Rectangle<int> character, juce::Rectangle<int> screen, bool top) {
        if (!heldDisplay) { heldDisplay = true; setName("Dance Companion held BPM"); }
        age = 0; heldBounds = heldBpmBounds(character, screen); text = heldBpmMessage(bpm);
        update(0, top);
    }
    bool expired() const { return !heldDisplay && age >= lifetime; }
    float opacity() const { return heldDisplay ? 1.0f : static_cast<float>(std::clamp(300 - std::pow(age * 15, 2), 0.0, 255.0) / 255.0); }
    const juce::String& message() const { return text; }
    void paint(juce::Graphics& g) override {
        juce::Graphics::ScopedSaveState save(g);
        g.setOpacity(1); g.setFont(juce::FontOptions(16, juce::Font::bold));
        const auto bounds = getLocalBounds().reduced(3);
        g.setColour(juce::Colours::black.withAlpha(opacity() * .8f));
        for (int x : {-1, 1}) for (int y : {-1, 1})
            g.drawText(text, bounds.translated(x, y), juce::Justification::centred, true);
        g.setColour(juce::Colours::white.withAlpha(opacity()));
        g.drawText(text, bounds, juce::Justification::centred, true);
    }
private:
    // Presentation timing is an approximation; original host tick rate is unknown.
    static constexpr double lifetime = 1.1547005383792515;
    juce::String text;
    juce::Point<int> anchor;
    juce::Rectangle<int> heldBounds;
    double age = 0;
    bool heldDisplay = false;
};
}
