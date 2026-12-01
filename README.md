# CrossDesk

CrossDesk 是三人的 C++17 / Qt Widgets / CMake 桌面窗口管理课程项目。
产品需求与待确认设计见[项目总览](docs/project-overview.md)，职责见[三人分工](docs/team-responsibilities.md)。

Windows 正常启动进入应用窗口总览：左侧竖排实时窗口卡片，右侧显示选中窗口的
大预览。`Ctrl+Alt+M` 打开/收起总览；选两个窗口后先预览、再确认排列。
文件格子、待办、随记及设置从“桌面工具”或托盘进入。功能与本机启动方法见
[C++/Qt 桌面功能](docs/qt-desktop-port.md)，操作规则见[交互取舍](docs/interaction-decisions.md)。
实现、分支集成情况和未验收项统一见[仓库状态](docs/repository-status.md)。

- [构建、运行与测试](docs/getting-started.md)：依赖、CMake、Qt 和非桌面/桌面测试命令。
- [Agent 与 PR 规范](agent.md)：独立工作区、提交、评审、接口边界及合并要求。
- [仓库维护](docs/repository-maintenance.md)：分支流向、GitHub 保护、自动检查和清理。
- [A 平台接口与实验](docs/a-platform-integration.md)：请求与观察结果、失败路径、DWM 与快捷键限制。
- [B 交接](docs/ai-handoff-b-core.md)、[C 交接](docs/ai-handoff-c-ui.md)、[扫描器原理](docs/windows-window-scanner.md)。
