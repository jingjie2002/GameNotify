# 5B TCP 协议：账号、会话与页面查询

更新日期：2026-09-29；协议版本 `2`。本文件是当前接口合同，取代阶段 2 中无认证的请求示例。实现入口为 `src/server/request_handler.cpp`、`src/auth/` 和 `src/client/notice_client.cpp`。

## 1. 帧与包络

默认连接 `127.0.0.1:45832`。帧仍为 4 字节大端载荷长度加 UTF-8 JSON：单帧 1 字节—1 MiB，未解析缓冲区上限 2 MiB，连接空闲 60 秒关闭。协议格式错误关闭连接，普通业务错误保留连接。

```json
{
  "request_id": "550e8400-e29b-41d4-a716-446655440000",
  "op": "list_my_inbox",
  "data": {"limit": 30},
  "session_token": "<本连接登录响应中的令牌>",
  "client_generation": "7"
}
```

- `request_id`：UUID 字符串。创建通知时同时是数据库去重键，同一次创建重试需复用 ID 和原内容。
- `op`：操作名；`data`：JSON 对象。
- `session_token`：登录后所有业务请求必填。令牌与当前 TCP 连接绑定，重新连接必须登录。
- `client_generation`：可选字符串。服务端原样回显，用于客户端拒绝旧账号的迟到响应；授权只依据服务端保存的会话和账号。
- 数据库 ID、执行版本和分页游标用十进制字符串传输；`limit`、次数、统计数量为 JSON 数字。

成功响应为 `request_id`、`ok: true`、`code: "OK"`、`data`；失败响应为 `request_id`、`ok: false`、`code`、`message`。可解析的请求若带字符串 `client_generation`，响应同时回显该字段。帧级协议错误不保证回显。

## 2. 登录与会话

| 操作 | 输入 `data` | 成功 `data` | 范围 |
|---|---|---|---|
| `hello` | `{}` | `server: "GameNotify"`、`protocol_version: 2`、`authentication_required: true` | 未登录可用 |
| `login` | `username`、`password`、可选 `expected_role` | `account`、`session_token`、`expires_at_utc`、`expires_in_seconds` | 未登录可用；重新登录会取代当前身份 |
| `logout` | `{}`，已登录时包络带令牌 | `logged_out: true` | 退出当前连接；游客也可取消尚未完成的登录 |
| `whoami` | `{}` | `account` | 任一有效账号 |
| `health` | `{}` | 见下方 | 任一有效账号 |
| `register_player` | `username`、`display_name`、`password` | `account`（含新分配的 `player_id`） | 未登录可用；只能创建玩家，拒绝 `role`、`player_id` 等额外字段 |
| `change_username` | `current_password`、`new_username` | `username_changed: true`、`login_required: true` | 仅当前有效管理员；校验本人当前密码，账号名唯一且不同，成功后全部旧会话失效 |
| `change_password` | `old_password`、`new_password` | `password_changed: true`、`login_required: true` | 当前有效账号；校验本人原密码，成功后全部旧会话失效 |

0.1.4 握手包含 `account_flows: true`、`password_min_length: 6` 和 `account_management_version: 2`，协议版本仍为 2。服务启动自动准备 `admin/admin123456`，仅在数据库完全没有管理员时创建；已有、改名或停用的管理员保持原有信息。`account_setup`、`initialize_admin` 已移除，返回 `UNKNOWN_OP`。

注册成功需调用 `login`。确认密码由界面验证，服务端检查新密码 6—256 字符／UTF-8 至多 1024 字节；新密码不可与原密码相同。注册事务同时创建玩家和账号，失败不留下玩家记录。

账号操作使用独立的 60 秒限制：整个服务的玩家注册最多 20 次，每个账号的改名与改密合计最多 5 次；重连不清除限制。输入校验通过后计数，成功也计数，超限返回 `ACCOUNT_RATE_LIMITED`。已有登录限制独立保留。改名、改密使用行锁和认证版本阻止旧会话或并发覆盖。命令行重置仅用于玩家账号，管理员返回 `FORBIDDEN`。

