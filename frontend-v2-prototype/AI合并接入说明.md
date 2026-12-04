# Open Office 新版前端合并接入说明（供接手 AI 快速执行）

> **适用目录**：本原型位于 `frontend-v2-prototype/`（离线 HTML/CSS/JS 视觉与交互原型，未改动任何老代码）。  
> **目标代码**：桌面端 C++17 / Qt 6 + ONLYOFFICE v10.0.0 CEF 宿主（`app/ui/`、`app/engine/`、`app/assistant/`）。  
> **最高优先级硬要求**：
> 1. **合并后必须彻底清除所有仅用于向用户展示、演示与解释的文字和检验组件**（完整逐行清单与一键验收正则见第 5 节）。
> 2. **严禁写入任何假数据**（无最近文件、无历史对话、无云端模型、无风格学习记录时一律留空或显示真实 0 条）。
> 3. **严禁删除 ONLYOFFICE 合规署名**（AGPL-3.0、`Ascensio System SIA` 商标与非官方发行声明）。
> 4. **保护工作区既有改动**：合并前先检查 `git status` 与 `git diff -- app/`（当前工作区有 2026-12-01 04:01 遗留的 10 个未提交改动，涉及表格一键美化与 `cells.fit`；切勿盲目覆盖或回滚，先确认再在其基础上集成）。

---

## 1. 原型文件总览与桌面端映射关系

### 1.1 原型目录结构（全部 7 个源码文件）

| 原型文件 | 职责 | 合并时的去向 |
| --- | --- | --- |
| `frontend-v2-prototype/styles/tokens.css` | 10 条视觉打磨规范设计令牌（浅/深色 1%–3% 明度阶梯、无纯黑、双环聚焦、深色字重 `-40`、等宽数字、90ms 模糊渐入等） | **全部迁移**为桌面端主题色板与 QSS/QPainter 令牌（`app/ui/main_window.cpp`、`assistant_ball.cpp`、`ai_settings_dialog.cpp`、`style_profile_dialog.cpp` 或新建 `app/ui/theme_tokens.{h,cpp}`） |
| `frontend-v2-prototype/styles/app.css` | 无边框标题栏、可收窄左侧轨、首页卡片、AI 悬浮球⇄停靠栏、AI 思考态、分页设置中心、创作手感样式、以及**仅供展示的 `.spec-*` 抽屉样式** | 迁移核心布局与组件样式；**彻底删除第 7 节 `.spec-*` 样式（行 2560–2718）及模拟画布相关冗余样式** |
| `frontend-v2-prototype/js/physics.js` | 二阶弹簧引擎 `Spring2D`、已调校跟手参数、果冻按压回弹、滑动弹簧指示器、流式 90ms/30ms 渐入、2.5s 复制淡出、三瓣玻璃球 Canvas 绘图（含思考态光晕与双能量弧） | **核心算法移植到 C++/Qt**（新建 `app/ui/spring_physics.{h,cpp}` + 增强 `app/ui/assistant_art.{h,cpp}`） |
| `frontend-v2-prototype/js/catalog.js` | 从老代码镜像的静态只读目录（9 套风格包、WCAG `paletteFor`、3 个 Qwen3 模型、11 条斜杠指令） | **不要复制这份 JS 数据**！桌面端直接复用真实 C++ 源头：`app/assistant/style_packs.json`、`document_style.cpp`、`model_catalog.cpp`、`assistant_commands.cpp` |
| `frontend-v2-prototype/js/writing_fx.js` | 关键帧出字、长按平滑拖选、滑动光标、浮动格式条、专注聚光灯、Markdown 快转、行首 `+` 插入 | **按架构边界处理（见第 2.2 节）**：ONLYOFFICE 编辑区是 CEF `<canvas>`，不可直接套用 DOM `contenteditable` 脚本；原生 Qt 控件可直接参考其参数与交互 |
| `frontend-v2-prototype/js/app.js` | 原型状态机、视图切换、AI 思考态与停靠/悬浮双形态、模拟回复、规范抽屉逻辑 | 仅参考交互流与状态机；**彻底丢弃 `initSpecInspector()`、`buildRealPrototypeReply()`、`__demo_stream__` 及浏览器 FileReader/localStorage 模拟代码**，全部对接真实 `OfficeEngine`、`LocalAssistant`、`ConversationStore`、`CloudProvider`、`StyleProfile`、`Relocation` |
| `frontend-v2-prototype/index.html` | 完整 UI 骨架与文案 | 仅作视觉布局与结构参考；**严格按第 5 节清除所有展示/原型/技术说明文字** |

### 1.2 桌面端现有 UI 与后端代码映射表

