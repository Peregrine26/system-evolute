#include "window_layout.h"
#include "core/window_layout.h"
#include "core/window_selection.h"
#include <algorithm>
#include <limits>

namespace crossdesk {
namespace {
bool equal(const WindowBounds& a, const WindowBounds& b) {
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}
}
LayoutPlanResult planTwoWindows(const WindowScanResult& scan, const std::array<WindowIdentity, 2>& selected,
                               const WindowBounds& work, TwoWindowMode mode, std::uint32_t own) {
    LayoutPlanResult result;
    if (!scan.complete) { result.error = LayoutPlanError::ScanIncomplete; return result; }
    if (!selected[0].handle || !selected[1].handle || selected[0].handle == selected[1].handle ||
        !selected[0].process_id || !selected[1].process_id) return result;
    const long long width = static_cast<long long>(work.right) - work.left;
    const long long height = static_cast<long long>(work.bottom) - work.top;
    if (width < 14 || width > std::numeric_limits<int>::max() || height <= 0 || height > std::numeric_limits<int>::max()) {
        result.error = LayoutPlanError::InvalidWorkArea; return result;
    }
    const auto picked = validateSelection(scan, selected[0].handle, selected[1].handle);
    if (!picked.ok()) { result.error = LayoutPlanError::WindowMissing; return result; }
    const std::array<const WindowInfo*, 2> windows{{&picked.first, &picked.second}};
    for (int i = 0; i < 2; ++i) {
        const auto* window = windows[i];
        if (window->process_id == own) { result.error = LayoutPlanError::WindowMissing; return result; }
        if (window->process_id != selected[i].process_id) { result.error = LayoutPlanError::IdentityChanged; return result; }
        result.plan.sources[i] = window->bounds;
        result.plan.targets[i].window = selected[i].handle;
        result.plan.targets[i].process_id = selected[i].process_id;
    }
    const auto layout = computeLayout(work, mode == TwoWindowMode::MainLeft ? LayoutMode::Primary6040 : LayoutMode::Equal5050);
    if (!layout.ok()) { result.error = LayoutPlanError::InvalidWorkArea; return result; }
    result.plan.targets[0].bounds = layout.left;
    result.plan.targets[1].bounds = layout.right;
    result.plan.mode = mode; result.plan.work_area = work;
    result.error = LayoutPlanError::None;
    return result;
}
LayoutPlanError validateTwoWindowPlan(const TwoWindowPlan& plan, const WindowScanResult& scan,
                                     const WindowBounds& work, std::uint32_t own) {
    if (!scan.complete) return LayoutPlanError::ScanIncomplete;
    if (!equal(plan.work_area, work)) return LayoutPlanError::WorkAreaChanged;
    std::array<WindowIdentity, 2> selection{{{plan.targets[0].window, plan.targets[0].process_id}, {plan.targets[1].window, plan.targets[1].process_id}}};
    const auto updated = planTwoWindows(scan, selection, work, plan.mode, own);
    if (!updated.valid()) return updated.error;
    for (int i = 0; i < 2; ++i) {
        if (!equal(plan.sources[i], updated.plan.sources[i])) return LayoutPlanError::WindowChanged;
        if (!equal(plan.targets[i].bounds, updated.plan.targets[i].bounds)) return LayoutPlanError::InvalidWorkArea;
    }
    return LayoutPlanError::None;
}
}
