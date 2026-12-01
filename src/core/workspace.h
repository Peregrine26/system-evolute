#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/core_types.h"
#include "window_info.h"

// ============================================================================
// Delivery 4: Workspace state model (FR-03 / FR-04).
//
// The manager owns three pieces of state:
//   * the workspace list, in creation order, never empty (ctor creates the
//     first one, and remove refuses to delete the last survivor);
//   * which workspace is currently selected;
//   * which workspace each window belongs to (exactly one, or none).
//
// It is plain state + rules: no Win32, no X11, no Qt, no window commands.
// "Switching" only moves the selection pointer; whether a switch also shows or
// hides real windows is a whole-team decision and is NOT made here. The
// candidate rules and the experiments are listed in
// docs/workspace-state-model.md.
//
// Lifecycle contract (docs/workspace-state-model.md is the authoritative text):
//   * sync() is the only place membership follows a scan. Membership tracks
//     scan.windows directly - the scanner already excludes shell surfaces, and
//     isCandidate() stays a display concern so a window that is temporarily
//     hidden or untitled does NOT silently lose its assignment.
//   * an incomplete scan never removes anything: "not seen" is inconclusive,
//     the same rule as selection validation. New windows are still added,
//     because seeing them is positive evidence.
//   * a complete scan removes windows that are absent, and assigns windows
//     never seen before to the CURRENT workspace (the user is working there).
//   * removing a workspace sends its windows to the oldest surviving
//     workspace; if the removed one was current, current moves there too.
//
// Workspace ids start at 1, are monotonic and are never reused after a
// remove(), so a UI holding an id can never accidentally address a different
// workspace. 0 is the "none" sentinel.
// ============================================================================

namespace crossdesk {

using WorkspaceId = std::uint64_t;

// Sentinel: the window does not belong to any workspace (or no workspace).
inline constexpr WorkspaceId kNoWorkspace = 0;

struct Workspace {
    WorkspaceId id = kNoWorkspace;
    std::wstring name;
    std::vector<WindowId> windows;  // in assignment order
};

enum class WorkspaceError {
    None = 0,
    WorkspaceNotFound,
    LastWorkspace,   // cannot remove the only remaining workspace
    InvalidName,     // blank (spaces, tabs, full-width/no-break spaces...)
};

struct WorkspaceOpResult {
    WorkspaceError error = WorkspaceError::None;
    std::string message;  // UTF-8 text, shown to the user as-is
    // create(): the new workspace's id on success; the other operations: the
    // target workspace id; kNoWorkspace after a failed call.
    WorkspaceId id = kNoWorkspace;

    bool ok() const { return error == WorkspaceError::None; }
};

// What one sync() changed, so C can update the overview without diffing.
struct WorkspaceSyncReport {
    std::vector<WindowId> appeared;  // new windows, assigned to the current one
    std::vector<WindowId> vanished;  // dropped because a COMPLETE scan lost them
    bool incomplete = false;         // scan was incomplete: nothing was removed
};

class WorkspaceManager {
public:
    // Creates the first workspace; the "at least one" invariant starts here.
    // The default name is 工作区 1, spelled as escapes so this header does not
    // depend on the source encoding.
    explicit WorkspaceManager(
        std::wstring firstWorkspaceName = L"\u5de5\u4f5c\u533a 1");

    WorkspaceOpResult create(const std::wstring& name);
    WorkspaceOpResult rename(WorkspaceId id, const std::wstring& name);
    WorkspaceOpResult remove(WorkspaceId id);
    // Pure state change: no window is shown, hidden or moved by this call.
    WorkspaceOpResult switchTo(WorkspaceId id);
    // Moves a window into a workspace; idempotent when already there.
    // A window not in the latest scan may still be assigned (the UI picked it
    // from a scan it saw); the next complete sync decides whether it survives.
    WorkspaceOpResult assign(WindowId window, WorkspaceId workspace);

    const std::vector<Workspace>& all() const { return m_workspaces; }
    WorkspaceId current() const { return m_current; }
    // kNoWorkspace when the window belongs to nothing.
    WorkspaceId workspaceOf(WindowId window) const;

    WorkspaceSyncReport sync(const WindowScanResult& scan);

private:
    Workspace* find(WorkspaceId id);
    const Workspace* find(WorkspaceId id) const;
    void detach(WindowId window);

    std::vector<Workspace> m_workspaces;  // creation order == id order
    WorkspaceId m_current = kNoWorkspace;
    WorkspaceId m_nextId = 1;             // ids are never reused
};

}  // namespace crossdesk
