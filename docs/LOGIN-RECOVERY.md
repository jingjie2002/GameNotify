# 0.1.5：登录页与连接恢复验收

完成日期：2026-09-29；分支：`2026-09-28`。

## 本次交付

- 主按钮简写为“登录”，“注册”移到其下方。删除账号权限说明及首次注册提示。
- 登录页每 25 秒使用公开 `hello` 保持连接；登录后使用 `whoami`，等待响应的心跳最多一条。心跳 15 秒未响应时关闭异常连接并进入恢复。
- 登录会话仍为固定 30 分钟，到期清除认证及私有界面，保留健康 TCP，可直接重新登录。
- 曾成功连接后异常断线，启动器统一自动恢复，最多三轮，等待间隔为 1、2、4 秒，另加每轮连接检查耗时。自有服务意外停止时尝试重启；初次启动的配置、数据库或协议错误直接显示具体失败原因。
- 登录页与托盘中的“重试”仅在失败时出现。恢复连接后需要重新登录，凭据与业务提交不会自动重放。
- 关闭窗口取消恢复计时器，正常退出及异常退出仍由 Windows Job 和停止事件回收自有后台。

默认管理员 `admin/admin123456`、玩家注册、管理员凭原密码修改账号名和密码均保留，无新增数据库迁移。

## 实际验证

| 验证 | 结果 | 证据 |
|---|---|---|
| Release 编译 | 通过 | `out/login-recovery/build.log` |
| CTest | 9/9；含连接原生窗口测试 | `out/login-recovery/ctest.log`、`ctest-detail.log` |
| 最终连接专项 | 6 项通过；短会话到期、同一 TCP 重新登录、未登录心跳、有界恢复、手动重试、不重放凭据、关闭取消恢复 | `out/login-recovery/connection.log` |
| 真实 MySQL/TCP 账号 | 9 组、3 种原生模式通过；注册、权限、改名改密、重启、最低窗口及 125% DPI | `out/login-recovery/account-flows-integration.json` |
| 桌面业务 | 5 种模式通过；通知投递、外观、丢失提交结果的幂等重试及 Redis 失联回退 | `out/login-recovery/desktop-integration.json` |
| 发布与进程生命周期 | 10 种模式通过；真实登录页等待 65 秒、自有服务被终止后自动重启、重新登录、关闭新后台、独立服务、启动失败和父进程异常退出 | `out/login-recovery/release-integration.json`、`release.log` |
| 日常入口 | 配置后的真实 exe、干净 Qt PATH 启动、默认管理员真实登录及截图，退出码 0 | `out/login-recovery/actual-startup.json` |
| 最终退出清理 | 工作区项目进程 0 | `out/login-recovery/process-cleanup.json` |

CTest 后补充了失败状态显示与托盘按钮隐藏，重新编译并执行最终连接专项和发布验收。会话到期使用缩短的会话期限验证；未声称等待了完整 30 分钟。验收在本机 Windows 完成。

仓库内可查看 [验收结果摘要](LOGIN-RECOVERY-VALIDATION.json)。详细本机日志保存在上述 `out/login-recovery/`，该目录不提交到 Git。

验收结束保留原有 **1397 条通知、3 名玩家、1 个应用账号**；临时账号、玩家和通知均清理。

## 打开新版

双击项目根目录 `GameNotify.lnk`。它指向：

`out/releases/GameNotify-local-20260929-164810/GameNotify.exe`

仅连接目录：`out/releases/GameNotify-client-20260929-164804/`。两种包的 exe 与本次构建一致，本机完整包的服务程序也与构建一致。分享用 zip 不包含本机数据库配置。

真实启动截图：

![0.1.5 登录页](desktop/5e/login-0.1.5.png)
