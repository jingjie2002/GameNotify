# 阶段 4 运行与配置

启动方式沿用 README 的两个 PowerShell 窗口。服务端默认使用 Redis，到期索引不可用时自动切换到 MySQL 扫描：

```powershell
.\scripts\run-server.ps1
```

如需明确运行 MySQL 基线：

```powershell
.\scripts\run-server.ps1 -SchedulerMode mysql
```

`local-config/db.json` 的原有数据库凭据保留，可按 `db/local-config.example.json` 增加 `redis_host`、`redis_port`、`redis_db`、`redis_password`。没有这些字段时使用 `127.0.0.1:6379`、数据库 0、无密码。密码只写本机被 Git 忽略的配置。当前本机 Redis 为 5.0.14.1。

## 调度行为

Redis ZSET 的成员是通知 ID，分数是 UTC 毫秒时间戳。使用 `ZADD` 写入或校正分数，`ZRANGEBYSCORE ... LIMIT 0 100` 找到到期候选，再由 MySQL 领取与投递。[ZADD 文档](https://redis.io/docs/latest/commands/zadd/)、[ZRANGEBYSCORE 文档](https://redis.io/docs/latest/commands/zrangebyscore/)

- 创建和取消仍以 MySQL 事务为准；提交后的异步提示交给调度线程。提示队列最多 1024 条，满时依赖 MySQL 补扫修复。
- 调度线程独占 Redis socket，网络线程不等待 Redis。读写使用总超时，出错、写入拒绝或超时后切换到 MySQL。
- 启动、Redis 恢复时立即开始补扫；健康期间每 5 秒再补扫一次。每页最多 200 条，用固定上界和递增 ID 游标，包含过去已到期的 `scheduled` 任务。大批补扫会跨多个调度轮次完成。
- 所有候选先核对 MySQL 状态、实际执行时间、租约与版本。未来任务的旧分数会被校正，取消或完成的残留成员会被删除。过期租约在补扫时恢复。
- 项目只操作专用到期 key；默认 `gamenotify:<数据库名>:due`。测试使用独立临时 Redis 进程和随机 key，不清空用户 Redis。

## 可选环境变量

直接启动 exe 时可设置下表；运行脚本提供 `SchedulerMode` 和本机 Redis 配置。

| 变量 | 默认值 |
|---|---|
| `GAMENOTIFY_SCHEDULER` | `redis`，也可为 `mysql` |
| `GAMENOTIFY_REDIS_HOST` / `PORT` / `DB` | `127.0.0.1` / `6379` / `0` |
| `GAMENOTIFY_REDIS_PASSWORD` | 空 |
| `GAMENOTIFY_REDIS_KEY` | `gamenotify:<数据库名>:due` |
| `GAMENOTIFY_SCHEDULER_TICK_MS` | 1000 |
| `GAMENOTIFY_SYNC_INTERVAL_MS` | 5000 |
| `GAMENOTIFY_REDIS_RETRY_MS` | 2000 |
| `GAMENOTIFY_REDIS_TIMEOUT_MS` | 500 |

测试命令（先关闭其他使用同一专用数据库的 GameNotify 服务端）：

```powershell
python tests\stage4-redis-integration.py
python tests\stage4-benchmark.py
```

基准测试默认使用 `build-ninja`；可设置 `GAMENOTIFY_BUILD_DIR` 指向 Release 目录。基准结果写入 `docs/STAGE-4-BENCHMARK.json`，会更新该文件。测试创建任务及站内信，并取消自己创建的未来任务；历史记录留在专用 MySQL 中。
