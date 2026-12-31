#include "Plugin.h"
#include "WindowPlacement.h"
#include "SpriteImport.h"
#include "ResettableSlider.h"
#include "CloseBehaviour.h"
#include "CharacterText.h"
#include "CharacterMenu.h"
#include <pluginterfaces/vst/ivsteditcontroller.h>
#include <iostream>
#include <stdexcept>

using namespace juce;
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void pump(int ms) { MessageManager::getInstance()->runDispatchLoopUntil(ms); }
Image renderCharacter(DanceProcessor& processor, bool reflection = false) {
    Image image(Image::ARGB, 256, 320, true, SoftwareImageType());
    Graphics g(image); processor.drawCharacter(g, image.getBounds().toFloat(), reflection);
    return image;
}
bool samePixels(const Image& a, const Image& b) {
    if (a.getBounds() != b.getBounds()) return false;
    const Image::BitmapData ad(a, Image::BitmapData::readOnly), bd(b, Image::BitmapData::readOnly);
    for (int y = 0; y < ad.height; ++y) for (int x = 0; x < ad.width; ++x)
        if (ad.getPixelColour(x, y) != bd.getPixelColour(x, y)) return false;
    return true;
}
struct TestHead : AudioPlayHead {
    bool playing = true;
    Optional<PositionInfo> getPosition() const override {
        PositionInfo p; p.setBpm(143); p.setPpqPosition(13); p.setIsPlaying(playing); return p;
    }
};
struct TestEditorHost final : Steinberg::Vst::IComponentHandler2 {
    int references = 1, requests = 0;
    Steinberg::tresult response = Steinberg::kResultOk;
    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID id, void** object) override {
        *object = nullptr;
        if (std::memcmp(id, Steinberg::Vst::IComponentHandler2_iid, 16) != 0) return Steinberg::kNoInterface;
        *object = static_cast<Steinberg::Vst::IComponentHandler2*>(this); addRef(); return Steinberg::kResultOk;
    }
    Steinberg::uint32 PLUGIN_API addRef() override { return static_cast<Steinberg::uint32>(++references); }
    Steinberg::uint32 PLUGIN_API release() override { return static_cast<Steinberg::uint32>(--references); }
    Steinberg::tresult PLUGIN_API setDirty(Steinberg::TBool) override { return Steinberg::kResultOk; }
    Steinberg::tresult PLUGIN_API requestOpenEditor(Steinberg::FIDString name) override {
        check(String(name) == "editor", "host receives standard editor view name"); ++requests; return response;
    }
    Steinberg::tresult PLUGIN_API startGroupEdit() override { return Steinberg::kResultOk; }
    Steinberg::tresult PLUGIN_API finishGroupEdit() override { return Steinberg::kResultOk; }
};
int main(int argc, char** argv) {
    ScopedJuceInitialiser_GUI gui;
    try {
        if (argc > 1 && String(argv[1]) == "--capture-smoke") {
            SystemAudio audioCapture; audioCapture.setEnabled(true);
            bool connected = false; SystemAudio::Reading reading;
            for (int i = 0; i < 120; ++i) {
                pump(50); reading = audioCapture.reading(); connected = connected || reading.running;
            }
            std::cout << "WASAPI connected=" << connected << " samplesSeconds=" << reading.seconds
                      << " bpm=" << reading.bpm << " locked=" << reading.locked << " rms=" << reading.level
                      << " status=" << reading.message << '\n';
            audioCapture.setEnabled(false);
            check(connected, "default output loopback opens");
            return 0;
        }
        const File folder(argc > 1 ? String(argv[1]) : File::getCurrentWorkingDirectory().getChildFile("validation").getFullPathName());
        folder.createDirectory();
        const File realSprite(SystemStats::getEnvironmentVariable("DANCE_TEST_SPRITE", ""));
        if (realSprite.existsAsFile()) {
            AudioProcessor::setTypeOfNextNewPlugin(AudioProcessor::wrapperType_VST3);
            DanceProcessor imported;
            imported.set("clockSource", 0); imported.set("overlay", 0);
            imported.importSheet(realSprite);
            check(imported.moves().size() > 2, "real sprite imports");
            for (bool software : {false, true}) for (int row : {0, 1, 9}) for (int column : {0, 3, 7}) {
                imported.displayRow = imported.displayNextRow = row;
                imported.displayPhase = (column + .1) / 8;
                Image target = software ? Image(Image::ARGB, 320, 400, true, SoftwareImageType())
                                        : Image(Image::ARGB, 320, 400, true);
                { Graphics g(target); g.setOpacity(0); imported.drawCharacter(g, target.getBounds().toFloat(), false); }
                int visiblePixels = 0;
                const Image::BitmapData data(target, Image::BitmapData::readOnly);
                for (int y = 0; y < data.height; ++y) for (int x = 0; x < data.width; ++x)
                    if (data.getPixelColour(x, y).getAlpha() > 20) ++visiblePixels;
                std::cout << "Real PNG software=" << software << " row=" << row << " column=" << column << " visible=" << visiblePixels << '\n';
                check(visiblePixels > 100, "imported real PNG must draw visible character pixels");
                if (row == 1 && column == 3 && !software) {
                    FileOutputStream stream(folder.getChildFile("real-png-preview.png"));
                    check(PNGImageFormat().writeImageToStream(target, stream), "real PNG rendering exports");
                }
            }
        }
        {
            Image pixels(Image::ARGB, 16, 4, true);
            { Graphics g(pixels);
              g.setColour(Colours::red); g.fillRect(0, 0, 2, 2);
              g.setColour(Colours::blue); g.fillRect(2, 0, 2, 2);
              g.setColour(Colours::red); g.fillRect(14, 0, 2, 2);
              g.setColour(Colours::green); g.fillRect(0, 2, 2, 2); }
            dance::SpriteFrameCache cache;
            const auto overlap = cache.render(pixels, 2, 0, 0, .0625, 1).getPixelAt(0, 0);
            check(overlap.getAlpha() == 255 && overlap.getRed() >= 127 && overlap.getBlue() >= 127,
                  "crossfade keeps overlapping opaque silhouettes opaque");
            const auto fading = cache.render(pixels, 2, 0, 0, .1875, 1).getPixelAt(0, 0);
            check(fading.getAlpha() >= 127 && fading.getAlpha() <= 128 && fading.getBlue() >= 250,
                  "previous silhouette fades into transparent next frame without dark fringe");
            const auto unblended = cache.render(pixels, 2, 0, 1, .9375, 0).getPixelAt(0, 0);
            check(unblended == Colours::red, "Blend zero keeps current last frame unchanged");
            const auto crossing = cache.render(pixels, 2, 0, 1, .9375, 1).getPixelAt(0, 0);
            check(crossing.getAlpha() == 255 && crossing.getRed() >= 127 && crossing.getGreen() >= 63,
                  "last frame crossfades to first frame of queued action");
            Image reflection(Image::ARGB, 4, 16, true);
            { Graphics g(reflection); g.fillAll(Colours::white); }
            dance::fadeReflection(reflection, .5f);
            check(reflection.getPixelAt(0, 0).getAlpha() > reflection.getPixelAt(0, 8).getAlpha()
                  && reflection.getPixelAt(0, 15).getAlpha() == 0, "reflection fades progressively to transparent");
            FileOutputStream reflectionStream(folder.getChildFile("reflection-fade.png"));
            check(PNGImageFormat().writeImageToStream(reflection, reflectionStream), "reflection diagnostic exports");
        }
        AudioProcessor::setTypeOfNextNewPlugin(AudioProcessor::wrapperType_VST3);
        DanceProcessor plugin;
        check(plugin.get("clockSource") == 2, "fresh DAW instance defaults to DAW sync");
        check(plugin.state.getParameter("clockSource")->getDefaultValue() == 1, "DAW parameter advertises DAW sync default");
        plugin.set("clockSource", 2);
        plugin.set("overlay", 0); plugin.prepareToPlay(48000, 512);
        TestHead head; plugin.setPlayHead(&head);
        AudioBuffer<float> audio(2, 512); audio.clear(); audio.addSample(0, 0, .8f);
        MidiBuffer midi; midi.addEvent(MidiMessage::noteOn(1, 61, uint8(100)), 0);
        plugin.processBlock(audio, midi);
        check(audio.getMagnitude(0, audio.getNumSamples()) == 0, "visual instrument must remain silent");
        pump(120);
        check(plugin.get("move") == 2, "MIDI event reaches visual parameter");
        midi.addEvent(MidiMessage::noteOn(1, 53, uint8(100)), 0);
        midi.addEvent(MidiMessage::noteOn(1, 46, uint8(100)), 1);
        plugin.processBlock(audio, midi); pump(70);
        check(plugin.get("visible") == 0 && plugin.get("move") == 2 && plugin.get("mirror") == 1, "same-block visibility and mirrored move both survive");
        midi.addEvent(MidiMessage::noteOn(1, 54, uint8(100)), 0);
        plugin.processBlock(audio, midi);
        midi.addEvent(MidiMessage::noteOn(1, 61, uint8(100)), 0);
        midi.addEvent(MidiMessage::noteOn(1, 100, uint8(100)), 1);
        plugin.processBlock(audio, midi); pump(70);
        check(plugin.get("visible") == 1 && plugin.get("move") == 2 && plugin.get("mirror") == 0, "multiple blocks and unmapped notes preserve independent MIDI effects");
        check(std::abs(plugin.displayBpm - 143) < .01, "host BPM reaches visual clock");
        plugin.set("clockSource", 0); plugin.set("bpm", 100); pump(70);
        check(std::abs(plugin.displayBpm - 100) < .01, "manual source ignores host BPM");
        plugin.set("clockSource", 2); plugin.processBlock(audio, midi); pump(70);
        check(std::abs(plugin.displayBpm - 143) < .01, "DAW source restores host BPM");
        head.playing = false; plugin.processBlock(audio, midi); pump(70);
        const auto stoppedHostPhase = plugin.displayPhase;
        check(!plugin.displayPlaying && plugin.displayRow == 0, "stopped DAW selects Waiting");
        pump(180);
        check(plugin.displayPhase != stoppedHostPhase, "Waiting advances while DAW transport is stopped");
        check(plugin.get("move") == 2, "Waiting preserves selected dance");
        head.playing = true; plugin.processBlock(audio, midi); pump(70);
        check(plugin.displayPlaying && plugin.displayRow == 1, "DAW playback resumes selected dance");
        plugin.set("speed", 1.5f);
        MemoryBlock saved; plugin.getStateInformation(saved); plugin.set("speed", 3);
        plugin.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        check(std::abs(plugin.get("speed") - 1.5f) < .001f, "state restores parameters");
        {
            std::unique_ptr<AudioProcessorEditor> editor(plugin.createEditor());
            pump(80);
            ComboBox* moveControl = nullptr;
            for (auto* child : editor->getChildren())
                if (auto* combo = dynamic_cast<ComboBox*>(child); combo && combo->getY() == 134) moveControl = combo;
            check(moveControl != nullptr, "MOVE control exists");
            const auto previousSync = plugin.get("sync");
            plugin.set("clockSource", 0); plugin.set("sync", 0); plugin.set("move", 1); pump(70);
            // Simulate a timer refresh before the queued ComboBox change callback.
            Thread::sleep(400);
            moveControl->setSelectedId(4, sendNotificationAsync);
            Timer::callPendingTimersSynchronously();
            check(moveControl->getSelectedId() == 4, "timer must not overwrite a pending MOVE choice");
            pump(70);
            check(plugin.get("move") == 3 && moveControl->getSelectedId() == 4,
                  "single MOVE selection survives timer refresh before its callback");
            check(plugin.displayRow == 2, "single MOVE selection reaches renderer with Sync off");
            {
                const auto syncMenu = dance::syncModeMenu(plugin);
                check(syncMenu.getNumItems() == 3, "flyout lists all three clock sources");
                int ticks = 0;
                for (PopupMenu::MenuItemIterator it(syncMenu); it.next();)
                    if (it.getItem().isTicked) { ++ticks; check(it.getItem().itemID == dance::syncMenuFirst, "flyout ticks current source"); }
                check(ticks == 1, "exactly one source is checked");
                const auto moves = dance::moveMenu(plugin);
                check(moves.getNumItems() == plugin.moves().size(), "MOVE flyout matches current character list");
                check(dance::applyCharacterMenuChoice(plugin, dance::moveMenuFirst + 1), "MOVE flyout accepts valid choice");
                pump(70);
                check(plugin.get("move") == 1 && moveControl->getSelectedId() == 2, "MOVE flyout updates settings control in one selection");
                for (int source = 0; source < 3; ++source) {
                    check(dance::applyCharacterMenuChoice(plugin, dance::syncMenuFirst + source), "source flyout accepts valid choice");
                    check(roundToInt(plugin.get("clockSource")) == source, "flyout changes shared source parameter");
                }
                check(!dance::applyCharacterMenuChoice(plugin, 0), "dismissed popup does not change state");
                check(!dance::applyCharacterMenuChoice(plugin, dance::moveMenuFirst + 256), "stale out-of-range move choice is ignored");
            }
            plugin.set("move", 2); pump(70);
            check(moveControl->getSelectedId() == 3, "external parameter change updates MOVE control");
            plugin.set("sync", previousSync); plugin.set("clockSource", 2);
            struct GestureListener : AudioProcessorParameter::Listener {
                int begins = 0, ends = 0;
                void parameterValueChanged(int, float) override {}
                void parameterGestureChanged(int, bool starting) override { if (starting) ++begins; else ++ends; }
            } gestures;
            auto* speedParameter = plugin.state.getParameter("speed");
            speedParameter->addListener(&gestures);
            for (auto* child : editor->getChildren()) if (auto* slider = dynamic_cast<ResettableSlider*>(child)) {
                auto* parameter = plugin.state.getParameter(slider->getComponentID());
                const auto oldValue = parameter->getValue();
                parameter->setValueNotifyingHost(parameter->getDefaultValue() < .5f ? .9f : .1f);
                slider->resetToDefault();
                check(std::abs(parameter->getValue() - parameter->getDefaultValue()) < .0001f, "numeric Reset uses parameter default");
                if (slider->getComponentID() == "speed") check(plugin.get("speed") == 2, "Speed Reset returns to two");
                parameter->setValueNotifyingHost(oldValue);
            }
            speedParameter->removeListener(&gestures);
            check(gestures.begins == 1 && gestures.ends == 1, "Reset sends one complete host edit gesture");
            auto screenshot = editor->createComponentSnapshot(editor->getLocalBounds(), true);
            FileOutputStream stream(folder.getChildFile("editor-preview.png"));
            check(PNGImageFormat().writeImageToStream(screenshot, stream), "editor render exports");
        }
        const File source = folder.getChildFile("test-sheet.png");
        Image sheet(Image::ARGB, 256, 96, true);
        { Graphics g(sheet); for (int y = 0; y < 3; ++y) for (int x = 0; x < 8; ++x) {
            g.setColour(Colour::fromHSV(x / 8.0f, .6f, .9f, 1.0f)); g.fillEllipse(x * 32.0f + 3, y * 32.0f + 3, 26, 26);
        } }
        { FileOutputStream stream(source); check(PNGImageFormat().writeImageToStream(sheet, stream), "fixture image exports"); }
        source.withFileExtension("txt").replaceWithText("Waiting\nBounce\nHeld\n");
        {
            auto first = dance::loadSharedSprite(source);
            auto second = dance::loadSharedSprite(source);
            check(first && first == second && first->image == second->image, "same path shares asset and decoded image pixels");
            std::weak_ptr<const dance::SpriteAsset> lifetime = first;
            auto peerInstance = std::make_unique<DanceProcessor>();
            auto& peer = *peerInstance;
            peer.set("overlay", 0); peer.set("clockSource", 0);
            plugin.importSheet(source); peer.importSheet(source);
            source.withFileExtension("txt").replaceWithText("Waiting\nSpin\nHeld\n");
            peer.importSheet(source);
            check(plugin.moves()[2] == "Bounce" && peer.moves()[2] == "Spin", "shared image keeps TXT lists independent and reloads changed labels");
            source.withFileExtension("txt").replaceWithText("Waiting\nBounce\nHeld\n");
            first.reset(); second.reset();
            check(!lifetime.expired(), "processors retain shared sprite asset");
            plugin.resetCharacter();
            check(!lifetime.expired(), "one instance release keeps other instance valid");
            peer.resetCharacter();
            check(lifetime.expired(), "last instance release frees asset without cache pinning");
        }
        plugin.importSheet(source);
        check(plugin.moves().size() == 3 && plugin.moves()[2] == "Bounce", "sheet excludes Held from moves");
        {
            Image padded(Image::ARGB, 80, 20, true, SoftwareImageType());
            { Graphics g(padded); g.setColour(Colours::white);
              for (int i = 0; i < 8; ++i) g.fillRect(i * 10 + 3, i == 7 ? 8 : 10, 4, i == 7 ? 10 : 8); }
            const auto ink = dance::spriteRowInkBounds(padded, 1);
            check(ink.size() == 1 && ink[0] == Rectangle<int>(3, 8, 4, 10), "visible bounds ignore transparent padding and cover all eight frames");
            const auto content = plugin.characterContentBounds({0, 0, 240, 293}, true).getSmallestIntegerContainer().translated(300, 300);
            const auto label = dance::heldBpmBounds(content, {0, 0, 1920, 1080});
            check(!label.intersects(content) && label.getBottom() == content.getY() - 4, "BPM stays close to visible sprite without covering it");
            check(label.getY() > 300 - 32 - 12, "content anchoring lowers BPM from previous whole-window position");
        }
        {
            Image target(Image::ARGB, 256, 320, true, SoftwareImageType());
            { Graphics g(target); g.setOpacity(0); plugin.drawCharacter(g, target.getBounds().toFloat(), true); }
            int visiblePixels = 0;
            const Image::BitmapData data(target, Image::BitmapData::readOnly);
            for (int y = 0; y < data.height; ++y) for (int x = 0; x < data.width; ++x)
                if (data.getPixelColour(x, y).getAlpha() > 20) ++visiblePixels;
            check(visiblePixels > 100, "PNG renderer must reset inherited transparent paint opacity");
        }
        {
            const auto savedBlend = plugin.get("blend");
            plugin.displayMirror = false; plugin.displayRow = plugin.displayNextRow = 2;
            plugin.displayPhase = .9375;
            plugin.setCharacterHeld(true); plugin.set("blend", 0);
            const auto heldZero = renderCharacter(plugin);
            const auto heldReflection = renderCharacter(plugin, true);
            plugin.set("blend", 1);
            check(samePixels(heldZero, renderCharacter(plugin)), "Held ignores general Blend zero versus one");
            check(samePixels(heldReflection, renderCharacter(plugin, true)), "Held reflection uses the same independent blend");
            check(plugin.get("blend") == 1, "Held rendering does not change saved Blend parameter");
            plugin.setCharacterHeld(false); plugin.set("blend", .7f);
            check(samePixels(heldZero, renderCharacter(plugin)), "Held pixels match normal rendering at Blend 0.7");
            plugin.set("blend", 0); const auto normalZero = renderCharacter(plugin);
            plugin.set("blend", 1);
            check(!samePixels(normalZero, renderCharacter(plugin)), "ordinary animation still responds to general Blend");
            check(!samePixels(heldZero, normalZero), "Held has actual frame mixing even when general Blend is zero");
            plugin.set("blend", savedBlend);
        }
        { MemoryBlock state; plugin.getStateInformation(state); plugin.resetCharacter(); plugin.setStateInformation(state.getData(), static_cast<int>(state.getSize())); pump(80);
          check(plugin.moves().size() == 3, "state restores sprite path"); }
        plugin.importSheet(folder.getChildFile("missing.png"));
        check(plugin.moves().size() == 3, "failed import preserves current character");
        {
            const auto writeNames = [](const File& image, const String& label) {
                image.withFileExtension("txt").replaceWithText("Waiting\n" + label + "\nHeld\n");
            };
            const File bmp = folder.getChildFile("format-test.bmp");
            MemoryOutputStream bytes;
            const int stride = (sheet.getWidth() * 3 + 3) & ~3;
            bytes.writeByte('B'); bytes.writeByte('M'); bytes.writeInt(54 + stride * sheet.getHeight());
            bytes.writeInt(0); bytes.writeInt(54); bytes.writeInt(40);
            bytes.writeInt(sheet.getWidth()); bytes.writeInt(sheet.getHeight());
            bytes.writeShort(1); bytes.writeShort(24); bytes.writeInt(0);
            bytes.writeInt(stride * sheet.getHeight());
            bytes.writeInt(0); bytes.writeInt(0); bytes.writeInt(0); bytes.writeInt(0);
            for (int y = sheet.getHeight() - 1; y >= 0; --y) {
                for (int x = 0; x < sheet.getWidth(); ++x) {
                    const auto c = sheet.getPixelAt(x, y);
                    bytes.writeByte(static_cast<char>(c.getBlue())); bytes.writeByte(static_cast<char>(c.getGreen()));
                    bytes.writeByte(static_cast<char>(c.getRed()));
                }
                for (int i = sheet.getWidth() * 3; i < stride; ++i) bytes.writeByte(0);
            }
            check(bmp.replaceWithData(bytes.getData(), bytes.getDataSize()), "BMP fixture exports");
            writeNames(bmp, "BMP dance");
            plugin.importSheet(bmp);
            check(plugin.moves()[2] == "BMP dance", "BMP decodes and uses companion TXT");
            const auto bmpPixels = dance::readSpriteImage(bmp);
            check(bmpPixels.isValid() && bmpPixels.getPixelAt(8, 8).getRed() > 50, "BMP pixel data is visible");
            {
                const auto original = dance::loadSharedSprite(bmp);
                const auto stamp = bmp.getLastModificationTime();
                MemoryBlock originalBytes; check(bmp.loadFileAsData(originalBytes), "cache edit fixture reads");
                auto editedBytes = originalBytes;
                auto* data = static_cast<unsigned char*>(editedBytes.getData()); data[54] ^= 255;
                check(bmp.replaceWithData(editedBytes.getData(), editedBytes.getSize()), "same-size BMP edit saves");
                bmp.setLastModificationTime(stamp);
                const auto updated = dance::loadSharedSprite(bmp);
                check(original && updated && original != updated, "same-size same-timestamp edit invalidates image");
                const auto oldPixel = original->image.getPixelAt(0, original->image.getHeight() - 1);
                check(oldPixel != updated->image.getPixelAt(0, updated->image.getHeight() - 1), "new load sees edited pixels and active old image stays intact");
                check(updated == dance::loadSharedSprite(bmp), "new generation is shared on subsequent load");
                check(bmp.replaceWithData("invalid", 7), "corrupt cache fixture saves");
                check(!dance::loadSharedSprite(bmp), "corrupt file does not return stale cached image");
                check(original->image.getPixelAt(0, original->image.getHeight() - 1) == oldPixel, "decode failure leaves active image untouched");
                check(bmp.replaceWithData(originalBytes.getData(), originalBytes.getSize()), "cache fixture restores");
                check(!dance::loadSharedSprite(folder.getChildFile("cache-does-not-exist.png")), "missing file never returns shared image");
            }
            const File jpeg = folder.getChildFile("format-test.JPEG");
            MemoryOutputStream jpegBytes;
            check(JPEGImageFormat().writeImageToStream(sheet, jpegBytes), "JPEG fixture exports");
            check(jpeg.replaceWithData(jpegBytes.getData(), jpegBytes.getDataSize()), "JPEG fixture saves");
            writeNames(jpeg, "JPEG dance");
            plugin.importSheet(jpeg);
            check(plugin.moves()[2] == "JPEG dance", "JPEG decodes with case-insensitive extension");
            const File gif = folder.getChildFile("format-test.gif");
            MemoryOutputStream gifBytes;
            check(Base64::convertFromBase64(gifBytes, "R0lGODdhCAAKAIEAAAAAAP9QPAAAAAAAACwAAAAACAAKAAAIHQABBBBIMMDAgwQLFkSIUOFBhgkhGnQIgOJEiAEBADs="), "GIF fixture decodes");
            check(gif.replaceWithData(gifBytes.getData(), gifBytes.getDataSize()), "GIF fixture saves");
            gif.withFileExtension("txt").replaceWithText("GIF first\nGIF second\n");
            plugin.importSheet(gif);
            check(plugin.moves().size() == 3 && plugin.moves()[2] == "GIF second", "GIF sprite sheet decodes and exposes both rows");
            auto editor = std::unique_ptr<AudioProcessorEditor>(plugin.createEditor());
            auto* drop = dynamic_cast<FileDragAndDropTarget*>(editor.get());
            check(drop != nullptr && drop->isInterestedInFileDrag({source.getFullPathName()}), "editor accepts PNG file drag");
            check(drop->isInterestedInFileDrag({bmp.getFullPathName()}) && drop->isInterestedInFileDrag({gif.getFullPathName()}), "editor accepts BMP and GIF drag");
            check(!drop->isInterestedInFileDrag({source.getFullPathName(), bmp.getFullPathName()})
                  && !drop->isInterestedInFileDrag({source.withFileExtension("txt").getFullPathName()}), "multiple images and TXT-only drops rejected");
            drop->filesDropped({source.getFullPathName()}, 100, 200);
            check(plugin.moves()[2] == "Bounce", "actual file-drop handler imports PNG and names");
            const auto pathBeforeInvalid = plugin.state.state.getProperty("spritePath").toString();
            const File corrupt = folder.getChildFile("corrupt.bmp"); corrupt.replaceWithText("not a bitmap");
            plugin.importSheet(corrupt);
            check(plugin.state.state.getProperty("spritePath").toString() == pathBeforeInvalid, "corrupt image preserves current sprite");
            const File fallback = folder.getChildFile("fallback-no-labels.png");
            Image tenRows(Image::ARGB, 80, 100, true);
            { Graphics g(tenRows); g.fillAll(Colours::orange); }
            MemoryOutputStream fallbackBytes;
            check(PNGImageFormat().writeImageToStream(tenRows, fallbackBytes)
                  && fallback.replaceWithData(fallbackBytes.getData(), fallbackBytes.getDataSize()), "missing TXT fixture exports");
            plugin.importSheet(fallback);
            check(plugin.moves().size() == 10 && plugin.moves()[1] == "Waiting" && plugin.moves()[9] == "Dervish",
                  "missing TXT uses default ten-row names and excludes Held");
            check(plugin.status().contains("default 10-row"), "fallback layout assumption is reported");
            MemoryBlock fallbackState; plugin.getStateInformation(fallbackState); plugin.resetCharacter();
            plugin.setStateInformation(fallbackState.getData(), static_cast<int>(fallbackState.getSize())); pump(70);
            check(plugin.moves().size() == 10, "fallback sprite restores without external TXT");
            const File invalid = folder.getChildFile("no-labels-invalid.png");
            Image nineHigh(Image::ARGB, 80, 9, true); MemoryOutputStream invalidBytes;
            check(PNGImageFormat().writeImageToStream(nineHigh, invalidBytes)
                  && invalid.replaceWithData(invalidBytes.getData(), invalidBytes.getDataSize()), "invalid fallback fixture saves");
            plugin.importSheet(invalid);
            check(plugin.moves().size() == 10 && plugin.status().contains("provide a matching TXT"), "incompatible missing-TXT layout rejected");
            const File emptyTxt = folder.getChildFile("empty-labels.png");
            check(emptyTxt.replaceWithData(fallbackBytes.getData(), fallbackBytes.getDataSize()), "empty-TXT fixture saves");
            emptyTxt.withFileExtension("txt").replaceWithText("");
            plugin.importSheet(emptyTxt);
            check(plugin.moves().size() == 10 && plugin.status().contains("1 to 256"), "present but empty TXT is not silently replaced");
        }
        plugin.resetCharacter();
        AudioProcessor::setTypeOfNextNewPlugin(AudioProcessor::wrapperType_Standalone);
        {
            DanceProcessor startup;
            startup.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
            check(startup.get("speed") == 2 && startup.get("scale") == 1 && startup.get("blend") == 0, "startup overrides previously saved speed, size and blend");
            startup.set("speed", 3); startup.set("clockSource", 0);
            MemoryBlock next; startup.getStateInformation(next); startup.set("speed", 1); startup.set("clockSource", 1);
            startup.setStateInformation(next.getData(), static_cast<int>(next.getSize()));
            check(startup.get("speed") == 3 && startup.get("clockSource") == 0, "later state loads preserve chosen speed and sync mode");
        }
        DanceProcessor desktop;
        check(desktop.get("clockSource") == 1, "fresh standalone defaults to PC music");
        check(desktop.get("trayOnClose") == 0, "system tray mode defaults off");
        check(desktop.get("speed") == 2 && desktop.get("scale") == 1 && desktop.get("blend") == 0, "requested startup defaults");
        desktop.set("clockSource", 0);
        desktop.set("overlay", 0); desktop.set("channel", 8);
        desktop.importSheet(source);
        desktop.set("manualPlay", 0); desktop.set("mirror", 1);
        pump(70);
        check(desktop.displayRow == 0, "stopped character waits before hold");
        const auto waitingPhase = desktop.displayPhase;
        const auto waitingFrame = dance::frame(waitingPhase, 0).first;
        pump(180);
        check(desktop.displayRow == 0 && desktop.displayPhase != waitingPhase, "Waiting animates with local playback disabled");
        check(dance::frame(desktop.displayPhase, 0).first != waitingFrame, "Waiting advances sprite frame, not just phase");
        auto heldEditor = std::unique_ptr<AudioProcessorEditor>(desktop.createEditor());
        const auto event = [&](ModifierKeys modifiers, Point<float> position) {
            return MouseEvent(Desktop::getInstance().getMainMouseSource(), position, modifiers,
                1.0f, 0, 0, 0, 0, heldEditor.get(), heldEditor.get(), Time::getCurrentTime(),
                position, Time::getCurrentTime(), 1, false);
        };
        heldEditor->mouseDown(event(ModifierKeys(ModifierKeys::rightButtonModifier), {100, 200}));
        check(!desktop.isCharacterHeld(), "right click does not start Held");
        heldEditor->mouseDown(event(ModifierKeys(ModifierKeys::leftButtonModifier), {400, 200}));
        check(!desktop.isCharacterHeld(), "settings area does not start Held");
        heldEditor->mouseDown(event(ModifierKeys(ModifierKeys::leftButtonModifier), {100, 200}));
        check(desktop.isCharacterHeld(), "preview mouseDown starts Held");
        pump(70);
        check(desktop.displayRow == 2, "press selects final Held row");
        const auto heldPhase = desktop.displayPhase;
        pump(100);
        check(desktop.displayPhase != heldPhase, "Held animates while local playback is stopped");
        check(desktop.get("move") == 0 && desktop.get("mirror") == 1, "Held preserves normal motion parameters");
        heldEditor->mouseUp(event(ModifierKeys(), {100, 200})); pump(70);
        check(desktop.displayRow == 0, "release restores waiting row");
        heldEditor.reset();
        desktop.set("manualPlay", 1); desktop.set("sync", 0); desktop.set("move", 2); pump(70);
        desktop.setCharacterHeld(true); pump(70);
        desktop.setCharacterHeld(false); pump(70);
        check(desktop.displayRow == 1, "release restores selected dance while playing");
        desktop.resetCharacter(); desktop.set("manualPlay", 0); desktop.setCharacterHeld(true); pump(70);
        check(desktop.isCharacterHeld(), "built-in character supports held pose");
        desktop.setCharacterHeld(false);
        // Special roles are optional and identified by labels, not positions.
        source.withFileExtension("txt").replaceWithText("Count\n");
        desktop.importSheet(source); desktop.setCharacterHeld(true); pump(70);
        check(desktop.displayRow == 0, "single-row sheet falls back to its sole row");
        check(desktop.displayPhase == 0 && desktop.moves().size() == 2, "one ordinary row stays still without Waiting or Held");
        desktop.setCharacterHeld(false);
        source.withFileExtension("txt").replaceWithText("Bounce\nSpin\n");
        desktop.importSheet(source);
        check(desktop.moves().size() == 3 && desktop.moves()[2] == "Spin", "two ordinary rows are both selectable");
        desktop.set("move", 2); desktop.set("manualPlay", 1); pump(70);
        check(desktop.displayRow == 1, "last ordinary row is not reserved for Held");
        desktop.setCharacterHeld(true); pump(70);
        const auto ordinaryHeldPhase = desktop.displayPhase;
        pump(120);
        check(desktop.displayRow == 1 && desktop.displayPhase != ordinaryHeldPhase, "drag without Held continues ordinary animation");
        check(desktop.displayMirror, "drag without Held preserves mirror");
        desktop.displayPhase = .9375; desktop.set("blend", 0);
        const auto missingHeld = renderCharacter(desktop);
        desktop.setCharacterHeld(false);
        check(samePixels(missingHeld, renderCharacter(desktop)), "sheet without Held keeps ordinary Blend while pressed");
        desktop.setCharacterHeld(false); desktop.set("manualPlay", 0); pump(70);
        check(desktop.displayRow == 1 && desktop.displayPhase == 0, "no Waiting uses selected ordinary still frame");
        source.withFileExtension("txt").replaceWithText(" hOlD \nSpin\n iDlE \n");
        desktop.importSheet(source); pump(70);
        check(desktop.moves().size() == 3 && desktop.moves()[1] == "Spin", "Held excluded regardless of position and case");
        check(desktop.displayRow == 2, "named Idle can appear after ordinary animation");
        const auto reorderedIdlePhase = desktop.displayPhase;
        pump(120);
        check(desktop.displayPhase != reorderedIdlePhase, "named Idle animates while stopped");
        desktop.setCharacterHeld(true); pump(70);
        check(desktop.displayRow == 0, "named Hold need not be the last row");
        desktop.setCharacterHeld(false); desktop.set("move", 1); desktop.set("manualPlay", 1); pump(70);
        check(desktop.displayRow == 1, "selection maps to original sprite row after excluding Held");
        desktop.set("manualPlay", 0);
        source.withFileExtension("txt").replaceWithText("Waiting\n");
        desktop.importSheet(source); pump(70);
        const auto singleWaitingPhase = desktop.displayPhase;
        pump(120);
        check(desktop.displayRow == 0 && desktop.displayPhase != singleWaitingPhase, "single Waiting row animates without Held");
        source.withFileExtension("txt").replaceWithText("Held\n");
        desktop.importSheet(source);
        check(desktop.moves()[1] == "Waiting", "Held-only file is rejected without losing current character");
        desktop.setCharacterHeld(false); desktop.resetCharacter();
        check(desktop.get("receiveMove") == 0, "MOVE receiving defaults off");
        desktop.set("clockSource", 2); desktop.set("sync", 0); desktop.set("move", 1);
        plugin.set("move", 3); plugin.set("sync", 0);
        plugin.set("channel", 8); plugin.set("broadcast", 1);
        plugin.processBlock(audio, midi);
        pump(180);
        check(desktop.status().contains("Following DAW"), "desktop receives local DAW packets");
        check(std::abs(desktop.displayBpm - 143) < .01, "desktop uses received BPM");
        check(desktop.displayRow == 0 && desktop.get("move") == 1, "MOVE off keeps app selection while linked");
        desktop.set("receiveMove", 1); pump(100);
        check(desktop.displayRow == 2 && desktop.get("move") == 1, "MOVE on follows sender without overwriting local selection");
        MemoryBlock moveReceiveState; desktop.getStateInformation(moveReceiveState);
        desktop.set("receiveMove", 0); desktop.set("move", 2); pump(100);
        check(desktop.displayRow == 1 && std::abs(desktop.displayBpm - 143) < .01, "MOVE off permits local changes while tempo remains linked");
        desktop.setStateInformation(moveReceiveState.getData(), static_cast<int>(moveReceiveState.getSize())); pump(100);
        check(desktop.get("receiveMove") == 1 && desktop.displayRow == 2, "MOVE receive preference persists");
        desktop.set("receiveMove", 0);
        plugin.set("broadcast", 0); pump(900);
        check(desktop.status().contains("Waiting for DAW"), "disconnect falls back to local clock");
        check(std::abs(desktop.displayBpm - desktop.get("bpm")) < .01, "fallback uses local BPM");
        const auto settingsWindows = [] {
            Array<DocumentWindow*> result;
            auto& desktop = Desktop::getInstance();
            for (int i = 0; i < desktop.getNumComponents(); ++i)
                if (auto* w = dynamic_cast<DocumentWindow*>(desktop.getComponent(i)); w && w->getName() == "Dance Companion settings") result.add(w);
            return result;
        };
        {
            TestEditorHost host;
            AudioProcessor::setTypeOfNextNewPlugin(AudioProcessor::wrapperType_VST3);
            DanceProcessor settings;
            settings.set("overlay", 0); settings.set("clockSource", 0);
            settings.getVST3ClientExtensions()->setIComponentHandler(&host);
            settings.showSettings();
            check(host.requests == 1 && settingsWindows().isEmpty(), "supported VST3 host opens its own editor");
            host.response = Steinberg::kNotImplemented;
            settings.showSettings();
            check(settingsWindows().size() == 1 && settingsWindows()[0]->isVisible(), "unsupported host falls back to owned settings window");
            auto* fallback = settingsWindows()[0];
            settings.showSettings();
            check(settingsWindows().size() == 1 && settingsWindows()[0] == fallback, "repeated View settings reuses window");
            fallback->closeButtonPressed();
            check(!fallback->isVisible(), "settings close hides only the settings window");
            settings.showSettings();
            check(fallback->isVisible(), "View settings reopens hidden fallback");
            std::unique_ptr<AudioProcessorEditor> hostEditor(settings.createEditor());
            check(settingsWindows().isEmpty(), "host-created editor replaces fallback without duplicate windows");
            settings.getVST3ClientExtensions()->setIComponentHandler(nullptr);
            check(host.references == 1, "host editor bridge balances retained interface references");
        }
        check(settingsWindows().isEmpty(), "processor destruction releases fallback settings window");
        {
            AudioProcessor::setTypeOfNextNewPlugin(AudioProcessor::wrapperType_Standalone);
            DanceProcessor settings; settings.set("overlay", 0); settings.set("clockSource", 0);
            std::unique_ptr<AudioProcessorEditor> editor(settings.createEditor());
            DocumentWindow window("Standalone settings test", Colours::black, DocumentWindow::closeButton);
            window.setContentNonOwned(editor.get(), true);
            window.setVisible(false);
            settings.showSettings();
            check(window.isVisible() && settingsWindows().isEmpty(), "standalone View settings restores existing application window");
            ToggleButton* closeToggle = nullptr;
            ToggleButton* receiveMoveToggle = nullptr;
            ResettableSlider* speedControl = nullptr;
            ResettableSlider* channelControl = nullptr;
            for (auto* child : editor->getChildren()) {
                if (auto* toggle = dynamic_cast<ToggleButton*>(child); toggle && toggle->getButtonText() == "System tray mode") closeToggle = toggle;
                if (auto* toggle = dynamic_cast<ToggleButton*>(child); toggle && toggle->getButtonText() == "Follow MOVE") receiveMoveToggle = toggle;
                if (auto* slider = dynamic_cast<ResettableSlider*>(child)) {
                    if (slider->getComponentID() == "speed") speedControl = slider;
                    if (slider->getComponentID() == "channel") channelControl = slider;
                }
            }
            check(closeToggle && receiveMoveToggle && speedControl && channelControl, "standalone close toggle and numeric fields exist");
            receiveMoveToggle->setToggleState(true, sendNotificationSync);
            check(settings.get("receiveMove") == 1, "Follow MOVE checkbox controls receiver preference");
            closeToggle->setToggleState(true, sendNotificationSync);
            check(settings.get("trayOnClose") == 1, "settings checkbox updates shared close policy");
            MemoryBlock closeState; settings.getStateInformation(closeState);
            settings.set("trayOnClose", 0);
            settings.setStateInformation(closeState.getData(), static_cast<int>(closeState.getSize()));
            check(settings.get("trayOnClose") == 1, "close policy persists through state save and reload");
            check(!dance::hideToTrayInsteadOfClosing(window, false, true), "disabled close policy delegates normal close");
            check(dance::hideToTrayInsteadOfClosing(window, settings.get("trayOnClose") > .5f, true), "enabled close policy consumes close request");
            pump(100);
            check(!window.isVisible(), "close policy hides settings window for tray");
            settings.showSettings(); pump(70);
            check(window.isVisible() && !window.isMinimised(), "View settings restores hidden settings window");
            check(!dance::hideToTrayInsteadOfClosing(window, true, false) && window.isVisible(), "unavailable tray never hides settings window");
            settings.set("speed", 1.234567f); pump(70);
            check(speedControl->getTextFromValue(speedControl->getValue()) == "1", "resting numeric display rounds to integer");
            SliderValueLabel* speedLabel = nullptr;
            SliderValueLabel* channelLabel = nullptr;
            for (auto* child : speedControl->getChildren()) if (auto* label = dynamic_cast<SliderValueLabel*>(child)) speedLabel = label;
            for (auto* child : channelControl->getChildren()) if (auto* label = dynamic_cast<SliderValueLabel*>(child)) channelLabel = label;
            check(speedLabel && channelLabel, "sliders use precision-aware editor labels");
            const auto originalSpeed = settings.get("speed");
            speedLabel->showEditor();
            check(speedLabel->getCurrentTextEditor() && speedLabel->getCurrentTextEditor()->getText() == "1.23", "click editor shows exactly two decimals");
            speedLabel->hideEditor(false);
            check(settings.get("speed") == originalSpeed, "opening and closing editor preserves full parameter precision");
            speedLabel->showEditor();
            auto* textEditor = speedLabel->getCurrentTextEditor();
            textEditor->setText("1.25", false);
            textEditor->keyPressed(KeyPress(KeyPress::returnKey));
            pump(50);
            check(std::abs(settings.get("speed") - 1.25f) < .0001f && speedLabel->getText() == "1", "two-decimal edit commits while resting label stays integer");
            speedLabel->showEditor();
            textEditor = speedLabel->getCurrentTextEditor(); textEditor->setText("1", false);
            textEditor->keyPressed(KeyPress(KeyPress::returnKey)); pump(40);
            check(settings.get("speed") == 1, "typing displayed integer still commits an exact integer value");
            speedLabel->showEditor();
            textEditor = speedLabel->getCurrentTextEditor(); textEditor->setText("3.50", false);
            textEditor->keyPressed(KeyPress(KeyPress::escapeKey)); pump(40);
            check(settings.get("speed") == 1, "Escape discards numeric edit");
            speedLabel->showEditor();
            textEditor = speedLabel->getCurrentTextEditor(); textEditor->selectAll(); textEditor->insertTextAtCaret("2.9876");
            check(textEditor->getText() == "2.98", "typed and pasted fractional digits are limited to two");
            textEditor->keyPressed(KeyPress(KeyPress::escapeKey));
            channelLabel->showEditor();
            check(channelLabel->getCurrentTextEditor() && channelLabel->getCurrentTextEditor()->getText() == "1", "integer channel remains integer during editing");
            channelLabel->hideEditor(true);
            window.clearContentComponent();
        }
        const Array<Rectangle<int>> monitors{Rectangle<int>(0, 0, 1920, 1040), Rectangle<int>(-1920, 0, 1920, 1080)};
        const Rectangle<int> leftBounds(-1500, 200, 240, 293);
        check(dance::visibleWindowBounds(leftBounds, monitors) == leftBounds, "negative secondary monitor coordinates preserved");
        const Array<Rectangle<int>> singleMonitor{Rectangle<int>(0, 0, 1920, 1040)};
        check(singleMonitor[0].contains(dance::visibleWindowBounds(leftBounds, singleMonitor)), "removed monitor recovers window to visible area");
        const Rectangle<int> edgePlacement(1900, 1000, 720, 878);
        check(dance::visibleWindowBounds(edgePlacement, singleMonitor) == edgePlacement, "partially offscreen character is not forced inward");
        const Rectangle<int> oversized(100, 100, 720, 878);
        check(dance::visibleWindowBounds(oversized, {Rectangle<int>(0, 0, 640, 480)}) == oversized, "oversized partial placement is preserved");
        check(!dance::savedPosition("nan 5") && !dance::savedPosition("99999999999 5") && !dance::savedPosition("20"), "malformed saved coordinates rejected");
        check(dance::savedPosition("-1500 200") == std::optional<Point<int>>({-1500, 200}), "saved negative coordinates parse");
        const auto findCharacter = []() -> Component* {
            auto& nativeDesktop = Desktop::getInstance();
            for (int i = 0; i < nativeDesktop.getNumComponents(); ++i)
                if (auto* c = nativeDesktop.getComponent(i); c->getName() == "Dance Companion character") return c;
            return nullptr;
        };
        for (auto wrapper : {AudioProcessor::wrapperType_VST3, AudioProcessor::wrapperType_Standalone}) {
            MemoryBlock positionedState;
            Point<int> savedPoint;
            {
                AudioProcessor::setTypeOfNextNewPlugin(wrapper);
                DanceProcessor positioned;
                positioned.set("clockSource", 0);
                const auto area = Desktop::getInstance().getDisplays().getPrimaryDisplay()->userBounds.toNearestInt();
                const auto start = area.getPosition() + Point<int>(80, 80);
                positioned.state.state.setProperty("characterPosition", String(start.x) + " " + String(start.y), nullptr);
                auto legacyPosition = positioned.state.copyState();
                legacyPosition.removeChild(legacyPosition.getChildWithProperty("id", "positionX"), nullptr);
                legacyPosition.removeChild(legacyPosition.getChildWithProperty("id", "positionY"), nullptr);
                MemoryBlock legacyBytes;
                AudioProcessor::copyXmlToBinary(*legacyPosition.createXml(), legacyBytes);
                positioned.setStateInformation(legacyBytes.getData(), static_cast<int>(legacyBytes.getSize()));
                check(roundToInt(positioned.get("positionX")) == start.x && roundToInt(positioned.get("positionY")) == start.y, "legacy position migrates to host parameters");
                pump(80);
                auto* window = findCharacter();
                check(window != nullptr && window->getPosition() == start, "native character restores stored position on creation");
                struct Changes : ComponentListener {
                    int count = 0;
                    void componentMovedOrResized(Component&, bool, bool) override { ++count; }
                } changes;
                // Model the one-pixel native size rounding seen at fractional DPI.
                // Animation must not keep forcing the unrounded logical height back.
                window->setSize(window->getWidth(), window->getHeight() - 1);
                pump(100); // Let the native peer finish its asynchronous size adjustment first.
                window->addComponentListener(&changes);
                pump(350);
                check(changes.count <= 1, "animation must not repeatedly undo native size rounding");
                changes.count = 0;
                const auto settledBounds = window->getBounds();
                pump(350);
                check(changes.count == 0 && window->getBounds() == settledBounds,
                      "animation refresh leaves settled native window position and size unchanged");
                window->removeComponentListener(&changes);
                const auto automated = start + Point<int>(23, 17);
                positioned.set("positionX", static_cast<float>(automated.x));
                positioned.set("positionY", static_cast<float>(automated.y));
                pump(100);
                check(window->getPosition() == automated, "host position parameters move native character");
                check(dance::savedPosition(positioned.state.state.getProperty("characterPosition").toString()) == automated, "automated coordinates update saved position");
                savedPoint = start + Point<int>(50, 30);
                window->setTopLeftPosition(savedPoint);
                check(roundToInt(positioned.get("positionX")) == savedPoint.x && roundToInt(positioned.get("positionY")) == savedPoint.y, "native drag coordinates update automation parameters");
                positioned.getStateInformation(positionedState);
                check(dance::savedPosition(positioned.state.state.getProperty("characterPosition").toString()) == savedPoint, "moving native window updates saved state");
                window->setTopLeftPosition(start);
                positioned.setStateInformation(positionedState.getData(), static_cast<int>(positionedState.getSize()));
                pump(80);
                check(window->getPosition() == savedPoint, "state reload repositions an existing native window");
                positioned.centreCharacter();
                check(dance::savedPosition(positioned.state.state.getProperty("characterPosition").toString()) == window->getPosition(), "Reposition updates persisted coordinates");
                if (wrapper == AudioProcessor::wrapperType_Standalone) {
                    positioned.set("reflect", 1);
                    const auto preview = window->createComponentSnapshot(window->getLocalBounds(), true);
                    FileOutputStream stream(folder.getChildFile("animation-reflection-preview.png"));
                    check(PNGImageFormat().writeImageToStream(preview, stream), "full character reflection renderer exports");
                }
            }
            AudioProcessor::setTypeOfNextNewPlugin(wrapper);
            DanceProcessor reopened;
            reopened.setStateInformation(positionedState.getData(), static_cast<int>(positionedState.getSize()));
            pump(80);
            check(findCharacter() != nullptr && findCharacter()->getPosition() == savedPoint, "new instance restores serialized position");
            check(reopened.get("clockSource") == 0, "saved mode is preserved instead of forcing fresh default");
        }
        {
            AudioProcessor::setTypeOfNextNewPlugin(AudioProcessor::wrapperType_VST3);
            DanceProcessor linked;
            linked.set("clockSource", 0);
            check(linked.get("onDesktop") == 1, "On desktop defaults on for existing display behaviour");
            linked.set("onDesktop", 0); pump(70);
            check(findCharacter() && findCharacter()->isVisible(), "unknown host does not hide character");
            DocumentWindow host("Native host policy test", Colours::black, DocumentWindow::allButtons);
            host.setBounds(120, 120, 800, 620); host.setVisible(true);
            std::unique_ptr<AudioProcessorEditor> embedded(linked.createEditor());
            ToggleButton* onDesktopToggle = nullptr;
            for (auto* child : embedded->getChildren())
                if (auto* toggle = dynamic_cast<ToggleButton*>(child); toggle && toggle->getButtonText() == "On desktop") onDesktopToggle = toggle;
            check(onDesktopToggle != nullptr, "VST3 settings expose On desktop checkbox");
            embedded->addToDesktop(0, host.getPeer()->getNativeHandle());
            embedded->setVisible(true); pump(120);
            onDesktopToggle->setToggleState(true, sendNotificationSync);
            check(linked.get("onDesktop") == 1, "On desktop checkbox changes shared parameter");
            host.setMinimised(true); pump(150);
            check(host.isMinimised(), "native test host minimises");
            check(findCharacter()->isVisible(), "On desktop on keeps character visible with minimised host");
            linked.set("onDesktop", 0); pump(100);
            check(!findCharacter()->isVisible(), "On desktop off hides character with minimised host");
            host.setMinimised(false); pump(120);
            check(findCharacter()->isVisible(), "restored host restores character visibility");
            embedded.reset(); pump(80);
            check(findCharacter()->isVisible(), "closing plugin editor alone keeps character visible");
            host.setMinimised(true); pump(120);
            check(!findCharacter()->isVisible(), "host tracking survives editor destruction");
            host.setMinimised(false); pump(100);
            linked.set("visible", 0); linked.set("onDesktop", 1); pump(70);
            check(!findCharacter()->isVisible(), "On desktop never overrides explicit hide");
            linked.set("visible", 1); linked.set("onDesktop", 0);
            MemoryBlock policyState; linked.getStateInformation(policyState);
            linked.set("onDesktop", 1);
            linked.setStateInformation(policyState.getData(), static_cast<int>(policyState.getSize()));
            check(linked.get("onDesktop") == 0, "On desktop preference persists");
            auto legacy = linked.state.copyState();
            legacy.removeChild(legacy.getChildWithProperty("id", "onDesktop"), nullptr);
            MemoryBlock legacyBytes; AudioProcessor::copyXmlToBinary(*legacy.createXml(), legacyBytes);
            linked.setStateInformation(legacyBytes.getData(), static_cast<int>(legacyBytes.getSize()));
            check(linked.get("onDesktop") == 1, "legacy projects retain always-visible policy");
        }
        for (auto wrapper : {AudioProcessor::wrapperType_VST3, AudioProcessor::wrapperType_Standalone}) {
            AudioProcessor::setTypeOfNextNewPlugin(wrapper);
            auto preferenceInstance = std::make_unique<DanceProcessor>(); auto& preference = *preferenceInstance;
            preference.set("overlay", 0); preference.set("clockSource", 0);
            check(preference.get("showHeldBpm") == 1, "held BPM defaults enabled in both app types");
            std::unique_ptr<AudioProcessorEditor> editor(preference.createEditor());
            ToggleButton* toggle = nullptr;
            for (auto* child : editor->getChildren())
                if (auto* button = dynamic_cast<ToggleButton*>(child); button && button->getButtonText() == "Show BPM on hold") toggle = button;
            check(toggle != nullptr, "settings expose held BPM preference");
            toggle->setToggleState(false, sendNotificationSync);
            check(preference.get("showHeldBpm") == 0, "checkbox disables held BPM");
            check(dance::applyCharacterMenuChoice(preference, dance::heldBpmMenuItem), "character menu accepts held BPM toggle");
            pump(70);
            check(preference.get("showHeldBpm") == 1 && toggle->getToggleState(), "popup and settings preference stay in sync");
            dance::applyCharacterMenuChoice(preference, dance::heldBpmMenuItem);
            MemoryBlock data; preference.getStateInformation(data);
            preference.set("showHeldBpm", 1);
            preference.setStateInformation(data.getData(), static_cast<int>(data.getSize()));
            check(preference.get("showHeldBpm") == 0, "disabled held BPM preference survives save and reload");
            auto legacy = preference.state.copyState();
            legacy.removeChild(legacy.getChildWithProperty("id", "showHeldBpm"), nullptr);
            MemoryBlock legacyData; AudioProcessor::copyXmlToBinary(*legacy.createXml(), legacyData);
            preference.setStateInformation(legacyData.getData(), static_cast<int>(legacyData.getSize()));
            check(preference.get("showHeldBpm") == 1, "legacy settings retain enabled BPM behaviour");
        }
        {
            check(dance::heldBpmMessage(128) == "128 BPM", "held BPM omits unnecessary decimals");
            check(dance::heldBpmMessage(128.16) == "128.2 BPM", "held BPM rounds to one fractional digit");
            check(dance::heldBpmMessage(0) == "BPM: ---" && dance::heldBpmMessage(std::numeric_limits<double>::quiet_NaN()) == "BPM: ---", "unavailable BPM uses placeholder");
            dance::HoldBpmState hold;
            hold.begin(10);
            check(!hold.update(10.1, true), "BPM waits briefly after actual press time");
            check(hold.update(10.13, true), "BPM appears after 120 ms without old 300 ms delay");
            check(!hold.update(10.2, false), "release cancels BPM");
            hold.begin(20);
            check(!hold.update(20.01, true), "new press starts a fresh timestamp");
            check(!hold.update(21, true, false), "disabled preference blocks BPM even during long hold");
            check(!hold.update(22, true) && hold.update(22.13, true), "reenabling starts a fresh short delay");
            hold.reset();
            check(!hold.update(30, true), "cleanup resets hold timing");
            const Rectangle<int> screen(0, 0, 1920, 1080);
            const Rectangle<int> characterBox(300, 300, 240, 293);
            const auto above = dance::heldBpmBounds(characterBox, screen);
            check(!above.intersects(characterBox) && above.getBottom() == characterBox.getY() - 4, "BPM leaves a compact gap above provided visible bounds");
            check(screen.contains(above), "normal BPM placement stays on monitor");
            for (const auto box : {Rectangle<int>(0, 0, 240, 293), Rectangle<int>(1800, 0, 240, 293), Rectangle<int>(0, 0, 240, 1070)}) {
                const auto bounds = dance::heldBpmBounds(box, screen);
                check(!bounds.intersects(box) && screen.contains(bounds), "screen edge placement falls below or beside without covering character");
            }
            const Rectangle<int> leftScreen(-1920, 0, 1920, 1080), leftCharacter(-1800, 200, 240, 293);
            check(leftScreen.contains(dance::heldBpmBounds(leftCharacter, leftScreen)), "BPM placement handles negative monitor coordinates");
            {
                auto text = std::make_unique<dance::CharacterText>(String(), Point<int>(300, 300));
                Component::SafePointer<dance::CharacterText> lifetime(text.get());
                text->updateHeldBpm(128, {300, 300, 240, 293}, {0, 0, 1920, 1080}, true);
                const auto anchor = text->getPosition();
                text->update(10, true);
                check(text->message() == "128 BPM" && !text->expired() && text->opacity() == 1 && text->isVisible(), "held BPM remains readable beyond normal greeting lifetime");
                text->updateHeldBpm(142.36, {320, 330, 240, 293}, {0, 0, 1920, 1080}, false);
                check(text->message() == "142.4 BPM" && text->getPosition() == anchor + Point<int>(20, 30), "held BPM refreshes value and follows dragged character");
                check(!text->getWantsKeyboardFocus() && !text->hitTest(10, 10), "held BPM shares greeting input-through style");
                text.reset();
                check(lifetime == nullptr, "held BPM peer is destroyed on cleanup");
            }
            check(dance::fileReaction({}, 0).isEmpty(), "empty file drop has no reaction");
            const StringArray files{folder.getChildFile("song.wav").getFullPathName()};
            check(dance::fileReaction(files, 0) == "Ooh, what's this?", "musical generic drop phrase is original wording");
            check(dance::fileReaction(files, 1) == "song.wav", "file reaction uses basename without full path");
            check(dance::fileReaction({folder.getChildFile("first.wav").getFullPathName(), folder.getChildFile("second.wav").getFullPathName()}, 2) == "first.wav", "multiple files use first basename");
            {
                dance::CharacterText text("Ready to sing?", {300, 300});
                const auto initial = text.getPosition();
                check(!text.getWantsKeyboardFocus() && !text.hitTest(10, 10), "reaction text never takes focus or mouse clicks");
                text.update(.2, true);
                check(text.opacity() == 1 && text.getPosition() == initial, "reaction starts with stationary readable text");
                text.update(.5, true);
                check(text.opacity() > 0 && text.opacity() < 1 && text.getY() < initial.y, "reaction rises and fades");
                text.update(1, true);
                check(text.expired() && !text.isVisible(), "reaction hides at end of lifetime");
            }
            const auto findReaction = []() -> dance::CharacterText* {
                auto& desktop = Desktop::getInstance();
                for (int i = 0; i < desktop.getNumComponents(); ++i)
                    if (auto* text = dynamic_cast<dance::CharacterText*>(desktop.getComponent(i))) return text;
                return nullptr;
            };
            AudioProcessor::setTypeOfNextNewPlugin(AudioProcessor::wrapperType_Standalone);
            auto companionInstance = std::make_unique<DanceProcessor>(); auto& companion = *companionInstance;
            companion.set("clockSource", 0); pump(100);
            auto* character = findCharacter(); check(character != nullptr, "reaction test creates character");
            const auto characterBounds = character->getBounds();
            check(findReaction() == nullptr, "greeting waits before appearing");
            pump(750);
            check(findReaction() && findReaction()->message() == "Ready to sing?", "character creation shows new musical greeting");
            check(character->getBounds() == characterBounds, "floating text does not change character bounds");
            auto* target = dynamic_cast<FileDragAndDropTarget*>(character);
            check(target && target->isInterestedInFileDrag(files), "character accepts file drops for text response");
            const auto pathBefore = companion.state.state.getProperty("spritePath").toString();
            target->filesDropped(files, 20, 20);
            check(findReaction() && (findReaction()->message() == "song.wav" || findReaction()->message() == "Ooh, what's this?"), "actual character drop callback shows new wording or basename");
            check(companion.state.state.getProperty("spritePath").toString() == pathBefore, "character file drop does not replace sprite");
            companion.set("clickThrough", 1);
            check(!target->isInterestedInFileDrag(files), "click-through character ignores file drops");
            companion.set("clickThrough", 0);
            companion.set("overlay", 0); pump(70);
            check(findReaction() == nullptr, "hiding character releases reaction text");
            companion.set("overlay", 1); pump(70);
            check(findReaction() == nullptr, "showing existing character does not repeat greeting");
            const auto reactionSheet = folder.getChildFile("reaction-sheet.png");
            check(source.copyFileTo(reactionSheet), "reaction image fixture copies");
            reactionSheet.withFileExtension("txt").replaceWithText("Waiting\nBounce\nHeld\n");
            companion.importSheet(reactionSheet); pump(800);
            check(findReaction() && findReaction()->message() == "Ready to sing?", "successful image import schedules greeting");
            pump(1300);
            check(findReaction() == nullptr, "processor removes expired reaction peer");
            companion.importSheet(folder.getChildFile("reaction-missing.png")); pump(800);
            check(findReaction() == nullptr, "failed import never schedules greeting");
            target->filesDropped(files, 20, 20);
            check(findReaction() != nullptr, "drop creates replacement reaction peer");
            companionInstance.reset();
            check(findReaction() == nullptr, "processor destruction removes reaction peer");
        }
        if (argc > 2) {
            AudioPluginFormatManager formats;
            auto vst = std::make_unique<VST3PluginFormat>();
            OwnedArray<PluginDescription> descriptions;
            vst->findAllTypesForFile(descriptions, String(argv[2]));
            check(!descriptions.isEmpty(), "compiled VST3 scans successfully");
            formats.addFormat(std::move(vst));
            String error;
            auto instance = formats.createPluginInstance(*descriptions[0], 48000, 512, error);
            check(instance != nullptr, ("compiled VST3 instantiates: " + error).toRawUTF8());
            for (auto* parameter : instance->getParameters())
                if (parameter->getName(100) == "Sync source") check(parameter->getValue() == 1 && parameter->getDefaultValue() == 1, "compiled VST3 defaults to DAW sync");
            for (auto* parameter : instance->getParameters()) if (parameter->getName(100) == "Desktop character") parameter->setValueNotifyingHost(0);
            for (auto* parameter : instance->getParameters()) if (parameter->getName(100) == "Sync source") parameter->setValueNotifyingHost(0);
            instance->prepareToPlay(48000, 512); instance->setPlayHead(&head);
            instance->processBlock(audio, midi);
            check(audio.getMagnitude(0, audio.getNumSamples()) == 0, "compiled VST3 outputs silence");
            MemoryBlock state; instance->getStateInformation(state);
            check(state.getSize() > 0, "compiled VST3 exports state");
            instance->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
            instance->setPlayHead(nullptr); instance->releaseResources();
            std::cout << "Compiled VST3 scan, instantiate, process, and state checks passed\n";
        }
        plugin.setPlayHead(nullptr);
        std::cout << "Processor silence, host clock, MIDI, state, sprite, rendering, Waiting/Held/release, DAW link, and disconnect checks passed\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
