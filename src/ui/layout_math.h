#pragma once

#include "window_item.h"

#include <QRect>
#include <QString>
#include <QVector>

namespace crossdesk::ui {

// 左右排列时每一列的最小宽度。再窄就没有"排列"的意义了。
inline constexpr int kMinPaneWidth = 320;

// 两列之间的固定间距，单位与屏幕坐标一致。
inline constexpr int kPaneGap = 12;

// 布局算术的 UI 适配层。
//
// 这是 UI 里唯一一处"算位置"的入口。减间距、等分 / 60:40 取整、余数归右等
// 算术已交给 B 的 crossdesk_core::computeLayout（src/core/window_layout.cpp，
// 设计文档 §4.1 口径）；本层只保留两件 UI 自己的事：
//   1. QRect（闭区间 right()）与 WindowBounds（半开区间）的换算；
//   2. 展示层门槛：每列至少 kMinPaneWidth，空间不够时给出能直接显示的
//      中文原因，而不是把窗口压成一条。
//
// 与旧实现的两处口径差异（对齐设计文档的结果）：
//   * 60:40 的左列从 qRound 改为 floor，整除余数归右列（两列宽度之和仍
//     恰好等于可用宽度，无 1 像素缝隙）；
//   * 窄屏上不再把 60:40 钳位变形（旧实现会把比例悄悄改成近似 50:50），
//     改为诚实地按"两列都 ≥320"拒绝。
//
// workArea 必须与窗口位置使用同一个坐标系（由 A 提供）；这里不写死分辨率。
// 失败时返回 false，error 里给出能直接显示给用户的中文原因。
bool computeLayout(const QRect& workArea,
                   int count,
                   LayoutMode mode,
                   int gap,
                   QVector<QRect>& out,
                   QString* error);

}  // namespace crossdesk::ui
