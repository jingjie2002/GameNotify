# 代码阅读与本人验收入口

先按 README 启动服务端和桌面端，亲自创建一条未来通知并取消，再创建一条立即到期通知，刷新状态和玩家信箱。保留请求 ID，可试同 ID 重试和改正文后的冲突。下面是建议阅读顺序。

| 顺序 | 文件 | 要解释的问题 |
|---|---|---|
| 1 | `db/schema.sql`、`src/business/notice_input.cpp` | 哪些输入由代码校验，哪些重复结果由 MySQL 约束挡住？ |
| 2 | `src/business/repository.cpp` | 创建、取消、领取和投递的事务分别保证什么？ |
| 3 | `src/protocol/frame.cpp`、`src/server/request_handler.cpp` | 半包与粘包如何处理，请求 ID 怎样关联响应？ |
| 4 | `src/server/notice_server.cpp` | socket 属于哪个线程，工作队列满时会发生什么？ |
| 5 | `src/server/scheduler.cpp`、`src/redis/client.cpp` | Redis 丢失后从哪里恢复，为什么 Redis 分数不能决定执行资格？ |
| 6 | `src/desktop/desktop_window.cpp` | 界面怎样异步收发，窗口销毁时为什么先断开 socket 回调？ |

核心路径：桌面创建 → TCP 解帧 → 工作线程校验 → MySQL 创建事务 → 返回任务 → 异步索引提示；到期候选 → MySQL 领取版本 → 核对租约和版本 → 同一事务写信与最终状态。

本人验收可按下面四项逐步进行，每次保留修改前后的复测结果：

1. 独立说明重复请求、取消与领取竞争、租约过期和旧 Worker 迟到的结果。
2. 修改一种输入规则，同时指出代码、SQL、协议和测试中哪些位置需要变化。
3. 用断点或日志复现一次 Redis 故障，解释为何创建仍可成功、降级后怎样补发。
4. 阅读 `docs/STAGE-4-BENCHMARK.json`，解释语句数减少为何不能直接证明延迟更低。

阶段验收记录证明工程实际运行过；个人学习进度以后续独立解释、修改、排错和复测为准。
