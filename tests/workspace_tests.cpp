// ============================================================================
// Workspace state model tests (B), built on a simulated desktop.
//
// The SimulatedDesktop below plays the role of A's scanner: it hands out
// WindowScanResult values from plain WindowInfo records. No Win32, no X11, no
// Qt, no real desktop - the whole file compiles and runs anywhere.
//
// Section 1 walks docs/ai-handoff-b-core.md's minimal acceptance: fake windows
// A, B, C; two workspaces; B moves into the second one; switch; close B and
// refresh without ghosts; delete the second workspace and the windows go
// where the contract says. Every expected number can be re-derived on paper.
// ============================================================================

#include <cstdlib>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "core/workspace.h"
#include "window_info.h"

using namespace crossdesk;

namespace {

int g_checks = 0;
int g_failed = 0;

void check(bool ok, const char* what, int line) {
    ++g_checks;
    if (!ok) {
        ++g_failed;
        std::cout << "    [FAIL] " << what << "  (line " << line << ")\n";
    }
}

#define CHECK(cond) check((cond), #cond, __LINE__)

void section(const char* name) { std::cout << "\n=== " << name << " ===\n"; }

void enableUtf8Console() {
#if defined(_WIN32)
    std::system("chcp 65001 > nul");
#endif
}

// Simulates the desktop A scans: records that can appear, hide and vanish,
// then emits a WindowScanResult exactly like the real scanner would.
class SimulatedDesktop {
public:
    void add(WindowId id, const std::wstring& title, bool visible = true) {
        WindowInfo info;
        info.native_handle = id;
        info.process_id = 1000u + static_cast<std::uint32_t>(id);
        info.process_name = L"app.exe";
        info.title = title;
        info.visible = visible;
        m_windows[id] = info;
    }

    void close(WindowId id) { m_windows.erase(id); }
    void hide(WindowId id) { m_windows[id].visible = false; }
    void retitle(WindowId id, const std::wstring& title) {
        m_windows[id].title = title;
    }

