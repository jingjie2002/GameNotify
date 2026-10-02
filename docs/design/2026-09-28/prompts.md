# 三版设计的最终提示词

使用内置 image_gen 工具；每版分别调用一次，不使用 CLI/API 回退。生成日期：2026-09-28。

## A：深色 Fluent

```text
Use case: ui-mockup.
Asset type: one high-fidelity static desktop application design screenshot for GameNotify, a Windows C++ Qt desktop app for scheduled game activity notifications.
Composition: landscape 16:10, ideally 1600x1000 or larger. Show exactly ONE entire flat desktop window, straight-on, crisp typography, no perspective, no monitor, no surrounding desk, no collage, no browser chrome. Native thin title bar with "GameNotify" and window buttons. This is a practical, implementable desktop GUI, using a Fluent QWidget visual language.
Functional structure must be the same across variants: left navigation about 195px wide, central workspace, right collapsible task details about 285px wide. Top brand area/header, four small summary cards, search/filter/create toolbar, task table, right selected task details. Generous but efficient whitespace.
Language: Simplified Chinese, render all text exactly and legibly, Chinese sans serif like Microsoft YaHei. Brand is "GameNotify"; no third party brand, no email/avatar/person/anime.
Left sidebar: small tasteful geometric bell logo plus "GameNotify"; a small subtitle "游戏活动通知"; selected item "任务管理"; other entries "创建通知", "玩家收件箱"; bottom entry "设置". Consistent thin line icons.
Main heading "任务管理", subtitle "管理通知，查看投递进度". Top-right green dot and label "服务运行中", small theme icon.
Four equal statistic cards with labels/numbers: "全部任务" 284, "待发送" 32, "已发送" 238, "失败" 14.
Toolbar search placeholder "搜索通知标题", blue or accent primary button "+ 创建通知". Status filter tabs "全部", "待发送", "已发送", "失败", "已取消", with 全部 selected.
Table columns "通知标题", "发送时间", "接收玩家", "状态". Six rows:
"秋季活动上线提醒" / "09-28 20:00" / "12 位玩家" / "待发送";
"每日签到提醒" / "09-28 09:00" / "24 位玩家" / "已发送";
"维护结束通知" / "09-27 18:00" / "8 位玩家" / "失败";
"礼包领取提醒" / "09-27 12:00" / "16 位玩家" / "已取消";
"版本更新公告" / "09-29 10:00" / "32 位玩家" / "待发送";
"周末双倍奖励" / "09-26 18:00" / "20 位玩家" / "已发送".
First row selected subtly. Status badges: pending blue, sent green, failed subdued red, canceled muted gray.
Right detail pane: title "通知详情" with collapse chevron; selected title "秋季活动上线提醒"; badge "待发送"; sections "发送时间" "2026-09-28 20:00"; "接收玩家" "12 位玩家"; "通知内容" with wrapped sentence "秋季活动即将开启，记得领取登录奖励。"; execution section "执行记录" with small two-step timeline "已创建" "18:10" and "等待发送" "20:00"; outlined bottom action "取消通知".
Bottom of content: visible label "演示数据 · 样式预览" and page text "第 1 页".
Constraints: coherent alignment, matching icon strokes, readable accessible contrast, clear hierarchy. No plots or fake analytical charts, no irrelevant ribbons/toolbars/developer panel, no mobile layout, no extra software functionality. Exact functional content above; only visual style and density differ.
Variant A — dark Fluent, closest to the supplied ElaWidgetTools reference: charcoal sidebar #202020, workspace #262626, panels #303030, quiet hairline borders #414141, white main text and gray secondary text, bright sky/cyan blue #40B9F5 accent. Compact modest masthead with a very subtle abstract blue geometric ribbon at the right; do not let illustration dominate. Flat, structured panels, 8px corner radius, only tiny shadows. Navigation selection is dark gray with a slim cyan vertical indicator. Sidebar, overview, clean table, and details pane feel like a mature Windows productivity application. Summary cards have small colored thin-line icons and plain numeric typography. Balanced medium information density. Tasteful, restrained, closest to Fluent UI dark theme. All functional content visible.
```

