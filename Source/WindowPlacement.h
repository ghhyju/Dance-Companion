#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <limits>

namespace dance {
inline std::optional<juce::Point<int>> savedPosition(const juce::String& text) {
    const auto tokens = juce::StringArray::fromTokens(text, " ", "");
    if (tokens.size() != 2) return {};
    int values[2]{};
    for (int i = 0; i < 2; ++i) {
        auto digits = tokens[i];
        if (digits.startsWithChar('-')) digits = digits.substring(1);
        if (digits.isEmpty() || !digits.containsOnly("0123456789") || digits.length() > 7) return {};
        const auto value = tokens[i].getLargeIntValue();
        if (value < -1000000 || value > 1000000) return {};
        values[i] = static_cast<int>(value);
    }
    return juce::Point<int>(values[0], values[1]);
}

// Logical desktop coordinates may be negative on secondary monitors.
inline juce::Rectangle<int> visibleWindowBounds(juce::Rectangle<int> bounds,
                                               const juce::Array<juce::Rectangle<int>>& areas) {
    // Preserve deliberate edge placement; only rescue a wholly lost window.
    for (const auto area : areas) if (area.intersects(bounds)) return bounds;
    juce::Rectangle<int> best;
    double bestOverlap = -1, bestDistance = std::numeric_limits<double>::max();
    for (const auto area : areas) {
        if (area.isEmpty()) continue;
        const auto intersection = bounds.getIntersection(area);
        const double overlap = static_cast<double>(intersection.getWidth()) * intersection.getHeight();
        const int x = std::clamp(bounds.getX(), area.getX(), std::max(area.getX(), area.getRight() - bounds.getWidth()));
        const int y = std::clamp(bounds.getY(), area.getY(), std::max(area.getY(), area.getBottom() - bounds.getHeight()));
        const double dx = static_cast<double>(bounds.getX()) - x, dy = static_cast<double>(bounds.getY()) - y;
        const double distance = dx * dx + dy * dy;
        if (overlap > bestOverlap || (overlap == bestOverlap && distance < bestDistance)) {
            best = area; bestOverlap = overlap; bestDistance = distance;
        }
    }
    if (best.isEmpty()) return bounds;
    return bounds.withPosition(
        std::clamp(bounds.getX(), best.getX(), std::max(best.getX(), best.getRight() - bounds.getWidth())),
        std::clamp(bounds.getY(), best.getY(), std::max(best.getY(), best.getBottom() - bounds.getHeight())));
}
}
