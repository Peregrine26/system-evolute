#include "core/workspace.h"

#include <algorithm>
#include <utility>

#include "core/window_filter.h"

namespace crossdesk {

namespace {

// Shared failure text builders so every path words the same reason the same
// way. UTF-8 on purpose; the build forces /utf-8 on MSVC.
std::string notFoundMessage() {
    return "\xe6\x89\xbe\xe4\xb8\x8d\xe5\x88\xb0\xe8\xbf\x99\xe4\xb8\xaa\xe5"
           "\xb7\xa5\xe4\xbd\x9c\xe5\x8c\xba\xe3\x80\x82";  // 找不到这个工作区。
}

std::string blankNameMessage() {
    return "\xe5\x90\x8d\xe7\xa7\xb0\xe4\xb8\x8d\xe8\x83\xbd\xe6\x98\xaf"
           "\xe7\xa9\xba\xe7\x99\xbd\xe3\x80\x82";  // 名称不能是空白。
}

std::string lastWorkspaceMessage() {
    return "\xe8\x87\xb3\xe5\xb0\x91\xe4\xbf\x9d\xe7\x95\x99\xe4\xb8\x80\xe4"
           "\xb8\xaa\xe5\xb7\xa5\xe4\xbd\x9c\xe5\x8c\xba\xef\xbc\x8c\xe4\xb8"
           "\x8d\xe8\x83\xbd\xe5\x88\xa0\xe9\x99\xa4\xe3\x80\x82";  // 至少保留一个工作区，不能删除。
}

}  // namespace

WorkspaceManager::WorkspaceManager(std::wstring firstWorkspaceName) {
    Workspace first;
    first.id = m_nextId++;
    first.name = std::move(firstWorkspaceName);
    m_workspaces.push_back(std::move(first));
    m_current = m_workspaces.front().id;
}

Workspace* WorkspaceManager::find(WorkspaceId id) {
    for (Workspace& workspace : m_workspaces) {
        if (workspace.id == id) return &workspace;
    }
    return nullptr;
}

const Workspace* WorkspaceManager::find(WorkspaceId id) const {
    for (const Workspace& workspace : m_workspaces) {
        if (workspace.id == id) return &workspace;
    }
    return nullptr;
}

void WorkspaceManager::detach(WindowId window) {
    for (Workspace& workspace : m_workspaces) {
        auto it = std::find(workspace.windows.begin(), workspace.windows.end(),
                            window);
        if (it != workspace.windows.end()) {
            workspace.windows.erase(it);
            return;  // a window belongs to exactly one workspace
        }
    }
}

WorkspaceOpResult WorkspaceManager::create(const std::wstring& name) {
    WorkspaceOpResult result;
    if (!hasVisibleTitle(name)) {
        result.error = WorkspaceError::InvalidName;
        result.message = blankNameMessage();
        return result;
    }
    Workspace workspace;
    workspace.id = m_nextId++;
    workspace.name = name;
    result.id = workspace.id;
    m_workspaces.push_back(std::move(workspace));
    return result;
}

WorkspaceOpResult WorkspaceManager::rename(WorkspaceId id,
                                           const std::wstring& name) {
    WorkspaceOpResult result;
    Workspace* workspace = find(id);
    if (workspace == nullptr) {
        result.error = WorkspaceError::WorkspaceNotFound;
        result.message = notFoundMessage();
        return result;
    }
    if (!hasVisibleTitle(name)) {
        result.error = WorkspaceError::InvalidName;
        result.message = blankNameMessage();
        return result;
    }
    workspace->name = name;
    result.id = id;
    return result;
}

WorkspaceOpResult WorkspaceManager::remove(WorkspaceId id) {
    WorkspaceOpResult result;
    Workspace* workspace = find(id);
    if (workspace == nullptr) {
        result.error = WorkspaceError::WorkspaceNotFound;
        result.message = notFoundMessage();
        return result;
    }
    if (m_workspaces.size() == 1) {
        result.error = WorkspaceError::LastWorkspace;
        result.message = lastWorkspaceMessage();
        return result;
    }

    // Windows of the removed workspace go to the oldest survivor, so nothing
    // is silently dropped. Same target when the removed one was current.
    // Membership already guarantees each orphan lives only in this workspace,
    // so moving the vector is the whole transfer.
    auto position = static_cast<std::ptrdiff_t>(workspace - m_workspaces.data());
    const WorkspaceId survivor =
        m_workspaces[position == 0 ? 1 : 0].id;

    const std::vector<WindowId> orphans = workspace->windows;
    m_workspaces.erase(m_workspaces.begin() + position);

    Workspace* target = find(survivor);
    target->windows.insert(target->windows.end(), orphans.begin(),
                           orphans.end());
    if (m_current == id) {
        m_current = survivor;
    }
    result.id = id;
    return result;
}

WorkspaceOpResult WorkspaceManager::switchTo(WorkspaceId id) {
    WorkspaceOpResult result;
    if (find(id) == nullptr) {
        result.error = WorkspaceError::WorkspaceNotFound;
        result.message = notFoundMessage();
        return result;
    }
    m_current = id;
    result.id = id;
    return result;
}

WorkspaceOpResult WorkspaceManager::assign(WindowId window,
                                           WorkspaceId workspaceId) {
    WorkspaceOpResult result;
    Workspace* workspace = find(workspaceId);
    if (workspace == nullptr) {
        result.error = WorkspaceError::WorkspaceNotFound;
        result.message = notFoundMessage();
        return result;
    }
    if (workspaceOf(window) == workspaceId) {
        result.id = workspaceId;  // idempotent: nothing to change
        return result;
    }
    detach(window);
    workspace->windows.push_back(window);
    result.id = workspaceId;
    return result;
}

WorkspaceId WorkspaceManager::workspaceOf(WindowId window) const {
    for (const Workspace& workspace : m_workspaces) {
        for (WindowId member : workspace.windows) {
            if (member == window) return workspace.id;
        }
    }
    return kNoWorkspace;
}

WorkspaceSyncReport WorkspaceManager::sync(const WindowScanResult& scan) {
    WorkspaceSyncReport report;
    report.incomplete = !scan.complete;

    Workspace* current = find(m_current);
    for (const WindowInfo& window : scan.windows) {
        if (workspaceOf(window.native_handle) != kNoWorkspace) {
            continue;
        }
        // New window: the user is working in the current workspace, so that is
        // where it starts. Scan order is preserved.
        if (current != nullptr) {
            current->windows.push_back(window.native_handle);
            report.appeared.push_back(window.native_handle);
        }
    }

    if (scan.complete) {
        for (Workspace& workspace : m_workspaces) {
            std::vector<WindowId> kept;
            kept.reserve(workspace.windows.size());
            for (WindowId window : workspace.windows) {
                bool present = false;
                for (const WindowInfo& scanned : scan.windows) {
                    if (scanned.native_handle == window) {
                        present = true;
                        break;
                    }
                }
                if (present) {
                    kept.push_back(window);
                } else {
                    report.vanished.push_back(window);
                }
            }
            workspace.windows = std::move(kept);
        }
    }
    // An incomplete scan adds but never removes: absence is inconclusive.
    return report;
}

}  // namespace crossdesk