| 新版前端模块 | 桌面端目标文件 | 对应真实后端接口 / 数据源 |
| --- | --- | --- |
| 一体化 42px 无边框标题栏 + 自动收窄左侧轨 + 首页工作台 | `app/ui/main_window.{h,cpp}` | `OfficeEngine`（`requestOpen` / `requestCreate` / `requestSave` / `setEditorAppearance`）、真实最近文件（`QSettings` 持久化真实打开路径，初始为空）、`LocalAssistant::statusText()` |
| AI 助手双形态（悬浮玻璃球 ⇄ 右侧停靠 Copilot 栏） | `app/ui/assistant_ball.{h,cpp}` + `app/ui/assistant_art.{h,cpp}`（可拆出共用内嵌面板控件 `AssistantPanelWidget`） | `LocalAssistant`、`ConversationStore`、`AssistantCommand`、`MainWindow::routeTypedRequest`、`showQuickActionsFor`、`showPlan`、`showDraftStyle`、`showCorrections` |
| 分页式深浅色设置中心（常规外观 / 本机模型 / 云端模型 / Ollama / 排版风格档案） | `app/ui/ai_settings_dialog.{h,cpp}` + `app/ui/style_profile_dialog.{h,cpp}`（合并为统一左侧导航分页对话框，同时保留原有公开测试方法） | `LocalAssistant`、`ModelDownloader`、`ModelCatalog`、`CloudProvider`（Windows DPAPI）、`OllamaClient`、`StyleProfile`、`DocumentStyle`、`MainWindow::relocateApplication()` |
| 真实文档/表格/演示编辑画布 | `app/engine/onlyoffice_engine_adapter_native.cpp` | `OfficeEngine::createEditorWidget()`（嵌入 ONLYOFFICE v10.0.0 CEF 视图，**不要用自绘 HTML 编辑器替代**） |

---

## 2. 架构边界与防踩坑要点（合并前必读）

### 2.1 Qt 6 + CEF 嵌入架构的硬约束
1. **悬浮球必须维持独立透明顶层子窗口**：现有 `AssistantBall` 之所以是 `MainWindow` 拥有的透明独立窗口，是为了浮在原生 Win32 CEF HWND 之上，且避免 Qt 输入框与 CEF 抢夺键盘焦点。**切换为“悬浮球形态”时务必保留此独立窗口机制；切换为“右侧停靠栏形态”时，把右侧停靠区作为 `MainWindow` 布局中与 `m_editorView` 并列的兄弟 Qt 控件（不与 CEF 重叠）**，两者通过 `setParent()` 共享同一个内部对话内容容器，切换形态时不丢失消息流与正在进行的思考/生成态。
2. **切形态时通知 ONLYOFFICE 重排**：右侧停靠栏展开/收起时，中间 `m_editorView` 宽度变化会自动触发 CEF 重排；动画结束后确保触发布局刷新，且不遮挡编辑器滚动条。
3. **主题同步到真实编辑器**：切换浅/深色时，除更新 Qt 壳层令牌外，必须继续调用 `m_engine->setEditorAppearance(m_darkTheme)`，使 ONLYOFFICE 编辑器界面与文档纸张同步变暗/恢复。

### 2.2 模拟画布与 `writing_fx.js` 的处理边界
- 原型里的 `#wordStage`、`#sheetStage`、`#slideStage` 与自绘 `#ribbonBar` **仅供离线浏览器演示**，合并后整个编辑舞台直接挂载真实 `m_editorView`（ONLYOFFICE 自带完整 Ribbon、公式栏、幻灯片缩略图、Undo/Redo 与文件读写）。
- **关于创作手感（关键帧出字、平滑拖选、液态光标）**：
  - 原型 `writing_fx.js` 依赖浏览器 DOM `contenteditable` 与 `Range.getClientRects()`；真实 ONLYOFFICE 编辑正文由 CEF 内 `<canvas>` 自绘，**不能直接注入 `writing_fx.js`**。
  - **推荐分两步落地**：
    - **阶段 1（立刻合并）**：先完整上线新版 Qt 壳层、双形态 AI 助手、Q 弹动效、AI 思考态、流式 90ms/30ms 模糊渐入、全深浅色设置中心与高跟手拖拽/过渡体验；在桌面端去掉原型中仅针对 HTML 模拟画布的「创作手感」7 项开关与底部模拟栏（除非对应能力已真实接入 ONLYOFFICE）。
    - **阶段 2（按需增强）**：如后续要在 ONLYOFFICE 内实现平滑光标/选区叠加或选区浮动「问 AI」气泡，通过 `ExecuteEditorScript` 订阅 ONLYOFFICE 光标/选区坐标事件并在透明覆盖层绘制。

