#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace dance {
inline bool hideToTrayInsteadOfClosing(juce::DocumentWindow& window, bool enabled, bool trayAvailable) {
    if (!enabled || !trayAvailable) return false;
    window.setVisible(false);
    return true;
}
}
