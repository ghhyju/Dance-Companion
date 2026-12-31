#include "HostEditorBridge.h"
#include <pluginterfaces/vst/ivsteditcontroller.h>

HostEditorBridge::~HostEditorBridge() { setIComponentHandler(nullptr); }
void HostEditorBridge::setIComponentHandler(Steinberg::FUnknown* next) {
    if (next) next->addRef();
    Steinberg::FUnknown* previous = nullptr;
    { const juce::ScopedLock guard(lock); previous = handler; handler = next; }
    if (previous) previous->release();
}
bool HostEditorBridge::requestEditor() {
    Steinberg::FUnknown* copy = nullptr;
    { const juce::ScopedLock guard(lock); copy = handler; if (copy) copy->addRef(); }
    if (!copy) return false;
    Steinberg::Vst::IComponentHandler2* extended = nullptr;
    const auto result = copy->queryInterface(Steinberg::Vst::IComponentHandler2_iid, reinterpret_cast<void**>(&extended));
    copy->release();
    if (result != Steinberg::kResultOk || extended == nullptr) return false;
    const bool accepted = extended->requestOpenEditor(Steinberg::Vst::ViewType::kEditor) == Steinberg::kResultOk;
    extended->release();
    return accepted;
}
