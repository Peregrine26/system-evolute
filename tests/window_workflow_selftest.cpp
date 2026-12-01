#include "desktop/window_overview.h"
#include "platform/windows/win32_api_adapter.h"
#include "window_layout.h"
#include "ui/preview_widgets.h"
#include "ui/window_cards.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QLabel>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPixmap>
#include <QPushButton>
#include <QScreen>
#include <QThread>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QCheckBox>
#include <QListWidget>
#include <iostream>

using namespace crossdesk;
using namespace crossdesk::desktop;
namespace {
void drain(int ms) { QElapsedTimer elapsed; elapsed.start(); do { QApplication::processEvents(); QThread::msleep(5); } while (elapsed.elapsed() < ms); }
bool same(const WindowBounds& a, const WindowBounds& b) { return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom; }
// Only this test's child process is visible to its overview. Native calls still
// exercise DWM/Win32, without displaying or operating on unrelated user windows.
class FixtureApi final : public WindowApiAdapter {
    Win32ApiAdapter native;
    std::uint32_t process;
    bool owns(NativeWindowHandle w) const { return native.get_process_id(w) == process; }
public:
    explicit FixtureApi(std::uint32_t pid) : process(pid) {}
    bool get_primary_work_area(WindowBounds& b) const override { return native.get_primary_work_area(b); }
    bool enumerate_top_level_windows(const WindowCallback& cb) const override { return native.enumerate_top_level_windows([&](NativeWindowHandle w) { return !owns(w) || cb(w); }); }
    bool is_manageable_window(NativeWindowHandle w) const override { return owns(w) && native.is_manageable_window(w); }
    std::wstring get_window_title(NativeWindowHandle w) const override { return native.get_window_title(w); }
    std::uint32_t get_process_id(NativeWindowHandle w) const override { return native.get_process_id(w); }
    std::wstring get_process_name(std::uint32_t pid) const override { return native.get_process_name(pid); }
    bool get_window_bounds(NativeWindowHandle w, WindowBounds& b) const override { return native.get_window_bounds(w, b); }
    bool is_window_visible(NativeWindowHandle w) const override { return native.is_window_visible(w); }
    bool is_window_minimized(NativeWindowHandle w) const override { return native.is_window_minimized(w); }
    WindowOperationResult hide_window(NativeWindowHandle w) const override { return owns(w) ? native.hide_window(w) : WindowOperationResult{}; }
    WindowOperationResult show_window_without_activation(NativeWindowHandle w) const override { return owns(w) ? native.show_window_without_activation(w) : WindowOperationResult{}; }
    WindowOperationResult activate_window(NativeWindowHandle w) const override { return owns(w) ? native.activate_window(w) : WindowOperationResult{}; }
    WindowOperationResult set_window_bounds(NativeWindowHandle w, const WindowBounds& b) const override { return owns(w) ? native.set_window_bounds(w, b) : WindowOperationResult{}; }
};
}
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    if (app.arguments().contains("--fixture")) {
        QWidget left, right; left.setWindowTitle("Project files - CrossDesk fixture"); right.setWindowTitle("Project tasks - CrossDesk fixture");
        const char* style = "QWidget {background:#f5f7fa;color:#26364a;font-family:'Segoe UI';font-size:13px;} QLabel#heading {font-size:22px;font-weight:600;} QListWidget {background:white;border:1px solid #dce3ec;padding:8px;} QListWidget::item {padding:9px;}";
        left.setStyleSheet(style); right.setStyleSheet(style);
        auto* l = new QVBoxLayout(&left); auto* r = new QVBoxLayout(&right);
        for (auto* column : {l, r}) { column->setContentsMargins(20, 20, 20, 20); column->setSpacing(12); }
        auto* filesHeading = new QLabel("Project files"); filesHeading->setObjectName("heading"); l->addWidget(filesHeading);
        l->addWidget(new QLabel("CrossDesk / Design workspace"));
        auto* files = new QListWidget; files->addItems({"Design brief.md", "Window layouts.png", "Meeting notes.md", "Prototype.cpp"}); files->setCurrentRow(0); l->addWidget(files, 1);
        auto* tasksHeading = new QLabel("Project tasks"); tasksHeading->setObjectName("heading"); r->addWidget(tasksHeading);
        r->addWidget(new QLabel("Today / Desktop workspace"));
        for (const auto& text : {"Review the window sidebar", "Check the large live preview", "Confirm the two-window layout"}) r->addWidget(new QCheckBox(text));
        r->addStretch();
        auto* first = new QLabel; auto* second = new QLabel; l->addWidget(first); r->addWidget(second);
        left.setGeometry(60, 70, 540, 420); right.setGeometry(630, 90, 540, 420);
        left.setAttribute(Qt::WA_ShowWithoutActivating); right.setAttribute(Qt::WA_ShowWithoutActivating); left.show(); right.show();
        QTimer timer; int frame = 0; QObject::connect(&timer, &QTimer::timeout, &app, [&] { first->setText("Live fixture / frame " + QString::number(++frame)); second->setText("Live fixture / frame " + QString::number(frame)); }); timer.start(100);
        QTimer::singleShot(12000, &app, &QApplication::quit); return app.exec();
    }
    QProcess fixture; auto environment = QProcessEnvironment::systemEnvironment(); environment.remove("QT_QPA_PLATFORM"); fixture.setProcessEnvironment(environment);
    fixture.start(QCoreApplication::applicationFilePath(), {"--fixture"});
    if (!fixture.waitForStarted(3000)) { std::cerr << "fixture process failed to start\n"; return 1; }
    const auto childPid = std::uint32_t(fixture.processId()); FixtureApi api(childPid);
    WindowScanResult scan; QElapsedTimer ready; ready.start();
    do { scan = WindowsWindowScanner(api).scan_with_status(); int count = 0; for (const auto& w : scan.windows) if (w.process_id == childPid && w.visible && !w.title.empty()) ++count; if (count == 2 && scan.complete) break; drain(20); } while (ready.elapsed() < 5000);
    std::array<WindowIdentity, 2> selected{}; int count = 0;
    for (const auto& w : scan.windows) if (w.process_id == childPid && w.visible && !w.title.empty() && count < 2) selected[count++] = {w.native_handle, w.process_id};
    if (count != 2) { std::cerr << "two isolated fixture windows not found\n"; fixture.kill(); fixture.waitForFinished(3000); return 1; }
    WindowOverview overview(api); overview.setProperty("reducedMotion", true); overview.setAttribute(Qt::WA_ShowWithoutActivating); overview.showOverview(); drain(250);
    auto* list = overview.findChild<QTreeWidget*>("windowList"); if (!list) return 1;
    auto* canvas = overview.findChild<crossdesk::ui::LayoutPreview*>("layoutPreview");
    int liveCards = 0;
    for (auto* card : overview.findChildren<crossdesk::ui::WindowCard*>()) if (card->isVisible() && card->livePreviewAvailable()) ++liveCards;
    const auto mainPanes = overview.findChildren<crossdesk::ui::ThumbnailSlot*>();
    bool ok = liveCards == 2 && canvas && canvas->paneCount() == 1 && mainPanes.first()->livePreviewAvailable();
    if (!ok) std::cerr << "Sidebar cards and the selected main pane must have live DWM content\n";
    const auto mainShot = app.arguments().indexOf("--main-screenshot");
    if (mainShot >= 0 && mainShot + 1 < app.arguments().size()) { overview.screen()->grabWindow(overview.winId()).save(app.arguments()[mainShot + 1]); drain(2000); }
    list->clearSelection();
    for (int i = 0; i < list->topLevelItemCount(); ++i) if (list->topLevelItem(i)->data(0, Qt::UserRole + 1).toUInt() == childPid) list->topLevelItem(i)->setSelected(true);
    const auto rows = list->selectedItems(); if (rows.size() != 2) return 1;
    for (int i = 0; i < 2; ++i) selected[i] = {rows[i]->data(0, Qt::UserRole).toULongLong(), childPid};
    WindowBounds work; api.get_primary_work_area(work);
    const auto plan = planTwoWindows(WindowsWindowScanner(api).scan_with_status(), selected, work, TwoWindowMode::Equal, std::uint32_t(app.applicationPid()));
    if (!plan.valid()) return 1;
    overview.findChild<QPushButton*>("previewLayout")->click(); drain(120);
    ok &= overview.property("layoutMode").toString() == "preview";
    int livePanes = 0;
    for (auto* pane : overview.findChildren<crossdesk::ui::ThumbnailSlot*>()) if (pane->isVisible() && pane->livePreviewAvailable()) ++livePanes;
    if (livePanes != 2) {
        std::cerr << "Both layout preview panes must have live DWM content\n";
        ok = false;
    }
    for (int i = 0; i < 2; ++i) { WindowBounds actual; ok &= api.get_window_bounds(selected[i].handle, actual) && same(actual, plan.plan.sources[i]); }
    const auto position = app.arguments().indexOf("--screenshot");
    if (position >= 0 && position + 1 < app.arguments().size()) { overview.screen()->grabWindow(overview.winId()).save(app.arguments()[position + 1]); drain(1800); }
    overview.findChild<QPushButton*>("confirmLayout")->click();
    QElapsedTimer confirmation; confirmation.start();
    while (overview.property("layoutMode").toString() != "overview" && confirmation.elapsed() < 5000) drain(10);
    for (int i = 0; i < 2; ++i) { WindowBounds actual; ok &= api.get_window_bounds(selected[i].handle, actual) && same(actual, plan.plan.targets[i].bounds); }
    ok &= overview.property("layoutMode").toString() == "overview";
    std::cout << "Isolated workflow: " << (ok ? "passed (live cards/main preview; two live layout panes; no moves before confirm; both targets reached)" : "failed (see diagnostics)") << '\n';
    overview.hide(); fixture.terminate(); if (!fixture.waitForFinished(3000)) { fixture.kill(); fixture.waitForFinished(3000); }
    return ok ? 0 : 1;
}