### 2.3 必须保留的现有测试契约（129 项 CTest 不得破坏）
现有 `tests/native/native_ui_test.cpp` 与 `app/ui/mcp_server.cpp` 通过 `objectName` 和公有方法驱动界面，**重构 UI 时必须完整保留以下标识与方法签名**：
- **`MainWindow` 公有方法与信号**：`selectDocument`、`selectedDocumentPath`、`documentOpened`、`darkTheme`、`setSaveDestinationChooser`、`runAssistantCommand`、`setAssistantJournalPath`、`openAiSettings`、`setRelocationFolderChooser`、`relocateApplication`、`relocationPlan`、`setConversationFolder`、`conversation`、`runExternalCommand`、`assistantBall`、`localAssistant`、`documentBusy`、`assistantBusy`、`lastTaskAnswer`、`documentStyleId`、`openedDocumentPath`。
- **`MainWindow` 关键 `objectName`**：
  - `QAction`：`homeAction`、`selectFileAction`、`openDocumentAction`、`saveDocumentAction`、`saveAsDocumentAction`、`editorPageAction`、`createTextAction`、`createSpreadsheetAction`、`createPresentationAction`、`assistantAction`、`themeAction`、`aboutAction`。
  - 容器与标签：`openOfficeMainWindow`、`mainToolBar`（可隐藏或集成进无边框顶栏，但保持 `QAction` 挂载在 `MainWindow` 下可被 `findChild<QAction*>()` 查到）、`applicationSurface`、`sidebar`、`workspaceStack`、`homeContent`、`editorHostPage`、`engineBanner`、`documentCard`、`selectionCard`、`engineStatusLabel`、`statusPrototypeLabel`、`attributionStatusLabel`、`activityStatusLabel`、`editorActivityStatusLabel`、`selectedFileNameLabel`、`relocationConfirm`。
- **`AssistantBall` 关键 `objectName` 与方法**：
  - `objectName`：`assistantBall`、`assistantContent`、`assistantScroll`、`assistantMessages`、`assistantWelcome`、`assistantActionBar`、`assistantLink`、`assistantInput`、`assistantSlashList`、`assistantConversations`、`assistantPrimary`、`assistantSecondary`、`assistantChip`、`assistantModelMenu`、`modelCard`、`modelRow`、`modelRule`、`modelManage`、`assistantBody`、`assistantCopy`、`assistantConversation`、`assistantRename`。
  - 全部公有方法与信号（`submitText`、`setQuickActions`、`triggerQuickAction`、`setModelChoices`、`showModelMenu`、`modelMenuLines`、`showCard`、`showRichCard`、`beginReply`/`appendReply`/`replaceReply`/`endReply`、`showCorrections`、`showConversationList`、`slashSuggestions`、`requestStop` 等）保持原语义。
- **`AiSettingsDialog` / `CloudProviderDialog` / `StyleProfileDialog`**：保留现有测试 seam 方法（`engineText`、`folderText`、`rowTexts`、`cloudRowTexts`、`styleSummaryText`、`openStyleProfile`、`fill`、`save`、`fetchModels`、`setManual`、`setPaused`、`clearLearned`）。

---

## 3. 视觉令牌与已调校物理参数速查表（直接照搬）

### 3.1 10 条视觉打磨规范精确参数（来自 `styles/tokens.css`）

