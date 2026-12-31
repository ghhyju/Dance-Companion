#include "Plugin.h"
#include "CloseBehaviour.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_plugin_client/detail/juce_PluginUtilities.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
// The client include defines Component as a compatibility macro.
#undef Component

namespace {
class DanceTrayIcon final : public juce::SystemTrayIconComponent {
public:
    std::function<void()> openSettings;
    DanceTrayIcon() {
        juce::Image image(juce::Image::ARGB, 32, 32, true);
        juce::Graphics g(image);
        g.setColour(juce::Colour(0xffa6f2cc));
        g.fillRoundedRectangle(3, 8, 26, 22, 8);
        g.fillEllipse(5, 1, 7, 15); g.fillEllipse(20, 1, 7, 15);
        g.setColour(juce::Colour(0xff253544));
        g.fillEllipse(10, 15, 3, 5); g.fillEllipse(20, 15, 3, 5);
        setIconImage(image, image);
        setIconTooltip("Dance Companion");
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (!e.mods.isPopupMenu()) { if (openSettings) openSettings(); return; }
        juce::PopupMenu menu;
        menu.addItem(1, "View settings");
        menu.addItem(2, "Quit Dance Companion");
        const juce::Component::SafePointer<DanceTrayIcon> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options(), [safe](int choice) {
            if (!safe) return;
            if (choice == 1 && safe->openSettings) safe->openSettings();
            if (choice == 2) if (auto* app = juce::JUCEApplicationBase::getInstance()) app->systemRequestedQuit();
        });
    }
};
class DanceStandaloneWindow final : public juce::StandaloneFilterWindow, private juce::Timer {
public:
    using juce::StandaloneFilterWindow::StandaloneFilterWindow;
    ~DanceStandaloneWindow() override { stopTimer(); tray.reset(); }
    void monitorTrayMode() { refreshTray(); startTimerHz(10); }
    void closeButtonPressed() override {
        refreshTray();
        if (auto* processor = dynamic_cast<DanceProcessor*>(getAudioProcessor());
            processor != nullptr && dance::hideToTrayInsteadOfClosing(*this,
                processor->get("trayOnClose") > .5f, tray != nullptr && tray->getNativeHandle() != nullptr)) {
            pluginHolder->savePluginState();
            return;
        }
        juce::StandaloneFilterWindow::closeButtonPressed();
    }
private:
    void timerCallback() override { refreshTray(); }
    void refreshTray() {
        auto* processor = dynamic_cast<DanceProcessor*>(getAudioProcessor());
        const bool enabled = processor != nullptr && processor->get("trayOnClose") > .5f;
        if (enabled && !tray) {
            tray = std::make_unique<DanceTrayIcon>();
            const juce::Component::SafePointer<DanceStandaloneWindow> safe(this);
            tray->openSettings = [safe] {
                if (safe) if (auto* p = dynamic_cast<DanceProcessor*>(safe->getAudioProcessor())) p->showSettings();
            };
        } else if (!enabled && tray) {
            if (!isVisible() && processor != nullptr) processor->showSettings();
            tray.reset();
        }
    }
    std::unique_ptr<DanceTrayIcon> tray;
};

class DanceStandaloneApp final : public juce::JUCEApplication {
public:
    DanceStandaloneApp() {
        juce::PropertiesFile::Options options;
        options.applicationName = JucePlugin_Name;
        options.filenameSuffix = ".settings";
        options.osxLibrarySubFolder = "Application Support";
        properties.setStorageParameters(options);
    }
    const juce::String getApplicationName() override { return JucePlugin_Name; }
    const juce::String getApplicationVersion() override { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override { return true; }
    void anotherInstanceStarted(const juce::String&) override {}
    void initialise(const juce::String&) override {
        auto holder = std::make_unique<juce::StandalonePluginHolder>(properties.getUserSettings(), false);
        if (juce::Desktop::getInstance().getDisplays().displays.isEmpty()) {
            headless = std::move(holder);
            return;
        }
        window = std::make_unique<DanceStandaloneWindow>(getApplicationName(), juce::Colour(0xff151a22), std::move(holder));
        window->setVisible(true);
        window->monitorTrayMode();
    }
    void shutdown() override {
        headless.reset(); window.reset(); properties.saveIfNeeded();
    }
    void systemRequestedQuit() override {
        if (headless) headless->savePluginState();
        if (window) window->pluginHolder->savePluginState();
        if (juce::ModalComponentManager::getInstance()->cancelAllModalComponents()) {
            juce::Timer::callAfterDelay(100, [] {
                if (auto* app = juce::JUCEApplicationBase::getInstance()) app->systemRequestedQuit();
            });
        } else quit();
    }
private:
    juce::ApplicationProperties properties;
    std::unique_ptr<DanceStandaloneWindow> window;
    std::unique_ptr<juce::StandalonePluginHolder> headless;
};
}
JUCE_CREATE_APPLICATION_DEFINE(DanceStandaloneApp)