5D 的受管理服务可在 `hello` 成功数据中附带 `instance_id` 字符串，供启动器核对自有进程就绪。普通独立服务可省略该字段；协议版本保持 2。它不授予操作权限或远程关闭能力，停止自有服务使用本机进程句柄及专属退出事件。

公开账号对象包含 `id`、`username`、`display_name`、`role`、`player_id`。管理员的 `player_id` 为 `null`；玩家为服务端绑定的 ID。响应不含密码哈希或内部认证版本。

登录用户名会去除首尾空格并转为小写；密码保持原样。正式桌面登录不发送 `expected_role`，按认证结果识别权限；该可选字段仅供基础 Qt 历史回归使用，值为 `admin` 或 `player`；账号真实角色由数据库确认。入口不匹配返回 `ROLE_MISMATCH`，不保留前一身份。

会话默认固定 30 分钟，不因心跳延长；测试可用 `GAMENOTIFY_SESSION_TTL_SECONDS` 缩短为 1—1800 秒。服务端使用单调时钟判断过期，UTC 时间只用于展示。32 字节随机令牌编码后为 43 位，服务端只在内存保存令牌的 SHA-256 摘要；客户端只在内存保存原令牌。

0.1.5 桌面每 25 秒发送连接心跳：未登录时使用公开 `hello`，已登录时使用 `whoami`，同一时刻最多一条心跳等待响应。心跳 15 秒未响应会关闭异常连接并启动恢复。会话到期只清除客户端认证与私有界面，保留健康 TCP；后续 `login` 可以在同一连接完成。连接恢复不重放凭据和业务请求。

退出、连接关闭、服务重启和新登录都会使原会话失效。密码重置／启用／停用增加账号认证版本，授权操作重新核对账号启用状态、版本、角色和玩家绑定。游客和已登录用户输入的 `role` 或其他账号资料不能改变身份。

每个规范化用户名在 60 秒窗口内最多尝试登录 5 次，成功后清除该窗口；重新建立连接不清除失败窗口。尝试表上限 1024 个用户名，属于本机服务进程内的限制。

## 3. 管理员接口

| 操作 | 输入 `data` | 成功结果 |
|---|---|---|
| `create_notice` | `title`、`body`、`execute_at`、`player_ids` | 任务对象，含 `duplicate_request` |
| `get_notice` | `notice_id` | 任务对象，以及 `players`、`events` |
| `cancel_notice` | `notice_id` | 取消后的任务对象 |
| `list_notices` | 可选 `limit`（默认 50）、`before_id`、`query`、`status` | `notices`、`has_more`、`next_before_id` |
| `notice_stats` | `{}` | `all` 与五种状态的全局数量 |
| `list_players` | 可选 `limit`（默认 50）、`before_id`、`query` | `players`、`has_more`、`next_before_id` |
| `list_inbox` | `player_id`，可选 `limit`（默认 100）、`before_id`、`query` | 指定玩家的 `messages` 和分页字段 |
| `get_message` | `message_id` | 消息对象，管理员诊断时另含 `notice_id`、`player_id` |
| `run_due` | 可选 `limit`（默认 50） | `recovered`、`claimed`、`succeeded` |
| `scheduler_stats` | `{}` | 当前服务的调度模式、计数及错误摘要 |
| `health` | `{}` | `server_available`、`database_available`、`scheduler` |

创建规则仍遵循 [项目规格](PROJECT-SPEC.md)：标题不超过 120 个 Unicode 字符，正文 UTF-8 不超过 4096 字节，目标去重后 1—100 人，执行时间为带 `Z` 的 UTC 字符串，最多未来 30 天。已过去时间视为立即到期。`request_id` 只能放在包络中。

任务对象包含 `id`、`request_id`、`title`、`body`、`execute_at_utc`、`status`、`attempts`、`execution_version`、`target_count`、`created_at_utc`、`last_error`。`get_notice` 的目标项为 `id`、`display_name`；事件最多返回 100 条、按 ID 升序，包含 `id`、`event_type`、`execution_version`、`detail`、`created_at_utc`。