| 规范项 | 浅色模式（Light） | 深色模式（Dark，严禁纯黑 `#000000`） |
| --- | --- | --- |
| **1. 1%–3% 明度阶梯（无边框分层）** | L0 画布 `hsl(220, 22%, 95.5%)`<br>L1 侧轨/顶栏 `hsl(220, 20%, 93.5%)`<br>L2 卡片/停靠栏 `hsl(220, 30%, 98.5%)`<br>L3 悬浮/胶囊底 `hsl(220, 18%, 90.8%)`<br>纸面 `#FFFFFF` | L0 画布 `hsl(222, 16%, 10.0%)` (`#16181F`)<br>L1 侧轨/顶栏 `hsl(222, 15%, 12.2%)` (`#1A1E26`)<br>L2 卡片/停靠栏 `hsl(222, 14%, 14.8%)` (`#20252F`)<br>L3 悬浮/胶囊底 `hsl(222, 13%, 17.6%)` (`#272D39`)<br>暗色纸面 `hsl(222, 13%, 15.8%)` |
| **文字主色 / 次色 / 弱色** | `#1D2434` / `#586274` / `#7D8696` | `#E6EAF1` / `#A1A9B8` / `#717A8A` |
| **品牌与三件套强调色** | Accent `#2663EB` · Doc `#2F6BFF` · Sheet `#0F9D73` · Slide `#D97226` | Accent `#4E8DFB` · Doc `#6396FF` · Sheet `#2ECC96` · Slide `#F29B56` |
| **2. 输入框双层环形聚焦（无 outline）** | 内环 `1.5px hsla(221,86%,54%,0.85)` + 外环 `4.5px hsla(221,86%,54%,0.18)` | 内环 `1.5px hsla(217,94%,66%,0.90)` + 外环 `4.5px hsla(217,94%,64%,0.24)` |
| **3. 深色模式字重 `-40`** | Regular `400` / Medium `500` / SemiBold `600` / Bold `700` | Regular `360` / Medium `460` / SemiBold `560` / Bold `660`（Qt 6 用 `QFont::setWeight(static_cast<QFont::Weight>(w))`） |
| **4. AI 流式模糊渐入** | 每字符 `90ms` 模糊渐入（`opacity 0→1`, `blur 4px→0`, `translateY 1px→0`），字符间错开 `30ms` | 同左（系统开启“减弱动态效果”时直接即时显示） |
| **5. 图标垂直对齐** | `-0.125em`（Qt 中自绘/布局垂直基线微调对应比例） | 同左 |
| **6. 数字等宽** | 全界面数字/计秒/文件大小/统计使用 `tabular-nums`（Qt 使用等宽数字字体特性或固定宽度渲染） | 同左 |
| **7. 折叠动画** | 等效 `grid 0fr → 1fr` 平滑高度过渡（`260ms cubic-bezier(0.22, 1, 0.36, 1)`，无硬编码高度截断） | 同左 |
| **8. 优雅折行** | 正文/描述段平衡折行避免孤字 | 同左 |
| **9. 二阶弹簧物理** | 拖拽归位：`k=1200, c=80`（过阻尼）；点赞/勾选：`k=380, c=18`（欠阻尼） | 同左 |
| **10. 复制成功勾选淡出** | 勾选图标以 `380/18` 弹入，保持 `2500ms` 后 `380ms` 自动淡出恢复复制图标 | 同左 |

### 3.2 已根据用户反馈调校完成的“高跟手”动效参数（来自第 74、76 条）

> **关键手感原则**：用户实测反馈“移动偏慢不跟手”后已全部提速调校，合并时请直接采用下表最终参数，**不要退回早期偏慢的数值**！

| 交互场景 | 最终参数（直接采用） | 说明 |
| --- | --- | --- |
| **悬浮球拖拽** | **按住拖动时 1:1 零延迟直跟指针**（仅叠加轻微速度果冻形变 `±7%`）；**松手触边归位**采用精确 `k=1200, c=80` 过阻尼弹簧 | 既满足零拖尾跟手，又严格遵守规范 9 |
| **点赞 / 勾选 / 发送⇄停止键变形** | `SPRING_POP`: `k=380, c=18, m=1` | 严格遵守规范 9 |
| **滑动高亮胶囊（顶栏切换 / 分段控件）** | `SPRING_SLIDE`: `k=760, c=32, m=1`（`precision=0.35px`，移动时叠加轻微速度纵压） | 丝滑利落 |
| **按钮/卡片按压果冻回弹** | `SPRING_BOUNCE`: `k=580, c=23`；`SPRING_JELLY`: `k=620, c=24` | 有弹性不晃眼 |
| **滑动光标（如在原生控件或覆层实现）** | `k=3200, c=108, m=1`（`precision=0.35px`），同帧驱动零额外 `rAF` 延迟，行高过渡 `85ms` | 约 55ms 收敛，极其跟手 |
| **长按平滑拖选插值（如实现）** | 指数追赶率 `55 rad/s`（`precision=0.35px`） | 跟手且无整字硬跳 |
| **关键帧出字 / 退格（如实现）** | 出字 `100ms`，轻烟退格 `105ms` | 快而不糊 |
| **左侧轨 / 停靠栏 / 弹窗 / 浮层过渡** | 左侧轨 `170ms`；右侧停靠栏 `210ms`；弹出菜单/气泡 `185–205ms`；设置/关于弹窗 `225–240ms` | 干脆利落 |
| **AI 思考态（真实等待阶段）** | 3 颗果冻圆点相位差 `0.15s` 挤压弹跳 + `正在思考 · 0.0s` 真实等宽计秒流光文字 + 2 条柔光呼吸条；玻璃球同步叠加呼吸光晕、花瓣提速旋转与双流光能量弧；发送键变形为红色方形停止键 | **严禁编造假思考过程文字**，只在真实等待模型首字期间显示 |

---

## 4. 关键交互行为对照（合并时按真实桌面能力对接）

1. **无边框标题栏（42px）**：
   - 左侧：品牌图标与主菜单弹窗（新建文档/表格/演示、打开、保存、另存为、展开/收起左侧轨、切换 AI 形态、设置、关于）+ `首页` / 当前文档胶囊（带类型色点与未保存状态点）+ 编辑态快捷 `撤销/重做/保存/另存为`。
   - 右侧：**去掉「视觉规范」按钮**，仅保留 `浅/深色切换`、`AI 助手`、`设置` 与 Win32 原生 `最小化 / 最大化还原 / 关闭`。
