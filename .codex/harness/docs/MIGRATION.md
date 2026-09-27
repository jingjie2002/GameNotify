# 迁移与维护

新空目录解压完整发行包即可，不只复制 AGENTS，不需要 Git 或初始化向导。开始业务任务后按需要生成记录，首次 hooks 信任依 Codex 提示完成。

已有项目可让助手“把新版 Harness 合并进来，保留资料和自定义规则”。从**干净新版发行目录**调用：

```powershell
node .codex/harness/cli.mjs install --target '目标项目的绝对路径'
node .codex/harness/cli.mjs install --target '目标项目的绝对路径' --apply
```

目标须已存在，默认只预览。用户已授权升级时可根据预览继续执行。安装器不修改全局配置、信任或账户。

仅自动更新与原始 v1 哈希一致、或与目标上一份发行清单一致的文件。其他同名文件列为冲突，任何冲突都会在写入前停止。此前单规则 v2 或定制过的 AGENTS 也可能冲突，需要审阅合并，不能强制覆盖。

旧字节备份到 `.codex/harness-backups/日期-编号/files/`，操作记录在 `transaction.json`。失败尝试回滚未被再次修改的路径，不完整时列明待核对项；备份不是全部业务资料的副本。

只移除逐字节匹配原包的旧 `.codex/hooks/` 脚本与 `codex-harness-init/mode` 技能。旧 context、reports、模板文档、执行 `.rules`、源码和自定义技能保留。旧说明供核对，新入口不会再批量加载它们。

合并 hooks/config 时保留有用功能，避免同一检查执行两遍；新定义须平台正常审核信任。保留的 `.rules` 可能继续影响命令审批，调整它们应单独审阅。迁移不会证明旧状态最新或重验全部业务。

`doctor` 的发行差异可能是有意定制，不要为消除提示覆盖自定义内容。修改代码后运行测试；只有明确制作已验证的发行版时才运行 `node .codex/harness/build.mjs` 更新清单及 hooks 配置。

运行时记录不入 Git，迁机按 README 处理。损坏状态或残留锁先核对进程与历史，不能简单清空 runtime 修复。