任务状态筛选值为 `scheduled`、`executing`、`succeeded`、`failed`、`canceled`；不筛选时省略 `status`。任务和信箱按标题进行字面子串查询，玩家按名字或 ID 的子串查询；查询去除首尾空格，最多 120 个 Unicode 字符，`%`、`_` 和引号按普通字符处理。匹配大小写等行为由数据库现有排序规则决定。

## 4. 玩家接口与归属

| 操作 | 输入 `data` | 成功结果 |
|---|---|---|
| `list_my_inbox` | 可选 `limit`（默认 100）、`before_id`、`query` | 本人 `messages` 和分页字段 |
| `list_inbox` | 兼容入口，省略或传入本人的 `player_id` | 本人信箱；传其他 ID 返回 `FORBIDDEN` |
| `get_message` | `message_id` | 本人的 `id`、`title`、`body`、`created_at_utc` |
| `whoami` | `{}` | 本人公开账号对象 |
| `health` | `{}` | `messages_available`、`account` |

玩家信箱项只含 `id`、`title`、`body`、`created_at_utc`；不返回来源任务或其他目标玩家资料。查询他人消息和查询不存在的消息均返回 `NOT_FOUND`。`list_my_inbox` 若传入他人 ID 也被拒绝。管理员没有绑定玩家，调用 `list_my_inbox` 返回 `FORBIDDEN`，应使用诊断入口 `list_inbox`。

## 5. 分页、异步与退出边界

所有分页 `limit` 为 1—100。按 ID 降序查询；第一页不带 `before_id`，下一页回传 `next_before_id`，只返回小于该 ID 的记录。没有下一页时 `has_more: false`、`next_before_id: null`。改变筛选条件后从第一页重新加载。

数据库操作在工作线程执行，socket 只由网络线程读写；全服务最多接收 64 个待完成工作请求，超出返回 `SERVER_BUSY`。响应可能乱序。客户端必须匹配请求 ID，并在退出／断线／身份切换时清空待处理请求、私有视图和会话；相同 ID 的旧响应也需检查身份代次。

服务端在收到登录时立即更换连接代次；慢登录不能覆盖之后的登录，游客退出能取消正在验证的登录。业务工作在数据库等待后再次检查当前会话。**已经通过授权检查并进入事务的写入可能在退出或断线后完成**；退出不撤销已提交通知。客户端若没有收到创建结果，应重新登录后保留原创建 ID 和原内容重试，由 MySQL 去重。

共享 Qt 客户端提供 `connectToServer`、`login`、`logout`、`request`，普通 `request` 不接受登录／退出／握手操作；每 25 秒发送不打扰页面的 `whoami`，请求超时 15 秒。登录响应只向界面发出公开账号资料，原令牌不会传给业务视图。

## 6. 错误与部署范围

| 错误码 | 含义／处理 |
|---|---|
| `AUTH_REQUIRED` | 当前连接未登录或没有令牌；清理私有视图后登录 |
| `AUTH_FAILED` | 账号／密码错误或账号已停用；使用同一通用提示 |
| `AUTH_INVALID` | 令牌、连接代次或账号认证版本失效；重新登录 |
| `AUTH_EXPIRED` | 会话到期；重新登录 |
| `AUTH_RATE_LIMITED` | 登录尝试达到窗口限制；稍后再试 |
| `ROLE_MISMATCH` | 账号与登录入口不匹配 |
| `FORBIDDEN` | 无管理权限、无本人信箱或试图查询他人信箱 |
| `DATABASE_ERROR` | 数据库操作失败；不返回 SQL、连接配置或凭据 |

原有 `INVALID_REQUEST`、`INVALID_INPUT`、`UNKNOWN_OP`、`NOT_FOUND`、`REQUEST_CONFLICT`、`UNKNOWN_PLAYER`、`ALREADY_EXECUTING`、`NOT_CANCELABLE`、`PROTOCOL_ERROR` 和 `SERVER_BUSY` 继续使用。客户端本地超时为 `CLIENT_TIMEOUT`，不是服务端返回码。

本阶段按本机回环 TCP 交付，尚无 TLS、多电脑服务部署和持续会话恢复。密码与令牌不得放入仓库、业务日志或界面保存设置；外部部署需另行设计传输保护与服务配置。
