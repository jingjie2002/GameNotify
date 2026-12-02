# GameNotify

GameNotify 是本机运行的 C++ 桌面通知工具。管理员创建、安排和诊断游戏活动通知。玩家可以注册并阅读自己的信箱。MySQL 保存任务与投递结果，Redis 可加速到期查询。

## 安装与使用

[运行包说明](docs/RELEASE-README.md)包含首次建库和账号准备、0.1.5 升级及回退、完整包和仅连接包的使用步骤。

完整包关闭时会停止自己启动的后台，逾期任务在下次启动后处理。需要关闭桌面后继续发送时，保持独立服务运行并使用仅连接包。服务监听本机回环地址。

## 源码构建

需要 Windows、Visual Studio 2022 C++ 工具链、CMake、Qt 5.15 和带有头文件及导入库的 MySQL 客户端 SDK。在项目根目录用 PowerShell 运行以下命令，将路径换成本机 SDK：

```powershell
.\scripts\build-desktop.ps1 -QtRoot 'C:\Qt\5.15.2\msvc2019_64' -MySqlRoot 'C:\mysql'
.\scripts\verify.ps1 -Suite Quick -QtBin 'C:\Qt\5.15.2\msvc2019_64\bin' -MySqlLib 'C:\mysql\lib'
```

默认构建目录为 `build-ninja`。用 `-BuildDir` 可以选择独立目录。已有固定版本的 Ela SDK 时，可以同时传入 `-ElaRoot` 和 `-ElaLibraryDir`。

## 验证与打包

```powershell
.\scripts\package-desktop.ps1 -Profile local -SkipBuild
.\scripts\package-desktop.ps1 -Profile client -SkipBuild
```

打包使用构建缓存里的 SDK 路径，输出到 `out/releases`。ZIP 包附带本身的版本、文件哈希和许可证。启用 `-ConfigureLocally` 时，仅解包目录使用本机数据库配置。

`verify.ps1 -Suite All` 需要合成数据的隔离 MySQL、Redis 和两个已生成的运行包。将测试数据库写入 `local-config/db.json`，并按发布说明配置完整包。输出包括可重跑的日志和 JUnit，默认保存在 `out/verify`。

协议和权限用例通过真实 TCP 运行。登录、创建、取消、投递、收件及账号失效后的界面检查使用发行版的 `FluentWindow`。

源码联调时配置 `local-config/db.json` 并准备应用管理员，分别运行 `scripts/run-server.ps1` 和 `scripts/run-desktop.ps1`。两个脚本都支持 `-Port`，默认服务地址为 `127.0.0.1:45832`。
