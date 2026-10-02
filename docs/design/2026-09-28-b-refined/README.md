# GameNotify · 第二版完整交互设计

以 B「浅色工作台」为基础，完成四个功能页面、主题、状态和反馈窗口。可直接在原型中点击体验。

## 打开

- 双击本目录的 [index.html](index.html)，在浏览器打开即可；不需要安装依赖或联网。
- 本次本机预览地址：[http://127.0.0.1:8791/](http://127.0.0.1:8791/)。该地址需要预览进程保持运行；关闭后仍可双击本地文件使用。
- 所有数据和连接为演示。原型不会读写真实 MySQL/Redis，也不读取本机密码。通知、草稿和外观偏好保存在当前浏览器。

## 页面

| 页面 | 已可操作的设计内容 | 浅色 | 深色 |
| --- | --- | --- | --- |
| 任务管理 | 概况筛选、标题搜索、状态筛选、刷新、加载更多、列表滚动、侧滑详情、取消 | [截图](screens/01-tasks-light.png) | [截图](screens/13-tasks-dark.png) |
| 创建通知 | 标题/正文、实时预览、立即/定时、日期时间、玩家多选、校验、提交、清空草稿 | [截图](screens/02-create-light.png) | [截图](screens/14-create-dark.png) |
| 玩家收件箱 | 玩家切换、搜索、消息阅读、刷新、加载更多、查看来源任务 | [截图](screens/06-inbox-light.png) | [截图](screens/15-inbox-dark.png) |
| 设置 | 浅色/深色/跟随系统、密度、动画开关、端口校验、连接反馈 | [截图](screens/09-settings-light.png) | [截图](screens/10-settings-dark.png) |

## 窗口与状态

- 服务状态：[浅色](screens/11-health-light.png)、[深色](screens/12-health-dark.png)。包含后台服务、数据库、Redis 和自动调度状态。
- 玩家选择：[多选窗口](screens/03-players-light.png)。可搜索名称/ID、全选当前结果、取消或确认。
- 任务详情：[深色详情](screens/16-detail-dark.png)。按需滑出，正文和执行记录可滚动。
- 取消：[浅色确认](screens/07-cancel-confirm-light.png)、[深色确认](screens/28-cancel-confirm-dark.png)、[取消后的任务](screens/08-canceled-light.png)。仅待发送任务可取消。
- 自动投递：[发送中](screens/04-executing-light.png)、[发送完成](screens/05-delivered-light.png)。结束状态不能取消。
- 加载：[浅色](screens/17-loading-light.png)、[深色](screens/24-loading-dark.png)。
- 空列表：[浅色](screens/18-empty-light.png)、[深色](screens/25-empty-dark.png)。
- 查询错误：[浅色](screens/19-error-light.png)、[深色](screens/26-error-dark.png)。
- 服务断开：[状态窗](screens/20-offline-light.png)；Redis 不可用：[降级状态](screens/21-redis-light.png)。
- 表单：[输入校验](screens/22-form-validation-light.png)、[失败时保留内容](screens/23-form-failure-light.png)；设置：[端口校验](screens/27-port-validation-light.png)。

## 推荐体验顺序

1. 打开“创建通知”，填写标题、正文，选择至少一位测试玩家，选“立即发送”，提交。
2. 在任务详情看到“待发送 → 发送中 → 已发送”；进入对应玩家收件箱查看消息。
3. 再创建一条定时通知，在详情中取消，确认它保留“已取消”状态。
4. 在设置中切换主题、列表密度和动画；顶部主题按钮也可快速切换。
5. 点击底部“状态预览”，检查加载、空列表、请求失败、服务断开和 Redis 降级；选择“恢复正常”继续使用。
6. 需要重新开始时点击“重置演示”，确认后恢复初始数据，保留外观偏好。

## 完成范围

这是包含实际演示行为的设计原型。页面、按钮、输入框和反馈已实现本地交互；浏览器演示流程不等于原 C++ 服务验收。现有 C++/Qt 源码、数据库脚本与配置均未修改。

真实 Qt 实现需要补齐全局搜索/统计、玩家列表、目标玩家/执行事件和服务健康查询，然后验证实际创建、取消、自动投递和恢复流程。完整动作与接口映射、业务限制、动态效果及状态覆盖见 [UI-SPEC.md](UI-SPEC.md)；实际验收见 [QA.md](QA.md)。
