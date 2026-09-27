# 阶段 0 验证记录（2026-09-27）

## 已验证

| 项目 | 实际结果 |
|---|---|
| MSVC C++17 / CMake / Ninja | `cmake -S . -B build-ninja -G Ninja ...` 配置成功；`cmake --build build-ninja` 编译成功，MSVC 19.44.35226.0 |
| Qt 5.15.2 Widgets | `--window-check` 通过，平台插件及事件循环正常 |
| Qt Network + 协议帧 | `--network-check` 本机 TCP 收发通过；`ctest` 的 `protocol_frame` 测试通过，覆盖半包、粘包和长度边界 |
| Redis | `--network-check` 发出 RESP `PING`，收到 `PONG` |
| MySQL | 3306 TCP 服务可达；本机 MySQL 服务正在运行 |

本机配置使用 `F:/Anaconda/Library` 的 Qt、`F:/mysql` 的 MySQL C 客户端库、Visual Studio 2022 的 MSVC。首次直接使用 Visual Studio CMake 生成器失败，原因是当前 Codex 进程环境同时存在 `Path` 与 `PATH`，MSBuild 在创建编译器子进程时报告键名重复。改用 VS 的 `vcvars64.bat` + Ninja 后配置与编译通过。这是当前 shell 环境问题，不能据此认定 MSVC 未安装。

## 尚未验证

MySQL 认证及 `SELECT 1` 未运行：当前没有设置 `GAMENOTIFY_DB_USER` / `GAMENOTIFY_DB_PASSWORD`；无密码连接 `root` 被服务端拒绝。项目不会读取其他工作区的数据库凭据。下一阶段开始前，需要在本机创建供 GameNotify 使用的低权限账号，并通过环境变量提供给进程；无需把密码发到聊天或写进仓库。

当前验证的是编译、Qt/TCP 运行时和两个服务的连通性，**不是业务功能完成**。阶段 1 将新增数据库结构和真实事务集成验证。

## 本机执行命令

```powershell
cmd.exe /d /s /c '"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul && cmake -S . -B build-ninja -G Ninja -DCMAKE_MAKE_PROGRAM="C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe" -DCMAKE_PREFIX_PATH=F:/Anaconda/Library -DMYSQL_ROOT=F:/mysql'
cmd.exe /d /s /c '"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul && cmake --build build-ninja'
$env:PATH='F:\Anaconda\Library\bin;F:\mysql\lib;' + $env:PATH
$env:QT_QPA_PLATFORM='offscreen'
ctest --test-dir build-ninja --output-on-failure
.\build-ninja\gamenotify_env_smoke.exe --window-check
.\build-ninja\gamenotify_env_smoke.exe --network-check
```
