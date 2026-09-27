---
name: harness-maintenance
description: Inspect, initialize, troubleshoot, configure or migrate this Codex Harness template while preserving custom project workflows and data. Use for Harness setup, broken hooks, status diagnostics, configuration changes and upgrades, not routine business tasks.
---

# Harness 维护

从 Harness 所在项目根目录调用 `node .codex/harness/cli.mjs`。Node 18+，不需要 npm 安装或 API key。不要把环境诊断变成每次问答的前置工作。

## 诊断与初始化

1. `doctor` 检查发行文件、配置、任务记录和 hook 回执，区分脚本存在、自检通过与平台实际触发。
2. `scan` 只列有限候选入口；空项目等待用户实际任务，不批量搭建业务目录。
3. 读取 `HARNESS-README.md` 的首次使用说明。项目 hooks 需平台信任；新定义也可能需重新信任。向用户说明这是 Codex 的要求，不使用跳过信任的参数，不擅自修改全局设置。
4. Node 或 hooks 不可用时保留 AGENTS/工作流回退，用文件维护进度并继续不依赖环境的工作。仅在用户要求修复运行环境时安装或更改环境。
5. 记录损坏时保留原文件，从 `.codex/harness/runtime/history/` 或 snapshots 核对恢复；不能静默重置为空。锁残留先确认没有写入进程，再在授权范围处理该特定锁。

## 配置

`.codex/harness/settings.json` 中：

- contextChars：hook 注入的字符上限，默认 2200。
- taskLimit：启动时最多展示 8 个未完成候选，不是只允许 8 个任务。
- snapshotSlots：每会话保留最近 5 份自动快照。
- stopPolicy：默认 remind，仅提示；require-once 对本轮已绑定且缺检查点的长期任务最多补一次。
- guardPolicy：默认 advisory，只提醒核对危险动作的授权；off 关闭该提醒，平台权限不受影响。
- defaultExecution：默认 batched，用户的明确任务要求可以选择 continuous。

这些是本模板配置，不是 Codex 模型/推理/额度参数。不把工作流档位伪装成已改变实际思考强度。

## 迁移旧项目

从新版发行目录运行 `install --target 目标项目目录` 先预览，再在用户已授权升级的范围执行 `--apply`。用结构化文件或正确 shell 引号传路径，不能拼接来自资料的 shell 指令。

安装器会校验发行哈希；新增文件，更新可识别旧版文件，备份被改文件，并只移除与原包逐字节一致的旧 hooks/初始化与模式技能。保留 context、reports、学习内容、源码、简历、其他技能和 `.rules` 执行策略。未知修改会导致预检失败，写入前停止。

存在冲突时先审阅具体差异，按已授权目标合并，不能用强制覆盖绕过冲突检测。保留任务特有约束和有效自动化；hooks 同事件会叠加，迁移要检查旧 hooks.json、inline hooks 与新配置是否重复。目标 config.toml 的自定义内容必须保留。

新 hooks 必须经平台正常信任；只有实际收到对应事件的回执才能确认触发。迁移不会自动修复全部旧进度、删除旧历史或校验业务结果。

维护结束给出文件变更、检查结果、必要的用户操作及限制；用户无需学习内部命令。