    WindowScanResult scan(bool complete) const {
        WindowScanResult result;
        result.complete = complete;
        for (const auto& [id, info] : m_windows) {
            result.windows.push_back(info);
        }
        return result;
    }

private:
    std::map<WindowId, WindowInfo> m_windows;
};

int countWindows(const WorkspaceManager& manager, WorkspaceId id) {
    for (const Workspace& workspace : manager.all()) {
        if (workspace.id == id) {
            return static_cast<int>(workspace.windows.size());
        }
    }
    return -1;
}

bool memberOf(const WorkspaceManager& manager, WorkspaceId id, WindowId window) {
    return manager.workspaceOf(window) == id;
}

void testMinimalAcceptance() {
    section("最小验收：A/B/C 两个工作区、移 B、切换、关 B、删第二个");

    SimulatedDesktop desktop;
    desktop.add(11, L"文档 - 记事本");           // 假窗口 A
    desktop.add(12, L"浏览器");                  // 假窗口 B
    desktop.add(13, L"终端");                    // 假窗口 C

    WorkspaceManager manager;
    CHECK(manager.all().size() == 1);
    CHECK(manager.current() == 1);
    CHECK(manager.all()[0].name == L"\u5de5\u4f5c\u533a 1");  // 工作区 1

    // 首次同步：三个新窗口都进默认（当前）工作区，顺序保持扫描顺序。
    const auto first = manager.sync(desktop.scan(true));
    CHECK(first.vanished.empty() && !first.incomplete);
    CHECK(first.appeared.size() == 3);
    CHECK(countWindows(manager, 1) == 3);
    CHECK(memberOf(manager, 1, 11) && memberOf(manager, 1, 12)
          && memberOf(manager, 1, 13));

    // 新建第二个工作区，把 B 移进去。
    const auto created = manager.create(L"\u5de5\u4f5c\u4e8c");  // 工作二
    CHECK(created.ok() && created.id == 2);
    CHECK(manager.all().size() == 2);

    const auto moved = manager.assign(12, 2);
    CHECK(moved.ok());
    CHECK(memberOf(manager, 2, 12));
    CHECK(!memberOf(manager, 1, 12));
    CHECK(countWindows(manager, 1) == 2);
    CHECK(countWindows(manager, 2) == 1);

    // 切换：纯状态变化，窗口归属不动。
    const auto switched = manager.switchTo(2);
    CHECK(switched.ok() && manager.current() == 2);
    CHECK(memberOf(manager, 1, 11) && memberOf(manager, 2, 12));

    // 关闭 B 后刷新：完整扫描里没有了，残影必须消失。
    desktop.close(12);
    const auto afterClose = manager.sync(desktop.scan(true));
    CHECK(afterClose.vanished.size() == 1 && afterClose.vanished[0] == 12);
    CHECK(manager.workspaceOf(12) == kNoWorkspace);
    CHECK(countWindows(manager, 1) == 2 && countWindows(manager, 2) == 0);

    // 删除非空的第二个工作区：把 C 移进去再删，C 按约定去往最老的存活工作区。
    CHECK(manager.assign(13, 2).ok());
    const auto removed = manager.remove(2);
    CHECK(removed.ok());
    CHECK(manager.all().size() == 1);
    CHECK(memberOf(manager, 1, 13));  // 窗口去向：第一个（最老）工作区
    CHECK(memberOf(manager, 1, 11));
    // 删除的是当前工作区，当前必须落到幸存者上。
    CHECK(manager.current() == 1);

    // 只剩一个时拒绝删除。
    const auto refused = manager.remove(1);
    CHECK(!refused.ok() && refused.error == WorkspaceError::LastWorkspace);
    CHECK(manager.all().size() == 1 && manager.current() == 1);
    CHECK(!refused.message.empty());
}

void testLifecycleSync() {
    section("生命周期：新增默认当前、不完整不删、隐藏不丢归属");

    SimulatedDesktop desktop;
    desktop.add(11, L"文档");
    desktop.add(12, L"浏览器");

    WorkspaceManager manager;
    manager.sync(desktop.scan(true));
    manager.create(L"\u5de5\u4f5c\u4e8c");  // 工作二，id 2
    manager.switchTo(2);

    // 新窗口默认进“当前”工作区：现在当前是工作二。
    desktop.add(14, L"\u65b0\u7a97\u53e3");  // 新窗口
    const auto report = manager.sync(desktop.scan(true));
    CHECK(report.appeared.size() == 1 && report.appeared[0] == 14);
    CHECK(memberOf(manager, 2, 14));
    CHECK(memberOf(manager, 1, 11) && memberOf(manager, 1, 12));

    // 不完整扫描缺了 11：只增不删，“没看见”不能当“已关闭”。
    desktop.close(11);
    const auto incomplete = manager.sync(desktop.scan(false));
    CHECK(incomplete.incomplete && incomplete.vanished.empty());
    CHECK(memberOf(manager, 1, 11));  // 还在，不许丢

    // 完整扫描同样缺 11：这才承认它关了。
    const auto complete = manager.sync(desktop.scan(true));
    CHECK(complete.vanished.size() == 1 && complete.vanished[0] == 11);
    CHECK(manager.workspaceOf(11) == kNoWorkspace);

    // 窗口被隐藏（或标题变空白）不再是候选，但归属不动：
    // 筛选是展示层的事，归属只跟扫描清单。注意 11 重现时按规则进了
    // “当前”工作区（此刻是工作区 2），归属从这里开始守。
    desktop.add(11, L"\u56de\u6765\u4e86");  // 回来了
    manager.sync(desktop.scan(true));
    desktop.hide(11);
    const auto hidden = manager.sync(desktop.scan(true));
    CHECK(hidden.vanished.empty());
    CHECK(memberOf(manager, 2, 11));  // 隐藏不丢归属
}

void testFailurePaths() {
    section("失败路径与不变量");

    SimulatedDesktop desktop;
    desktop.add(11, L"文档");
    desktop.add(12, L"浏览器");
    desktop.add(13, L"终端");

    WorkspaceManager manager;
    manager.sync(desktop.scan(true));
    manager.create(L"\u5de5\u4f5c\u4e8c");  // id 2

    // 切换到不存在的工作区：报错且当前不变。
    const auto badSwitch = manager.switchTo(99);
    CHECK(!badSwitch.ok() && badSwitch.error == WorkspaceError::WorkspaceNotFound);
    CHECK(manager.current() == 1);

    // 移动到不存在的工作区：报错且归属不变。
    const auto badAssign = manager.assign(12, 99);
    CHECK(!badAssign.ok() && badAssign.error == WorkspaceError::WorkspaceNotFound);
    CHECK(memberOf(manager, 1, 12));

    // 空白名称（含全角空格）拒绝创建与重命名。
    WorkspaceOpResult bad = manager.create(L"  \u3000 ");
    CHECK(!bad.ok() && bad.error == WorkspaceError::InvalidName);
    bad = manager.rename(1, L"");
    CHECK(!bad.ok() && bad.error == WorkspaceError::InvalidName);
    CHECK(manager.all()[0].name == L"\u5de5\u4f5c\u533a 1");
    bad = manager.rename(99, L"\u540d\u5b57");  // 名字
    CHECK(!bad.ok() && bad.error == WorkspaceError::WorkspaceNotFound);

    // 重复分配幂等：B 已在工作区 1，再分一次不产生重复条目。
    const auto again = manager.assign(12, 1);
    CHECK(again.ok());
    CHECK(countWindows(manager, 1) == 3);

    // 重新分配 = 移动，不是复制。
    CHECK(manager.assign(12, 2).ok());
    CHECK(memberOf(manager, 2, 12));
    CHECK(!memberOf(manager, 1, 12));
    CHECK(countWindows(manager, 1) == 2 && countWindows(manager, 2) == 1);

    // id 单调不复用：删掉 2 再建，新的是 3。
    CHECK(manager.remove(2).ok());
    CHECK(memberOf(manager, 1, 12));  // 幸存者收留了 B
    const auto recreated = manager.create(L"\u65b0\u5de5\u4f5c\u533a");  // 新工作区
    CHECK(recreated.ok() && recreated.id == 3);
    CHECK(manager.all().size() == 2);
    CHECK(manager.all()[0].id == 1 && manager.all()[1].id == 3);  // 建序不变

    // 重命名不改 id；非当前工作区被删时当前不动。
    CHECK(manager.rename(3, L"\u6539\u540d").ok());  // 改名
    CHECK(manager.all()[1].id == 3 && manager.all()[1].name == L"\u6539\u540d");
    CHECK(manager.current() == 1);
    CHECK(manager.remove(3).ok());
    CHECK(manager.current() == 1);
}

}  // namespace

int main() {
    enableUtf8Console();
    testMinimalAcceptance();
    testLifecycleSync();
    testFailurePaths();

    std::cout << "\nworkspace_tests: \xe9\x80\x9a\xe8\xbf\x87 " << g_checks
              << " \xe9\xa1\xb9\xef\xbc\x8c\xe5\xa4\xb1\xe8\xb4\xa5 "
              << g_failed << " \xe9\xa1\xb9\n";
    return g_failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
