#pragma once

#include "crossdesk_service.h"
#include "window_item.h"

#include <QHash>
#include <QPixmap>
#include <QVector>
#include <QWidget>

class QGraphicsOpacityEffect;
class QLabel;
class QPushButton;
class QShowEvent;
class QTimer;

namespace crossdesk::ui {

class CardStack;
class LayoutPreview;

// 主窗口：左边一摞窗口卡，右边是选中的那个窗口，铺满整个显示器。
//
// 两条硬规则写在代码里，答辩时可以直接指着讲：
//   1. 界面只认 CrossDeskService，不 include windows.h，不自己算窗口归属；
//   2. 界面不保存第二份"窗口在哪"的真相——每次刷新都重新读服务，失败状态也只记
//      "哪个窗口失败 + 原因"，位置永远以服务为准。
class MainWindow : public QWidget {
    Q_OBJECT

public:
    explicit MainWindow(CrossDeskService* service, QWidget* parent = nullptr);

    // 是否允许真正隐藏窗口。只有 A 的全局热键接入后才应打开，
    // 否则窗口一收起就从任务栏消失，用户再也叫不回来。
    void setAllowHide(bool allow);

    // 收起：Esc 或全局热键触发。
    void collapse();

    WindowId selectedWindow() const { return m_selected; }

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void buildUi();
    void connectService();

    void applyWindows();
    void onCardClicked(WindowId id, Qt::KeyboardModifiers modifiers);
    void onCardActivated(WindowId id);  // 双击 = 把真实窗口切到前台
    void onRefresh();
    void onActivate();
    void onArrange();  // M3：确认两窗左右排列
    // 右键窗口：展开该格子堆叠的所有项目（全屏、模糊背景）。
    // stack 是该格子里从最前到最里的所有窗口（最多 4 层）。
    // previews 是这些窗口对应的预览画面（假数据模式由 FakeService 生成）。
    void openTaskView(const QVector<WindowItem>& stack, const QHash<WindowId, QPixmap>& previews);

    void showSelection(bool animate = true);  // 选中变化后刷新右侧画面

    void showSelected(bool animate = true);
    void setStatus(const QString& text, bool error = false);
    void layoutStatus();
    void updateArrangeToolbar();  // 按选中数量显示/隐藏排列工具条
    void finishArrange();         // 两窗结果都回来后聚合写状态条、恢复按钮
    void onArrangeTimeout();      // 服务违约兜底：两窗结果一直没回来时恢复界面

    const WindowItem* findWindow(WindowId id) const;

    CrossDeskService* m_service = nullptr;
    QVector<WindowItem> m_windows;
    WindowId m_selected = 0;
    WindowId m_secondSelected = 0;  // M3：Ctrl+点第二张卡选中，两窗排列
    LayoutMode m_layoutMode = LayoutMode::Equal;  // 等宽 / 左侧主窗口 60:40
    QHash<WindowId, QString> m_failures;

    CardStack* m_cards = nullptr;
    LayoutPreview* m_canvas = nullptr;
    QLabel* m_statusLabel = nullptr;
    QGraphicsOpacityEffect* m_sceneEffect = nullptr;

    // M3 排列工具条：选了两个窗口才显示
    QWidget* m_arrangeBar = nullptr;
    QPushButton* m_equalBtn = nullptr;
    QPushButton* m_masterBtn = nullptr;
    QPushButton* m_arrangeBtn = nullptr;
    // 批次超时兜底：服务契约是"恰好两条结果"，但契约靠实现自觉，
    // 违约时按钮不能永久禁用、状态条不能永远停在"排列中"。
    QTimer* m_arrangeTimeoutTimer = nullptr;

    // 排列批次进行中：还差几条结果 + 已收到的结果。
    // 服务契约是"恰好两条、先左后右"；聚合按窗口 id 配对，不按到达顺序猜，
    // 实现就算乱序回报也不会把名字安错头。数量不对走防御分支，不越界。
    int m_arrangePending = 0;
    QVector<OperationResult> m_arrangeResults;
    WindowId m_arrangeLeftId = 0;
    WindowId m_arrangeRightId = 0;
    // 发起排列时两个窗口的标题快照：结果回来前列表可能变（窗口被关、被刷新），
    // 失败提示要用发起时的名字，否则会退化成"已选窗口"这种没法认的称呼。
    QString m_arrangeLeftName;
    QString m_arrangeRightName;

    bool m_allowHide = false;
    bool m_firstShow = true;
    bool m_statusTakenByRefresh = false;
};

}  // namespace crossdesk::ui