2. **智能左侧导览轨（200px ⇄ 52px）**：
   - 首页默认展开 200px；新建或打开文档进入编辑器后自动收窄至 52px 图标轨，最大化编辑视野；用户手动切换后尊重用户选择。
3. **首页工作台**：
   - 3 张新建卡片（DOCX / XLSX / PPTX）直接触发 `MainWindow::createDocument(kind)`。
   - 最近使用区默认空态，仅记录本机真实打开/保存过的文件路径（双击或单击直接调用 `selectDocument` + `requestOpen`，支持文件拖拽 `dragEnterEvent`/`dropEvent`）。
   - 底部左侧状态胶囊绑定真实 `LocalAssistant::statusText()`，点击打开设置中心；右侧保留 ONLYOFFICE 合规署名。
4. **AI 办公助手双形态**：
   - 保留现有全部真实能力：`/` 斜杠补全、快捷操作（选区改写/校对/总结/起草/表格规划与美化/演示修改）、模型快速切换弹窗（本机/云端/Ollama）、历史对话列表（打开/重命名/二次确认删除）、结果确认卡片与「全部改正」逐条撤销。
   - 新增头部「切换停靠右侧栏 / 浮出为悬浮球」按钮与 `Ctrl+Shift+A` 全局开关；流式输出接入 90ms/30ms 模糊渐入；等待首字时展示果冻思考态与真实计秒，点击停止键立即调用 `stopRequested()`。
5. **设置中心与排版风格档案**：
   - 将现有 `AiSettingsDialog` 与 `StyleProfileDialog` 统一收拢到 5 分页设置中心（`常规与外观`、`本机模型`、`云端模型`、`Ollama`、`排版风格档案`），全浅/深色一致。
   - `本机模型` 保留真实下载/暂停/使用/删除与显存/进度提示；`常规与外观` 保留真实的程序路径显示与「迁移到其他位置…」按钮；`排版风格档案` 保留真实学习记录次数、暂停开关、清除记录按钮与 9 套风格包 WCAG 色板（支持点击复制色号 + 2.5s 自动淡出勾选）。

---

## 5. 【强制清理清单】合并后必须去除的所有展示与说明文字及组件

> **核心原则**：合并完成后的桌面软件面向真实用户日常办公使用。界面上**不得残留任何**“原型标识、给用户演示/验收的说明、技术参数/实现原理注释、源码文件名、浏览器限制说明”。

### 5.1 必须彻底删除的整块展示/检验模块（零保留）

| 模块 | 原型中的位置 | 合并后动作 |
| --- | --- | --- |
| **顶部「视觉规范」按钮** | `index.html:66-69` (`#specToggleBtn`)<br>`js/app.js:141, 2816, 2909-2920, 3235-3238` | **彻底删除**，不迁移到桌面端 |
| **10 条视觉规范实时检验抽屉** | `index.html:580-747` (`#specDrawer` 全部内容)<br>`styles/app.css:2560-2718` (`.spec-*`, `.ladder-*`, `.spring-pad`, `.spring-puck`, `.icon-ruler-line`)<br>`js/app.js:63, 239-263, 359-371, 1451-1452, 2655-2797, 3279` | **彻底删除**，不迁移到桌面端 |
| **AI「体验思考与流式」演示芯片** | `js/app.js:1598, 1605, 1612, 1625-1626` (`__demo_stream__`) | **彻底删除**，改为真实办公快捷动作 |
| **原型模拟兜底回复与「查看交互说明」** | `js/app.js:1636-1663, 1987-2095` (`buildRealPrototypeReply`、`"查看交互说明"`、`"前端视觉原型提示"`) | **彻底删除**，接入真实 `LocalAssistant` 与命令执行管线（折叠控件仅用于真实修改明细/工具详情，标题如「查看详情」） |
| **离线 HTML 模拟文档/表格/演示画布与 Ribbon** | `index.html:320-374` (`#ribbonTabs`, `#wordStage`, `#sheetStage`, `#slideStage`)<br>`js/app.js:687-1273` | **彻底替换为真实 ONLYOFFICE CEF 视图**（`m_editorView`） |
| **仅针对模拟画布的「创作手感」7 开关弹层** | `index.html:384-389, 774-808`（若未真正对接 ONLYOFFICE 内部能力） | **未真实实现的能力一律不出现在设置/底栏中**；若后续实现真实专注模式等，仅保留真实有效项并重写通俗文案 |

### 5.2 逐条文案清理对照表（全部 28 处展示/说明文字，零遗漏）

