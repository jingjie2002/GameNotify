# 阶段 5：Qt 组件环境验证

验证日期：2026-09-28。结论：本机现有工具链可构建、运行 ElaWidgetTools 官方示例，可以继续制作 GameNotify 界面样板。

## 打开展示程序

在资源管理器中双击：

`out/previews/ela-components/ElaWidgetToolsExample.exe`

它是第三方组件展示程序，运行不需要 MySQL 或 Redis。左侧可查看 `ElaBaseComponents`（基础控件）、`ElaCard`（卡片）、`ElaTableView`（表格）、`ElaPopup`（弹窗）和 `Setting`（设置）。窗口顶部月亮／太阳按钮可以切换主题。关闭时上游示例会弹出确认框。

当前目录用于本机预览；GameNotify 正式发布包的安装、数据库配置和完整业务启动流程属于后续工作。

## 工具链和来源

| 项目 | 实际结果 |
|---|---|
| Qt | 5.15.2，`win32-msvc`，本机位置 `F:/Anaconda/Library` |
| 编译器 | VS 2022 x64，MSVC 19.44.35226.0 |
| 构建 | C++17、CMake 3.31.6-msvc6、Ninja 1.12.1、Release |
| 私有头文件 | Qt Widgets 5.15.2 私有头文件及 `Qt5::WidgetsPrivate` 存在 |
| 可视化工具 | 本机存在 `designer.exe`；本轮未进行 Designer 的交互验收 |
| 候选组件库 | [ElaWidgetTools 官方仓库](https://github.com/Liniyous/ElaWidgetTools)，MIT 许可 |
| 固定源码 | 提交 `454cac2d57a47d3cc28577dc817793aec1881ca7` |
| 压缩包 SHA256 | `028CF0537C10EA85B78A6B3626ECE9F78C058231526D61BBABBA573AE5001C87` |

Git 浅克隆曾因连接重置失败，随后使用官方 codeload 压缩包完成下载。来源和校验值保存在 `tools/qt-environment-dependency.json`，上游许可证已复制到预览目录。

## 实际解决的问题

1. **Qt 5 moc 与中文 include 路径。** 首次链接失败，缺失宏生成的属性信号。对 `ElaWindow.h` 做最小对照：中文 include 路径下 `pCurrentStackIndexChanged` 出现 0 次，英文路径映射下出现 5 次；保留中文输入文件、仅补充英文 include 路径也出现 5 次。验证脚本临时映射工作区，用 `CMAKE_AUTOMOC_MOC_OPTIONS` 补充路径，并在构建和部署结束后移除自己创建的映射。没有移动工程目录。
2. **部署路径与 Conda 运行库。** 使用英文映射路径调用 `windeployqt`，检查实际收集到的 Qt DLL 和 `qwindows.dll`。清理 PATH 后首次启动返回 `0xC0000135`（缺少 DLL）；依赖扫描补齐 `zlib`、`zstd`、PNG、JPEG、SSL/Crypto 和 Qt PDF 的本机运行库后，程序正常启动。

上游示例入口仅加入一个可选的 `--environment-check` 检查钩子；普通运行仍显示上游示例页面。检查代码位于 `tools/qt-environment-probe.h`，不接入 GameNotify 的数据库或业务协议。

## 运行验收

使用 Windows 平台插件，子进程 PATH 仅保留 Windows/System32，清除 Qt 插件和 QML 路径环境变量；插件目录由预览目录的 `qt.conf` 指定。

程序通过导航 API 切换页面并检查实际当前页、可见性、主题、窗口尺寸和截图保存：

| 检查 | 结果 |
|---|---|
| 首页、基础控件、卡片、表格、弹窗页面、设置页面 | 6 项通过 |
| 深色基础控件页面 | 通过 |
| 缩小窗口后重新显示首页 | 通过 |
| 正常关闭与进程退出 | 返回 0 |
| 图像查看 | 首页、基础控件和深色截图中的文字、图标及页面内容正常显示 |
| 复现脚本 | `verify-qt-environment.ps1 -CleanBuild` 完成全部目标的干净构建和 8/8 运行检查 |

原始报告和八张截图位于 `out/build/qt-environment-qa/`，本次工具链、源码、可执行文件校验值及运行结果快照见 [STAGE-5-ENVIRONMENT.json](STAGE-5-ENVIRONMENT.json)。最终报告的 Qt 插件搜索路径仅包含预览目录，临时盘符映射和测试进程均已清理。这验证了组件环境与上述页面路径；尚未逐一测试全部控件、弹窗行为、屏幕采集功能或不同电脑的兼容性。用户实际操作与外观反馈属于下一批样板验收。

## 复现

在项目根目录运行：

```powershell
.\scripts\verify-qt-environment.ps1 -CleanBuild
```

脚本从本机配置的 `qt_bin` 推导 Qt SDK；也可传入 `-QtRoot`。下载、源码、构建、日志、预览及截图位于被 Git 忽略的 `out/`；依赖版本、验证入口和记录在仓库中保留。源码目录内的上游 CMake 虽打印作者的 SDK 示例路径，实际 Qt 选择由本机 `CMAKE_PREFIX_PATH` 指定。

下一步：使用已验证的组件库制作 GameNotify“任务管理＋创建通知”样板，提供明确标注的演示数据和正常、空列表、加载、错误状态。
