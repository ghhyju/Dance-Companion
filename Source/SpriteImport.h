#pragma once
#include <juce_graphics/juce_graphics.h>
#include <memory>

namespace dance {
inline bool isSpriteFile(const juce::File& file) {
    return file.hasFileExtension("png;bmp;jpg;jpeg;gif");
}
inline juce::StringArray defaultSpriteNames() {
    return {"Waiting", "Stepping", "Jumping", "Zombie", "Waving", "Hula", "Windmill", "Zitabata", "Dervish", "Held"};
}
juce::Image readSpriteImage(const juce::File&);
struct SpriteAsset {
    juce::Image image; // Shared read-only by processors; frame rendering owns its pixels.
};
std::shared_ptr<const SpriteAsset> loadSharedSprite(const juce::File&);
}
