#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace crossdesk {

struct WindowBounds {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
};

struct WindowInfo {
    // Stored as an integer to keep Win32 HWND/X11 Window types out of the
    // platform-neutral data model.
    std::uintptr_t native_handle = 0;
    std::uint32_t process_id = 0;
    std::wstring process_name;
    std::wstring title;
    WindowBounds bounds;
    bool visible = false;
    bool minimized = false;
};

// Shared by the scanner and the platform-neutral core. False includes an
// aborted enumeration or a per-window bounds query failure; absence is then
// inconclusive and must never be presented as a confirmed closed window.
struct WindowScanResult {
    bool complete = false;
    std::vector<WindowInfo> windows;
};

}  // namespace crossdesk
