#include "layout_math.h"

#include <QtMath>

#include "core/window_layout.h"

namespace crossdesk::ui {

namespace {

// QRect 的 right() 是闭区间（left + width - 1），WindowBounds 是半开区间
// （width == right - left）。换算时左右各差 1，别直接抄 right()/bottom()。
WindowBounds toBounds(const QRect& area) {
    return WindowBounds{area.left(), area.top(),
                        area.left() + area.width(),
                        area.top() + area.height()};
}

QRect toRect(const WindowBounds& bounds) {
    return QRect(bounds.left, bounds.top,
                 bounds.right - bounds.left,
                 bounds.bottom - bounds.top);
}

crossdesk::LayoutMode toCoreMode(LayoutMode mode) {
    return mode == LayoutMode::Equal ? crossdesk::LayoutMode::Equal5050
                                     : crossdesk::LayoutMode::Primary6040;
}

}  // namespace

bool computeLayout(const QRect& workArea,
                   int count,
                   LayoutMode mode,
                   int gap,
                   QVector<QRect>& out,
                   QString* error) {
    out.clear();

    const auto fail = [error](const QString& text) {
        if (error) {
            *error = text;
        }
        return false;
    };

    if (!workArea.isValid() || workArea.width() <= 0 || workArea.height() <= 0) {
        return fail(QStringLiteral("没有拿到屏幕可用区域，无法计算布局。"));
    }
    if (count != 2) {
        return fail(QStringLiteral("左右排列需要恰好两个窗口。"));
    }

    // 界面门槛（展示层约束，不是算术）：每列至少 320 逻辑像素，再窄就没有
    // "排列"的意义了。减间距、60:40 取整、余数归右这些算术全部交给
    // crossdesk_core::computeLayout —— 布局算术的权威在 B 的
    // src/core/window_layout.cpp（设计文档 §4.1：g=12、余数归右）。
    // 比例门槛按短板列算：60:40 时右列只有 40%，可用宽度必须让两列都够宽。
    const int spacing = gap < 0 ? 0 : gap;
    const int usable = workArea.width() - spacing;
    const int ratioNeed = (mode == LayoutMode::LeftMaster)
                              ? static_cast<int>(qCeil(kMinPaneWidth / 0.4))
                              : 2 * kMinPaneWidth;
    if (usable < ratioNeed) {
        return fail(QStringLiteral("可用区域只有 %1 像素宽，放不下两个窗口。")
                        .arg(workArea.width()));
    }

    const crossdesk::LayoutResult result = crossdesk::computeLayout(
        toBounds(workArea), toCoreMode(mode), spacing);
    if (!result.ok()) {
        // core 的失败消息是 UTF-8 中文；按 core 头文件写明的编码契约取用。
        return fail(QString::fromUtf8(result.message.c_str()));
    }

    out.push_back(toRect(result.left));
    out.push_back(toRect(result.right));
    return true;
}

}  // namespace crossdesk::ui
