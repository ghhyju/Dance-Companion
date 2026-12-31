#include "HostWindowState.h"
#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

void HostWindowState::observeEditor(void* nativeEditor) {
#if defined(_WIN32)
    const auto editor = static_cast<HWND>(nativeEditor);
    if (!IsWindow(editor)) return;
    const auto root = GetAncestor(editor, GA_ROOTOWNER);
    // An unattached editor or our own fallback window is not a host window.
    if (root == nullptr || root == editor || !IsWindow(root)) return;
    DWORD ownerProcess = 0;
    GetWindowThreadProcessId(root, &ownerProcess);
    host = root; process = ownerProcess;
#else
    (void) nativeEditor;
#endif
}
bool HostWindowState::isMinimised() const {
#if defined(_WIN32)
    const auto window = static_cast<HWND>(host);
    if (!IsWindow(window)) return false;
    DWORD ownerProcess = 0;
    GetWindowThreadProcessId(window, &ownerProcess);
    if (ownerProcess != process) return false;
    const auto root = GetAncestor(window, GA_ROOTOWNER);
    return IsIconic(window) != FALSE || (root != nullptr && IsIconic(root) != FALSE);
#else
    return false;
#endif
}