## B：浅色工作台

```text
Use case: ui-mockup.
Asset type: one high-fidelity static desktop application design screenshot for GameNotify, a Windows C++ Qt desktop app for scheduled game activity notifications.
Composition: landscape 16:10, ideally 1600x1000 or larger. Show exactly ONE entire flat desktop window, straight-on, crisp typography, no perspective, no monitor, no surrounding desk, no collage, no browser chrome. Native thin title bar with "GameNotify" and window buttons. This is a practical, implementable desktop GUI, using a Fluent QWidget visual language.
Functional structure must be the same across variants: left navigation about 195px wide, central workspace, right collapsible task details about 285px wide. Top brand area/header, four small summary cards, search/filter/create toolbar, task table, right selected task details. Generous but efficient whitespace.
Language: Simplified Chinese, render all text exactly and legibly, Chinese sans serif like Microsoft YaHei. Brand is "GameNotify"; no third party brand, no email/avatar/person/anime.
Left sidebar: small tasteful geometric bell logo plus "GameNotify"; a small subtitle "游戏活动通知"; selected item "任务管理"; other entries "创建通知", "玩家收件箱"; bottom entry "设置". Consistent thin line icons.
Main heading "任务管理", subtitle "管理通知，查看投递进度". Top-right green dot and label "服务运行中", small theme icon.
Four equal statistic cards with labels/numbers: "全部任务" 284, "待发送" 32, "已发送" 238, "失败" 14.
Toolbar search placeholder "搜索通知标题", blue or accent primary button "+ 创建通知". Status filter tabs "全部", "待发送", "已发送", "失败", "已取消", with 全部 selected.
Table columns "通知标题", "发送时间", "接收玩家", "状态". Six rows:
"秋季活动上线提醒" / "09-28 20:00" / "12 位玩家" / "待发送";
"每日签到提醒" / "09-28 09:00" / "24 位玩家" / "已发送";
"维护结束通知" / "09-27 18:00" / "8 位玩家" / "失败";
"礼包领取提醒" / "09-27 12:00" / "16 位玩家" / "已取消";
"版本更新公告" / "09-29 10:00" / "32 位玩家" / "待发送";
"周末双倍奖励" / "09-26 18:00" / "20 位玩家" / "已发送".
First row selected subtly. Status badges: pending blue, sent green, failed subdued red, canceled muted gray.
Right detail pane: title "通知详情" with collapse chevron; selected title "秋季活动上线提醒"; badge "待发送"; sections "发送时间" "2026-09-28 20:00"; "接收玩家" "12 位玩家"; "通知内容" with wrapped sentence "秋季活动即将开启，记得领取登录奖励。"; execution section "执行记录" with small two-step timeline "已创建" "18:10" and "等待发送" "20:00"; outlined bottom action "取消通知".
Bottom of content: visible label "演示数据 · 样式预览" and page text "第 1 页".
Constraints: coherent alignment, matching icon strokes, readable accessible contrast, clear hierarchy. No plots or fake analytical charts, no irrelevant ribbons/toolbars/developer panel, no mobile layout, no extra software functionality. Exact functional content above; only visual style and density differ.
Variant B — light professional workbench: very light cool gray workspace #F4F6F9, white sidebar and white panels, slate #182434 text, muted gray secondary labels, blue #3478F6 accent. Selected navigation pale blue with blue indicator. Thin cool gray borders, soft minimal shadow, 10px corner radius. A compact white masthead without an illustration, calm clean negative space. Four summary cards white, a small thin colored line/icon rather than large fills. Task table uses gentle alternating or separated white rows and blue selected row, clear grid alignment, slightly tighter row spacing for practical daily work. Right details pane white, obvious section spacing, a faint gray timeline. Primary button solid blue. Crisp and quiet, immediately easy to read, plausible native Windows Fluent desktop interface, never a web marketing dashboard. All same functional content visible.
```

## C：深色游戏主题

