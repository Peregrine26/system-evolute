# 实现与验证状态

2026-12-01 核对的基线：`main` 为 `0aaf36a`（PR #6 合入后），本分支采用的 C 控件副本来源为 `9fa95c3`。
本文维护实现位置与验证证据；产品目标由[项目总览](project-overview.md)持有，
角色职责由[三人分工](team-responsibilities.md)持有。后续合入时更新本表。

| 内容 | 实现位置与状态 | 证据或剩余验证 |
| --- | --- | --- |
| Windows 查询、控制及结果类型 | 已在 `main`；`WindowApiAdapter` 不只提供查询 | [A 接口与实验](a-platform-integration.md)，[PR #2](https://github.com/Peregrine26/system-evolute/pull/2) |
| 两窗布局执行器 | 已在 `main`；接收 B 提供的矩形，分别提交与观察 | 假适配器测试覆盖扫描失败、重复选择、PID 变化、拒绝、延迟和关闭 |
| 原生/Qt DWM、全局快捷键桥接 | A 的独立实验已在 `main`，不等于正式 UI 已接线 | [A 实机记录](a-platform-integration.md)；本机快捷键占用失败路径通过，真实按键仍待可用环境验证 |
| C 全屏卡片总览 | [PR #1](https://github.com/Peregrine26/system-evolute/pull/1) 已合入 `c`，尚未合入 `main` | head `507a82b` 经独立 AI 复核，本机 11/11 CTest、UI 63 项断言及 [CI](https://github.com/Peregrine26/system-evolute/actions/runs/40472354148) 通过；合并树与该 head 一致 |
| A 控件级预览桥接 | [PR #4](https://github.com/Peregrine26/system-evolute/pull/4) 已合入 `main`，合并提交 `cceae24` | 提供控件局部坐标、裁剪/遮挡及 DPI 映射；保留旧 C 夹具兼容检查，正式总览接线见下文 PR #10 |
| B 筛选、选择与布局 | [PR #6](https://github.com/Peregrine26/system-evolute/pull/6) 已合入 `main@0aaf36a` | 统一 `WindowScanResult`，边界查询失败标为不完整；PR #10 直接调用核心筛选、校验和布局，不保留另一套矩形算法 |
| 主线 Qt 用户入口 | `src/app/main.cpp` 仍是最小窗口骨架 | 不将演示程序或角色分支的能力记为正式用户流程已完成 |
| Workspace、X11、配置及整体验收 | 尚未在 `main` 实现完整流程 | [项目总览](project-overview.md)；原型、编译通过与桌面验收分别记录 |

主线 CMake 当前的非桌面用例包括核心、流水线、布局假适配器、Qt 预览区域（默认与 150% 缩放各一项）
和 Qt 生命周期；Win32/DWM 自测、控件预览与演示程序标记为 `interactive-desktop`，
CI 用 `-LE interactive-desktop` 过滤。各主题/角色分支可新增测试，不能把一个分支的
数量写成所有分支的共同事实。构建入口统一见
[构建与测试](getting-started.md)，CI 范围见[仓库维护](repository-maintenance.md)。

[Issue #5](https://github.com/Peregrine26/system-evolute/issues/5) 的扫描完整性修复和
[#9](https://github.com/Peregrine26/system-evolute/issues/9) 的共享结果类型已随 PR #6 合入。
流水线场景 6 直接断言查询失败后返回不完整，不再以宏固化旧缺陷。

本轮仓库整改针对管理流程、文档事实和自动检查。工作区里尚未提交的课程范围改写
不自动替换已发布的主线需求；角色分支中的课程简化文档须随集成 PR 由全组对账。

## PR #10 的集成状态

2026-12-01，[PR #10](https://github.com/Peregrine26/system-evolute/pull/10) 集成上述主线基线，尚未合入 `main`。
窗口总览从 `c` 分支 `9fa95c3` 的卡片和画布取副本并改造，使用 A 的控件预览桥接与现有布局执行器。
默认主入口为左侧窗口卡片、右侧所选窗口大预览；两窗排列继续分预览和确认两步。
桌面工具在同一进程中单独进入，功能和限制见 [C++/Qt 桌面功能](qt-desktop-port.md)，
冲突取舍集中在[交互取舍](interaction-decisions.md)。

本机 Windows x64 / Qt 6.8.3 / MinGW GCC 13.1，开启 CI 固定的旧 C 夹具 `5de55c0` 后通过 30 项 CTest，
另通过仓库检查及其 11 项 Python 单测。新增的原生桌面验证只枚举和移动独立子进程的两个测试窗口，
检查左侧卡片、右侧单窗和两窗预览均有实时 DWM 内容，预览不改变原边界，确认后达到目标。
分隔条保留完整拖动区域，缩放后的阴影不侵入邻窗内容；失败时保留标题和进程信息。
CI 保留原有 C 夹具检查，夹具使用自己的 UI 声明，避免与本分支适配后的控件声明混用。
CI 结果与精确提交绑定在 PR 正文；真实多屏组合、ARM64 和 Linux X11 仍待验收。

评审修复覆盖：真实文件 URL 的单词边界、跨轮次传输错误历史和未解决错误、Unicode Shell 命令结构、
未变化的格子免写入、播放器切换期间禁用旧会话控制、单实例冷启动重试，以及排列完成条件等待。
媒体读取/控制沿用已有后台线程，新增慢后端和页面销毁回归；DWM 更新复用仍有效的关系，
按来源 PID/线程验证并释放移除/失效项。不同真实显示器/DPI 组合仍需独立验收。
