# 5B 账号与权限配置

更新日期：2026-09-28。本机账号迁移已复核成功；本说明也用于其他 checkout 的首次配置。实际验收见 [5B 验证记录](STAGE-5B-VALIDATION.md)。

## 1. 增量数据库迁移

现有 MySQL 运行账号只有读写权限，不能创建账号表。首次迁移时，使用建库时的 MySQL 管理员，在交互式客户端选择已有 GameNotify 数据库后执行：

```sql
USE gamenotify;
SOURCE G:/ai编程/GameNotify/db/migrations/005-accounts.sql;
SELECT version FROM schema_migrations WHERE version = '005-accounts';
```

如果数据库名不是 `gamenotify`，第一行改为配置中的实际库名。脚本仅新增 `app_accounts` 和 `schema_migrations`，保留玩家、通知、信箱和调度表。SQL 使用 `IF NOT EXISTS` 和版本记录的 `INSERT IGNORE`；本次已确认表结构、约束和版本记录，未用管理员再次执行迁移。当前运行账号对本数据库已有的读写授权覆盖新增表。

不要在聊天中发送 MySQL 管理员密码或应用账号密码。

## 2. 应用账号初始化

2026-09-29 更新：0.1.4 服务首次自动准备 admin/admin123456；日常使用提供玩家注册、登录后管理员账号改名及本人改密界面，见 [5E 账号流程](STAGE-5E-SETUP.md)。以下命令保留给开发夹具、既有玩家绑定和玩家账号恢复，不是日常注册或管理员登录的必需步骤。

GameNotify 应用账号用于桌面登录，与 `local-config/db.json` 中的 MySQL 连接账号分别管理。原型的演示账号／密码不适用于真实服务。

先按 [README](../README.md) 构建工程，再在项目根目录的 PowerShell 中执行：

```powershell
# 临时开发管理员夹具；正式默认管理员由服务自动准备
.\scripts\manage-accounts.ps1 -Command create -Username qa_admin -Role admin -DisplayName '开发夹具'

# 玩家；1001 必须已存在于 players 表，初始 seed.sql 提供这个玩家
.\scripts\manage-accounts.ps1 -Command create -Username player1001 -Role player -DisplayName '测试玩家一' -PlayerId 1001
```

密码输入会隐藏，要求 6—256 个字符、UTF-8 不超过 1024 字节；密码大小写和空格保持原样。用户名是 3—32 位小写英文字母、数字或下划线，首位为字母。每个玩家最多绑定一个账号；管理员不绑定玩家 ID。再次创建已有用户名会返回 `ACCOUNT_EXISTS`，保留已有账号。

脚本调用 `build-ninja/gamenotify_accounts.exe`，私下加载本机数据库配置，并在结束时恢复进程环境。密码通过子进程环境传入，不进入命令行参数、日志或仓库；数据库只保存带独立随机盐的密码哈希。日常账号已可在界面准备，临时 QA 账号不会保留给用户登录。

## 3. 重置密码、停用与启用

```powershell
.\scripts\manage-accounts.ps1 -Command reset-password -Username player1001
.\scripts\manage-accounts.ps1 -Command disable -Username player1001
.\scripts\manage-accounts.ps1 -Command enable -Username player1001
```

重置密码需要输入新密码。三种操作都会增加账号认证版本，原有会话在后续授权请求中被拒绝；启用后仍需重新登录。停用期间登录返回通用的账号／密码错误。

本机工具可恢复玩家密码、启用／停用及创建开发夹具账号；管理员密码必须登录后凭原密码修改，命令行重置会被拒绝。TCP 提供玩家注册、本人改密与管理员改名接口，游客无法创建或重置管理员。迁移需要 MySQL 管理员，日常账号流程只使用现有数据库读写权限。

## 4. 打开当前原生桌面

```powershell
# 第一个 PowerShell 窗口
.\scripts\run-server.ps1
```

```powershell
# 第二个 PowerShell 窗口
.\scripts\run-desktop.ps1
```

连接成功后，在登录页填写刚创建的应用账号和密码，直接登录，由服务端认证结果识别权限。管理员可创建、查询、取消通知和诊断玩家信箱；玩家只能加载自己绑定的信箱。退出、断线和会话失效会清空当前业务视图。会话默认 30 分钟，到期需要重新登录。

5B 的 1040×760 基础 Qt 窗口保留供账号回归；当前桌面使用约 1100×760 的 Ela 窗口，导航、状态窗、主题、背景及滑动效果已完成。日常使用 [5D 统一双击入口](STAGE-5D-SETUP.md)；上述两套脚本供开发调试。页面功能见 [5C 设置说明](STAGE-5C-SETUP.md)，范围见 [桌面开发计划](DESKTOP-DEVELOPMENT-PLAN.md)。

## 5. 复现验收

在构建完成且迁移存在的环境执行：

```powershell
$env:PATH = 'F:\Anaconda\Library\bin;F:\mysql\lib;' + $env:PATH
$env:QT_QPA_PLATFORM = 'offscreen'
ctest --test-dir build-ninja --output-on-failure
python tests\stage5b-auth-integration.py
```

Qt 与 MySQL 路径按本机安装调整。Python 集成脚本从 `local-config/db.json` 加载配置，另起临时端口的服务，生成随机测试账号和玩家，执行真实 MySQL/TCP/Qt 检查后清理本轮数据。它不需要把应用密码填进脚本。阶段 2—4 的集成脚本也已接入同一登录夹具；Redis 故障脚本使用自己的 Redis 进程和键。

当前协议已要求登录；原有未带会话的业务请求需按 [5B TCP 协议](STAGE-5B-PROTOCOL.md) 更新。
