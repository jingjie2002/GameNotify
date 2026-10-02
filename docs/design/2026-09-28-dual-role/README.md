# GameNotify · 5A 双角色桌面设计

日期：2026-09-28。以第二版 B 浅色工作台为基础，补齐登录、管理员／玩家桌面、个人背景、磨砂及窗口交互。

## 打开与登录

当前预览：[打开可点击原型](http://127.0.0.1:8791/2026-09-28-dual-role/)。也可直接用浏览器打开本目录的 [index.html](index.html)，无需安装前端依赖。预览服务停止后，本地 HTML 仍可打开。

登录页有“填入管理员账号”“填入玩家一”等按钮；填入后点击“进入管理员桌面”或“进入玩家桌面”。

| 演示账号 | 身份 | 绑定玩家 |
|---|---|---|
| `admin` | 活动管理员 | — |
| `player1001` | 测试玩家一 | 1001 |
| `player1002` | 测试玩家二 | 1002 |
| `player1003` | 测试玩家三 | 1003 |

统一演示密码：`Demo2026!`。这些是原型中公开的虚构凭据；不要输入真实账号或密码。

**本批交付的是可点击设计。** 通知、连接、登录和权限提示使用浏览器演示数据，没有连接 TCP、MySQL 或 Redis；磨砂使用 CSS 预览，窗口和托盘也是页面内模拟。真实服务端授权在 5B、Qt 双角色界面和材质在 5C、统一 exe 启动包在 5D 落实。

## 建议体验顺序

1. 登录管理员，查看任务统计、搜索／筛选、滚动、加载更多及右侧详情。
2. 创建通知：填写标题正文，选择“立即发送”，选择玩家二并提交；稍后可看到“已发送”。表单初始为定时发送，请留意发送安排。
3. 点击左下角“切换账号／退出登录”，改用玩家二登录，在“我的通知”中阅读刚才的消息。玩家一不能收到仅发给玩家二的消息。
4. 查看两种身份的状态窗：管理员看到后台诊断，玩家看到本人的消息连接。
5. 进入“外观与设置”，尝试浅色／深色／跟随系统、内置背景或本地图片、面板材质、透明度、模糊、遮罩及动画开关。各账号分别保存外观。
6. 拖动顶部标题栏、拖动右下角改变大小，再尝试最大化、最小化与关闭。托盘预览提供返回和退出，退出后可重新启动。
7. 用底部“状态预览”查看加载、空列表、请求失败、断线和会话失效。管理员还可查看数据库异常及 Redis 降级。状态恢复可在预览窗中选择“恢复正常”。

“重置演示”需要确认，恢复示例通知并返回登录；个人外观会保留。演示业务、账号外观及窗口位置大小分别保存在当前浏览器的三个本地存储项；会话和密码不保存。文件打开和 HTTP 打开的浏览器存储可能彼此独立。

## 主要页面与状态截图

| 设计区域 | 截图 |
|---|---|
| 登录：浅色／深色／连接失败 | [浅色](screens/01-login-light.png) · [深色](screens/31-login-dark.png) · [连接失败](screens/32-login-offline.png) |
| 管理员：任务／创建／详情 | [任务](screens/02-admin-tasks-light.png) · [创建](screens/04-admin-create.png) · [详情](screens/30-admin-detail-glass-light.png) |
| 管理员：浅色磨砂／深色工作台 | [浅色图片磨砂](screens/29-admin-glass-light.png) · [深色](screens/33-admin-dark.png) |
| 玩家：个人消息／个人信息 | [浅色消息](screens/07-player-two-message.png) · [深色图片磨砂](screens/12-player-inbox-glass-dark.png) · [个人信息](screens/15-player-profile.png) |
| 分角色状态窗 | [管理员](screens/14-admin-health-light.png) · [玩家](screens/13-player-health-dark.png) |
| 外观设置及较小窗口 | [浅色外观](screens/10-player-settings-light.png) · [1024×768 屏幕](screens/28-settings-1024.png) |
| 加载／空／错误／离线 | [加载](screens/22-player-loading.png) · [空信箱](screens/21-player-empty.png) · [错误](screens/23-player-error.png) · [离线](screens/24-player-offline.png) |
| 会话／取消／托盘／退出 | [会话失效](screens/09-session-expired.png) · [取消确认](screens/18-admin-cancel-confirm.png) · [托盘](screens/25-tray.png) · [退出确认](screens/26-exit-confirm.png) |

共 33 张正常页面及状态截图，完整清单见 [QA.json](QA.json)。截图记录当时的演示时间、通知状态和外观，不要求每张来自同一连续会话。

## 规格与开发接入

- [页面、动作、权限及外观规格](UI-SPEC.md)
- [实际验证记录与限制](QA.md)
- [桌面四批开发计划](../../DESKTOP-DEVELOPMENT-PLAN.md)
- [保留的第二版 B 原型](../2026-09-28-b-refined/README.md)

接下来根据界面反馈修订设计，再进入 5B 的真实账号、会话、服务端权限和数据库增量迁移。
