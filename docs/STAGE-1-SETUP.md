# 阶段 1：MySQL 业务版运行说明

当前实现提供本地命令行入口，先验证业务与数据库事务。Qt/TCP 界面会在下一阶段接入同一业务模块。MySQL 8.0、`utf8mb4`、InnoDB 是数据库基线。

## 建立专用数据库和账号

使用自己的 MySQL 管理员账号进入交互式客户端，执行下面的 SQL。把示例密码改成仅存放在本机的随机密码；不要把真实密码发到聊天或提交到 Git。运行时账号只有业务表的读写权限，建表仍由管理员执行。

```sql
CREATE DATABASE IF NOT EXISTS gamenotify
  CHARACTER SET utf8mb4 COLLATE utf8mb4_0900_ai_ci;
CREATE USER 'gamenotify_app'@'127.0.0.1'
  IDENTIFIED BY 'REPLACE_WITH_LOCAL_RANDOM_PASSWORD';
GRANT SELECT, INSERT, UPDATE, DELETE ON gamenotify.*
  TO 'gamenotify_app'@'127.0.0.1';
```

然后在工程根目录的 **Windows 命令提示符（cmd）** 中运行（客户端会提示管理员密码）：

```bat
mysql -u root -p gamenotify < db\schema.sql
mysql -u root -p gamenotify < db\seed.sql
```

`schema.sql` 使用 `CREATE TABLE IF NOT EXISTS`，不会清理已有业务数据。示例玩家 ID 为 1001、1002、1003。应使用独立的本地数据库。

## 本机配置与命令

复制 [配置样例](../db/local-config.example.json) 为 `local-config/db.json`，填入专用账号密码。`local-config/` 已被 Git 忽略；不要改样例中的密码并提交。配置文件仅供本机运行脚本读取，CLI 进程只从环境变量读取凭据。

```powershell
.\scripts\run-local.ps1 db-check
.\scripts\run-local.ps1 create db\create-notice.example.json
.\scripts\run-local.ps1 run-due
.\scripts\run-local.ps1 get 1
.\scripts\run-local.ps1 inbox 1001
.\scripts\run-local.ps1 cancel 2
```

示例通知的执行时间是过去的 UTC 时间，因此创建后立即处于待执行状态；`run-due` 会补发。重复运行同一个 `create` 文件会返回原任务并显示 `duplicate_request: true`。若同一 `request_id` 改用不同标题、正文、时间或目标玩家，返回 `REQUEST_CONFLICT`。重新创建独立任务时，必须换新的 UUID。

`run-due` 先处理过期租约，再领取最多 50 条到期任务并在事务中投递。当前需要手动调用；后台调度、并发线程和 Redis 会在后续阶段接入。任务 ID 以 JSON **字符串**返回，避免跨语言的 64 位整数精度问题。

## 本阶段待验收

取得本地数据库凭据后，先执行 `db-check`，再运行 `tests/stage1-integration.ps1`。它使用随机请求 ID 写入少量演示记录，验证同 ID 同内容、同 ID 不同内容、部分目标写入后的回滚、取消与到期执行、重复 `run-due` 不增信箱条数，以及一次取消与领取竞争。当前本机的实际结果见 [阶段 1 验证记录](STAGE-1-VALIDATION.md)；在其他机器或重建数据库后须重新验收。
