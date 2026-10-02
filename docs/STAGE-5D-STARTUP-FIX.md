# 5D 后续修复：启动时输入框闪窗

2026-09-29，分支 `2026-09-28`。**已修复并更新运行包。** 用户通过根目录 `GameNotify.lnk` 发现主窗口打开前有多个白色小窗口闪过。当前打开方法见 [使用说明](STAGE-5D-SETUP.md)，完整脱敏结果及哈希见 [修复记录](STAGE-5D-STARTUP-FIX.json)。

已实际复现：固定 Ela 版本的 `ElaLineEdit` 在构造函数末尾调用 `setVisible(true)`。页面输入框此前没有在构造时传入父组件，布局接管前变成了短暂的顶层窗口。原生 Show 事件测试记录到 6 次提前显示及 1 次正式主窗口显示。

修复六处页面输入框及玩家选择弹窗搜索框：构造时传入实际父页面／面板／对话框。修改 `fluent_pages.cpp` 和 `fluent_dialogs.cpp`，输入框辅助函数要求显式父组件。固定版本的第三方 DLL 保持原样。

## 实际验证

| 检查 | 修复前 | 修复后 |
|---|---|---|
| 原生 Qt Show 事件，主窗显示前 | 6 个独立输入框 | 0 个提前显示的窗口 |
| 实际发布 exe，Windows 原生窗口事件 | 6 个约 216×74 像素小窗及 1 个主窗 | 只有 1 个主窗 |
| 实际第二个 exe 激活私有测试实例 | — | 0 个新窗口，正常退出 0 |
| 完整／仅连接包，清除开发 Qt PATH | — | 两种真实 exe 均只显示主窗，退出 0 |
| 随机端口实际启动与正常关闭自有服务 | — | self-check 退出 0，只显示主窗 |

Windows 事件观察仅针对本轮新建的测试进程，记录窗口类和尺寸，不读取用户其他窗口。原生 Show 事件在构造期间同步捕获，避免只看启动完成状态而遗漏短暂显示。

Release 构建通过，CTest 6/6。5C 五种原生模式全部通过：完整业务、125% DPI、材质普通回退、响应丢失后原内容重试和 Redis 中断降级；完整业务模式额外断言启动及玩家选择过程中没有独立输入框窗口。原有 1397 个通知 ID 保留，本轮临时测试数据清理。

复现：

```powershell
.\scripts\build-desktop.ps1
build-ninja\gamenotify_startup_window_test.exe
python tests\stage5c-desktop-integration.py
python tests\startup-window-integration.py '<完整包目录>\GameNotify.exe' 1
python tests\startup-window-integration.py '<完整包目录>\GameNotify.exe' 0 --duplicate
python tests\startup-window-integration.py '<完整包目录>\GameNotify.exe' 1 --self-check
```

第一项构建后的原生测试需本机 Qt DLL 路径；发布 exe 的 Windows 事件测试自行移除开发路径。旧包测试保留在 `out/startup-window-fix/product-before.json`，新包和测试日志在同一目录。

## 当前入口

根目录 `GameNotify.lnk` 已指向 `out/releases/GameNotify-local-20260929-035416/GameNotify.exe`；仅连接目录为 `GameNotify-client-20260929-035704`。两个分享 ZIP 均不含本机数据库配置。旧运行目录保留，用户原有运行中的窗口和后台服务未被终止。

升级时，从系统托盘选择 **退出应用**，确认后重新双击根目录快捷方式。直接点主窗右上角关闭按钮默认收至托盘；此时再打开会返回仍运行的旧实例。

本修复沿用本机 Windows 11 和既有账号／数据库设置。5D 原始发布的验收报告和哈希保留其历史版本含义，本次修改以本记录为准。未提交或推送 Git。
