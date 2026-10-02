# 0.1.3：统一登录入口验收

日期：2026-09-29。执行分支：`2026-09-28`。

## 本次修正

- 启动始终进入同一个登录页，账号为空，不要求选择玩家或管理员。
- 玩家首次点击右上方“玩家注册”，成功后返回同一个登录页并填入用户名；已有账号直接登录。
- 登录请求只携带账号和密码，正式桌面不指定预期角色。服务端认证成功后返回账号权限；同一个桌面框架自动显示管理功能或个人信箱。
- 没有管理员时，登录页提供附加的“首次管理员设置”按钮；不会自动跳入设置页。设置页可以返回登录，切换时清除密码输入。已有管理员不能被首次设置覆盖。
- 默认管理员账号为 `admin`，密码由使用者首次设置。保留六位最低密码、原密码验证与本人改密、服务端权限检查。
- 保留关闭窗口后退出主程序与自有后台服务的行为。

## 真实验证

| 验证 | 结果 | 证据 |
|---|---|---|
| `scripts/build-desktop.ps1` | Release 构建成功 | `out/unified-login/build.log` |
| CTest | 8/8 通过 | `out/unified-login/ctest.log` |
| `tests/stage5e-account-flows-integration.py` | 8 组检查、bootstrap/player/dpi125 三种原生模式通过；登录后分别自动识别 admin/player，玩家被拒绝进入管理功能；注册、六位密码、改密及旧密码拒绝通过 | `out/unified-login/account-flows-integration.json` |
| `tests/stage5d-release-integration.py` | 9 种运行模式通过；真实管理员创建与玩家阅读、窗口关闭回收自有服务、单实例、故障与超时清理、干净 PATH 启动通过 | `out/unified-login/release-integration.json` |
| 最终本机包 `--self-check --capture-startup` | 退出码 0；在无管理员的现有库上仍显示统一登录页；实图检查无身份选择且注册可见 | `out/unified-login/actual-startup.json`、`out/unified-login/actual-login.png` |
| 发布文件与快捷方式 | 本机包、仅连接包和构建产物 exe 的 SHA256 一致；文件版本 0.1.3；根目录快捷方式指向新版本机包 | `out/unified-login/package-verification.json` |
| 最后进程检查 | 本项目主程序和后台服务残留均为 0 | `out/unified-login/final-processes.json` |

真实账号测试前有 1397 条通知、3 个玩家、0 个应用账号。测试仅使用并清理自己的 QA 数据，原有记录保留；没有留下公开初始密码或测试账号。未改变数据库结构，也不需要新增迁移。

## 当前可打开入口

- 项目根目录 `GameNotify.lnk`。
- 本机完整目录：`out/releases/GameNotify-local-20260929-153924/GameNotify.exe`。
- 仅连接目录：`out/releases/GameNotify-client-20260929-153918/GameNotify.exe`。

实际启动窗口：

![统一登录页](../out/unified-login/actual-login.png)

操作说明见 [账号使用流程](STAGE-5E-SETUP.md)。测试结束后程序已退出，双击根目录快捷方式即可使用新版。
