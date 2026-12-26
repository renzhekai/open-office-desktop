# Open Office

面向 Windows 的开源办公应用。代码仓库：<https://github.com/renzhekai/open-office-desktop>（公开，AGPL-3.0）。需求原文保留在 [requirements.md](requirements.md)。默认入口带一个 AI 助手悬浮球，用软件自带的本地引擎（llama.cpp）运行本地模型，对话和文档内容只在本机处理（见下文“AI 助手（当前版本）”）。

当前入口使用 C++17 / Qt 6 Widgets，嵌入 ONLYOFFICE 原生编辑视图。已从固定源码编译的部分：
- Windows 原生核心、13 个格式静态库、V8、转换器、桌面核心和 Qt 包装层。
- 编辑器使用的 5 个 WASM 引擎（字体、zip/图像、拼写、哈希、PDF），以及它们的 Emscripten 胶水代码。

现在的版本（2026-12-26）：

| 版本 | 在哪里 | 说明 |
| --- | --- | --- |
| 最新正式开发版 | [Releases 页面](https://github.com/renzhekai/open-office-desktop/releases)的 `20261226` | 由 `build/full-source-run-agent-v7` 打包（含第 142 条架构重构与 P0/P1 修复，替代带 `AR-01` 缺陷的 `20261224`） |
| 默认入口 | `build/full-source-run-agent-v7` | 第 142/145 条：重构模块结构、外置 64 份脚本、修复 `AR-01/B-141-1` 丢修改、`B-141-2` 草稿恢复、`B-141-3` 占用文件容错、`AR-02` 子进程清理与 `AR-08` 插件版本保护 |

- 自动测试：4 组共 332 项全过（0 失败、0 跳过，0 编译告警）。
- 改代码前先看[模块结构](docs/architecture/模块结构.md)，接手前先看[交接文档](交接文档.md)。

各功能是在哪一条加的（测试数字是当时那一版的；1.7B 模型已在第 131 条移除）：
- 第 92 条：排版更好看——风格增加到 14 套，行距按字体重新定过（公文接近国标行距）；文档里的表格分三线表、浅色表头、深色表头三种画法，列宽按内容分配，数字列右对齐，“合计”行加粗并突出；说“美化一下这个表格”时能认出总标题和列名行，日期、百分比、金额（千分位）按列设格式，合计行突出，列宽只按表格内容调整（打印不再溢出到第 2 页）。审美规则由 Gemini 在开发时看真实效果评审，程序运行时不调用它。
- 第 82 条：界面动效——助手悬浮球拖动跟手，弹出、收起和回弹用弹簧动画，回答逐字出现，设置导航和首页新建卡片有过渡（修了“新建演示”卡片偶尔没有悬停效果）；设置里可以打开“减弱动态效果”。
- 第 79 条：界面换成新版设计——浅色/深色新配色，首页有新建卡片和“最近使用”（只列你打开过的文件），文件拖进窗口就打开；编辑时侧栏自动收窄、顶栏一条；助手可以停靠在右侧（编辑器让出位置）或做悬浮球，等回答时有跳动的小点和计秒；设置改成左侧分页。
- 第 78 条：表格边框一次设全（之前只画出一部分）、列宽自动适应、说“美化一下这个表格”由程序按风格给方案（边框、表头、隔行底色、列宽）、改完助手只说一两句。
- 表格里的排序、筛选、删除重复的行、图表、多个工作表（第 71 条）：说“按销售额从高到低排序”“只显示华东的数据”“用区域和销售额做柱形图”“新建一个工作表叫汇总”，助手先给你看要做什么，点“执行”才改，都能撤销；公式写错了一格也不写，并说明哪里错。真实编辑器 44 步全过（[记录](evidence/office-kinds/kinds-r22.json)）；本机 1.7B 调试 8/8、留出 5/5，4B 调试 7/7、留出 5/5（`x8` 是之后加的，4B 没跑它）。
- 助手改表格和演示文稿（第 69 条）：读表、写内容和公式、设格式；读幻灯片、加一页、改标题和正文。本机 1.7B、4B 在真实编辑器里听人话改，4 个场景全过（[记录](evidence/assistant-live/)）。
- 表格（XLSX）和演示文稿（PPTX）（第 66 条）：新建、打开、编辑、保存、另存为在真实编辑器里自动验证过（[记录](evidence/office-kinds/kinds-r22.json)）。
- AI 助手改表格在真实编辑器里自动实测（不用人点屏幕）：本版 4B 模型调试 11 个场景、留出 8 个场景全过；1.7B 调试 9/11、留出 6–7/8（错的都是小模型改错字或漏改），[记录](evidence/assistant-live/)。
- 段落和文字格式（1.7B）：调试 7 个、留出 7 个场景全过。
- 让助手做表格（第 59 条）：模型写的表格（Markdown 或 HTML）由程序整理成整页宽的规整表格，插入后读回核对行数、列数和表头；本机 1.7B 实测 4/4，4B 4/4。
- 排版风格档案（第 64 条）：起草时会参考你插入和换掉过的风格；在“AI 模型设置 → 排版风格档案”里能查看、设常用或不用、暂停、清除。
- 起草的排版（第 62 条）：起草后由程序按权重筛出几种排版风格、模型挑一种，整套套用到标题、小节、正文、强调和表格；本机 1.7B 起草 4 个场景全过（活动方案、通知、上线总结、文章）。
- 本机 1.7B 回归（确认是本机模型回答的）：改表格 9/11、留出表格 6/8、段落 7/7、留出段落 7/7、默认样式 2/2。
- 云端模型的接入用本机起的兼容 OpenAI 的服务实测过（4 个表格场景全过）；另有一轮实测误用了开发者自己设好的 DeepSeek（真实服务，全过）。DeepSeek 的 400 报错已修。
- 真实模型（Qwen3 1.7B，显卡）：校对、润色、改正式、总结、按要求改写、起草都能在 5–7 秒内给出结果（记录在 [接手文档](Open_Office_AI接手文档.md) 第 41、43、49、50 条）。
- 用户在这一系列版本里手动试用过对话、改写和起草。

更早的版本在真实编辑器中通过了以下验证（之后的版本保留这些功能，界面测试继续覆盖）：
- 本地 AI：用本机 Ollama 提问，确认后插入文字，再保存，[结果](evidence/host-candidate/local-ai-session1-result.json)；连不上 Ollama 时给出启动引导。
- AI 助手悬浮球的插入、撤销、重做、读取选中、状态、保存，以及摆放和显示规则，[复查记录](evidence/host-candidate/assistant-ball-r7-session-result.json)（在上一版 r7 上做的；本地 AI 版只增加了 AI 对话，界面测试继续覆盖）。
- DOCX 新建、首次保存、另存为、原路径保存、同窗口换文档、编辑器内保存、关闭提示，[复查记录](evidence/host-candidate/host-saveas-r2-recheck-result.json)（在更早的宿主上做的；之后的宿主没有改这些流程的功能，界面测试继续覆盖，后来的复查里也实际执行了保存）。
- 同一套 WASM 与核心的 DOCX 中文编辑、保存、全新进程重开，[验收记录](evidence/wasm-source/candidate-docx-roundtrip-result.json)。

构建边界：
- CEF、Qt 属于第三方预编译依赖。
- PDF 加载器中的第一方模板 JS 没有公开源码，取自固定 SDKJS 的官方生成文件，只替换了其中的胶水代码。
- `fonts_native.js`、`drawingfile_native.js` 等少数预生成 JS 沿用官方文件。
- 因此不能称所有第一方资产都已从源码重编。详见 [WASM 来源审计](docs/feasibility/full-source-wasm-provenance.md)。

## 安装

安装程序在 GitHub 的 [Releases 页面](https://github.com/renzhekai/open-office-desktop/releases)下载，每个版本都保留。目前最新的是 `OpenOffice-Setup-0.1.0-dev-20261226-win64.exe`（347.1 MiB / 363,924,391 字节，SHA256 `d8d8cebc38a66d9be637820e35e8b07549e1b5ceeca06a443770ea4c71cf5884`，同一页有 `.sha256.txt`；替代存在 `AR-01` 缺陷的 `20261224`）。安装包超过 100 MB，不放进 git 仓库。

1. 双击运行，按中文向导安装。
2. 默认装到 `%LOCALAPPDATA%\Programs\OpenOffice`，只为当前用户安装，不需要管理员权限。可以选择是否创建桌面快捷方式；开始菜单里会有“Open Office”。
3. 卸载：在 Windows“设置 → 应用 → 已安装的应用”里卸载“Open Office（开发版）”，或用开始菜单里的“卸载 Open Office”。卸载会一起删除程序生成的 `openoffice-profile`（配置、缓存、对话记录）和下载的模型（`models`）。用“迁移到其他位置”搬过的安装，从新位置卸载也能删干净。

说明：
- 安装包由 `scripts/build_installer.py` 里 `SOURCE` 指定的运行目录打包，现在是 `build/full-source-run-agent-v7`。另外附带 VC++ 运行库（只放在程序文件夹里，没装过运行库的电脑也能启动）和内置引擎 llama.cpp 的许可证原文（`ai-engine\llama.cpp-LICENSES.txt`）。安装包不带模型，见下文“AI 助手（当前版本）”。
- 更早的版本也在 Releases 页面：`…-20261123`（r19，排序筛选和图表之前）、`…-20261121`（r18，助手改表格和幻灯片之前）、`…-20261120-4`（r17，表格和演示文稿之前）、`…-20261120-3`（r16，风格档案之前）、`…-20261117`（r12，起草排版、做表格的修正和 DeepSeek 修正之前）、`…-20261116-2`（r11，模型列表和云端模型之前）、`…-20261116`（r10，改表格，段落格式之前；字号只有一半）、`…-20261109`（r9，改表格之前）、`…-20261107-2`（接 Ollama 的本地 AI）、`…-20261107`（悬浮球，不接模型）、`…-20261106`（新建、另存为；附便携压缩包）。
- 安装程序没有数字签名。从网上下载后运行，Windows 可能提示“Windows 已保护你的电脑”，需点“更多信息 → 仍要运行”。
- 自动安装测试只在这台电脑上做过，覆盖了安装、逐文件比对、启动和卸载，结果见 [测试记录](evidence/installer/OpenOffice-Setup-0.1.0-dev-20261120-win64.json)。还没在别的电脑上装过。
- 重新生成：`python -I scripts/build_installer.py --test`；同一天再生成时加 `--same-day 2`（3、4…），文件名会带上编号，不覆盖当天已有的安装包。用到项目内的 Inno Setup 6.7.4（`dependencies/innosetup-6.7.4`）。
- 发布：`python -I scripts/publish_release.py dist/<安装包> --notes <说明.md>`，建一个预发布版本并上传安装包和校验文件，上传后核对大小，记录在 `evidence/releases/`。每次修改都会出一版。

## 启动（不安装，直接从项目运行）

找不到版本时，双击项目根目录的启动文件：`打开稳定版.cmd`（默认入口）、`打开最新版.cmd`（最近构建的版本，可能还没验证完）、`版本一览.cmd`（列出全部版本）。

在资源管理器中打开 `D:\open office\build\full-source-run-agent-v7`，双击 **OpenOffice.exe**。默认启动和文件选择可用已验证（[首页记录](evidence/full-source-gui/local-ai-default-home/session.json)）；不需要命令行参数。

1. 打开现有文档：点击“选择本地文件”，选一个 DOCX，再点“打开所选文件”，等界面确认文档就绪。
2. 新建：点首页“新建文档”或“文件 → 新建”，得到“文档1.docx”。
3. 保存：点顶部“保存”，等界面确认完成；新文档第一次保存时选择位置。“另存为…”（Ctrl+Shift+S）存到新路径后继续编辑新文件。编辑器内的 Ctrl+S 也可以保存。
4. 换文档：在同一窗口打开另一份 DOCX 或新建；当前文档有修改时会提示保存、不保存或取消。点“编辑器”可从首页回到当前文档。
5. AI 助手：打开文档后，窗口里的玻璃球就是助手。点开后可以直接用中文提问，也可以输入 / 开头的指令；第一次用前要先放好模型，见下文“AI 助手”。
6. 使用窗口关闭按钮退出。

PowerShell 等效入口（从项目目录运行）：

```powershell
& '.\build\full-source-run-agent-v7\OpenOffice.exe'
```

可选直接打开本次已保存的测试样本：

```powershell
& '.\build\full-source-run-agent-v7\OpenOffice.exe' --open 'D:\open office\fixtures\results\wasm-candidate-docx-roundtrip.docx'
```

请保留整个 `build/full-source-run-agent-v7` 文件夹。EXE 依赖同目录核心、CEF、Qt、converter、编辑资源、字体和词典；默认 profile 在首次启动时写到该目录的 `openoffice-profile`。目前只在这台电脑上验收过，还没在干净系统上验证。

目录来历：
- 由 `scripts/stage_host_candidate_runtime.py` 从 `build/full-source-run-wasm-candidate` 复制而来，替换了自有程序和编辑器插件，加上内置 AI 引擎，记录在 `openoffice-host-candidate.json`。
- `build/full-source-run-wasm-candidate` 又由 `scripts/stage_wasm_candidate_runtime.py` 从 `build/full-source-run` 复制，只替换了 15 个 WASM 引擎文件，并删除一个不再使用的 `spell.js.mem`，记录在 `openoffice-wasm-candidate.json`。
- `openoffice-full-source-stage.json` 原样复制，描述的是最初的源码运行目录。

编辑器功能（2026-12-05 加入，已在发布的安装包里）：
- **打印**：窗口菜单“打印…”（Ctrl+P）或编辑器里的打印，打开编辑器自己的打印面板，列出这台电脑的打印机，可选页码、份数、纸张、单双面；按“打印”直接打，点“系统对话框”才弹 Windows 的打印对话框。
- **导出 PDF**：窗口菜单“导出为 PDF…”，或编辑器里的“下载为 / 打印为 PDF”；选好位置后导出，确认文件写出来了才提示“已导出”，当前文档不变。
- **插入图片**：编辑器里的插入图片会弹出系统文件框。
- **演示全屏放映**：放映时只显示幻灯片，结束后恢复窗口。
- **打开链接**：网页和邮件地址直接打开；本机的文档、图片、文件夹先问再开；程序、脚本、安装包、网络共享路径和其他协议不打开。
- 还没实测：打到真打印机、系统打印对话框、可见窗口里的全屏放映、ODT/RTF/TXT/ODS/CSV/ODP 导出。
- **写作手感**：文字文档里打字时新字轻轻浮现、删掉的字淡出、光标滑到新位置并柔和闪烁，拖选时选区平滑跟随；用鼠标选中文字后弹出小工具条（加粗、斜体、下划线、标题 1/2、“问 AI”打开助手处理选中的文字）；空段落开头打“# ”“## ”“### ”变成标题、“> ”变成引用，撤销一次就回来；可选的专注模式（只突出光标所在段落，其余变淡）和打字机滚动（打字时当前行停在窗口中间偏上）。表格里选框会滑到新单元格，演示文稿换页时新页轻轻滑入。在“设置 → 常规与外观 → 写作手感”里可以分别开关（专注模式和打字机滚动默认关）；打开“减弱动态效果”或 Windows 关掉动画时不放动效。

暂未开放或验收：
- 打开 PDF（表格和演示文稿的新建、打开、保存已在第 66 条验收）。
- 多文档标签页和媒体功能。

小型文字/表格样本通过不代表所有 Office 文件完整保真。

## AI 助手（当前版本）

打开文档后，窗口里的玻璃球就是助手。下面是现在的做法；再往下的几节是之前各版本的记录。

- **换模型**：输入框上方“新对话”左边的按钮显示正在用的模型，点开可以在本机模型、云端模型、Ollama 模型（在设置里打开 Ollama 选项后）之间切换。推荐的本机模型是“Open Office 专精 4B”。
- **云端模型**：在“AI 模型设置 → 云端模型（API Key）”里添加：名称、接口地址（Base URL）、API Key、模型名称（可以点“获取模型列表”）。兼容 OpenAI 接口的服务都可以（DeepSeek、通义千问、Kimi、OpenAI 等）。API Key 用 Windows 数据保护加密保存在这台电脑上。用云端模型时，你的提问、选中的文字和相关的文档内容会发给该服务商；第一次切换到某个服务商时会先问你。
- **本地引擎**：软件自带 llama.cpp（`ai-engine`，有独立显卡用显卡，没有用处理器），不需要另装 Ollama（Ollama 可在设置的“高级”里改用）。本机模型有两档：“Open Office 专精 4B”（主力，2.3 GB）和“Open Office 专精 8B”（旗舰，4.7 GB），按这台电脑推荐一个。**这两个模型现在不能在软件里下载**，要自己把 `OpenOffice-Qwen3-4B-Q4_K_M.gguf` 或 `OpenOffice-Qwen3-8B-Q4_K_M.gguf` 放进软件文件夹的 `models` 里，软件会自动识别；放在哪里供人下载还没定。
- **模型放在哪**：固定放在软件文件夹的 `models` 里；想换盘，在“本地 AI 设置 → 软件位置 → 迁移到其他位置…”把整个软件搬过去，快捷方式和卸载信息会跟着改，搬完自动重新打开。
- **常用活一键完成**：选中文字后润色、纠错、精简、扩写、改正式、翻译；没选中时总结全文、提取待办、全文校对、起草通知/纪要/总结/邮件/请假条/方案。结果先给你看，再选“替换原文 / 插到后面 / 插入文档 / 复制 / 重写”。
- **直接打字也行**：选中文字后说“详细一点”“改正式一些”“翻译成英文”等，按改写处理（会换成明确的指令和字数）；改写结果和原文一样时自动再试一次，还一样就如实说明。说“写一篇……”“帮我起草……”按起草处理。提问照常回答。
- **起草的排版**：起草完（快捷按钮“起草…”或说“写一份……”）会出一张“排版：<风格名>”卡片，按这个风格预览草稿开头，可以“插入文档”“换个风格”“重写”“复制”。软件带 14 套排版风格（稳重蓝、公文黑白、简约灰蓝、科技青、清新绿、活力橙、喜庆红、典雅紫、学术三线表、财税松绿、求职靛蓝、暖棕信笺、极简墨黑、学院酒红），每套是标题、小节、正文、强调色、表格样式的完整搭配，配色由程序生成并保证文字看得清。程序按“通用权重＋场景匹配（通知、会议、汇报、活动、节日、财务、教学、技术、求职、书信）＋少量随机”打分，筛出 5 套让模型挑一套；不常用的风格（如喜庆红）在合适的场景也会被选中。插入后这份文档记住这套风格，之后在这份文档里插入的内容也用它。风格包是 `app/assistant/style_packs.json`，读取时会校验。会学你的偏好：插入时选中的风格加分（换过一次再选中的加得多），被换掉的减分；同一种倾向至少 3 次、2 份文档才算数，时间久了会淡化，按场景分开学。在“AI 模型设置 → 排版风格档案”里能看到学到了什么，可以把某套风格设为“常用”或“不用”、暂停学习、清除记录；这些记录只在这台电脑上，只记风格和场景，不记文档内容。还不插图表和形状。
- **在表格里**：直接说“在 D 列算出 A 乘 B”“表头加粗加浅蓝底色”“把金额那一列设成两位小数”，助手先读表，再写内容或公式、设格式；写入前会把要写的内容排成表格给你看，点“执行”才改，能撤销。公式由表格自己算。
- **在演示文稿里**：说“在最后加一页，标题是…，要点：…”“把第 2 页标题改成…”，助手先读各页，再加一页（用“标题和内容”版式）或改标题、正文；同样先给你看，能撤销。
- **对话**：每次打开软件、每打开或新建另一份文档，都开一个新对话；`/新对话` 或“新对话”按钮手动开；`/历史` 或“历史”看以前的对话（标题、工作文件、时间），可以打开接着聊、重命名、删除。对话只存在这台电脑的配置文件夹里。
- **指令**：在输入框打 `/` 会弹出全部指令和说明，可以用方向键选、回车确认。
- **改表格**：点进表格（或说“第 2 张表格”，或提到某一列的列名）再说要求，例如“帮我检查一下这个表格，有错直接改”“表头加粗居中，加浅蓝底色”“已取消的整行标成浅灰色”“日期统一写成 2026-11-16 这种”“手机号统一成 11 位数字”。助手读出整张表，列出要改的每一处（哪一格、改成什么、为什么），可以一条条“改”，也可以“全部改正”，每一处都能撤销。算术（乘积、相加、加减）、日期写法、格式要求由程序自己算和读，不交给模型；模型算错的数不会被采用。小模型（1.7B）偶尔漏改或把错别字改错，4B 在测试里全对。
- **优化样式**：说“帮我优化一下样式”“排版好看点”，助手按常用样式列出建议（表头加粗居中加浅色底、数字列右对齐；标题居中加粗加大、编号小标题加粗、落款右对齐），一条条改或全部改正。助手要改文档前，确认卡片会写清楚改哪里、改成什么。
- **改段落和文字格式**：直接说“把标题加粗居中、字号改成二号”“把文中所有“截止日期”标红加粗”““一、”“二、”开头的小标题改成二级标题”“最后两段右对齐”“含有“负责人”的段落加粗”“全文字号改成小四”，助手马上列出要改的地方（这类要求由程序读懂，不用等模型），一条条改或“全部改正”，都能撤销。选中文字后说“加粗”“改成红色”就是给选中的文字设格式。
- **自动测试接口（开发用）**：`OpenOffice.exe --mcp-port 0 --mcp-test` 开一个只在本机、要令牌的 MCP 服务，助手的全部命令（读结构、读表格、改单元格、设格式、撤销、保存…）和测试工具（打开文档、像人一样打字和按按钮）都能调用；`python -I scripts/assistant_live.py <标签> --runtime <运行目录> [--model qwen3-4b] <场景.json>` 用它在真实编辑器里跑场景（总是用自己的设置文件和本机模型，不会用到你设好的云端模型；显卡被占满时可以用 `OPEN_OFFICE_AI_ENGINE` 指向只有 CPU 版的引擎目录）。默认不开。测试工具 `test.editor` 能替编辑器的插入图片、导出、打印、打开链接预先给出答案（不弹对话框、打印到 PDF 文件、不打开浏览器），也能用 `writingFeel` 开关写作手感（typing、toolbar、markdown、focus、typewriter、motion）；加 `--background-window` 时窗口放在屏幕外、不抢焦点，自动验证不会盖住正在用的屏幕。

## AI 助手（之前各版本的记录）

默认入口带有 AI 助手悬浮球：可以用 / 指令直接操作文档，也可以接上这台电脑里的 Ollama，用中文提问、让它帮忙写进文档。

- **悬浮球**：打开文档后，窗口里会浮着一颗玻璃球，回首页时隐藏。它可以在文档区域里拖到任意位置，但出不了窗口。工具栏的"助手"（Ctrl+Shift+A）可以开关它。
- **指令**：点球展开输入胶囊，输入以 / 开头的指令：`/插入 文字`、`/选中`、`/撤销`、`/重做`、`/状态`、`/保存`、`/新建`、`/命令`（英文别名也可以，如 `/undo`）。编辑器执行完并回报后，结果才会显示出来。
- **不以 / 开头的话**：交给这台电脑上的本地 AI（见下一节）；还没配好时，球会给出配置步骤，不会编造回答。
- **命令日志**：写在 profile 目录的 `assistant-commands.jsonl`，只记来源、命令名和结果，不记正文。
- **深色外观**：编辑器界面和文档页面会一起变暗（只改显示，不改文件）。

复查记录见 [r7 结果](evidence/host-candidate/assistant-ball-r7-session-result.json)，设计预览见 [docs/design](docs/design/assistant-ball-preview-contrast.png)。

### 办公助手：常用活一键完成（候选 `build/full-source-run-office-ai-r3`，2026-11-08，还不是默认入口）

> 2026-11-08 用户决定：Office 之后不再用 Ollama，改用软件自带的本地引擎（llama.cpp，正在另一处进行）。下面的办公功能与后端无关，接好内置引擎后照样使用；本节和下一节里关于 Ollama 的检测、下载和选模型的说明，届时会换成内置引擎的版本。

不用会写提示词。打开球，输入框上方会有一排按钮，跟着你在做的事变化：

- **选中了文字**：润色、纠错、精简、扩写、正式（改成书面语）、翻译（中英互译，自动判断方向）。结果先显示在球里，再由你选：
  - **替换原文**：保留原来的字体、加粗、段落格式；如果你在这期间改了选区，它会提醒，不会改错地方；
  - **插到后面**、**复制**、**重写**（再出一版）。
- **没选文字**：
  - **总结全文**：主旨加要点；**提取待办**：事项、负责人、截止时间的表格；
  - **全文校对**：逐条列出错别字、用错的词、标点和语病，只列文档里真找得到的。可以一条条点“改”，也可以“全部改正”；
  - **起草…**：通知、会议纪要、工作总结、邮件、请假条、活动方案。选一种，写几句要点，生成带标题和列表的初稿。没给的信息用【】标出让你填，不会编造；“插入文档”后标题是真正的标题样式，表格是真正的表格。
- **直接提问**：会自动带上文档内容和选中的文字，所以可以问“这份通知的时间地点是什么”“帮我把第二段改短一点”。要改文档时仍会先弹出确认。
- **更快**：打开球时就提前把模型装进内存，常用功能一次生成，不再“模型→工具→模型”来回两轮。
- 所有修改都能用撤销恢复；命令日志只记命令名和结果，不记正文。
- **慢了会说清楚原因**：选模型时先看显卡——模型能整个放进显卡才快，放不进去的大部分要靠处理器算，会慢几十倍（这台电脑上 gpt-oss:20b 每秒不到 1 个词）。所以会优先选放得进显卡的模型，推荐下载的模型也按显存挑（显存 7.5 GB 以上推荐 `qwen3:8b`，4.5 GB 以上推荐 `qwen3:4b`，没有独立显卡按内存推荐 `qwen3:4b` 或 `qwen3:1.7b`）。现在用的模型太慢时，状态里会标“较慢”，回答后会弹出一次说明，并给出“下载更合适的模型”的按钮。
- **等的时候能看到进度、能停**：“正在思考…”后面会显示已经等了几秒，超过 15 秒会说明原因；发送按钮会变成 ■，点一下就停。
- **下载失败说人话**：例如代理软件（Clash 的 Fake-IP / 虚拟网卡模式）把模型库地址解析成内网地址时，会直接说明原因和解决办法，而不是显示英文报错。

验证（2026-11-08）：
- CTest 三组共 84 项全过。用假的 Ollama 服务和假引擎走通了：选中润色 → 替换原文（带原文核对）、全文校对 → 只列文档里找得到的错 → 逐条改、起草通知 → 带格式插入、按显卡选模型、慢模型判断、停止、下载失败的解释。
- 新增的编辑器脚本（读全文、替换选区、带格式插入、查找替换）从宿主源码原样取出，在真实编辑器里逐条执行：替换选区保留了粗斜体，选区变了会拒绝，插入后标题是真正的“标题 2”、列表是真正的列表，每步一次撤销就恢复。
- 真实编辑器会话（r2，这台电脑）：选中一句话后球里的按钮变成润色等六个；状态标出“gpt-oss:20b · 较慢”（它放不进 12 GB 显卡）；“正在思考”计秒、发送键变 ■、点一下显示“已停止”和“重试”。
- **还没在真实编辑器里走完整的校对 / 润色 / 起草**：本机唯一能用的模型 gpt-oss:20b 每秒不到 1 个词，第一次会话里全文校对等了 6 分钟没结果（这正是加上面这些改进的原因）。推荐的 `qwen3:8b` 因为代理的 Fake-IP 模式没下载成功，等网络调整后再验证。

### 本地 AI（2026-11-07 起在默认入口）

悬浮球可以接上电脑里的 [Ollama](https://ollama.com)，直接用中文提问，也可以让它往文档里写字。安装包 `…-20261107-2-win64.exe` 已带有这个功能（上面的办公助手还没进安装包）。

- **第一次用**：点球，再点“本地 AI”，或者直接提问。助手会自己检测这台电脑，并给出下一步：
  - 没装 Ollama：给出“打开下载页”（Ollama 官网 Windows 下载页）和“重新检测”。
  - 装了但没运行：给出“启动 Ollama”和“重新检测”。
  - 没有可用模型：按内存推荐一个模型并写明大小（内存不到 7.5 GB 推荐 `qwen3:1.7b` 约 1.4 GB，不到 15 GB 推荐 `qwen3:4b` 约 2.5 GB，再大推荐 `qwen3:8b` 约 5.2 GB；标称 8 GB 的电脑落在第二档，16 GB 的落在第三档）。只有点了“下载”按钮才会下载，进度显示在球里。
  - 已就绪：直接回答。卡片上可以换用本机已有的其他模型，选择会记住。
- **自动选模型**：优先能操作文档的模型（Ollama 标明支持工具调用），再看中文能力和大小。模型文件超过内存 55% 的不选，嵌入模型不选。
- **只在本机**：只连本机回环地址，不走代理。Ollama 转发到云端的模型（如 `xxx:cloud`）不会被列出，也不会被使用。
- **改文档要你同意**：模型想插入文字、保存或新建文档时，球里会出现一张卡片，写明要做什么。点“执行”才会做，点“不要”就不做，模型也会被告知。读取选中文字、查看文档状态不需要确认。执行结果会告诉模型，由它用一句话说明。
- **命令日志**：模型提议并经你同意的命令，在日志里来源记为 `assistant`；仍然不记正文。
- **高级设置**：环境变量 `OPEN_OFFICE_OLLAMA_URL`（或 Ollama 自己的 `OLLAMA_HOST`）可指定端口，但只接受本机地址。

验证：
- CTest 三组共 75 项全过，其中用假的 Ollama 服务测试了检测、选模型、工具调用、拒绝执行、连不上和无模型。
- 真实编辑器会话（这台电脑，Ollama 0.40.15，自动选中 `gpt-oss:20b`）：提问 → 确认卡片 → 执行 → 保存，6 项检查全过，[结果](evidence/host-candidate/local-ai-session1-result.json)。
- 另用一个连不上的地址启动，确认显示“启动本地 AI 引擎”卡片、不编造回答（`evidence/full-source-gui/local-ai-session2`）。
- 没在没装 Ollama 的电脑上试过，也没实际点过“下载”按钮。

## 证据与复现

默认入口的新宿主（新建、另存为、同进程换文档）：

- [r2 复查结果](evidence/host-candidate/host-saveas-r2-recheck-result.json)：同一进程内依次新建并首次保存、另存为、打开另一份 DOCX、原路径保存、改动后新建并选“不保存”、编辑器内 Ctrl+S（先取消再保存）、无修改时保存、改动后关闭并选“不保存”。8 项文件与事件日志检查全部通过，退出码 0。截图：[中文提示](evidence/full-source-gui/host-saveas-r2-recheck/replace-prompt-chinese.jpg)。
- [上一版回归](evidence/host-candidate/host-saveas-session1-result.json)、[另存为截图](evidence/full-source-gui/host-saveas-session1/saveas-window.jpg)：同一流程，修正中文按钮与首页状态之前的宿主。
- 装配记录：`evidence/host-candidate/candidate-runtime-*.json`；复核命令 `python -I scripts/verify_host_saveas_session.py <标签> …`（会写新的结果文件，已存在时拒绝）。

源码重建 WASM（默认入口沿用）：

- [DOCX 端到端结果](evidence/wasm-source/candidate-docx-roundtrip-result.json)：两个独立进程均退出 0，中文段落保留，原 2×2 表格一致；[重开截图](evidence/full-source-gui/wasm-candidate-docx-reopen/reopen-window.jpg)。
- [保存文件语义检查](evidence/wasm-source/candidate-docx-saved-semantics.json)：可用 `python -B scripts/verify_full_source_docx_sample.py --after fixtures/results/wasm-candidate-docx-roundtrip.docx --marker "源码重建WASM编辑保存验证 2026-11-05"` 复核。
- 5 个 WASM 的准备、编译和与官方逐项比对的差分测试：`evidence/wasm-source/`，汇总见 [WASM 来源审计](docs/feasibility/full-source-wasm-provenance.md)。

原生核心源码版本（`build/full-source-run`，现为回退）：

- [DOCX 端到端结果](evidence/full-source-docx-roundtrip-result.json)：两个独立进程均退出 0，中文段落保留，原 2×2 表格一致。
- [保存文件语义检查](evidence/full-source-docx-saved-semantics.json)：可用 `python -B scripts/verify_full_source_docx_sample.py` 复核。
- [运行库来源检查](evidence/full-source-runtime-probe-pass1.json)：76 DLL 校验、21 目标实际加载；另有运行中宿主模块路径记录。
- [源码构建进展与边界](docs/feasibility/full-source-progress.md)、[装配说明](docs/feasibility/full-source-runtime-staging.md)。
- [源码适配补丁与重放步骤](evidence/full-source-patches-final/README.md)：8 个主工作树、37 个依赖仓库。
- [默认首页运行记录](evidence/full-source-gui/default-home/result.json)、[首页截图](evidence/full-source-gui/default-home/home.png)。截图是自有 QWidget 首页；真实 CEF 文档截图已在任务中观察。

编译自有程序并跑四组测试：

```powershell
.\scripts\build_full_source_host.cmd manual-rebuild-1
```

原生构建使用现有 MSVC 14.44 / Qt 6.11.1。源码与构建目录在 `build/full-source`，装配脚本拒绝使用旧预编译核心补齐缺项。既有运行目录不会被该脚本覆盖；重新装配的前置条件和来源记录见装配说明。

## 回退与工程位置

这几个运行目录要保留，不要覆盖：
- `build/full-source-run-agent-v7`：默认入口。
- `build/full-source-run-wasm-candidate`：装配新版本的底子，宿主只支持每个进程打开一份现有 DOCX。
- `build/full-source-run`：原生核心源码构建、WASM 使用官方 SDKJS 资产的版本，编译时也要用它的运行库。原记录在 [full-source-docx-roundtrip-result.json](evidence/full-source-docx-roundtrip-result.json)。

其他 `build/full-source-run-*` 是历次测试版本，用 `版本一览.cmd` 可以列出来。

### 源码在哪里

各模块的分工、依赖方向和“加一条命令要改哪里”见[模块结构](docs/architecture/模块结构.md)。

| 路径 | 用途 |
| --- | --- |
| `app/main.cpp`、`app/ui/` | 程序入口、主窗口（按功能分成 `main_window*.cpp`）、助手球、设置 |
| `app/core/` | 各模块共用：安全写文件、表格文件补齐、结束子进程 |
| `app/engine/` | 编辑器接口、插件加载、真实 CEF 视图和事件处理 |
| `app/engine/scripts/` | 在编辑器里执行的脚本，一条命令一个文件 |
| `app/assistant/` | AI 助手：命令目录、任务（`*_tasks.cpp`）、模型和对话 |
| `app/toolbox/`、`app/cli/` | 工具箱（PDF、模板）和命令行 `openoffice-cli.exe` |
| `tests/native/` | 四组测试 |
| `scripts/build_full_source_host.cmd` | 编译自有程序并跑四组测试 |
| `scripts/build_full_source_core.cmd` | 隔离原生模块构建入口 |
| `scripts/full_source_v8.py` | 固定 V8 工具、构建和功能验证 |
| `scripts/stage_full_source_runtime.py` | 逐文件来源、哈希和运行目录装配 |
| `scripts/prepare_wasm_module_source.py`、`scripts/build_wasm_module.py` | WASM 隔离源码准备与编译（Emscripten 3.1.48） |
| `scripts/test_wasm_fonts.py`、`scripts/test_wasm_engines.py` | WASM 重建版与官方版的差分测试 |
| `scripts/stage_wasm_candidate_runtime.py` | 装配 WASM 候选 `build/full-source-run-wasm-candidate`（上一个默认入口） |
| `scripts/stage_host_candidate_runtime.py` | 从 WASM 候选复制并只替换新宿主，装配宿主候选（当前默认入口 `build/full-source-run-agent-v7` 也由它装配） |
| `scripts/verify_host_saveas_session.py` | 只读核对新建/另存为回归留下的文件和事件日志 |
| `scripts/build_installer.py`、`installer/` | 用 Inno Setup 生成并测试安装程序（中文向导、按用户安装、附带 VC++ 运行库） |
| `scripts/package_portable_zip.py` | 生成便携 zip，并解压试启动 |
| `build/full-source-host`、`build/full-source-qt6` | 自有宿主及 Qt 包装层产物 |
| `upstream/DesktopEditors` | 保留的固定官方源码 |

## 许可证

本项目自己的代码按 [GNU AGPL v3.0](LICENSE) 发布。程序链接并分发 ONLYOFFICE 的组件，它们按 ONLYOFFICE 的许可证（AGPL v3.0 加 Ascensio System SIA 的附加条款）提供，原文见 [licenses/ONLYOFFICE-LICENSE.txt](licenses/ONLYOFFICE-LICENSE.txt)。按其附加条款：保留 ONLYOFFICE / Ascensio 的署名和许可证；修改版要标明修改日期并说明基于 ONLYOFFICE；界面里要能看到 ONLYOFFICE 是原始开发者，并能查到许可信息；不授予 ONLYOFFICE 商标的使用权。其他第三方组件见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。

新运行目录的 `OPEN_OFFICE_THIRD_PARTY_NOTICES.md` 与来源清单描述此次实际组成；本项目不是 ONLYOFFICE 官方发行版。需求及后续范围见 [TASK.md](TASK.md)。
