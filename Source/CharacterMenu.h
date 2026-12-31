#pragma once
#include "Plugin.h"

namespace dance {
constexpr int syncMenuFirst = 100;
constexpr int moveMenuFirst = 1000;
constexpr int heldBpmMenuItem = 5;

inline juce::PopupMenu syncModeMenu(const DanceProcessor& processor) {
    juce::PopupMenu menu;
    const juce::StringArray names{"Manual BPM", "PC music", "DAW sync"};
    const auto selected = juce::roundToInt(processor.get("clockSource"));
    for (int i = 0; i < names.size(); ++i) menu.addItem(syncMenuFirst + i, names[i], true, i == selected);
    return menu;
}
inline juce::PopupMenu moveMenu(const DanceProcessor& processor) {
    juce::PopupMenu menu;
    const auto names = processor.moves();
    const auto selected = juce::roundToInt(processor.get("move"));
    for (int i = 0; i < names.size(); ++i) menu.addItem(moveMenuFirst + i, names[i], true, i == selected);
    return menu;
}
inline bool applyCharacterMenuChoice(DanceProcessor& processor, int choice) {
    const char* id = nullptr;
    int value = 0;
    if (choice == heldBpmMenuItem) { id = "showHeldBpm"; value = processor.get(id) > .5f ? 0 : 1; }
    else if (choice >= syncMenuFirst && choice < syncMenuFirst + 3) { id = "clockSource"; value = choice - syncMenuFirst; }
    else if (choice >= moveMenuFirst && choice < moveMenuFirst + processor.moves().size()) { id = "move"; value = choice - moveMenuFirst; }
    if (id == nullptr) return false;
    auto* parameter = processor.state.getParameter(id);
    parameter->beginChangeGesture();
    processor.set(id, static_cast<float>(value));
    parameter->endChangeGesture();
    return true;
}
}
