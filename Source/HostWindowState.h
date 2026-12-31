#pragma once
#include <cstdint>

// Message-thread only. Remember the host's native parent, not the editor lifetime.
class HostWindowState {
public:
    void observeEditor(void* nativeEditor);
    bool isMinimised() const;
private:
    void* host = nullptr;
    uint32_t process = 0;
};
