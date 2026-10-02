# 0.1.4：默认管理员与登录后账号管理验收

日期：2026-09-29。执行分支：`2026-09-28`。

## 本次交付

- 尚无管理员时，服务启动自动准备 `admin/admin123456`，数据库保存带独立盐的密码哈希。
- 统一登录页仅提供登录和玩家注册；管理员初始化页面、按钮及未登录设置接口已移除。
- 管理员登录后，在个人信息凭当前密码修改登录账号名；新账号名必须合规、唯一且不同于当前账号。
- 现有改密码功能保留，验证原密码和确认新密码，最低六位。账号名或密码修改成功后重新登录，旧会话失效。
- 改名保留账号 ID 和管理员角色；重启保持修改结果。自动准备按管理员角色检查，已有、改名或停用的管理员保持原有凭据。
- 玩家无法修改管理员账号；游客无法改名或改密。命令行工具禁止重置管理员密码，保留玩家恢复和开发夹具用途。

## 真实验证

| 项目 | 结果 | 证据 |
|---|---|---|
| Release 构建 | 通过 | `out/default-admin/build.log` |
| CTest | 8/8 通过 | `out/default-admin/ctest.log` |
| MySQL/TCP 账号集成 | 9 组检查通过：默认管理员、重启保留、撞名事务回滚、原密码、玩家及游客权限、旧会话失效、并发注册/改密、CLI 拒绝管理员重置 | `out/default-admin/account-flows-integration.json` |
| 真实 Qt 账号窗口 | admin/player/dpi125 三种模式通过；默认直接登录、管理员改名改密与重新登录、玩家注册和实际收件、125% 缩放与最小窗口 | 同上、`out/default-admin/screens/` |
| 最终发布运行包 | 9 种运行模式全部通过；真实通知、单实例、关闭回收自有服务、父进程异常退出、启动故障与超时、干净 PATH 启动 | `out/default-admin/release-integration.json` |
| 正式 exe 实际启动 | 退出码 0；启动截图检查显示统一登录页，初始化入口已移除 | `out/default-admin/actual-startup.json`、`out/default-admin/actual-login.png` |
| 发布一致性 | GUI 和服务 exe 与构建产物 SHA256 一致，GUI 文件版本 0.1.4；根目录快捷方式指向新版 | `out/default-admin/package-verification.json` |
| 最终进程检查 | 项目主程序和后台服务残留均为 0 | `out/default-admin/final-processes.json` |

本次开始时有 1397 条通知、3 个玩家、0 个应用账号，因此验证了真正的首次自动准备。测试期间用已登录接口完成默认账号的改名、改密、重启验证，并通过已认证操作恢复这一本次新增账号为要求的 `admin/admin123456`。最终保留 1397 条通知、3 个原有玩家和 1 个默认管理员；自有 QA 数据已清理。没有新增数据库迁移。

## 打开与使用

双击根目录 `GameNotify.lnk`，对应完整目录：

`out/releases/GameNotify-local-20260929-160723/GameNotify.exe`

仅连接目录：`out/releases/GameNotify-client-20260929-160717/`。操作步骤见 [账号使用说明](STAGE-5E-SETUP.md)。测试完成后程序已退出，用户可以直接打开新版。

[实际登录页截图](../out/default-admin/actual-login.png) · [管理员账号设置截图](../out/default-admin/screens/01-admin-account-settings.png)
