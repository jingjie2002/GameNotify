# GameNotify

GameNotify 是一个用于学习 C++ 游戏服务端开发的定时通知项目。阶段 0—4 的核心功能已实现，完整业务边界见 [项目规格](docs/PROJECT-SPEC.md)。

## 当前进度：统一桌面与双击运行包

阶段 0—4 核心基线、Qt/Ela 环境和 [5A 双角色设计](docs/design/2026-09-28-dual-role/README.md)已完成。**5B 真实账号与权限、5C Ela/Qt 原生页面和个人外观、5D 统一启动与运行包均已实现**。管理员与玩家共用登录页和桌面框架，认证后自动显示有权使用的功能，通知操作连接真实服务；提供状态窗、浅深色、图片背景、局部磨砂和动画。双击根目录 **GameNotify** 快捷方式即可打开，统一入口自动管理本机通知服务。具体见 [5D 打开说明](docs/STAGE-5D-SETUP.md)、[发布验收](docs/STAGE-5D-VALIDATION.md) 和 [桌面开发计划](docs/DESKTOP-DEVELOPMENT-PLAN.md)。

以下说明适用于核心工程和当前正式桌面。数据库需完成 [5B 迁移](docs/STAGE-5B-SETUP.md)；应用账号现在直接在界面设置：默认管理员 `admin/admin123456` 自动准备、玩家自行注册、管理员登录后凭当前密码修改登录账号名或密码，见 [5E 使用说明](docs/STAGE-5E-SETUP.md)。

2026-09-29 当前版本为 **0.1.5**：登录页使用“登录”和下方“注册”，默认管理员 **admin / admin123456** 可以直接登录，玩家自行注册。管理员在“个人信息”凭当前密码修改账号名或密码；密码最低 **6 位**，重启保留修改结果。登录页自动维持连接，异常断线自动恢复，失败后才显示“重试”；会话过期保留健康连接。关闭窗口会取消恢复并退出主程序与自有后台服务。使用步骤见 [账号说明](docs/STAGE-5E-SETUP.md)，本次实测见 [登录与连接验收](docs/LOGIN-RECOVERY.md)。

源码构建需要 Windows、Visual Studio 2022 C++ 工具链、CMake、Qt 5.15 和 MySQL C 客户端库。运行包已包含桌面依赖，使用时需要可用的本机 MySQL；Redis 不可达可自动降级。当前本机 Qt 位于 `F:/Anaconda/Library`，MySQL 位于 `F:/mysql`；它们只是本机示例路径，构建时可覆盖。

直接用 Visual Studio 2022 打开项目根目录时，CMake 会从 `PATH` 中的 `mysql.exe` 推断 MySQL 客户端安装目录；也可以在 CMake 配置中显式设置 `MYSQL_ROOT`。这里需要的是 `include/mysql.h` 和 `lib/libmysql.lib`，仅创建数据库或配置 `local-config/db.json` 不会提供这两个编译依赖。若 Visual Studio 仍显示旧的 CMake/IntelliSense 错误，可在“项目”菜单中选择“删除缓存并重新配置”，然后等待配置完成。

推荐在项目根目录的 PowerShell 构建：

```powershell
.\scripts\build-desktop.ps1
```

脚本使用 `local-config/db.json` 的安装路径、Release 和固定 Ela 依赖，并检测中文 MSVC 的实际依赖前缀，让 Ninja 正确跟踪头文件。高级 CMake 配置可覆盖 `MYSQL_ROOT`、`ELA_ROOT` 和 `ELA_LIBRARY_DIR`；只构建核心时可设置 `GAMENOTIFY_BUILD_DESKTOP=OFF`。

然后在 PowerShell 中验证：

```powershell
$env:PATH = "F:\Anaconda\Library\bin;F:\mysql\lib;$env:PATH"
$env:QT_QPA_PLATFORM = 'offscreen'  # 无桌面会话时使用；正常桌面可省略
ctest --test-dir build-ninja --output-on-failure
build-ninja\gamenotify_env_smoke.exe --window-check
build-ninja\gamenotify_env_smoke.exe --network-check
```