| # | 原型位置 | 当前展示/说明文字（禁止保留） | 合并后正式桌面端文案 / 处理 |
| --- | --- | --- | --- |
| 1 | `index.html:6` | `Open Office · 新版前端视觉原型` | `Open Office`（打开文档时显示 `<文档名> - Open Office`） |
| 2 | `index.html:92-99` | `窗口控制（视觉原型展示）`、`最小化（桌面端生效）`、`最大化 / 还原（桌面端生效）`、`关闭窗口（桌面端生效）` | `最小化`、`最大化 / 还原`、`关闭` |
| 3 | `index.html:187-188` | `本地优先 · Windows 桌面端` / `基于 ONLYOFFICE 开源底座` | 去除“Windows 桌面端”，仅保留精简合规署名 `基于 ONLYOFFICE` |
| 4 | `index.html:204` | `经典 Office 操作手感与现代无边框工作空间，所有编辑与本地 AI 均优先在本机完成。` | **删除**设计理念自述（首页标题 `从一份文档开始` 已足够简洁，或仅留空） |
| 5 | `index.html:297-299` | `拖入本机 DOCX、XLSX、PPTX、PDF 或文本文件，或点击上方新建卡片开始。此处仅记录真实打开过的文档，不填充任何示例假数据。` | **删掉后半句**，改为：`拖入 DOCX、XLSX、PPTX 或 PDF 文件，或点击上方新建。` |
| 6 | `index.html:308` | `前端视觉原型 · 未连接桌面推理引擎（点击查看模型与风格设置）` | 绑定真实 `LocalAssistant::statusText()`（例如 `本机 AI 就绪 · Qwen3 4B` / `尚未配置 AI 模型`） |
| 7 | `index.html:330` | `应用项目内置排版风格包（来自 style_packs.json）` | 去掉源码文件名；如保留入口则改为 `排版风格` |
| 8 | `index.html:347` | `在此直接输入正文（支持 # 标题、- 列表、> 引用等 Markdown 快转），长按左键拖选可体验平滑选区与浮动格式条…` | 随模拟画布一并移除（禁止出现任何“可体验…”文案） |
| 9 | `index.html:354` | `输入内容或公式（例如 =SUM(A1:A5)），方向键/Tab/拖选均可平滑移动` | 随模拟表格一并移除 |
| 10 | `index.html:405` | `点击展开 AI 助手；拖动可任意摆放（1200/80 过阻尼弹簧）` | **删除弹簧参数**，改为 `AI 办公助手（点击展开，拖动移动）` |
| 11 | `index.html:541` | `API Key（桌面端使用 Windows DPAPI 加密保存）` | `API Key（本机加密保存）` |
| 12 | `index.html:542` | `在此输入 API Key（原型不会发起网络请求）` | `输入 API Key` |
| 13 | `index.html:565-567` | `当前打开的是 Open Office 新版前端 HTML 视觉原型（独立位于 frontend-v2-prototype/，未改动任何老代码）。` | **彻底删除**，替换为 `Open Office 版本 <OPEN_OFFICE_VERSION>` |
| 14 | `index.html:569` | `桌面端基于 ONLYOFFICE 开源编辑底座（AGPL-3.0）。` | `基于 ONLYOFFICE 开源编辑底座（AGPL-3.0）。`（保留其后 3 行合法署名） |
| 15 | `index.html:778-806` | `实时生效 · 零污染文档`、`中英文输入法安全，100ms 柔焦浮现`、`多行液态荧光插值，消除整字硬跳` 等 | 随模拟弹层移除；如未来接入真实开关，只用通俗短语，禁止出现毫秒数、插值、DOM 等实现词 |
| 16 | `js/app.js:590` | `已记录 ${file.name}…；二进制文档解析由桌面端 ONLYOFFICE 引擎完成` | **彻底删除**，直接打开真实文档 |
| 17 | `js/app.js:624` | `浏览器出于安全限制无法静默重读本地磁盘文件，请重新选择该文件` | **彻底删除**，桌面端直接按真实路径打开文件 |
| 18 | `js/app.js:1643` | `查看交互说明` | **彻底删除**（真实折叠详情使用 `查看详情` / `查看修改明细`） |
| 19 | `js/app.js:1815-1818` | `当前为前端视觉原型：可真实体验 AI 思考态果冻跃动、/状态、/插入、/全文、多行输入、模型列表、历史对话以及 90ms 模糊渐入流式动效。右上角按钮可在「悬浮球」与「右侧停靠栏」间无缝切换。` | **彻底删除整段**，替换为真实状态行 + 简洁引导：`输入需求，或键入 / 查看命令。` |
| 20 | `js/app.js:1851` | `还没有保存的历史对话。发送一条消息后会自动记录在这里（仅保存在本机浏览器）。` | `还没有历史对话。` |
| 21 | `js/app.js:2194` | `本机模型（官方目录 · 桌面端下载运行）` | `本机模型` |
| 22 | `js/app.js:2246` | `Ollama（需在桌面端探测本机服务）` | `Ollama`（并列出真实本机 Ollama 模型） |
| 23 | `js/app.js:2295-2297` | `本机模型（内置 llama.cpp 目录）`、`云端模型（OpenAI 兼容接口）`、`Ollama（可选本机服务）` | `本机模型`、`云端模型`、`Ollama` |
| 24 | `js/app.js:2316` | `深色模式采用无纯黑阶梯色板，并自动将字重降低 40` | `切换浅色或深色外观，编辑器页面将同步跟随` |
| 25 | `js/app.js:2371` | `关闭弹簧回弹、流式模糊渐入与旋转过渡` | `减少界面过渡与动态效果` |
| 26 | `js/app.js:2392-2398` | `桌面端支持将整个程序与模型一键迁移…`、`仅桌面端可用`、`当前路径：（未连接 Windows 桌面端，留空）` | 按钮改为 `迁移到其他位置…`，路径绑定真实安装目录 `QCoreApplication::applicationDirPath()` |
| 27 | `js/app.js:2405-2418, 2439, 2467` | `来自 model_catalog.cpp`、`在 Windows 桌面端运行`、`桌面端检测安装状态`、`桌面端使用 Windows DPAPI`、`原型配置（未存储明文 Key）` | 全部去除源码名、原型词与平台隔阂词；绑定真实 `ModelDownloader` 下载状态与真实 `CloudProvider` 信息 |
| 28 | `js/app.js:2506, 2517, 2548, 2924` | `以下 9 套配色均由项目 WCAG 对比度算法实时计算（点击色块可复制色号并体验 2.5 秒勾选淡出）`、硬编码 `0 次`、`主色对比度 X:1`、窗口控制 toast `将在 Windows Qt 6 桌面宿主中对接原生 Win32 窗口控制` | 改为：`只在本机记录排版风格偏好，不记录文档正文。点击色块可复制色号。`；绑定真实 `StyleProfile` 统计；去掉对比度比值；删除窗口控制 toast |

