# B 模块联调说明：窗口筛选、选择校验与两窗布局

PR #6 以 `main@cceae24` 为基线，提供纯 C++17 的窗口筛选、选择校验与两窗布局。
2026-12-01 按评审意见统一共享扫描结果，并修复单窗口边界查询失败时的完整性标记。
对应 [#5](https://github.com/Peregrine26/system-evolute/issues/5) 和
[#9](https://github.com/Peregrine26/system-evolute/issues/9) 的修改仍随 PR 评审，未合入主线前不关闭 issue。

## 1. 模块与构建

| 文件 | 作用 |
| --- | --- |
| `src/window_info.h` | 平台无关的 `WindowInfo`、`WindowBounds` 和唯一的 `WindowScanResult` |
| `src/core/core_types.h` | `WindowId` 以及边界比较/宽高自由函数，无扫描器依赖 |
| `src/core/window_filter.h/.cpp` | 保留可见且标题包含非空白字符的窗口；保留最小化、Explorer 和 Windows 设置 |
| `src/core/window_selection.h/.cpp` | 校验不同窗口、当前可用性；不完整扫描缺席时返回 `ScanIncomplete` |
| `src/core/window_layout.h/.cpp` | 50:50 / 60:40，固定间距 12，截断后余数归右侧，支持负原点 |
| `tests/core_tests.cpp` | 纯核心验收，包含精确边界、过滤和错误消息 |
| `tests/pipeline_tests.cpp` | 假适配器 → 真实扫描器 → 核心 → 布局执行器，覆盖拒绝、枚举中断和查询失败 |

不需要 Qt 或真实桌面的 Windows 验证：

```powershell
cmake -S . -B build-core -G "Visual Studio 17 2022" -A x64 -DCROSSDESK_BUILD_GUI=OFF
cmake --build build-core --config Release
ctest --test-dir build-core -C Release -LE interactive-desktop --output-on-failure --no-tests=error
```

`core_tests`、`pipeline_tests` 不带 `interactive-desktop` 标签，CI 的 platform 和 qt 作业按标签自动执行；
无需维护测试名称正则。真实桌面自检仍单独标记，普通验证命令不会移动或隐藏用户窗口。

## 2. 唯一的扫描结果与调用约定

`WindowScanResult` 已从 `windows_window_scanner.h` 移到 `window_info.h`，字段顺序和默认值保持
`{bool complete = false; std::vector<WindowInfo> windows;}`。包含扫描器头的原调用方仍可见同一类型。
B 删除了 `ScanSnapshot`，`validateSelection` 直接接收扫描器返回值；调用方不再复制窗口列表或转换结构。
核心只包含数据头，不依赖 Qt、适配器或 Win32。

```cpp
const auto scan = scanner.scan_with_status();
const auto picked = crossdesk::validateSelection(scan, first, second);
if (!picked.ok()) { showUtf8(picked.message); return; }

crossdesk::WindowBounds workArea;
if (!adapter.get_primary_work_area(workArea)) return;
const auto layout = crossdesk::computeLayout(workArea, mode);
if (!layout.ok()) { showUtf8(layout.message); return; }
const std::array<crossdesk::WindowMoveTarget, 2> targets{{
    {picked.first.native_handle, picked.first.process_id, layout.left},
    {picked.second.native_handle, picked.second.process_id, layout.right},
}};
const auto execution = crossdesk::LayoutExecutor(adapter).submit(targets);
```

选择与布局的 `message` 均为 UTF-8；Qt 使用 `QString::fromUtf8`，MSVC 编译目标保持 `/utf-8`。
`WindowBounds` 保留现有数据结构，宽高和比较采用自由函数，不增加重复状态。

## 3. 完整性与失败语义

旧扫描器只把枚举返回值赋给 `complete`，边界查询失败的窗口被跳过后仍可能报告完整。
现在分别记录枚举与单窗口查询结果：`complete = enumerated && queriesComplete`。
任一可管理窗口的边界查询失败时，保留其他成功窗口、继续枚举，但结果不完整；
核心对缺席的选中窗口返回 `ScanIncomplete`，只有完整扫描缺席才返回 `WindowGone`。

`pipeline_tests` 场景 6 使用正常断言验证新语义，不再用宏固化已知缺陷。
场景中查询失败发生在枚举中途，之后仍有成功查询，以防结束赋值覆盖失败标记。
场景 5 继续覆盖枚举中断，场景 3/4 覆盖目标矩形到达和拒绝移动。

## 4. 精确布局与验证范围

| 输入 | 输出 |
| --- | --- |
| 工作区 `(100,50,1101,850)`，50:50 | `(100,50,594,850)` / `(606,50,1101,850)` |
| 同工作区，60:40 | `(100,50,693,850)` / `(705,50,1101,850)` |
| 宽 13、默认间距 12 | `TooNarrow` |
| 宽 14、默认间距 12 | `(0,0,1,100)` / `(13,0,14,100)` |

2026-12-01 本机 Windows x64 / MinGW GCC 13.1，GUI 关闭，使用上述标签过滤方式验证核心和平台单测。
精确 head、命令与 CI 结果记录在 PR 正文；旧 MSVC 验证属于历史证据，不能替代新 head 检查。
真实多屏、DPI 组合及 Linux X11 构建仍待验收。