```text
Use case: ui-mockup.
Asset type: one high-fidelity static desktop application design screenshot for GameNotify, a Windows C++ Qt desktop app for scheduled game activity notifications.
Composition: landscape 16:10, ideally 1600x1000 or larger. Show exactly ONE entire flat desktop window, straight-on, crisp typography, no perspective, no monitor, no surrounding desk, no collage, no browser chrome. Native thin title bar with "GameNotify" and window buttons. This is a practical, implementable desktop GUI, using a Fluent QWidget visual language.
Functional structure must be the same across variants: left navigation about 195px wide, central workspace, right collapsible task details about 285px wide. Top brand area/header, four small summary cards, search/filter/create toolbar, task table, right selected task details. Generous but efficient whitespace.
Language: Simplified Chinese, render all text exactly and legibly, Chinese sans serif like Microsoft YaHei. Brand is "GameNotify"; no third party brand, no email/avatar/person/anime.
Left sidebar: small tasteful geometric bell logo plus "GameNotify"; a small subtitle "游戏活动通知"; selected item "任务管理"; other entries "创建通知", "玩家收件箱"; bottom entry "设置". Consistent thin line icons.
Main heading "任务管理", subtitle "管理通知，查看投递进度". Top-right green dot and label "服务运行中", small theme icon.
Four equal statistic cards with labels/numbers: "全部任务" 284, "待发送" 32, "已发送" 238, "失败" 14.
Toolbar search placeholder "搜索通知标题", blue or accent primary button "+ 创建通知". Status filter tabs "全部", "待发送", "已发送", "失败", "已取消", with 全部 selected.
Table columns "通知标题", "发送时间", "接收玩家", "状态". Six rows:
"秋季活动上线提醒" / "09-28 20:00" / "12 位玩家" / "待发送";
"每日签到提醒" / "09-28 09:00" / "24 位玩家" / "已发送";
"维护结束通知" / "09-27 18:00" / "8 位玩家" / "失败";
"礼包领取提醒" / "09-27 12:00" / "16 位玩家" / "已取消";
"版本更新公告" / "09-29 10:00" / "32 位玩家" / "待发送";
"周末双倍奖励" / "09-26 18:00" / "20 位玩家" / "已发送".
First row selected subtly. Status badges: pending blue, sent green, failed subdued red, canceled muted gray.
Right detail pane: title "通知详情" with collapse chevron; selected title "秋季活动上线提醒"; badge "待发送"; sections "发送时间" "2026-09-28 20:00"; "接收玩家" "12 位玩家"; "通知内容" with wrapped sentence "秋季活动即将开启，记得领取登录奖励。"; execution section "执行记录" with small two-step timeline "已创建" "18:10" and "等待发送" "20:00"; outlined bottom action "取消通知".
Bottom of content: visible label "演示数据 · 样式预览" and page text "第 1 页".
Constraints: coherent alignment, matching icon strokes, readable accessible contrast, clear hierarchy. No plots or fake analytical charts, no irrelevant ribbons/toolbars/developer panel, no mobile layout, no extra software functionality. Exact functional content above; only visual style and density differ.
Variant C — refined game-themed dark dashboard, STILL practical Windows desktop GUI: deep navy sidebar #111722 and workspace #171E2A, slightly lighter navy cards #212B3C, light text with muted blue-gray secondary text, cyan #48CAF3 plus controlled violet #8475E9 accents. Top main header is a 120px low-key blue/violet gradient banner with abstract layered geometric ribbons toward its right; heading/subtitle left; sophisticated game activity atmosphere but no anime, no mascots, no neon glow overload, no sci-fi ornaments. Four rounded 12px overview cards with subtly tinted colored icon tiles, thin borders, subtle tonal depth. Navigation selected softly cyan/navy; task rows slightly more spacious and selected row gently cyan-tinted; right detail pane a softly separated navy card. Primary create button blue/cyan and violet gradient only if tasteful. Excellent readability, rich visual hierarchy, a little more card breathing room than A, every task row and right details still visible. Same exact functional content. Do not add arbitrary marketing sections.
```
