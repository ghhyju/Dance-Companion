#include "SystemAudio.h"
#include "TempoEstimator.h"
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <mmdeviceapi.h>
 #include <audioclient.h>
 #include <mmreg.h>
 #include <ksmedia.h>
 #include <wrl/client.h>
#endif

SystemAudio::SystemAudio() : Thread("PC music tempo") {}
SystemAudio::~SystemAudio() { signalThreadShouldExit(); notify(); stopThread(-1); }
void SystemAudio::setEnabled(bool value) {
    if (enabled.exchange(value) == value) return;
    if (value) { if (!isThreadRunning()) startThread(); notify(); }
    else { locked.store(false); running.store(false); message("PC audio off"); notify(); }
}
void SystemAudio::message(const juce::String& value) { const juce::ScopedLock lock(textLock); text = value; }
SystemAudio::Reading SystemAudio::reading() const {
    Reading r;
    r.bpm = bpm.load(); r.seconds = seconds.load(); r.confidence = confidence.load(); r.level = level.load();
    r.locked = locked.load(); r.running = running.load();
    const juce::ScopedLock lock(textLock); r.message = text; return r;
}
void SystemAudio::run() {
   #if JUCE_WINDOWS
    const auto result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(result)) { message("PC audio: COM initialization failed"); return; }
    while (!threadShouldExit()) {
        if (!enabled.load()) { wait(100); continue; }
        capture();
        if (enabled.load() && !threadShouldExit()) wait(1000);
    }
    CoUninitialize();
   #else
    message("PC audio capture requires Windows");
   #endif
}
void SystemAudio::capture() {
   #if JUCE_WINDOWS
    using Microsoft::WRL::ComPtr;
    running.store(false); locked.store(false); bpm.store(0); confidence.store(0); seconds.store(0); level.store(0);
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> endpoint;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> input;
    auto failure = [&](const char* action, HRESULT hr) { message(juce::String("PC audio: ") + action + " (0x" + juce::String::toHexString(static_cast<int>(hr)) + ")"); };
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
    if (FAILED(hr)) { failure("device service unavailable", hr); return; }
    if (FAILED(hr = enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &endpoint))) { failure("no default output device", hr); return; }
    juce::String deviceId;
    LPWSTR id = nullptr; if (SUCCEEDED(endpoint->GetId(&id))) { deviceId = juce::String(id); CoTaskMemFree(id); }
    if (FAILED(hr = endpoint->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client))) { failure("cannot open output device", hr); return; }
    WAVEFORMATEX* raw = nullptr;
    if (FAILED(hr = client->GetMixFormat(&raw))) { failure("cannot read device format", hr); return; }
    const auto freeFormat = [](WAVEFORMATEX* p) { CoTaskMemFree(p); };
    std::unique_ptr<WAVEFORMATEX, decltype(freeFormat)> format(raw, freeFormat);
    bool floating = raw->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
    bool pcm = raw->wFormatTag == WAVE_FORMAT_PCM;
    if (raw->wFormatTag == WAVE_FORMAT_EXTENSIBLE && raw->cbSize >= 22) {
        const auto* extension = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(raw);
        floating = IsEqualGUID(extension->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT);
        pcm = IsEqualGUID(extension->SubFormat, KSDATAFORMAT_SUBTYPE_PCM);
    }
    const int bytesPerSample = raw->wBitsPerSample / 8;
    if ((!floating && !pcm) || (floating && bytesPerSample != 4) || (!floating && bytesPerSample != 2 && bytesPerSample != 3 && bytesPerSample != 4)
        || raw->nChannels == 0 || raw->nBlockAlign < raw->nChannels * bytesPerSample) { message("PC audio: unsupported output format"); return; }
    hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 1000000, 0, raw, nullptr);
    if (FAILED(hr)) { failure("loopback unavailable", hr); return; }
    if (FAILED(hr = client->GetService(IID_PPV_ARGS(&input)))) { failure("cannot open loopback stream", hr); return; }
    if (FAILED(hr = client->Start())) { failure("cannot start capture", hr); return; }
    dance::TempoEstimator detector; detector.reset(raw->nSamplesPerSec);
    running.store(true); message("PC audio: listening");
    auto lastData = juce::Time::getMillisecondCounterHiRes(), lastDeviceCheck = lastData;
    bool stalled = false;
    bool failed = false;
    while (enabled.load() && !threadShouldExit() && !failed) {
        UINT32 packetFrames = 0;
        hr = input->GetNextPacketSize(&packetFrames);
        if (FAILED(hr)) { failure("output device changed; reconnecting", hr); break; }
        while (packetFrames > 0 && enabled.load() && !threadShouldExit()) {
            BYTE* data = nullptr; UINT32 frames = 0; DWORD flags = 0;
            hr = input->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
            if (FAILED(hr)) { failure("capture interrupted; reconnecting", hr); failed = true; break; }
            for (UINT32 frame = 0; frame < frames; ++frame) {
                float selected = 0;
                if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT) && data != nullptr) for (int channel = 0; channel < raw->nChannels; ++channel) {
                    const BYTE* source = data + frame * raw->nBlockAlign + channel * bytesPerSample;
                    float sample = 0;
                    if (floating) std::memcpy(&sample, source, 4);
                    else if (bytesPerSample == 2) { int16_t value; std::memcpy(&value, source, 2); sample = value / 32768.0f; }
                    else if (bytesPerSample == 3) { int32_t value = source[0] | (source[1] << 8) | (source[2] << 16); if (value & 0x800000) value |= ~0xffffff; sample = value / 8388608.0f; }
                    else { int32_t value; std::memcpy(&value, source, 4); sample = static_cast<float>(value / 2147483648.0); }
                    // Pick the strongest channel per sample to avoid opposite-phase cancellation.
                    if (std::abs(sample) > std::abs(selected)) selected = sample;
                }
                detector.push(selected);
            }
            if (FAILED(hr = input->ReleaseBuffer(frames))) { failure("capture interrupted; reconnecting", hr); failed = true; break; }
            bpm.store(detector.tempo()); confidence.store(detector.certainty()); level.store(detector.rms()); seconds.store(detector.seconds()); locked.store(detector.hasTempo());
            lastData = juce::Time::getMillisecondCounterHiRes();
            stalled = false;
            hr = input->GetNextPacketSize(&packetFrames);
            if (FAILED(hr)) { failed = true; failure("capture interrupted; reconnecting", hr); break; }
        }
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (now - lastData > 1500 && !stalled) {
            detector.reset(raw->nSamplesPerSec); locked.store(false); bpm.store(0); level.store(0); stalled = true;
        }
        if (now - lastDeviceCheck > 1000) {
            ComPtr<IMMDevice> current; LPWSTR currentId = nullptr;
            if (FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &current)) || FAILED(current->GetId(&currentId))) break;
            const bool changed = deviceId != juce::String(currentId); CoTaskMemFree(currentId);
            if (changed) { message("PC audio: output changed; reconnecting"); break; }
            lastDeviceCheck = now;
        }
        wait(10);
    }
    client->Stop(); running.store(false); locked.store(false);
   #endif
}
