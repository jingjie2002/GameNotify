---
name: harness-workflow
description: Coordinate ongoing or multi-stage work in this Harness workspace, resume an existing task, and save verifiable checkpoints. Use for sustained development, courses, job-search management or document delivery; ordinary standalone questions and tiny edits do not need task registration.
---

# 持续工作与自动续接

用户不负责模式、任务 ID、内部路径或状态 JSON；这些由助手维护。入口权限与协作约定见根 AGENTS，勿重复增加审批点。

## 识别与恢复

1. 用当前请求定位实际工作对象、参考资料及已有记录；需要时执行 `node .codex/harness/cli.mjs scan`。脚本只列候选，不替你判断任务。
2. 执行 `node .codex/harness/cli.mjs tasks` 查看已有任务，按目标和会话上下文选择，不能仅选最新一条。选择后用 `show --id ID` 或 `check --id ID` 核对状态、成果、专用记录及之后的修改。
3. 已有 `.learning/` 课程状态、岗位台账或具体开发计划时沿用它；找不到可信当前记录再建立简短说明。长旧日志先定位相关标题、日期和近期证据，不全文读取。索引元数据不等于当前事实。
4. 只读相关参考：[开发](references/development.md)、[学习与面试](references/learning.md)、[求职](references/career.md)、[PPT与文稿](references/documents.md)。混合任务可组合；其他任务按目标选验收。

## 建立本批合同

大型任务默认本批完成一个可验收成果。用户要连续完成则用 continuous；不向用户追问内部字段。

把以下 JSON 以真实信息写入 `.codex/harness/runtime/input.json`（多个会话用各自独立文件名），再执行 `node .codex/harness/cli.mjs start --file 相对输入路径 --session 当前会话ID`。会话 ID 来自 hook 上下文；缺失时省略，仍可保存和列表恢复，只是本轮自动检查不能绑定。

```json
{
  "title": "当前长期任务的简短名称",
  "kind": "development",
  "goal": "整个任务完成后应达到的结果",
  "acceptance": ["整体可核查的完成条件"],
  "constraints": ["已确认的边界"],
  "batch": "本批交付物和停点",
  "next": "马上要做的第一步",
  "remaining": ["后续里程碑"],
  "progressRef": null,
  "execution": "batched"
}
```

`kind` 为 development / learning / career / document / general。`progressRef` 可指向项目内已存在的专用进度文件；不迁移该文件、不在任务记录重复整份课程或台账。正式成果始终放现有业务目录。

继续同一长期任务时使用 `bind --id ID --session 会话ID`。每个新用户回合会清除本轮绑定但保留上次焦点；仅在确实推进该长期任务时重新绑定。插问与小问答不绑定，避免被旧任务收尾检查打断。

## 执行与检查点

执行已授权工作；在重要成果形成后、耗时操作前及本批结束前保存检查点。先维护已有专用进度，再记录调度摘要和证据路径。不能让“待会收尾”成为唯一保存时机。

用 `show --id ID` 获取 revision，准备 JSON，然后执行 `checkpoint --id ID --file 相对输入路径`：

```json
{
  "expectedRevision": 1,
  "status": "paused",
  "summary": "本批真实完成情况；专用记录已同步到哪里",
  "next": "下一批明确第一步与验收方式",
  "verified": ["实际检查方法、结果及证据位置"],
  "unverified": [],
  "remaining": ["整任务未完成的验收项"],
  "artifacts": ["项目内真实成果路径"]
}
```

status: active 表示继续本任务；paused 表示本批收尾待续；blocked 表示确有外部阻塞（同时填写 blocker）；completed 只用于整任务通过验收。没有实际验证就如实保留未验证项，不能编造验证文字以通过结构校验。

revision 冲突时重读合并，不能强制覆盖。成果、专用进度路径必须有效。脚本保留最近五版任务记录；更长历史继续用已有项目文档。CLI 不执行验证命令，verified 仅是助手提供的证据摘要。

## 收尾

- 完成本批必要验收，保存检查点，再给用户结果与剩余事项。用户下次只需说“继续”。不要求复制内部恢复路径。
- Stop 默认只提示检查点缺失，不产生额外模型轮次。用户明确需要更强约束时，可通过维护技能设为 require-once；它最多尝试补一次检查点，不执行下一里程碑。
- hooks 的快照保存已有记录，不能生成未写下的理解或替用户作答。中断后核对真实文件再续接。
