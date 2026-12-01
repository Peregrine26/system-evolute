#include "desktop/window_overview.h"
#include "platform/windows/win32_api_adapter.h"
#include "platform/windows/qt_desktop_bridge.h"
#include "window_layout.h"
#include "window_catalog.h"
#include "ui/window_cards.h"
#include "ui/preview_widgets.h"

#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QLabel>
#include <QHeaderView>
#include <QScrollBar>
#include <QSplitter>
#include <QScreen>
#include <QResizeEvent>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QShortcut>
#include <QSignalBlocker>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <optional>

namespace crossdesk::desktop {
namespace {
QString ui(const char* text) { return QCoreApplication::translate("CrossDesk", text); }
std::uint32_t ownPid() { return std::uint32_t(QCoreApplication::applicationPid()); }
QString identity(NativeWindowHandle handle, std::uint32_t pid) { return QString::number(qulonglong(handle)) + '/' + QString::number(pid); }
QString planError(LayoutPlanError error) {
    switch (error) {
    case LayoutPlanError::ScanIncomplete: return ui("扫描未完成，未移动窗口；请刷新重试");
    case LayoutPlanError::InvalidWorkArea: return ui("工作区不足，无法预览排列");
    case LayoutPlanError::WindowMissing: return ui("窗口已关闭或不可管理，请重新选择");
    case LayoutPlanError::IdentityChanged: return ui("窗口身份已变化，请重新选择");
    case LayoutPlanError::WindowChanged: return ui("窗口位置已变化，请重新预览后确认");
    case LayoutPlanError::WorkAreaChanged: return ui("屏幕工作区已变化，请重新预览后确认");
    default: return ui("请选择两个不同窗口");
    }
}
class SidebarList final : public QTreeWidget {
public:
    using QTreeWidget::QTreeWidget;
    std::function<void()> resized;
protected:
    void resizeEvent(QResizeEvent* event) override { QTreeWidget::resizeEvent(event); if (resized) resized(); }
};
class PreviewPane final : public ui::LayoutPreview {
public:
    using ui::LayoutPreview::LayoutPreview;
    std::function<void()> resized;
protected:
    void resizeEvent(QResizeEvent* event) override { ui::LayoutPreview::resizeEvent(event); if (resized) resized(); }
};

}

struct WindowOverview::Impl {
    enum class Mode { Overview, Preview, Submitting };
    WindowOverview& owner;
    std::unique_ptr<Win32ApiAdapter> native;
    const WindowApiAdapter& api;
    WindowsWindowScanner scanner;
    SidebarList* list;
    QSplitter* scene;
    QWidget* arrangementControls;
    QLabel *windowCount, *emptyPreview;
    std::vector<WindowInfo> snapshot;
    bool initialSelection = true;
    QHash<qulonglong, ui::WindowCard*> cards;
    PreviewPane* preview;
    QLabel *titles, *status, *instruction, *shortcutStatus;
    QComboBox* ratio;
    QPushButton *refresh, *locate, *begin, *confirm, *back, *swap, *tools;
    std::unique_ptr<QtDesktopBridge> bridge;
    QPropertyAnimation animation;
    Mode mode = Mode::Overview;
    bool transition = false, closing = false;
    std::optional<TwoWindowPlan> plan;

