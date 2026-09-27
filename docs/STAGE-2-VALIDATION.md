# 阶段 2 验证（2026-09-28）

## 交付

- `gamenotify_server`：本机 Qt TCP 服务端，4 字节大端帧、JSON 请求包络、限容量异步业务队列和 MySQL 操作。
- `gamenotify_desktop`：Qt Widgets 客户端；连接/重连、创建、任务列表与详情、取消、手动处理到期任务、玩家信箱和错误提示。任务列表及信箱按 ID 游标翻页，重连后从 MySQL 重新读取。
- `scripts/run-server.ps1`、`scripts/run-desktop.ps1`：按本机配置提供服务端凭据和客户端 Qt 运行库路径。
- `tests/stage2-server-integration.py` 与 `gamenotify_desktop_flow_test`：真实 MySQL + TCP + Qt 完整操作验收。

## 实际检查

| 检查 | 结果 |
|---|---|
| VS 2022 MSVC/Ninja Debug 和 Release 干净构建 | 服务端、桌面程序和测试目标成功 |
| Visual Studio `out/build/x64-Debug` 干净构建 | 全部目标成功；桌面程序 `--smoke` 正常启动退出 |
| `ctest --test-dir build-ninja --output-on-failure` | 2/2 通过 |
| Debug 的 `python tests/stage2-server-integration.py` | 创建、重复请求、冲突、查询、取消、任务游标翻页、信箱游标翻页及手动到期处理通过 |
| TCP 异常与断线 | 半包、粘包、非法 JSON、零长度、超长帧、客户端断线后的后续请求通过 |
| Qt 完整流程 | 创建、查询、取消、任务列表、处理到期任务、查看信箱正文、错误反馈、重连读取持久任务通过；关闭窗口正常退出 |
| 图形界面目视检查 | Windows 原生平台截图检查了任务和信箱两个页面；文字、表格及操作控件可见，未见遮挡 |

测试使用随机 UUID 创建少量任务和站内信，记录保留在专用本地数据库中。先前服务端联调修复了错误码的 UTF-8 转换和断线后跨线程引用 socket 的问题。本批桌面联调发现：若 socket 成员在待处理请求表之后析构，关闭时的信号回调可能访问已释放的请求表并导致堆损坏；现于窗口析构开始时断开回调并关闭 socket，Debug 与 Release 的完整流程均能正常退出。

## 阶段边界

阶段 2 的 TCP 与桌面交互已验收。在阶段 2 交付时，到期处理由界面按钮或 CLI 手动触发；后台自动调度、执行租约下的并发与重启恢复留待阶段 3，Redis 索引和降级留待阶段 4。本记录不将当时的手动按钮演示当作自动投递验收。