### 5.3 绝对禁止残留在正式版 UI 字符串中的 6 类词汇总览
合并完请确保面向用户的 UI 字符串里**完全不出现**：
1. **原型词**：`视觉原型`、`前端原型`、`HTML 原型`、`frontend-v2`、`原型配置`、`未改动老代码`
2. **演示/验收词**：`现场检验`、`视觉规范`、`播放演示`、`体验`、`查看交互说明`、`示例假数据`、`假数据`、`测试`
3. **跨端隔阂词**：`桌面端生效`、`仅桌面端可用`、`未连接桌面`、`本机浏览器`、`浏览器出于安全限制`
4. **底层/源码泄露词**：`requirements.md`、`style_packs.json`、`model_catalog.cpp`、`assistant_commands.cpp`、`local_assistant`、`llama.cpp`、`DPAPI`、`WCAG`、`DOM`、`零污染`
5. **暴露给用户的视觉/物理参数**：`1200/80`、`380/18`、`90ms`、`30ms`、`100ms`、`0fr`、`1fr`、`字重降低 40`、`1%–3%`、`2.5 秒`、`对比度`
6. **设计理念自述**：在首页或弹窗里向用户推销/解释界面设计原则的句子

### 5.4 合并后一键残留扫描命令（PowerShell，目标结果：0 命中）

合并完成后，在项目根目录 `D:\open office` 执行以下命令检查 `app/ui/` 中的用户可见字符串（排除代码注释后必须为 **0 命中**）：

```powershell
Select-String -Path "app\ui\*.cpp","app\ui\*.h" -Pattern "视觉原型|前端原型|视觉规范|现场检验|播放演示|体验思考|交互说明|假数据|桌面端生效|仅桌面端可用|未连接桌面|本机浏览器|frontend-v2|style_packs\.json|model_catalog\.cpp|assistant_commands\.cpp|WCAG|DPAPI|1200/80|380/18|90ms|100ms|0fr|字重降低|主色对比度|原型配置" | Where-Object { $_.Line -notmatch "^\s*//" }
```

*(注：`main_window.cpp` 原有的 `statusPrototypeLabel` 在引擎不可用时测试 `native_ui_test` 会断言 `"开发原型"`，该测试断言属于老代码契约，不属于本次原型展示文案；如需改动请同步确认 `tests/native/native_ui_test.cpp`。)*

---

## 6. 推荐合并实施步骤与验收命令