    Impl(WindowOverview& window, const WindowApiAdapter* injected)
        : owner(window), native(injected ? nullptr : std::make_unique<Win32ApiAdapter>()), api(injected ? *injected : *native), scanner(api) {
        owner.setObjectName("windowOverview");
        owner.setStyleSheet(
            "#windowOverview, #windowOverview QWidget {background:#0f1114;color:#e6e8ec;font-family:'Microsoft YaHei UI';font-size:13px;}"
            "#windowOverview QPushButton, #windowOverview QComboBox {background:#252a35;border:1px solid #343c49;border-radius:6px;padding:7px 14px;}"
            "#windowOverview QPushButton:hover {background:#323b49;}"
            "#windowOverview QPushButton:disabled {color:#737b88;border-color:#252a35;}"
            "#windowOverview QPushButton#confirmLayout {background:#0a84ff;color:white;border-color:#0a84ff;}"
            "#windowOverview QLabel#overviewHeading {font-size:19px;font-weight:600;}"
            "#windowOverview QLabel#cardProcess, #windowOverview QLabel#overviewInstruction, #windowOverview QLabel#overviewStatus, #windowOverview QLabel#overviewShortcutStatus {color:#a6afbc;}"
            "#windowOverview QSplitter::handle {background:#242a34;width:8px;}"
            "#windowOverview QScrollBar:vertical {background:#171b22;width:8px;}"
            "#windowOverview QScrollBar::handle:vertical {background:#414b5c;min-height:30px;border-radius:4px;}"
            "#windowOverview QScrollBar::add-line:vertical, #windowOverview QScrollBar::sub-line:vertical {height:0;}"
        );
        auto* layout = new QVBoxLayout(&owner);
        layout->setContentsMargins(18, 14, 18, 12); layout->setSpacing(10);
        auto* actions = new QHBoxLayout;
        auto* heading = new QLabel(ui("CrossDesk · 窗口总览")); heading->setObjectName("overviewHeading"); actions->addWidget(heading); actions->addSpacing(18);
        refresh = new QPushButton(ui("刷新 · Ctrl+R")); refresh->setObjectName("refreshWindows"); actions->addWidget(refresh);
        locate = new QPushButton(ui("定位 · Enter")); locate->setObjectName("activateWindow"); actions->addWidget(locate);
        actions->addStretch(); tools = new QPushButton(ui("桌面工具")); tools->setObjectName("openDesktopTools"); actions->addWidget(tools); layout->addLayout(actions);
        instruction = new QLabel; instruction->setObjectName("overviewInstruction"); instruction->setWordWrap(true); layout->addWidget(instruction);
        arrangementControls = new QWidget; arrangementControls->setObjectName("arrangementControls");
        auto* controls = new QHBoxLayout(arrangementControls); controls->setContentsMargins(0, 0, 0, 0);
        ratio = new QComboBox; ratio->setObjectName("layoutRatio"); ratio->addItems({ui("等宽 50:50"), ui("左侧主窗口 60:40")}); controls->addWidget(ratio);
        begin = new QPushButton(ui("预览排列 · Ctrl+Enter")); begin->setObjectName("previewLayout"); controls->addWidget(begin);
        back = new QPushButton(ui("返回总览 · Esc")); back->setObjectName("backToOverview"); controls->addWidget(back);
        swap = new QPushButton(ui("交换左右")); swap->setObjectName("swapLayoutWindows"); controls->addWidget(swap);
        controls->addStretch();
        confirm = new QPushButton(ui("确认排列 · Ctrl+Enter")); confirm->setObjectName("confirmLayout"); controls->addWidget(confirm); layout->addWidget(arrangementControls);
        scene = new QSplitter(Qt::Horizontal); scene->setObjectName("windowScene");
        // Reserve the complete drag target; a 1px handle expands its hit area
        // over the adjacent preview and the bridge correctly rejects that overlap.
        scene->setHandleWidth(8);
        auto* sidebar = new QWidget; sidebar->setObjectName("windowSidebar"); sidebar->setMinimumWidth(240); sidebar->setMaximumWidth(380);
        auto* sideLayout = new QVBoxLayout(sidebar); sideLayout->setContentsMargins(0, 0, 0, 0); sideLayout->setSpacing(8);
        windowCount = new QLabel; windowCount->setObjectName("windowCount"); sideLayout->addWidget(windowCount);
        list = new SidebarList; list->setObjectName("windowList"); list->setHeaderLabels({ui("窗口"), ui("进程"), ui("位置与大小")});
        list->setHeaderHidden(true); list->setRootIsDecorated(false); list->setColumnHidden(1, true); list->setColumnHidden(2, true);
        list->header()->setSectionResizeMode(0, QHeaderView::Stretch); list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setSelectionMode(QAbstractItemView::ExtendedSelection); list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        list->setStyleSheet("QTreeWidget {border:0;background:transparent;padding:0;} QTreeWidget::item {padding:3px;border:0;} QTreeWidget::item:selected {background:transparent;}");
        sideLayout->addWidget(list, 1); scene->addWidget(sidebar);
        auto* main = new QWidget; main->setObjectName("mainWindowPreview"); auto* mainLayout = new QVBoxLayout(main); mainLayout->setContentsMargins(0, 0, 0, 0);
        titles = new QLabel; titles->setObjectName("selectedWindowTitle"); titles->setTextFormat(Qt::PlainText); titles->setWordWrap(true); mainLayout->addWidget(titles);
        preview = new PreviewPane; preview->setObjectName("layoutPreview"); mainLayout->addWidget(preview, 1);
        emptyPreview = new QLabel(ui("选择左侧窗口，右侧显示实时大预览")); emptyPreview->setObjectName("emptyWindowPreview"); emptyPreview->setAlignment(Qt::AlignCenter); mainLayout->addWidget(emptyPreview, 1);
        scene->addWidget(main); scene->setStretchFactor(0, 0); scene->setStretchFactor(1, 1); scene->setSizes({320, 1100});
        layout->addWidget(scene, 1);
        status = new QLabel; status->setObjectName("overviewStatus"); status->setTextFormat(Qt::PlainText); status->setWordWrap(true); layout->addWidget(status);
        shortcutStatus = new QLabel; shortcutStatus->setObjectName("overviewShortcutStatus"); shortcutStatus->setTextFormat(Qt::PlainText); shortcutStatus->setWordWrap(true); layout->addWidget(shortcutStatus);
        shortcutStatus->hide();
        bridge = std::make_unique<QtDesktopBridge>(owner);
        preview->resized = [this] { QTimer::singleShot(0, &owner, [this] { previews(); }); };
        list->resized = [this] { resizeCards(); QTimer::singleShot(0, &owner, [this] { previews(); }); };
        QObject::connect(list->verticalScrollBar(), &QScrollBar::valueChanged, &owner, [this] { QTimer::singleShot(0, &owner, [this] { previews(); }); });
        QObject::connect(scene, &QSplitter::splitterMoved, &owner, [this] { resizeCards(); QTimer::singleShot(0, &owner, [this] { previews(); }); });
        QObject::connect(refresh, &QPushButton::clicked, &owner, [this] { if (!busy()) { leavePreview(false); rescan(); } });
        QObject::connect(locate, &QPushButton::clicked, &owner, [this] { activate(); });
        QObject::connect(begin, &QPushButton::clicked, &owner, [this] { beginPreview(); });
        QObject::connect(confirm, &QPushButton::clicked, &owner, [this] { execute(); });
        QObject::connect(back, &QPushButton::clicked, &owner, [this] { if (!busy()) leavePreview(true); });
        QObject::connect(swap, &QPushButton::clicked, &owner, [this] { if (plan && !busy()) { auto ids = identities(); std::swap(ids[0], ids[1]); buildPreview(ids); } });
        QObject::connect(tools, &QPushButton::clicked, &owner, [this] { if (!busy() && owner.openDesktopTools) owner.openDesktopTools(); });
        QObject::connect(list, &QTreeWidget::itemSelectionChanged, &owner, [this] { if (mode == Mode::Overview) previews(); updateUi(); });
        QObject::connect(ratio, &QComboBox::currentIndexChanged, &owner, [this] { if (plan && !busy()) buildPreview(identities()); else previews(); });
        QObject::connect(&animation, &QPropertyAnimation::finished, &owner, [this] {
            transition = false; owner.setWindowOpacity(1.0);
            if (closing) { closing = false; owner.hide(); }
            updateUi(); previews();
        });
        auto shortcut = [this](const QKeySequence& key, const std::function<void()>& action) {
            auto* command = new QShortcut(key, &owner); command->setAutoRepeat(false); QObject::connect(command, &QShortcut::activated, &owner, action);
        };
        shortcut(QKeySequence("Ctrl+R"), [this] { if (!busy()) { leavePreview(false); rescan(); } });
        shortcut(QKeySequence(Qt::Key_Return), [this] { activate(); });
        shortcut(QKeySequence("Ctrl+Return"), [this] { if (mode == Mode::Overview) beginPreview(); else execute(); });
        shortcut(QKeySequence(Qt::Key_Escape), [this] { if (!busy()) { if (mode == Mode::Preview) leavePreview(true); else requestHide(); } });
        auto* collapse = new QPushButton(ui("收起 · Esc")); collapse->setObjectName("collapseOverview"); actions->addWidget(collapse);
        QObject::connect(collapse, &QPushButton::clicked, &owner, [this] { requestHide(); });
        updateUi();
    }
    bool busy() const { return transition || mode == Mode::Submitting; }
    static NativeWindowHandle handle(QTreeWidgetItem* row) { return row->data(0, Qt::UserRole).toULongLong(); }
    static std::uint32_t pid(QTreeWidgetItem* row) { return row->data(0, Qt::UserRole + 1).toUInt(); }
    std::array<WindowIdentity, 2> identities() const { return {{{plan->targets[0].window, plan->targets[0].process_id}, {plan->targets[1].window, plan->targets[1].process_id}}}; }
    void updateUi() {
        const bool inPreview = mode != Mode::Overview;
        owner.setProperty("layoutMode", mode == Mode::Submitting ? "submitting" : inPreview ? "preview" : "overview");
        begin->setVisible(!inPreview); back->setVisible(inPreview); swap->setVisible(inPreview); confirm->setVisible(inPreview); list->setEnabled(!busy() && !inPreview);
        arrangementControls->setVisible(inPreview || list->selectedItems().size() == 2);
        refresh->setEnabled(!busy()); locate->setEnabled(!busy() && !inPreview && list->selectedItems().size() == 1);
        ratio->setEnabled(!busy()); begin->setEnabled(!busy() && list->selectedItems().size() == 2);
        back->setEnabled(!busy()); swap->setEnabled(!busy()); confirm->setEnabled(!busy() && bool(plan)); tools->setEnabled(!busy());
        instruction->setText(inPreview ? ui("这里只预览目标位置，确认后才移动窗口。Esc 返回总览。") : ui("单击左侧卡片查看主窗口；Ctrl+单击选择第二个，预览后确认排列。Enter 定位。"));
    }
    void animate(bool hide = false) {
        animation.stop(); bridge->clear_previews(); closing = hide;
        if (QApplication::platformName() == "offscreen" || owner.property("reducedMotion").toBool()) {
            transition = false; if (hide) { closing = false; owner.hide(); } updateUi(); previews(); return;
        }
        transition = true; updateUi(); animation.setTargetObject(&owner); animation.setPropertyName("windowOpacity");
        animation.setStartValue(hide ? 1.0 : 0.72); animation.setEndValue(hide ? 0.2 : 1.0); animation.setDuration(140); animation.start();
    }
    void requestHide() { if (!busy()) animate(true); }
    void leavePreview(bool animated) {
        if (mode == Mode::Submitting) return;
        plan.reset(); preview->clear(); mode = Mode::Overview; updateUi();
        status->setText(ui("已返回总览，窗口位置未改变")); preview->update();
        if (animated) animate(); else previews();
    }
    void rescan() {
        const auto result = scanner.scan_with_status();
        if (!result.complete) { status->setText(ui("扫描未完成，请重试；保留上一次窗口列表")); return; }
        QStringList selected; for (auto* row : list->selectedItems()) selected << identity(handle(row), pid(row));
        QSignalBlocker blocker(list); bridge->clear_previews(); cards.clear(); list->clear(); snapshot = result.windows;
        for (const auto& window : applicationWindows(result.windows, ownPid())) {
            const auto& b = window.bounds;
            auto* row = new QTreeWidgetItem(list, {QString::fromStdWString(window.title), QString::fromStdWString(window.process_name),
                QString("%1,%2 · %3×%4").arg(b.left).arg(b.top).arg(b.right - b.left).arg(b.bottom - b.top)});
            row->setData(0, Qt::UserRole, QVariant::fromValue<qulonglong>(window.native_handle)); row->setData(0, Qt::UserRole + 1, window.process_id);
            row->setSelected(selected.contains(identity(window.native_handle, window.process_id)));
            auto* tile = new QWidget; tile->setAttribute(Qt::WA_TransparentForMouseEvents);
            auto* tileLayout = new QVBoxLayout(tile); tileLayout->setContentsMargins(5, 5, 5, 5); tileLayout->setSpacing(4);
            auto* card = new ui::WindowCard; card->setObjectName("sidebarWindowCard"); card->setWindow(itemFor(window.native_handle)); tileLayout->addWidget(card, 1);
            auto* title = new QLabel(QString::fromStdWString(window.title)); title->setObjectName("cardTitle"); title->setTextFormat(Qt::PlainText); title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred); title->setToolTip(title->text()); tileLayout->addWidget(title);
            auto* process = new QLabel(QString::fromStdWString(window.process_name)); process->setObjectName("cardProcess"); process->setTextFormat(Qt::PlainText); process->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred); tileLayout->addWidget(process);
            list->setItemWidget(row, 0, tile); cards.insert(qulonglong(window.native_handle), card);
        }
        if (initialSelection && list->topLevelItemCount()) { list->setCurrentItem(list->topLevelItem(0)); list->topLevelItem(0)->setSelected(true); initialSelection = false; }
        windowCount->setText(ui("打开的窗口 · %1").arg(list->topLevelItemCount())); resizeCards();
        status->setText(ui("单击查看，Ctrl+单击选第二个窗口；Enter 定位，Ctrl+Enter 预览排列")); updateUi(); previews();
    }
    ui::WindowItem itemFor(NativeWindowHandle handle) const {
        ui::WindowItem item; item.id = handle;
        for (const auto& w : snapshot) if (w.native_handle == handle) {
            item.title = QString::fromStdWString(w.title); item.processName = QString::fromStdWString(w.process_name);
            const auto& b = w.bounds; item.bounds = QRect(b.left, b.top, b.right - b.left, b.bottom - b.top); item.hasBounds = true; break;
        }
        return item;
    }
    void resizeCards() {
        if (!list) return;
        const int width = qMax(160, list->viewport()->width() - 8);
        const int count = qMax(1, qMin(4, list->topLevelItemCount()));
        const int height = qBound(150, (list->viewport()->height() - 8) / count, 235);
        for (int i = 0; i < list->topLevelItemCount(); ++i) {
            auto* row = list->topLevelItem(i); const QSize desired(width, height);
            if (row->sizeHint(0) != desired) row->setSizeHint(0, desired);
            if (auto* tile = list->itemWidget(row, 0)) {
                if (auto* title = tile->findChild<QLabel*>("cardTitle")) title->setText(title->fontMetrics().elidedText(row->text(0), Qt::ElideRight, qMax(40, width - 20)));
                if (auto* process = tile->findChild<QLabel*>("cardProcess")) { process->setText(process->fontMetrics().elidedText(row->text(1), Qt::ElideRight, qMax(40, width - 20))); process->setToolTip(row->text(1)); }
            }
        }
    }
    void previews() {
        if (!owner.isVisible() || transition) return;
        const auto rows = list->selectedItems();
        const auto primary = rows.isEmpty() ? NativeWindowHandle(0) : handle(rows.first());
        for (auto it = cards.begin(); it != cards.end(); ++it) {
            it.value()->setSelected(it.key() == primary);
            it.value()->setSecondary(rows.size() > 1 && it.key() == handle(rows[1]));
        }
        WindowBounds area{}; api.get_primary_work_area(area);
        const QRect work(area.left, area.top, area.right - area.left, area.bottom - area.top);
        if (plan) {
            QVector<ui::WindowItem> windows;
            QVector<ui::Placement> places;
            for (const auto& target : plan->targets) { const auto& b = target.bounds; windows << itemFor(target.window); places << ui::Placement{target.window, QRect(b.left, b.top, b.right - b.left, b.bottom - b.top)}; }
            preview->showArrangement(work, places, windows);
        } else if (primary) preview->showSingle(work, itemFor(primary));
        else preview->clear();
        preview->setVisible(bool(plan) || primary); emptyPreview->setVisible(!plan && !primary);
        std::vector<QtWidgetPreview> regions;
        for (auto* pane : preview->findChildren<ui::ThumbnailSlot*>()) if (pane->isVisible() && pane->windowId()) regions.push_back({pane->windowId(), pane, pane->contentRect()});
        const auto mainCount = regions.size();
        for (auto it = cards.begin(); it != cards.end(); ++it) regions.push_back({NativeWindowHandle(it.key()), it.value(), it.value()->contentRect()});
        if (regions.empty()) { bridge->clear_previews(); titles->setText(ui("没有可预览的窗口")); return; }
        const auto results = bridge->set_widget_previews(regions);
        for (std::size_t i = 0; i < regions.size(); ++i) {
            if (auto* pane = qobject_cast<ui::ThumbnailSlot*>(regions[i].widget)) pane->setLivePreviewAvailable(results[i].ready());
            if (auto* card = qobject_cast<ui::WindowCard*>(regions[i].widget)) card->setLivePreviewAvailable(results[i].ready());
        }
        QStringList text;
        for (int i = 0; i < int(mainCount); ++i) {
            const auto item = itemFor(regions[i].source);
            text << item.title.left(70) + (results[i].ready() ? ui(" · 实时预览") : ui(" · 此窗口暂不可预览"));
        }
        titles->setText(text.isEmpty() ? ui("选择左侧窗口，右侧显示实时大预览") : text.join("     |     "));
    }

    void activate() {
        if (busy() || mode != Mode::Overview) return;
        const auto selected = list->selectedItems();
        if (selected.size() != 1) { status->setText(ui("请选择一个窗口")); return; }
        const auto window = handle(selected.first());
        if (api.get_process_id(window) != pid(selected.first()) || pid(selected.first()) == ownPid()) { status->setText(ui("窗口身份已变化，请刷新")); return; }
        const auto result = api.activate_window(window);
        status->setText(result.reached_target() ? ui("已定位窗口") : result.status == WindowOperationStatus::RequestedUnconfirmed
            ? ui("定位请求已接受，Windows 尚未确认") : ui("窗口已关闭或 Windows 拒绝置前"));
        if (result.reached_target()) { bridge->clear_previews(); owner.hide(); }
    }
    void beginPreview() {
        if (busy() || mode != Mode::Overview) return;
        const auto selected = list->selectedItems();
        if (selected.size() != 2) { status->setText(ui("请选择两个不同窗口")); return; }
        buildPreview({{{handle(selected[0]), pid(selected[0])}, {handle(selected[1]), pid(selected[1])}}});
    }
    void buildPreview(const std::array<WindowIdentity, 2>& selected) {
        WindowBounds work;
        if (!api.get_primary_work_area(work)) { status->setText(ui("无法读取工作区")); return; }
        const auto scan = scanner.scan_with_status();
        const auto result = planTwoWindows(scan, selected, work, ratio->currentIndex() ? TwoWindowMode::MainLeft : TwoWindowMode::Equal, ownPid());
        if (!result.valid()) { leavePreview(false); status->setText(planError(result.error)); return; }
        plan = result.plan; mode = Mode::Preview;
        status->setText(ui("预览已就绪；确认排列后才会移动这两个窗口")); updateUi(); animate();
    }
    void execute() {
        if (busy() || mode != Mode::Preview || !plan) return;
        WindowBounds work;
        if (!api.get_primary_work_area(work)) { status->setText(ui("无法读取工作区")); return; }
        const auto error = validateTwoWindowPlan(*plan, scanner.scan_with_status(), work, ownPid());
        if (error != LayoutPlanError::None) {
            if (error != LayoutPlanError::ScanIncomplete) { leavePreview(false); rescan(); }
            status->setText(planError(error)); return;
        }
        const auto frozen = *plan; mode = Mode::Submitting; updateUi();
        auto execution = LayoutExecutor(api).submit(frozen.targets);
        if (!execution.submitted) { mode = Mode::Overview; plan.reset(); preview->clear(); rescan(); status->setText(ui("选择已失效或扫描未完成，请刷新重试")); return; }
        QElapsedTimer elapsed; elapsed.start();
        QTimer::singleShot(40, &owner, [this, execution, elapsed] { observeExecution(execution, elapsed); });
    }
    void observeExecution(LayoutExecution execution, QElapsedTimer elapsed) {
        LayoutExecutor(api).observe(execution);
        bool pending = false;
        for (const auto& report : execution.windows) pending |= report.observation != MoveObservation::Reached
            && report.observation != MoveObservation::Missing && report.request.status != WindowOperationStatus::Rejected;
        if (pending && elapsed.elapsed() < 1500) {
            QTimer::singleShot(40, &owner, [this, execution, elapsed] { observeExecution(execution, elapsed); });
            return;
        }
        QStringList reports;
        for (int i = 0; i < 2; ++i) {
            const auto& report = execution.windows[i];
            reports << ui("窗口 %1：%2").arg(i + 1).arg(report.observation == MoveObservation::Reached ? ui("已达到目标")
                : report.observation == MoveObservation::ScanIncomplete ? ui("扫描未完成，状态未知")
                : report.observation == MoveObservation::Missing ? ui("窗口已失效")
                : report.request.status == WindowOperationStatus::Rejected ? ui("Windows 未接受调整请求，请查看实际位置") : ui("未达到目标，可能不支持调整大小"));
        }
        mode = Mode::Overview; plan.reset(); preview->clear(); rescan(); status->setText(reports.join(ui("；"))); updateUi(); animate();
    }
};

