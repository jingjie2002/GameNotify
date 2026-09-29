# 5D 统一启动与运行包验收

后续更新：2026-09-29 的启动闪窗修复及新运行包见 [修复验收](STAGE-5D-STARTUP-FIX.md)。本文件与 JSON 保留原始 5D 交付版本的验证与哈希。

验收日期：2026-09-29。执行分支：`2026-09-28`。**本批完成，5A—5D 的当前桌面交付完成。** 打开方式见 [5D 使用说明](STAGE-5D-SETUP.md)，脱敏结果、源码／运行包及截图哈希见 [JSON](STAGE-5D-VALIDATION.json)。

## 1. 实际交付

- `GameNotify.exe`：Windows GUI 入口、图标／版本资源、异步服务检查与隐藏启动、就绪／失败反馈；同端口重复打开返回已有窗口。
- 系统托盘：显示窗口、重连、明确退出；关闭和最小化默认收至托盘，设置可改为询问退出。无托盘时可返回窗口继续操作。
- 自有服务用退出事件正常停止，父进程句柄用于意外退出检测；15 秒未退出时只回收自己的子进程。独立服务被复用后继续运行。数据库任务不因窗口关闭而删除。
- 完整及仅连接两类运行目录／ZIP；Qt/Ela、平台及图片插件、实际非系统 DLL、VC 运行库、第三方许可证随包保存。客户端配置与服务数据库配置分开，分享 ZIP 在复制本机配置之前生成。
- 根目录 `GameNotify.lnk` 指向本机配置版。源码构建、打包、账号管理脚本和首次配置说明保留。

## 2. 环境及执行

Windows 11 x64 Build 26200、MSVC v143、CMake 3.31.6、Ninja 1.12.1、Qt 5.15.2 Release、Ela 固定提交 `454cac2d57a47d3cc28577dc817793aec1881ca7`、MySQL 8.0.42。发布原生测试使用实际 `windows` 平台插件；PATH 只保留 Windows 目录，并清除 Qt 开发插件路径及数据库环境变量。

```powershell
.\scripts\build-desktop.ps1
.\scripts\package-desktop.ps1 -Profile local -ConfigureLocally -SkipBuild
.\scripts\package-desktop.ps1 -Profile client -SkipBuild
python tests\stage5d-release-integration.py
ctest --test-dir build-ninja --output-on-failure
python tests\stage5b-auth-integration.py
python tests\stage5c-desktop-integration.py
```

CTest 需使用本机 Qt/MySQL 路径，发布脚本自行初始化工具链。真实数据库测试顺序执行，使用随机账号、玩家、端口和通知标题；结束后只清理本轮夹具。测试入口 `--self-check` 实际检查／启动后正常回收自有服务；`--smoke` 只验证 GUI 加载。

## 3. 真实发布验证

`tests/stage5d-release-integration.py` **退出 0，8 次原生模式、16 项 PASS**：

| 验收 | 实际结果 |
|---|---|
| 完整／仅连接包，干净 PATH | 两个真实 `GameNotify.exe --smoke` 均退出 0，插件与 DLL 齐全 |
| 真实角色业务 | 隐藏启动自有服务，管理员创建立即通知，玩家登录读取真实信箱 |
| 单实例、关闭、最小化、托盘返回 | 实际第二个产品 exe 激活已有窗口；保持同一服务 PID 和登录；托盘显示／退出取消动作有效 |
| 明确退出 | 确认后自有服务正常结束；未来通知仍为 scheduled |
| 重启补发 | 实际产品进程启动后补发已到期任务，MySQL 确认只有一条信箱消息 |
| 意外关闭父进程 | 终止本轮实际产品进程后，自有服务退出，无孤儿服务 |
| 复用独立服务 | 无 DB 配置和服务 exe 的仅连接包可登录玩家；退出保留独立服务 |
| 无托盘模式 | 注入无托盘环境，关闭确认可返回，确认退出后保留独立服务 |
| 被占用的端口 | 本轮私有黑洞服务触发可读协议错误，未终止该监听者 |
| 数据库／配置／离线故障 | 原生窗口显示数据库不可达、配置缺失、仅连接服务未启动；修复后实际产品 self-check 退出 0 |
| 启动超时与强制回收 | 只在 QA 复制目录替换无响应服务：约 20 秒显示超时，15 秒停止上限后回收自己的进程 |
| 发布与数据检查 | 两个 ZIP 无本机 db.json；仅连接包无服务／MySQL；临时数据清理，原有 1397 个通知 ID 保留 |

证据：`out/stage5d/release-integration.json`、`release-integration.log` 和 8 张原生 PNG。代表页面保存至 [登录](desktop/5d/login.png)、[管理员](desktop/5d/admin.png)、[玩家](desktop/5d/player.png)、[运行设置](desktop/5d/runtime-settings.png)。已查看四张真实代表截图，文字、输入和操作没有遮挡。

## 4. 受影响的回归

- **CTest 6/6**：运行配置校验与子进程环境隔离、账号哈希／会话、客户端代次、协议帧、通知输入、Redis 协议。证据 `out/stage5d/ctest.log`。
- **5B 13 组全部通过**：未登录／玩家越权、连接绑定、真实投递与本人归属、查询／取消、入口／退出／到期／账号变更、迟到登录、数据库故障和服务重启。证据 `auth-regression.log`。
- **5C 5 种原生模式全部通过**：完整功能、125% DPI、系统材质尝试／普通回退、已提交但响应丢失后同内容与请求 ID 重试、真实 Redis 中断后 MySQL 接管并送达玩家。证据 `native-regression.log`。
- **独立控制台退出通过**：本轮私有端口实际 hello 后 Ctrl+Break，正常退出 0；没有创建数据库测试数据。证据 `console-shutdown.log` 和 `console-shutdown-check.json`。

原有阶段 2—4 的全量回归证据见 [5B](STAGE-5B-VALIDATION.md)。5D 没有更改调度核心、租约和事务规则，本轮按入口、共享页面／客户端及服务退出影响回归；历史性能对照保留原版本解释。

## 5. 发布检查和边界

最终运行目录：`out/releases/GameNotify-local-20260929-032615/` 和 `out/releases/GameNotify-client-20260929-032711/`，各自有同名 ZIP。本机完整目录含服务配置；分享 ZIP 不含该文件。清单记录每个发布文件的哈希，JSON 单独记录 exe／ZIP／截图与实现源码，避免包含密码或令牌。

最终清单补充二进制文件版本后重新生成两类包；其全部 exe／DLL 哈希与完整生命周期验收版本一致。最终包再次通过干净 PATH GUI 加载、清单和 ZIP 哈希核对。PowerShell 语法、5 份 Python 编译、10 份文档的 86 个本地链接、39 份源码／文档哈希、8 张 PNG、快捷方式目标、PE GUI 入口及客户端没有 MySQL 导入、ZIP 配置隔离和 Git 空白检查均通过。旧 B HTML 哈希保持 `883a576548753c0780e6fa14b86aff1171ea629acb42f95adf9996f6b5c837a2`。本机配置、输出、快捷方式由 Git 忽略；本批未提交或推送。

当前交付依赖已配置的本机 MySQL 和应用账号，不安装数据库。临时 QA 账号已清理，现库启用的应用账号为 0；首次个人账号设置按 5D 说明在本机隐藏输入密码完成。服务只监听本机；其他 Windows 版本未实际验收。浅深色、普通主题及应用内图片磨砂可用；Mica／Acrylic 的系统效果仍未作为可选主题开放，实际尝试及普通回退见 [5C](STAGE-5C-VALIDATION.md)。
