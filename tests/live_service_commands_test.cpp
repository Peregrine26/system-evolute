// Only self-owned hidden windows; no focus changes or user desktop targets.
#include "ui/live_service.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QThread>
#include <QTimer>
#include <windows.h>
#include <atomic>
#include <functional>
#include <future>
#include <iostream>
#include <thread>

namespace {
struct Behavior {
    std::atomic<int> delay{0};
    std::atomic<bool> entered{false};
    std::atomic<bool> reject{false};
    std::atomic<bool> close{false};
};
LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto* behavior = reinterpret_cast<Behavior*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (behavior && message == WM_WINDOWPOSCHANGING) {
        const int delay = behavior->delay.exchange(0);
        if (delay) { behavior->entered = true; Sleep(static_cast<DWORD>(delay)); }
        if (behavior->reject) {
            reinterpret_cast<WINDOWPOS*>(lp)->flags |= SWP_NOMOVE | SWP_NOSIZE;
        }
    }
    if (behavior && message == WM_WINDOWPOSCHANGED && behavior->close.exchange(false)) {
        DestroyWindow(window);
        return 0;
    }
    if (message == WM_CLOSE) { DestroyWindow(window); return 0; }
    if (message == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(window, message, wp, lp);
}
struct Fixture {
    Behavior behavior;
    HWND window = nullptr;
    std::thread thread;
    Fixture() {
        std::promise<HWND> ready;
        auto future = ready.get_future();
        thread = std::thread([this, &ready] {
            WNDCLASSW cls{};
            const auto name = L"CrossDeskAsyncCommandsFixture" + std::to_wstring(GetCurrentThreadId());
            cls.hInstance = GetModuleHandleW(nullptr);
            cls.lpfnWndProc = procedure;
            cls.lpszClassName = name.c_str();
            if (!RegisterClassW(&cls)) { ready.set_value(nullptr); return; }
            const HWND own = CreateWindowW(cls.lpszClassName, L"Own hidden fixture",
                WS_OVERLAPPEDWINDOW, 0, 0, 320, 200, nullptr, nullptr, cls.hInstance, &behavior);
            ready.set_value(own);
            if (own) {
                MSG msg{};
                while (GetMessageW(&msg, nullptr, 0, 0) > 0) DispatchMessageW(&msg);
            }
            UnregisterClassW(cls.lpszClassName, cls.hInstance);
        });
        window = future.get();
    }
    ~Fixture() {
        if (IsWindow(window)) PostMessageW(window, WM_CLOSE, 0, 0);
        if (thread.joinable()) thread.join();
    }
    crossdesk::ui::WindowId id() const { return reinterpret_cast<std::uintptr_t>(window); }
};
bool until(const std::function<bool()>& done, int timeout = 4000) {
    QElapsedTimer timer;
    timer.start();
    while (!done() && timer.elapsed() < timeout) {
        QCoreApplication::processEvents();
        QThread::msleep(2);
    }
    return done();
}
bool matches(HWND window, const QRect& target) {
    RECT rect{};
    return GetWindowRect(window, &rect) && rect.left == target.x() && rect.top == target.y()
        && rect.right - rect.left == target.width() && rect.bottom - rect.top == target.height();
}
}

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    int failures = 0;
    auto check = [&](bool ok, const char* message) {
        if (!ok) { ++failures; std::cerr << message << '\n'; }
    };
    Fixture fixture;
    if (!fixture.window) return 2;
    crossdesk::ui::LiveService service;
    QVector<crossdesk::ui::OperationResult> results;
    QObject::connect(&service, &crossdesk::ui::CrossDeskService::operationFinished,
                     [&](const auto& result) { results.push_back(result); });
    int ticks = 0;
    QTimer heartbeat;
    QObject::connect(&heartbeat, &QTimer::timeout, [&] { ++ticks; });
    heartbeat.start(10);

    fixture.behavior.delay = 700;
    const QRect target(10, 20, 420, 310);
    QElapsedTimer elapsed;
    elapsed.start();
    service.placeWindow(fixture.id(), target);
    check(elapsed.elapsed() < 100, "placeWindow blocked its caller");
    check(results.isEmpty(), "request acceptance was reported as success");
    service.placeWindow(fixture.id() + 1, target);
    check(results.size() == 1 && !results[0].success && results[0].window == fixture.id() + 1,
          "busy rejection lost the requested identity");
    check(until([&] { return fixture.behavior.entered.load(); }), "slow fixture was not reached");
    check(results.size() == 1, "unapplied bounds were reported as complete");
    check(until([&] { return results.size() == 2; }) && results.last().success
          && matches(fixture.window, target) && ticks > 15, "busy window froze UI or failed verification");

    results.clear();
    fixture.behavior.reject = true;
    service.placeWindow(fixture.id(), QRect(30, 40, 430, 320));
    check(until([&] { return !results.isEmpty(); }) && !results.last().success,
          "ignored placement was reported successful");
    fixture.behavior.reject = false;

    results.clear();
    fixture.behavior.delay = 2200;
    const QRect late(40, 50, 440, 330);
    service.placeWindow(fixture.id(), late);
    check(until([&] { return !results.isEmpty(); }) && !results.last().success
          && results.last().message.contains(QStringLiteral("未能确认")), "timeout asserted completion");
    check(until([&] { return matches(fixture.window, late); }), "late request fixture never executed");

    results.clear();
    fixture.behavior.close = true;
    fixture.behavior.delay = 100;
    service.placeWindow(fixture.id(), QRect(50, 60, 450, 340));
    check(until([&] { return !results.isEmpty(); }) && !results.last().success
          && !IsWindow(fixture.window), "closed target reported success");

    {
        Fixture pending;
        if (!pending.window) return 2;
        auto doomed = std::make_unique<crossdesk::ui::LiveService>();
        pending.behavior.delay = 700;
        doomed->placeWindow(pending.id(), target);
        check(until([&] { return pending.behavior.entered.load(); }), "destruction fixture not reached");
        elapsed.restart();
        doomed.reset();
        check(elapsed.elapsed() < 100, "service destruction waited for a foreign window");
        check(until([&] { return matches(pending.window, target); }), "detached worker did not finish safely");
    }
    // ---- M3 批量摆位：两窗一次排好，都在同一个工作线程里顺序执行 ----
    // 注意：不能用上面的 fixture —— "closed target" 用例已经把它销毁了，
    // 复用死 HWND 只会得到两条与实现无关的失败。每个用例都开全新的 Fixture。
    results.clear();
    {
        Fixture left;
        Fixture second;
        if (!left.window || !second.window) return 2;
        const QRect leftTarget(0, 100, 600, 400);
        const QRect rightTarget(612, 100, 600, 400);
        service.arrangeWindows(left.id(), second.id(), leftTarget, rightTarget);
        check(until([&] { return results.size() == 2; }),
              "批量摆位恰好回报两条结果（先左后右）");
        if (results.size() == 2) {
            check(results[0].window == left.id() && results[0].success,
                  "第一条结果属于左窗且成功");
            check(results[1].window == second.id() && results[1].success,
                  "第二条结果属于右窗且成功");
        }
        check(matches(left.window, leftTarget), "左窗真的被摆到目标矩形");
        check(matches(second.window, rightTarget), "右窗真的被摆到目标矩形（不再被命令占用挡掉）");
    }

    // 忙碌时：批量入口立即给两条失败结果（契约数量不能少，否则界面的聚合器
    // 会停在"排列中"），先前的单窗命令照常执行。
    results.clear();
    {
        Fixture busy;
        if (!busy.window) return 2;
        busy.behavior.delay = 700;
        service.placeWindow(busy.id(), QRect(70, 80, 460, 350));
        service.arrangeWindows(busy.id(), busy.id() + 1,
                               QRect(0, 0, 10, 10), QRect(0, 0, 10, 10));
        check(results.size() == 2 && !results[0].success && !results[1].success
              && results[0].window == busy.id() && results[1].window == busy.id() + 1,
              "忙碌时批量摆位立即给出两条带窗口标识的失败结果");
        // 等单窗命令的结果真正回报（而不是只等窗口挪到位）：until 先判条件
        // 后处理事件，若只等 matches，完成信号可能还压在队列里、命令槽未释放，
        // 下一个用例就会误入忙碌分支。此刻 results 里已有批量入口的 2 条忙碌
        // 失败（下一条 check 验证它们），单窗命令的成功结果是第 3 条。
        check(until([&] { return results.size() == 3 && results[2].success
                              && matches(busy.window, QRect(70, 80, 460, 350)); }),
              "忙碌场景里先前的单窗命令照常执行");
    }

    // 单窗被拒：另一窗照常摆位，两条结果一条失败一条成功。
    results.clear();
    {
        Fixture left;
        Fixture second;
        if (!left.window || !second.window) return 2;
        left.behavior.reject = true;
        service.arrangeWindows(left.id(), second.id(),
                               QRect(0, 100, 600, 400), QRect(612, 100, 600, 400));
        check(until([&] { return results.size() == 2; }), "单窗被拒时仍恰好两条结果");
        if (results.size() == 2) {
            check(!results[0].success && results[1].success,
                  "被拒的窗口失败，另一个照常摆位");
        }
        check(matches(second.window, QRect(612, 100, 600, 400)),
              "左窗被拒时右窗仍被摆位");
    }

    // 服务层防御：left==right 不进工作线程，同步补两条失败。契约的"恰好两条"
    // 不因参数无效而破，界面的聚合器既不会停在"排列中"，也不会真的摆同一个窗。
    results.clear();
    {
        Fixture solo;
        if (!solo.window) return 2;
        service.arrangeWindows(solo.id(), solo.id(),
                               QRect(0, 100, 600, 400), QRect(612, 100, 600, 400));
        check(results.size() == 2 && !results[0].success && !results[1].success
              && results[0].window == solo.id() && results[1].window == solo.id(),
              "left==right 时同步补两条带窗口标识的失败结果");
        check(!solo.behavior.entered.load(), "无效参数不会真的执行摆位");
    }

    results.clear();
    service.activateWindow(0);
    check(until([&] { return !results.isEmpty(); }) && !results.last().success,
          "invalid activation was reported successful");
    return failures ? 1 : 0;
}
