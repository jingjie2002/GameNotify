# 阶段 2 服务端首批验证（2026-09-28）

## 本批交付

- `gamenotify_server`：本机 Qt TCP 服务端，4 字节大端帧、JSON 请求包络、创建/查询/取消/信箱业务接口。
- 网络线程负责 socket 和解帧；有容量上限的工作队列处理 MySQL 请求，线程间只传连接编号与 JSON 数据。
- `scripts/run-server.ps1`：从被 Git 忽略的本机配置载入数据库凭据和运行库路径。
- `tests/stage2-server-integration.py`：对专用本地数据库执行真实 TCP 集成测试。

## 实际检查

| 检查 | 结果 |
|---|---|
| VS 2022 MSVC/Ninja 构建 | `cmake --build build-ninja --target gamenotify_server` 成功 |
| Visual Studio 生成目录 | `cmake -S . -B out/build/x64-Debug` 和该目录的 `gamenotify_server` 构建成功 |
| TCP 业务联调 | 创建、相同请求重试、冲突、查询、取消、信箱与输入错误通过 |
| 分帧与连接 | 半包、粘包、非法 JSON、零长度、超长帧、客户端断线后的后续请求通过 |
| 原有回归 | `ctest --test-dir build-ninja --output-on-failure`：2/2 通过 |

测试使用随机 UUID 创建少量任务，并取消其未来执行的通知；记录留在专用本地数据库中。联调曾发现业务错误码经 Qt 的 `std::string` 转换后变为空串，现已改为显式 UTF-8 转换。断线场景还发现跨线程携带 Qt socket 弱引用会使后续请求停滞，现只把连接编号传入工作线程，socket 始终由网络线程管理。

## 阶段边界

Qt 可操作桌面界面、任务列表展示、图形化的完整操作与人工检查尚未交付。后台自动到期调度、并发恢复和 Redis 属后续阶段；本批 TCP 接口沿用阶段 1 的手动 `run-due` 入口。