WindowOverview::WindowOverview(QWidget* parent) : QWidget(parent, Qt::Window | Qt::FramelessWindowHint) {
    setWindowTitle(ui("CrossDesk · 窗口总览")); resize(1400, 850); setMinimumSize(800, 560); impl_ = std::make_unique<Impl>(*this, nullptr);
}
WindowOverview::WindowOverview(const WindowApiAdapter& api, QWidget* parent) : QWidget(parent, Qt::Window | Qt::FramelessWindowHint) {
    setWindowTitle(ui("CrossDesk · 窗口总览")); resize(1400, 850); setMinimumSize(800, 560); impl_ = std::make_unique<Impl>(*this, &api);
}
WindowOverview::~WindowOverview() = default;
void WindowOverview::setShortcutStatus(const QString& message) { impl_->shortcutStatus->setText(message); impl_->shortcutStatus->setVisible(!message.isEmpty()); }
void WindowOverview::showOverview() {
    if (auto* modal = QApplication::activeModalWidget()) { modal->raise(); modal->activateWindow(); return; }
    if (impl_->mode == Impl::Mode::Submitting) { raise(); activateWindow(); return; }
    if (impl_->mode != Impl::Mode::Submitting) { impl_->animation.stop(); impl_->transition = false; impl_->closing = false; impl_->leavePreview(false); }
    if (!isVisible() || isMinimized()) showFullScreen(); else { impl_->rescan(); impl_->animate(); }
    raise(); activateWindow();
}
void WindowOverview::toggleOverview() {
    if (auto* modal = QApplication::activeModalWidget()) { modal->raise(); modal->activateWindow(); return; }
    if (isVisible() && !isMinimized()) impl_->requestHide(); else showOverview();
}
void WindowOverview::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (impl_) QTimer::singleShot(0, this, [this] {
        const int side = qBound(240, int(width() * 0.22), 380);
        impl_->scene->setSizes({side, qMax(240, impl_->scene->width() - side - impl_->scene->handleWidth())});
        impl_->resizeCards(); impl_->previews();
    });
}
void WindowOverview::showEvent(QShowEvent* event) {
    QWidget::showEvent(event); if (impl_->mode != Impl::Mode::Submitting) impl_->rescan(); impl_->animate();
}
void WindowOverview::hideEvent(QHideEvent* event) { impl_->bridge->clear_previews(); QWidget::hideEvent(event); }
void WindowOverview::closeEvent(QCloseEvent* event) { event->ignore(); if (closeRequested) closeRequested(); else impl_->requestHide(); }
} // namespace crossdesk::desktop