`--network-check` 检查本机 Qt TCP 回环、Redis PING 与 MySQL 服务可达。若设置 `GAMENOTIFY_DB_USER`、`GAMENOTIFY_DB_PASSWORD`，还会执行真实的 MySQL `SELECT 1`；不设置时会明确输出未验证身份认证。不要把密码写入仓库、命令行或测试日志。

本机的实际检查结果见 [阶段 0 验证记录](docs/STAGE-0-VALIDATION.md)。阶段 1 已交付 MySQL 业务 CLI；建表和运行方法见 [阶段 1 运行说明](docs/STAGE-1-SETUP.md)，真实数据库验收见 [阶段 1 验证记录](docs/STAGE-1-VALIDATION.md)。

日常打开使用 [5D 运行包](docs/STAGE-5D-SETUP.md)，无需手动启动以下两套脚本。开发时仍可分开调试服务端和桌面。完成上述构建并配置 `local-config/db.json` 后，在第一个 PowerShell 窗口启动服务端：

```powershell
.\scripts\run-server.ps1
```

在第二个 PowerShell 窗口启动界面：

```powershell
.\scripts\run-desktop.ps1
```

服务端默认仅监听 `127.0.0.1:45832`；两个脚本都可传入相同的 `-Port` 自定义端口。桌面端连接后，先使用初始化的应用账号登录。管理员可创建、查询、取消通知，诊断玩家投递结果；玩家只加载本人信箱。未登录和越权操作由服务端拒绝，退出／断线／失效后清空界面私有数据。

后台默认每秒读取 Redis 到期索引，Redis 出错时切换 MySQL，恢复后从 MySQL 补建索引。当前任务和信箱页面会自动刷新，也可点击“刷新”；管理员状态窗显示调度方式并提供“执行到期任务”。创建请求的 ID 成功后更新；若响应丢失，同一进程内重新登录同一账号，可保留原 ID 和原内容重试。

账号权限与原生登录验收执行 `python tests\stage5b-auth-integration.py`。阶段 2 TCP／Qt 测试执行 `python tests\stage2-server-integration.py`；阶段 3 调度与恢复测试执行 `python tests\stage3-server-integration.py`。脚本另起临时服务端并自动生成测试应用管理员；会在配置的演示数据库写入任务和站内信，使用前需完成账号迁移。当前请求格式见 [5B TCP 协议](docs/STAGE-5B-PROTOCOL.md)，历史帧说明保留在 [阶段 2 协议](docs/STAGE-2-PROTOCOL.md)。核心边界见 [阶段 2](docs/STAGE-2-VALIDATION.md)、[阶段 3](docs/STAGE-3-VALIDATION.md) 验证记录；Redis 配置及历史对照见 [阶段 4 运行说明](docs/STAGE-4-SETUP.md) 和 [验证记录](docs/STAGE-4-VALIDATION.md)。

项目稳定后的阅读顺序与本人操作验收见[代码阅读入口](docs/CODE-MAP.md)。

## 阶段 5：界面体验与发布

现有 Qt/MSVC 环境已完成 ElaWidgetTools 组件验证，展示程序位于 `out/previews/ela-components/ElaWidgetToolsExample.exe`，可直接双击查看组件。复现入口为 `scripts/verify-qt-environment.ps1`，详见[环境验证记录](docs/STAGE-5-ENVIRONMENT.md)。

保留的 [第二版 B 原型](docs/design/2026-09-28-b-refined/README.md)提供初始四页设计；[5A 双角色原型](docs/design/2026-09-28-dual-role/README.md)补齐登录、角色页面／状态窗和主题，共 33 张截图。原型使用演示数据。当前入口为 `src/launcher/main.cpp` 的 `GameNotify.exe`，使用 `src/desktop/fluent_window.cpp` 的真实原生桌面，基础 Qt 窗口保留供历史回归。[5D](docs/STAGE-5D-SETUP.md) 已提供单实例、托盘、自有服务生命周期、完整及仅连接两类运行包。后续可以继续修改代码和设计；源码构建与打包脚本可复现交付。