### Step 1：先确认工作区现况
```powershell
git status --short
git diff --stat -- app/
```
确认 2026-12-01 遗留的 10 个 `app/` 文件改动（表格美化与 `cells.fit`），在其基础上叠加合并，勿丢失已有功能。

### Step 2：建立 C++ 令牌与弹簧物理基础层
- 新建 `app/ui/theme_tokens.{h,cpp}`：放入第 3.1 节浅/深色全部色值、圆角、字重（深色 `-40`）、阴影与双环焦点绘制辅助函数。
- 新建 `app/ui/spring_physics.{h,cpp}`：按 `frontend-v2-prototype/js/physics.js` 移植 `Spring2D`（`dt <= 2ms` 子步进半隐式欧拉积分 + `precision` 像素收敛阈值），预置第 3.2 节全部已调校参数；兼容 `art::prefersReducedMotion()`。
- 更新 `app/ui/assistant_art.{h,cpp}`：将玻璃球思考态呼吸光晕、果冻微呼吸与双流光能量弧合并进 `paintBall` / `paintBallPresence` / `paintActivityArc`。

### Step 3：升级主窗口壳层（`app/ui/main_window.{h,cpp}`）
- 实现 42px 无边框一体化标题栏（Win32 `WM_NCHITTEST` 原生拖拽/缩放/贴靠，保留全部 `QAction` `objectName`）。
- 实现 200px ⇄ 52px 自动收窄左侧导览轨（首页展开、编辑态自动收窄）。
- 重排首页工作台：3 张新建卡片 + 真实最近文件列表/拖拽区（默认空态，零假数据）+ 真实 AI 状态胶囊 + ONLYOFFICE 署名。
- 编辑器页挂载真实 `m_editorView`，并在右侧预留可折叠的 Copilot 停靠容器（与悬浮球共享内嵌对话面板）。

### Step 4：升级双形态 AI 助手（`app/ui/assistant_ball.{h,cpp}`）
- 抽出共用内部面板，支持「独立透明悬浮球」与「右侧停靠栏」无缝切换。
- 悬浮球拖拽改为**按住 1:1 零延迟跟手 + 松手 1200/80 过阻尼边界归位**。
- 实现真实思考态果冻三点 + 等宽计秒 + 微光扫过 + 发送⇄停止键 `380/18` 弹簧变形；接入流式文字 `90ms/30ms` 渐入与复制成功勾选 `2500ms` 自动淡出；保留全部真实指令、快捷芯片、卡片、表格/格式确认计划与历史对话功能。

### Step 5：合并分页设置中心（`app/ui/ai_settings_dialog.{h,cpp}`、`style_profile_dialog.{h,cpp}`）
- 合并为统一 5 分页深浅色一致设置中心（常规与外观 / 本机模型 / 云端模型 / Ollama / 排版风格档案），引入滑动弹簧分段指示器与液态开关；保留原有全部公开测试 seam 方法与真实后端连接（模型下载、DPAPI 加密、迁移、风格档案暂停/清除）。

### Step 6：净化展示文案、编译、测试、装配与文档同步
1. **文案净化**：运行第 5.4 节 PowerShell 正则扫描，确认 **0 处展示/原型/技术说明文字残留**。
2. **编译与 3 组 CTest**（`engine_contract`、`native_ui`、`assistant` 必须全过）：
   ```powershell
   scripts\build_full_source_host.cmd frontend-v2-merge-1
   ```
3. **装配候选运行目录并补齐语言包与演示主题（必跑，否则 PPTX 只读）**：
   ```powershell
   python -I scripts/stage_host_candidate_runtime.py --target build/full-source-run-builtin-ai-r23 --build-label frontend-v2-merge-1 --ai-engine dependencies/llama.cpp-b12202
   python -I scripts/complete_runtime_extras.py build/full-source-run-builtin-ai-r23
   ```
4. **真实界面验收**：
   - 使用 `scripts/assistant_live.py`（仅本机模型与独立设置文件，严禁读取用户 DeepSeek Key）复测核心编辑与助手链路；
   - 实机核对浅/深色首页、新建/打开 DOCX/XLSX/PPTX、悬浮球⇄右侧停靠切换、思考态与流式输出、设置中心与风格档案，确认视觉无残影且界面**无任何展示/说明残留文案**。
5. **发布与交接文档**：
   - 如用户要求正式发布，按 `交接文档.md` 第 1 节流程执行 `python -I scripts/build_installer.py --test`（同步更新 `SOURCE`）、提交推送与发布 GitHub Releases。
   - 同步更新根目录 `交接文档.md` 与 `Open_Office_AI接手文档.md`（保持 LF 换行），并运行：
     ```powershell
     python -I scripts/check_handoff_doc.py
     ```
     确认输出 `OK: appendix A byte-identical to requirements.md; maintenance sections present`。
