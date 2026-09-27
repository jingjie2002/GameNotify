# GameNotify

GameNotify 是一个用于学习 C++ 游戏服务端开发的定时通知项目。当前正在按阶段建设，完整业务边界见 [项目规格](docs/PROJECT-SPEC.md)。

## 当前阶段：TCP 服务端与 Qt 桌面界面

需要 Windows、Visual Studio 2022 C++ 工具链、CMake、Qt 5.15、MySQL C 客户端库和 Redis。当前本机 Qt 位于 `F:/Anaconda/Library`，MySQL 位于 `F:/mysql`；它们只是本机示例路径，构建时可覆盖。

直接用 Visual Studio 2022 打开项目根目录时，CMake 会从 `PATH` 中的 `mysql.exe` 推断 MySQL 客户端安装目录；也可以在 CMake 配置中显式设置 `MYSQL_ROOT`。这里需要的是 `include/mysql.h` 和 `lib/libmysql.lib`，仅创建数据库或配置 `local-config/db.json` 不会提供这两个编译依赖。若 Visual Studio 仍显示旧的 CMake/IntelliSense 错误，可在“项目”菜单中选择“删除缓存并重新配置”，然后等待配置完成。

在 **x64 Native Tools Command Prompt for VS 2022** 中配置并编译：

```bat
cmake -S . -B build-ninja -G Ninja -DCMAKE_PREFIX_PATH=F:/Anaconda/Library -DMYSQL_ROOT=F:/mysql
cmake --build build-ninja
```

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

阶段 2 的 TCP 服务端和 Qt 桌面界面已经可运行。完成上述构建并配置 `local-config/db.json` 后，在第一个 PowerShell 窗口启动服务端：

```powershell
.\scripts\run-server.ps1
```

在第二个 PowerShell 窗口启动界面：

```powershell
.\scripts\run-desktop.ps1
```

服务端默认仅监听 `127.0.0.1:45832`；两个脚本都可传入相同的 `-Port` 自定义端口。桌面端连接后从 MySQL 加载任务列表，可创建、查询、取消通知，手动处理到期任务，再在“玩家信箱”页查看投递结果。创建请求的 ID 会在成功后更新；若响应丢失，重试同一次创建时保留原 ID。

独立运行集成测试时执行 `python tests\stage2-server-integration.py`；它会另起临时服务端，在专用数据库中写入测试任务和站内信。请求格式与已验证边界见 [阶段 2 TCP 协议](docs/STAGE-2-PROTOCOL.md)和[阶段 2 验证记录](docs/STAGE-2-VALIDATION.md)。后台自动到期调度、并发恢复和 Redis 属后续阶段。
