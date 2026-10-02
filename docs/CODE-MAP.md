# 代码阅读与本人验收入口

按 [统一启动说明](STAGE-5D-SETUP.md) 双击打开桌面，在界面 [设置默认管理员、注册玩家](STAGE-5E-SETUP.md)。管理员创建未来通知并取消，再创建立即到期通知；退出后以目标玩家登录，读取本人信箱。界面自动生成请求 ID，结果不确定时保留原内容重试；协议脚本可明确指定 ID，复现相同内容重试和不同内容冲突。下面是建议阅读顺序。

| 顺序 | 文件 | 要解释的问题 |
|---|---|---|
| 1 | `db/schema.sql`、`src/business/notice_input.cpp` | 哪些输入由代码校验，哪些重复结果由 MySQL 约束挡住？ |
| 2 | `src/business/repository.cpp` | 创建、取消、领取和投递的事务分别保证什么？ |
| 3 | `src/protocol/frame.cpp`、`src/server/request_handler.cpp` | 半包与粘包如何处理，请求 ID 怎样关联响应？ |
| 4 | `src/server/notice_server.cpp` | socket 属于哪个线程，工作队列满时会发生什么？ |
| 5 | `src/server/scheduler.cpp`、`src/redis/client.cpp` | Redis 丢失后从哪里恢复，为什么 Redis 分数不能决定执行资格？ |
| 6 | `db/migrations/005-accounts.sql`、`src/auth/password.cpp`、`src/auth/accounts.cpp` | 应用账号与数据库账号有什么区别，密码怎样保存，停用／重置如何使旧会话失效？ |
| 7 | `src/auth/sessions.cpp`、`src/server/request_handler.cpp` | 服务端怎样绑定连接与角色，为什么客户端伪造玩家 ID 仍无法读取他人消息？ |
| 8 | `src/client/notice_client.cpp` | 为什么只在内存保存令牌，退出和身份切换怎样拒绝迟到响应，同 ID 旧响应为什么还要检查代次？ |
| 9 | `src/desktop/main.cpp`、`src/desktop/fluent_window.cpp` | 正式窗口怎样验证服务、加载角色页面、关联异步结果、清理旧身份和恢复不确定的提交？ |
| 10 | `src/desktop/fluent_pages.cpp`、`fluent_dialogs.cpp` | 页面、详情抽屉、目标玩家、诊断、执行记录与分角色状态窗怎样落实到真实接口？ |
| 11 | `src/desktop/appearance.cpp`、`fluent_appearance.cpp`、`ui_widgets.cpp` | 为什么只缓存背景模糊，怎样隔离账号偏好、避免调整滑块重复解码图片和清除旧动画快照？ |
| 12 | `tests/fluent_desktop_test.cpp`、`tests/stage5c-desktop-integration.py` | 如何在实际 Windows Qt 窗口操作控件，并从 MySQL 确认真实投递、重试唯一结果和 QA 清理？ |
| 13 | `src/desktop/desktop_window.cpp`、`tests/desktop_auth_test.cpp` | 保留的基础窗口怎样支撑 5B 授权与共享客户端回归？ |
| 14 | `src/launcher/main.cpp`、`single_instance.cpp`、`desktop_runtime.cpp` | 如何单实例返回现有窗口、异步探测并区分自有服务，托盘和父进程退出怎样处理？ |
| 15 | `src/launcher/runtime_config.cpp`、`scripts/package-desktop.ps1` | 为什么客户端配置没有数据库密码，分享 ZIP 和本机配置目录怎样分开生成？ |
| 16 | `tests/launcher_lifecycle_test.cpp`、`tests/stage5d-release-integration.py` | 如何在干净 PATH 的真实发布包验证启动、复用、超时、托盘、正常退出和重启补发？ |
| 17 | `src/desktop/fluent_accounts.cpp`、`tests/account_flows_desktop_test.cpp`、`tests/stage5e-account-flows-integration.py` | 默认管理员怎样只设置一次，注册如何自动创建玩家并完整回滚，原密码与认证版本如何保护改密及并发操作？ |

核心路径：登录验证账号 → 当前连接建立会话 → 桌面创建 → TCP 解帧 → 工作线程检查会话／管理员权限和输入 → MySQL 创建事务 → 返回任务 → 异步索引提示；到期候选 → MySQL 领取版本 → 核对租约和版本 → 同一事务写信与最终状态。玩家查询由服务端按绑定身份限制信箱归属。

本人验收可按下面几项逐步进行，每次保留修改前后的复测结果：

1. 独立说明重复请求、取消与领取竞争、租约过期和旧 Worker 迟到的结果。
2. 修改一种输入规则，同时指出代码、SQL、协议和测试中哪些位置需要变化。
3. 用断点或日志复现一次 Redis 故障，解释为何创建仍可成功、降级后怎样补发。
4. 阅读 `docs/STAGE-4-BENCHMARK.json`，解释语句数减少为何不能直接证明延迟更低。
5. 用玩家会话调用管理接口和他人消息，解释拒绝发生在哪一层；退出后发送旧响应，说明为何界面不会恢复前一账号的数据。

阶段验收记录证明工程实际运行过；个人学习进度以后续独立解释、修改、排错和复测为准。
