#include "window_catalog.h"
#include "core/window_filter.h"
namespace crossdesk {
std::vector<WindowInfo> applicationWindows(const std::vector<WindowInfo>& windows,
                                         std::uint32_t ownProcessId) {
    std::vector<WindowInfo> result;
    for (const auto& window : selectCandidates(windows)) {
        if (window.process_id == ownProcessId || !window.native_handle) continue;
        result.push_back(window);
    }
    return result;
}
}
