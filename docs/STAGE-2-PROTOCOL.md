# 阶段 2 TCP 协议

**版本说明：** 下文保留阶段 2 的帧格式与基线操作；5B 起业务请求必须先登录并携带当前连接的会话。当前登录、权限及新增页面查询以 [5B TCP 协议](STAGE-5B-PROTOCOL.md) 为准；下方无令牌示例不能直接用于当前服务。

服务端默认监听 `127.0.0.1:45832`。每条消息为 4 字节无符号大端长度头，后面紧跟该长度的 UTF-8 JSON 对象；长度不包含头本身。载荷为 1 字节至 1 MiB，未解析的连接缓冲区最多 2 MiB。零长度、超长帧及无效 JSON 返回 `PROTOCOL_ERROR`，随后关闭连接；空闲 60 秒的连接会关闭。普通业务错误以响应返回，连接可继续使用。

每个请求都使用以下包络：

```json
{"request_id":"550e8400-e29b-41d4-a716-446655440000","op":"get_notice","data":{"notice_id":"42"}}
```

`request_id` 是 UUID 字符串。创建通知时，它同时是业务去重键；同一次创建的网络重试必须复用这个 ID。其他操作用新的 ID 匹配异步响应。数字 ID 用十进制字符串传输，避免 JSON 数字的 64 位精度问题。

| `op` | `data` 字段 | 成功响应的 `data` |
|---|---|---|
| `create_notice` | `title`、`body`、`execute_at`（`YYYY-MM-DDTHH:mm:ss.mmmZ`）、`player_ids`（玩家 ID 数组） | 任务详情，含 `id`、`status`、`duplicate_request` |
| `get_notice` | `notice_id` | 任务详情 |
| `cancel_notice` | `notice_id` | 取消后的任务详情 |
| `list_notices` | 可选 `limit`（1—100，默认 50）、`before_id` | `notices`、`has_more`、`next_before_id` |
| `list_inbox` | `player_id`、可选 `limit`（1—100，默认 100）、`before_id` | `messages`、`has_more`、`next_before_id` |
| `run_due` | 可选 `limit`（1—100，默认 50） | 本次 `recovered`、`claimed`、`succeeded` 数量 |
| `scheduler_stats` | 空对象 | 本机调度模式与计数，用于诊断和对照实验 |

列表按数字 ID 降序排列。第一页不传 `before_id`；下一页把上一页的 `next_before_id` 原样传回。`before_id` 必须是正整数字符串，查询只返回 ID 小于该值的记录；没有下一页时 `has_more` 为 `false`，游标为 `null`。`run_due` 是本地演示的立即检查入口；阶段 3 服务端还会每秒自动扫描到期任务。

成功响应包含 `request_id`、`ok: true`、`code: "OK"`、`data`；失败响应包含 `request_id`、`ok: false`、`code`、`message`。对于未能解析包络的协议错误，响应的 `request_id` 为空字符串。常见业务错误码包括 `INVALID_REQUEST`、`INVALID_INPUT`、`UNKNOWN_OP`、`NOT_FOUND`、`REQUEST_CONFLICT`、`UNKNOWN_PLAYER`、`ALREADY_EXECUTING`、`NOT_CANCELABLE`、`DATABASE_ERROR` 和 `SERVER_BUSY`。

服务端只在网络线程读写 socket，数据库操作在工作线程执行。最多同时接收 64 个待完成请求；超出时返回 `SERVER_BUSY`。响应可能与请求顺序不同，客户端必须用 `request_id` 对应。断开的客户端不会收到迟到响应。
