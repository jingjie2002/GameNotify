# 阶段 1 验证记录（2026-09-27）

## 交付

- `db/schema.sql`、`db/seed.sql`：通知、目标玩家、站内信、事件和测试玩家结构。
- `gamenotify_cli`：创建、查询、取消、玩家信箱和手动执行到期任务。
- MySQL C API 连接封装、事务封装和业务仓储；创建使用 `request_id` 与规范化内容哈希判定重试或冲突，投递使用站内信唯一约束和同一事务写入。
- `scripts/run-local.ps1` 和被 Git 忽略的 `local-config/db.json` 提供本机运行入口。提交内容没有数据库密码。

## 实际检查

| 检查 | 结果 |
|---|---|
| MSVC/Ninja 构建 | `cmake --build build-ninja` 成功 |
| 单元测试 | `ctest --test-dir build-ninja --output-on-failure`：`protocol_frame`、`notice_input`，2/2 通过 |
| 数据库认证 | `scripts/run-local.ps1 db-check`：通过，`SELECT 1` 返回 1 |
| MySQL 业务集成 | `tests/stage1-integration.ps1`：通过；本次证据任务 ID：投递 38、回滚后重建 42、取消 43、取消/领取竞争 44 |

2026-09-28 补充：Visual Studio 2022 直接打开文件夹时，独立的 `out/build/x64-Debug` 缓存未设置 `MYSQL_ROOT`，导致 CMake 找不到 MySQL 客户端头文件和库。CMake 现可通过系统 `PATH` 中的 `mysql.exe` 推断安装目录。在该 IDE 生成目录中重新配置成功，缓存解析为 `F:/mysql/include`、`F:/mysql/lib/libmysql.lib`；使用 VS 2022 开发者环境构建成功，CTest 2/2 通过。普通 PowerShell 未初始化 MSVC 环境时编译缺少标准库头文件，这是终端环境差异；上述构建结果来自开发者环境。

集成脚本验证了同一请求 ID 重试返回原任务、同 ID 不同内容返回冲突、目标列表部分写入后遇到未知玩家时整体回滚、到期任务写入站内信、重复调度不增加重复站内信、已成功任务不可取消、待执行任务可取消，以及一次并行取消/领取后任务状态与信箱结果一致。每次 CLI 调用都是新进程，因此业务状态跨进程保存。脚本使用随机请求 ID，测试记录保留在专用的本地 GameNotify 数据库中。

调试中发现并修正了两个实际问题：Qt 运行库与 `std::string` 的转换路径会令 CLI 错误码为空，已改为显式 UTF-8 字节转换；本机 MySQL 对缺失外键返回错误码 `1216`，现与 `1452` 一并归类为 `UNKNOWN_PLAYER`。最终集成测试是在这些修正后运行的。

## 阶段边界

当前到期任务由命令手动运行。Qt/TCP 界面、后台并发队列、自动调度、Redis 补偿和性能对照尚未实现；旧 Worker 租约过期后迟到的确定性故障实验留到并发恢复阶段。取消/领取测试只覆盖了实际运行的一次交错，不能视为穷尽所有调度时序。
