#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <cmath>

class ResettableSlider final : public juce::Slider {
public:
    void bind(juce::RangedAudioParameter& p) {
        parameter = &p;
        setComponentID(p.paramID);
        setName(p.getName(64));
        setTooltip("Right-click the slider to reset to its default value");
    }
    void resetToDefault() {
        if (parameter == nullptr) return;
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost(parameter->getDefaultValue());
        parameter->endChangeGesture();
    }
    juce::String getTextFromValue(double value) override { return juce::String(juce::roundToInt(value)); }
    int editingDecimalPlaces() const { return getComponentID() == "channel" ? 0 : 2; }
    void commitEditorText(const juce::String& text) {
        const auto factor = editingDecimalPlaces() == 0 ? 1.0 : 100.0;
        const auto value = std::round(getValueFromText(text) * factor) / factor;
        if (parameter != nullptr) {
            const auto normalised = parameter->convertTo0to1(static_cast<float>(value));
            if (normalised != parameter->getValue()) {
                parameter->beginChangeGesture();
                parameter->setValueNotifyingHost(normalised);
                parameter->endChangeGesture();
            }
        } else setValue(value, juce::sendNotificationSync);
        updateText();
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu() && isEnabled()) {
            juce::PopupMenu menu;
            menu.addItem(1, "Reset");
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
                [safe = juce::Component::SafePointer<ResettableSlider>(this)](int choice) {
                    if (safe && choice == 1) safe->resetToDefault();
                });
        } else juce::Slider::mouseDown(e);
    }
private:
    juce::RangedAudioParameter* parameter = nullptr;
};

class DecimalInputFilter final : public juce::TextEditor::InputFilter {
public:
    explicit DecimalInputFilter(int places) : decimals(places) {}
    juce::String filterNewText(juce::TextEditor& editor, const juce::String& incoming) override {
        const auto selection = editor.getHighlightedRegion();
        const auto prefix = editor.getText().substring(0, selection.getStart());
        const auto suffix = editor.getText().substring(selection.getEnd());
        juce::String accepted;
        for (auto character : incoming) {
            if (character == ',') character = '.';
            if (character == '.' && decimals == 0) break;
            const auto part = juce::String::charToString(character);
            const auto candidate = prefix + accepted + part + suffix;
            if (candidate.length() > 16 || !candidate.containsOnly("0123456789.-")) continue;
            const int dot = candidate.indexOfChar('.'), minus = candidate.indexOfChar('-');
            if (minus > 0 || candidate.lastIndexOfChar('-') != minus) continue;
            if (dot >= 0 && (decimals == 0 || candidate.lastIndexOfChar('.') != dot || candidate.length() - dot - 1 > decimals)) continue;
            accepted += part;
        }
        return accepted;
    }
private:
    int decimals;
};

class SliderValueLabel final : public juce::Label {
public:
    explicit SliderValueLabel(ResettableSlider& slider) : owner(slider) {}
protected:
    void editorShown(juce::TextEditor* editor) override {
        initialText = owner.editingDecimalPlaces() == 0 ? juce::String(juce::roundToInt(owner.getValue()))
                                                      : juce::String(owner.getValue(), owner.editingDecimalPlaces());
        editor->setText(initialText, false);
        editor->setInputFilter(new DecimalInputFilter(owner.editingDecimalPlaces()), true);
        editor->selectAll();
        juce::Label::editorShown(editor);
    }
    void editorAboutToBeHidden(juce::TextEditor* editor) override {
        preserveUnchangedValue(*editor);
        juce::Label::editorAboutToBeHidden(editor);
    }
    void textEditorReturnKeyPressed(juce::TextEditor& editor) override {
        const auto text = editor.getText();
        const auto changed = text != initialText;
        auto slider = juce::Component::SafePointer<ResettableSlider>(&owner);
        hideEditor(true);
        if (slider && changed) slider->commitEditorText(text);
    }
private:
    void preserveUnchangedValue(juce::TextEditor& editor) {
        if (editor.getText() == initialText) editor.setText(getText(), false);
    }
    ResettableSlider& owner;
    juce::String initialText;
};

class SettingsLookAndFeel final : public juce::LookAndFeel_V4 {
public:
    juce::Label* createSliderTextBox(juce::Slider& slider) override {
        auto* valueSlider = dynamic_cast<ResettableSlider*>(&slider);
        if (valueSlider == nullptr) return juce::LookAndFeel_V4::createSliderTextBox(slider);
        std::unique_ptr<juce::Label> defaults(juce::LookAndFeel_V4::createSliderTextBox(slider));
        auto* label = new SliderValueLabel(*valueSlider);
        defaults->copyAllExplicitColoursTo(*label);
        label->setFont(defaults->getFont());
        label->setJustificationType(defaults->getJustificationType());
        label->setBorderSize(defaults->getBorderSize());
        label->setKeyboardType(juce::TextInputTarget::decimalKeyboard);
        return label;
    }
};
