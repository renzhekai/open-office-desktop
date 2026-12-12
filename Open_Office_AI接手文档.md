# Open Office AI 接手文档（持续维护）

最后更新于 2026-12-12，Codex。第 99 条完成阶段 2 A2 首页懒加载、编辑器生命周期与两次真实试装，本轮未提交、未发布。
项目根目录：`D:\open office`  
初版：2026-11-03T04:53:07Z 由 Codex 生成，依据当时读取的项目文件和用户指令。此后由接手智能体持续维护，初版校验记录的适用范围见第 11 节。

## 维护规则（每个接手智能体都要遵守）

- 这是用户明确要求维护的唯一接手文件。每次更改后都要更新“0. 当前速览”、相关正文和“13. 变更日志”，写清已完成、未完成、这次改了什么、用户的新要求。
- 变更日志只追加，不删历史条目。结论变化时，改正文并在日志里写明原因。
- 附录 A 必须与 `requirements.md` 逐字节一致。改完运行 `python -I scripts/check_handoff_doc.py` 校验。
- 本文必须保持 LF 换行。在 Windows 上用 Python 改本文时，用 `write_bytes` 或 `open(..., newline="\n")`；`write_text` 会把整份改成 CRLF，校验会失败（2026-11-04 踩过一次）。
- 和用户交流全部用中文，包括摘要、问题和按钮。
- 每次更新都要同步到 git 和 GitHub（用户 2026-11-07 要求）：改完、测完、更新本文后，在项目根目录提交并推送到 GitHub 仓库 `open-office-desktop`。提交前确认 `.gitignore` 仍挡住 build/、dist/、upstream/、dependencies/ 和 evidence 里 5 MB 以上的文件；提交邮箱用仓库本地配置的 GitHub 隐私邮箱，不改全局 git 配置。
- **每次修改完都要出安装包并发布（用户 2026-11-09 要求）：** 用最新版本出安装包（`python -I scripts/build_installer.py --test`），同时把默认入口（`build_installer.py` 的 `SOURCE`）指向这个最新版本；推代码后用 `python -I scripts/publish_release.py <安装包> --notes <说明>` 发到 GitHub Releases（用 Git 已保存的凭据，只在调用时传给 `gh`），**每个版本都留在 GitHub**；发布成功后删除本机 `dist/` 里以前的安装包。测试版本目录、测试会话等用户没让删，不要删。
- **项目根目录还有一份 `交接文档.md`（用户全局规则，2026-11-09 起）：** 按固定八项（用户要求、项目要求、当前进度、已完成、正在进行、未完成/待办、接手要点和坑、更新日志）写的简明版。每轮结束前和本文一起更新；本文保留详细历史。

## 0. 当前速览

**2026-12-12，Codex，第 99 条。** 最新本机包为 `dist/OpenOffice-Setup-0.1.0-dev-20261212-2-win64.exe`，默认打包源为 `build/full-source-run-phase2-a2`。宿主和插件必须配套，实测见 `build/assistant-live/phase2-lazy/summary.json`。保留 r22、r23、WASM、A1 原目录和旧安装包。以下旧版本记录仅作历史参考。

**最终目标：** 用户自己的 Windows 开源办公软件。第一版不含 AI，功能接近 Microsoft Office，所有功能免费，文件兼容性高；第二阶段再加本地部署的 AI 助手和专用 MCP。底座已定为 ONLYOFFICE v10.0.0，保留其署名和标识。详见第 2 节和附录 A。

**本机安装包 r23（2026-12-05，只给用户自己装，没发布；第 91 条）：** `dist/OpenOffice-Setup-0.1.0-dev-20261205-win64.exe`，程序目录 `build/full-source-run-builtin-ai-r23` = r22 只换主程序为 feel-87-3（新版前端、42px 标题栏、动效、编辑器五项功能、两批写作手感）。默认入口（`build_installer.py` 的 `SOURCE`）仍是 r22，这一批做完、发布时再改。

**默认入口（2026-11-27 起）：** `build/full-source-run-builtin-ai-r22`（按用户规则“每次装最新版”，与安装包一致；第 71 条）。之前是 r19（2026-11-23，第 69 条）。之前是 r18（2026-11-21，第 66 条）。之前是 r17（2026-11-20，第 64 条）。同日更早是 r16（第 62 条）。同日更早是 r14（第 59 条）；r15 装配后发现草稿标题层级的问题，改好出了 r16，r15 没有发布。之前是 r12（2026-11-17，第 57 条）；r13 装配后发现问题，没有发布（第 59 条）。以后每次修改后都换成新的最新版本。之前是 r11、r10（2026-11-16，第 55、53 条）、r9（2026-11-09，第 51 条）。

**新版前端 HTML 视觉原型与 AI 合并接入说明（2026-12-03～04，独立目录，未改动任何老代码，第 73–77 条）：** `frontend-v2-prototype/`（直接双击 `index.html` 即可离线浏览，无需构建）。采用“42px 无边框一体化标题栏 + 编辑时自动收窄 52px 左侧轨 + AI 悬浮玻璃球⇄右侧停靠栏双形态 + 深浅色全适配分页设置中心”，落地 `requirements.md` 全部 10 条视觉打磨规范、Q 弹物理微交互与 AI 思考态动效、创作手感引擎及高跟手速度全链路调校，严守零假数据规范。另已在 `frontend-v2-prototype/AI合并接入说明.md` 写好供另一 AI 快速合并到 Qt 6 + ONLYOFFICE 桌面端的完整指南，明确要求**合并后彻底去除所有面向用户展示、演示与解释的文字和检验组件**并给出逐行清理表与零残留校验正则。

**最新进展（2026-12-12）：** 第 96 条：由 Antigravity 担任监督员、派发 `codex-cli`（第 1–2 批 `gpt-6.2-astra` / `high`，第 3 批用户换中转站后定为 `gpt-6.3-astra` / `high`）在第 94 条工作区基础上分三批完成并逐项真机验收——① **第一批（第 95 条写论文体验 A–F 全套修复）**：`format.paragraphs`/`format.selection` 新增 `font`、`firstLineIndentChars`、`lineHeight`、`spaceBefore`、`spaceAfter`（写入修改记录，保存 DOCX/导出 PDF 不丢且 1 步撤销），`documentClauseFormats` 认宋体/小四/首行缩进 2 字符/1.5 倍行距/全文正文；选中文字提格式不再误进 `ReworkSelection`，未支持项直接给菜单指引，失败提示区分云端/本机；`classifyRequest` 识别作业/论文长写作要求走起草，解析字数区间（不足九成自动补写 1 次，预览卡支持“再扩写”）、必填个人信息未给用 `【】` 留空、显式正文格式覆写风格包；补齐流式写作/插入字数进度、完整正文记录与 `modelHistory` 持久化。`batch1-paper-5` 编译 0 警告、CTest 145 项全过，本机 1.7B 实跑原日志作业要求产出 665 字 1 页论文（宋体 12pt + 480 twips 首行缩进 + `【】` 留空，`build/assistant-live/batch1-paper/final/`）。② **第二批（Logo 方案 A · 琉璃折角全端换标）**：用户否决 V1 浏览器圆环风后重绘 V2 三套纯办公架构 Logo 并定案方案 A；迁入 `app/resources/`（`openoffice.ico`、32/64/128/256 四档 PNG、`openoffice.rc`），新增 `app/ui/brand_icon.{h,cpp}`，替换 EXE 7 档原生图标、Qt 窗口与 `20×20` 顶栏图标及 `installer/OpenOffice.iss`。`batch2-logo-1` 编译 0 警告、CTest 146 项全过，EXE 7 档图层逐字节一致，浅深色真机截图过检（`build/assistant-live/batch2-logo/`）。③ **第三批（C 档 PPT 演示审美）**：`document_style.{h,cpp}` 为 14 套风格包映射演示视觉令牌（40/26/18pt 投影下限），升级 `slide.add` 完全向后兼容并支持 6 类版式（`cover`/`section`/`bullets`/`compare`/`metrics`/`ending`）、保存重开语义读回与 1 步撤销，补齐演示多版式轮换起草计划卡与指标过滤。`batch3-ppt-6` 编译 0 警告、CTest **3/3 套件 147 项全绿**（engine_contract 24、native_ui 63、assistant 60），开发产物 `build/full-source-run-dev/OpenOffice.batch3-ppt.exe`，真实 ONLYOFFICE 导出稳重蓝 6 页＋学院酒红 3 页总览图肉眼过检（`build/assistant-live/batch3-ppt/`）。留待处理：演示形状仍继承约 1px 主题底边（`SetShadow(null)` 未清主题 `effectRef`）、演示智能起草尚未跑真实本地模型端到端实测；第 94 与 96 条均未提交推送、`OpenOffice.exe` 未换、未出新安装包。 第 95 条：用户说助手写论文“有很多问题”，查了那次的日志。原因：作业要求以“一、题目角度…”开头，不是“写……”，没进“按要求起草”，落到普通对话，由模型直接调 `text_insert` 写进文档，所以没有预览卡、没套风格、不核对字数（要求 600–800 字，只插入 490 个字符）；“宋体小四、首行缩进2字符”程序和模型都没有对应的命令（段落格式只有加粗、斜体、字号、颜色、对齐、标题样式）；选中文字后说“帮我首行缩进2字符”，程序读不懂，按“选中 + 短句”交给模型改写文字，改不出缩进，重试后提示“小模型有时会照抄原文”“扩写成两倍长”，都不对。另外写入前约 2 分 46 秒界面不显示写了多少（正文在工具参数里），对话记录只存了“已插入 490 个字符”。修复方案 A–F 列在第 95 条，先修哪些等用户决定；代码没改。 第 94 条：按用户“做 A 档”做完 Antigravity 审美验收报告的 A 档。文档：深色表头不再被浅色竖线切开，浅色表头、隔行底色和合计行没有白缝，活力橙一类的主色不再压成棕色（5:1），标题“与下段同页”编辑器本来就有、没改；列表编号比正文小的根因是编辑器的 HTML 粘贴给段落标记设格式时不写修改记录，而桌面版保存和导出 PDF 是重放修改记录，所以保存/导出后编号退回 11 磅等线——在适配器的粘贴里补记新段落的段落标记（同一步撤销），14 套风格导出后编号和圆点都和正文同字号。电子表格：`cells.format` 加行高、垂直居中、单边框、字体、合并（会丢内容时拒绝），新命令 `sheet.printFit`（打印缩放到 N 页宽），“美化表格”默认方案按报告重写（行高 30/26/22/24、垂直居中、真三线表、合并总标题、1 页宽），14 个样表都是 1 页、没有 `####`。同一次打开里改完马上导出 PDF 时转换器不认 1 页宽（上游，编辑器里打印和重新打开后导出都对），没修，等用户决定。全量编译 stage3-7 0 警告、CTest 3 组全过；没提交，`OpenOffice.exe` 没换。第 93 条：按用户“推送”把第 87–92 条提交推送（`112f706`，根目录两张预览图没提交），没出安装包；按“查看最新文件夹改动”查到 Antigravity 新加了根目录 `审美验收与优化建议.md`（文档 8.5、表格 7.2、演示 0 分，6 处问题，A/B/C 三档建议，等用户定范围）和 `aesthetic-benchmarks/`（10 份标杆样例、规范卡、3 套 Logo 提案），都没进 git。第 92 条：按用户“是的”把 Gemini 第 2 轮的审美结论核对后写进程序——14 个风格包定稿（行距按字体单倍行距重定、活力橙和喜庆红分开、墨黑不再当默认），灰阶包标题改深色，文档里的表格分三线/浅色/深色表头、按内容定列宽、数字右对齐、合计行突出，公文三级标题用楷体；“美化表格”改成 11 步（认出总标题行和列名行，日期、百分比、千分位按列设，合计行突出）；`cells.fit` 改为只量表格范围内的行并多留 1 个字宽（14 个样表都回到 1 页、没有 `########`，每次适配一步撤销）。Gemini 让单元格设行距的一条前提不对（单元格本来就是单倍），没照搬。全量编译（stage3-3）0 警告、CTest 3 组全过；已提交推送（`112f706`），没出安装包。第 90 条：按用户“要”把 run-dev 的 `OpenOffice.exe` 换成 feel-87-3（旧的改名 `OpenOffice.before-feel-87-3.exe`）；按用户“开始让 gemini 辅助提高审美”“不是接入，而是用 gemini 的 neon xhigh 辅助”开始阶段 3：Gemini 只在开发时当审美顾问（程序运行时不调用），把它第 1 轮的 14 个风格包原样装进测试版、用程序真实路径渲染样稿和美化表格，连同实测数据交给它第 2 轮评审。第 89 条：用户问“为什么打开最新版没有”。查明用户实际打开的是 `build/full-source-run-dev/OpenOffice.feel-86.exe`（第 86 条的版本，只有第一批、只在文字文档里），那次打开的也不是文字文档，所以什么都没有；第二批只在 `OpenOffice.feel-87-3.exe` 里，同目录的 `OpenOffice.exe` 是 12-04 的旧版本，一点写作手感都没有。代码没改。第 88 条：按用户“验证完”把第 87 条没验证的场景补测完——长文档、大表格的性能和关掉动效时相当，表格单元格、缩放、冻结窗格、多选区、切深浅色、单元格里打字、放映、真实设置里的“减弱动态效果”都试过；顺手修好专注模式四个问题（亮带边缘露出相邻行、表格里整行都亮、被挤到下一页的段落和跨页段落中间的页脚页眉没变淡、竖排单元格亮带位置错）和退出放映时多放一次换页过渡；全量编译（feel-87-3）0 警告、CTest 3 组全过，由程序自己注入复验；已和第 87 条一起提交推送（`112f706`）。第 87 条：第二批“写作手感”已做进真实编辑器——文字文档里拖选时选区平滑跟随、专注模式（只突出光标所在段落）、打字机滚动（当前行停在窗口 42% 处），表格里选框弹簧滑到新单元格，演示文稿换页时淡入滑入；设置多了三个开关（专注、打字机默认关，表格/演示动效默认开），减弱动态效果时都不动；全量编译 0 警告、CTest 3 组全过，离屏真实编辑器里文字、表格、演示都验证过，表格选框停下后和编辑器原样逐像素一致（浅色、深色都是）；已提交推送（`112f706`），没出新版本。第 84、86 条已按用户“可以，继续做”提交推送（`6e832ff`）。第 86 条：第一批“写作手感”已做进真实的文字编辑器（出字浮现、删除淡出、光标滑动和柔和闪烁、选中文字后的小工具条和“问 AI”、段首“# ”“## ”“### ”“> ”变标题或引用），设置“常规与外观”里三个开关，减弱动态效果时不动；全量编译 0 警告、CTest 全过（界面 60、契约 24、助手 57），离屏真实编辑器里由程序自己注入后逐项验证过；已和第 84 条一起提交推送（`6e832ff`），没出新版本。第 85 条查明了原型的手感为什么一直没进程序。第 84 条：阶段 2 的编辑器五项功能（插入图片、打印、导出 PDF、演示全屏放映、打开链接）已做完，全量编译 0 警告、CTest 全过（界面 59、契约 23、助手 57），并在不弹到用户屏幕的离屏窗口里用真实编辑器逐项验证过（文字、表格、演示都试了）；已提交推送（`6e832ff`），没出新版本。之前：第 82 条（阶段 1 动效）已验收（全量编译 0 警告、CTest 全过、截图核对、加固两处），12-05 连同 hover 修复已提交推送（`483f157`），没有出新版本。首页“新建演示”卡片经常没有 hover 效果的问题已修好（用户 12-05 用诊断版复测说“应该已经修复了”）：诊断日志证实 Qt 偶尔把鼠标交给这张卡片却不发进入事件，“鼠标在卡片上移动也算”的兜底补上了 hover，这次又补上手形光标；临时诊断代码已删，全量编译 0 警告、CTest 全过。Qt 为什么跳过进入事件还没查明。第 83 条用 Gemini（xhigh）出了第一轮审美数据（14 个风格包、检查规则、表格美化改进、演示版式），还没写进程序。

**已经达到：** 上一个默认入口 `build/full-source-run-local-ai/OpenOffice.exe`（2026-11-07 用户第二次要求“设为默认入口”，第 13 节第 33 条）能启动，能打开、编辑、保存现有 DOCX，退出后能重开。它还能新建 DOCX、首次保存时选位置、另存为，在同一窗口换文档（第 26、27 条）。它带有 AI 助手悬浮球（第 29、30 条），并能接本机 Ollama 本地模型（第 32 条）。原生核心、V8、转换器、桌面核心以及编辑器的 5 个 WASM 引擎均已从源码编译（边界：PDF 加载器模板 JS 与两个原生桥 JS 取自官方生成文件；CEF、Qt 为第三方预编译）。已验收的 `build/full-source-run-assistant-ball-r7`（上一个默认入口，2026-11-07 的安装包装的是它）、`build/full-source-run-host-saveas-r2`（更早的默认入口，2026-11-06 的安装包和便携包装的是它）、`build/full-source-run-wasm-candidate`、`build/full-source-run` 与 `build/native-engine-run` 保留为回退。

**安装包（2026-11-27）：** `OpenOffice-Setup-0.1.0-dev-20261127-win64.exe`（663,925,904 字节，SHA256 `14c9820def440b2c67b8133e6fbef330c6475f9f7b5af93f0ca62e5f5ebb3387`），装的是 r22；**还没发布到 GitHub**：上传 4 次都被网络断开，GitHub 上最新的仍是 r19（第 72 条）。之前的：**安装包（2026-11-23）：** `OpenOffice-Setup-0.1.0-dev-20261123-win64.exe`（663,885,181 字节，SHA256 `325d834e92cebab0b3b72a115823ae78fe7a605b52b50db15da7b2a76af1e402`），装的是 r19；已发布在 GitHub Releases（`v0.1.0-dev-20261123`，第 70 条）。之前的：**安装包（2026-11-21）：** `OpenOffice-Setup-0.1.0-dev-20261121-win64.exe`（663,920,326 字节，SHA256 `e88bcfe81c600192307fb10ab8849acc2d41df84801f8a1599d7cc35d7d88321`），装的是 r18；已发布在 GitHub Releases（`v0.1.0-dev-20261121`，第 68 条）。之前的：**安装包（2026-11-20 第四版）：** `OpenOffice-Setup-0.1.0-dev-20261120-4-win64.exe`（627,250,592 字节，SHA256 `20c982f663b9b5b71c6eca062f981238596db5319bcc7f959e707969544f0556`），装的是 r17；已发布在 GitHub Releases（`v0.1.0-dev-20261120-4`，第 65 条）。之前的：**安装包（2026-11-20 第三版）：** `OpenOffice-Setup-0.1.0-dev-20261120-3-win64.exe`（627,228,347 字节，SHA256 `b45ad8af30a66e3b5e7e4bb86422723e8aa39c147e034d2f2373b965788c7eb5`），装的是 r16；已发布在 GitHub Releases（`v0.1.0-dev-20261120-3`，第 63 条）。之前的：**安装包（2026-11-20，还没发布到 GitHub：上传 6 次都被网络断开，见第 60、61 条；GitHub 上最新的仍是 2026-11-17 的 r12）：** `OpenOffice-Setup-0.1.0-dev-20261120-win64.exe`（627,140,366 字节，SHA256 `139b49ac5f4a68f4c6d146c789e6cf7d40fe38ea3fa30e342b6233644d46a0d9`），装的是 r14。之前的：**安装包（2026-11-17）：** `OpenOffice-Setup-0.1.0-dev-20261117-win64.exe`（627,172,291 字节，SHA256 `d9be5391c10aa810d614edddca42f03c9b59ae638d3b2411967e65eed1723e70`），装的是 r12。之前的：**安装包（2026-11-16 第二版）：** `OpenOffice-Setup-0.1.0-dev-20261116-2-win64.exe`（627,241,227 字节，SHA256 `cb4f6a0038b26144d0132dc1cc15161fbbef64e23aa47c7ae96d431e8d1eac20`），装的是 r11。同日第一版 `OpenOffice-Setup-0.1.0-dev-20261116-win64.exe`（627,409,948 字节，SHA256 `11380a9365c90775e3e8d17a310b33a7fcb11fb0a9b2ff752402c8afba695ca7`），装的是 r10，另带 `ai-engine\llama.cpp-LICENSES.txt`。上一个是 11-09 的 r9 安装包（仍在 Releases，本机已删）。
- 用 Inno Setup 6.7.4 生成：中文向导，按当前用户安装，附带 VC++ 运行库，带卸载；卸载会删除配置和模型，迁移过的安装也能删干净（第 47 条）。
- 本机静默安装、逐文件比对（21,091 个文件）、启动、卸载测试通过（r10 第 53 条，r9 第 51 条）。
- 以前的安装包（11-06 带便携包、11-07、11-07-2）已补传到 Releases，每个版本一个发布；本机 `dist/` 只留最新的。
- 都没有数字签名，也没在别的电脑上测过。

**代码仓库（2026-11-07 用户要求“把代码放入 git 和在 GitHub 建立仓库”）：** <https://github.com/renzhekai/open-office-desktop>（公开，AGPL-3.0，分支 `main`，远端名 `origin`）。项目根目录就是工作区。放代码、文档和 5 MB 以下的证据；安装包、运行目录、源码树和下载的工具都不进 git。提交邮箱是仓库本地配置的 GitHub 隐私邮箱。每次更新都要提交并推送（见“维护规则”，第 35、36 条）。

**AI 助手（2026-11-06～07，用户要求“尝试接入 AI 助手，先做接口”）：** `build/full-source-run-assistant-ball-r7`（宿主 `039299d6…`，构建 `free-ball-1`），现为回退。
- 第一版接口已完成：8 条带参数校验和来源标记的命令，编辑器命令由编辑器回报后才算完成；只记元数据的命令日志。没有接模型，也没有 MCP 服务。
- 交互形态是悬浮球：玻璃球图标、限制在窗口里的文档区域内任意摆放、只在文档页面显示；深色外观会让编辑器和文档页面一起变暗。
- 三组测试共 67 项通过；r7 真实编辑器复查 6 项全过（第 13 节第 29 条）。
- 2026-11-07 曾按用户要求设为默认入口（第 30 条），同日被本地 AI 版取代（第 33 条）。

**本地 AI（2026-11-07，用户要求“接入本地 Ollama，做好通用性适配，让小白也能快速使用”）：** `build/full-source-run-local-ai`（宿主 `3eb9a92a…`，构建 `local-ai-2`），**2026-11-07 起为默认入口**（第 33 条），已打进安装包 `…-20261107-2-win64.exe`（第 34 条）。
- 悬浮球接上本机 Ollama：自动检测、按状态给出“打开下载页 / 启动 Ollama / 下载推荐模型 / 重新检测”卡片；按内存自动选模型；流式回答。
- 模型把助手命令当工具调用；改文档、保存、新建都要用户点“执行”。只连本机回环地址，云端模型不列出。
- CTest 共 75 项通过；真实编辑器里用本机 `gpt-oss:20b` 完成“提问 → 确认 → 插入 → 保存”，6 项检查全过；连不上时显示启动卡片。见第 32 条。

**办公助手（2026-11-08，用户说“AI 的功能还是很拉，无法满足实际办公需求，要结合实际、从用户角度做”）：** 最新候选 `build/full-source-run-office-ai-r3`（宿主 `76ab8d1a…`，构建 `office-ai-5`），**还不是默认入口，也不在安装包里**。
- 常用活一键完成，不用写提示词：选中文字后润色、纠错、精简、扩写、改正式、翻译；没选文字时总结全文、提取待办、全文校对；起草通知、会议纪要、工作总结、邮件、请假条、活动方案。结果先给人看，再选“替换原文 / 插到后面 / 插入文档 / 复制 / 重写”。
- 编辑器新命令：读全文、替换选区（保留格式、核对原文）、带格式插入（Markdown 转成真正的标题、列表、表格）、查找替换。直接提问时自动带上文档内容和选区。
- 快慢：按显卡显存选模型和推荐下载；太慢时标“较慢”并说明原因、给下载按钮；“正在思考”计秒；发送键变 ■ 可停止；下载失败用中文说明（例如代理 Fake-IP）。
- CTest 共 84 项通过；编辑器脚本在真实编辑器里逐条验证过；真实会话验证了按钮随选区变化、“较慢”标记、计秒和停止。**完整的校对 / 润色 / 起草还没在真实编辑器里走完**：本机只有很慢的 gpt-oss:20b，推荐的 qwen3:8b 因代理 Fake-IP 没下载成功，用户说稍后自己调整网络。见第 37、38 条。

**内置 AI 引擎（2026-11-08，用户决定 Office 不再用 Ollama，改用软件自带的 llama.cpp；Ollama 只作可选）：** 代码已完成并通过测试，**还没有设为默认入口，也没进安装包**。详见第 13 节第 39 条。
- **模型位置（2026-11-09 用户决定，第 47 条）：** 模型固定下载到软件文件夹里的 `models`，设置页不能再单独改；要换盘就在“本地 AI 设置 → 软件位置 → 迁移到其他位置…”把整个软件（程序、编辑器配置、模型）一起搬走，搬完自动重新打开，快捷方式和卸载信息跟着改。开发版本由 `OPEN_OFFICE_MODEL_DIR` 指到 `dependencies/local-models/download`（`打开最新版.cmd` 等启动文件会自动设）。
- **对话（2026-11-09 用户要求，第 48 条）：** 每次启动软件、每打开或新建另一份文档，都自动开一个新对话；`/新对话` 或悬浮球里的“新对话”手动开；`/历史` 或“历史”列出以前的对话（标题、工作文件、时间、条数），可以打开（AI 接着记得）、重命名、删除（点两次）、删除其他所有。对话存在程序配置文件夹的 `conversations`，只在本机。输入 `/` 时在输入框上方弹出指令列表，可筛选、↑↓ 选、回车或 Tab 确认。
- **打字提要求（2026-11-09 用户反馈，第 49 条）：** 选中文字后打“详细点”“改正式一些”“翻译成英文”这类修改要求，由程序判定为“按要求改写”，先给结果再选“替换原文/插到后面/复制/重写”；“写一篇…”“帮我起草…”按“按要求起草”先给全文再“插入文档”；提问和其他话照旧对话。模型插入没标格式的 Markdown 时自动按格式插入；插入后的回答不再重复整篇。
- **改写没改动（2026-11-09 用户反馈，第 50 条）：** “详细一点”这类说法会换成对应快捷操作的明确指令（含具体字数），短要求不再把原话塞进提示；结果和原文一样时自动再改一次，两次都一样就如实说明并给“重试”。
- 本机安装包 r23（第 91 条，没发布）：`build/full-source-run-builtin-ai-r23`，r22 换上 feel-87-3 主程序（`35fda012…`），装出来是新版前端。
- 最新版本：`build/full-source-run-builtin-ai-r22`（构建 `live-41`，CTest 129 项全过；2026-11-27 装配并补了主题和中文语言包，第 71 条），在 r19 基础上：助手在表格里能排序、筛选、删除重复的行、插图表、新建工作表和改名、改别的工作表；公式写之前先检查，写错了一格也不写。
- 上一个：`build/full-source-run-builtin-ai-r19`（构建 `live-38`，CTest 129 项全过；2026-11-23 装配并补了主题和中文语言包，第 69 条），在 r18 基础上：助手能直接改表格（读表、写内容和公式、设格式）和演示文稿（读幻灯片、加一页、改标题和正文），改之前先给人看。
- 上一个：`build/full-source-run-builtin-ai-r18`（构建 `live-35`，CTest 128 项全过；2026-11-21 装配，并补了演示主题和中文语言包，第 66 条），在 r17 基础上：表格（XLSX）和演示文稿（PPTX）能新建、打开、编辑、保存、另存为；在表格和演示文稿里助手能回答和起草（复制），还不能直接改。
- 上一个：`build/full-source-run-builtin-ai-r17`（构建 `live-30`，CTest 127 项全过；2026-11-20 装配，第 64 条），在 r16 基础上加了排版风格档案（学用户的排版偏好，可查看、设常用/不用、暂停、清除）。
- 上一个：`build/full-source-run-builtin-ai-r16`（构建 `live-27`，CTest 125 项全过；2026-11-20 装配，第 62 条），在 r14 基础上加了起草的排版风格（风格包＋权重＋模型挑选）。
- 没有发布：`build/full-source-run-builtin-ai-r15`（构建 `live-26`），复查时发现 1.7B 把标题写成“##”后整篇层级下降，改好出了 r16。
- 上一个：`build/full-source-run-builtin-ai-r14`（构建 `live-23`，CTest 122 项全过；2026-11-20 装配，第 59 条），在 r12 基础上：修 DeepSeek 的 400（工具调用没回复）；做表格整理成规整的整页表格、插入后读回核对；模型写成 HTML 的表格也变成真表格；用户说了列名而模型漏了表头时补上；表头前的“| - | |”这种空行丢掉；只要求改文字时不跟着改格式；文档里已有表格时“在文末加一个表格”是新建；“文末”插到文档最后；确认卡片里预览表格；模型列表改成悬浮球风格。
- 没有发布：`build/full-source-run-builtin-ai-r13`（构建 `live-17`，2026-11-17 装配）。装配后才发现那次实测用的是用户的 DeepSeek 而不是本机模型；换回本机 1.7B 实测，发现模型把表格写成 HTML 会原样插进文档，于是改好出了 r14。r13 的安装包（`OpenOffice-Setup-0.1.0-dev-20261117-2-win64.exe`）没有发布，r14 发布后在本机删掉（第 60 条）。
- 上一个：`build/full-source-run-builtin-ai-r12`（构建 `live-16`，CTest 122 项全过；2026-11-17 装配，第 57 条），在 r11 基础上：推荐 4B、云端模型（API Key＋Base URL）、助手里的模型列表、“优化样式”给默认计划、模型提出的坏命令先拦下、确认卡片写清改什么。
- 上一个：`build/full-source-run-builtin-ai-r11`（构建 `live-14`，CTest 113 项全过；2026-11-16 装配，第 55 条），在 r10 基础上加了下面“AI 助手改段落和文字格式”，并修了字号只有一半的问题。
- 上一个：`build/full-source-run-builtin-ai-r10`（构建 `live-13`，CTest 112 项全过；2026-11-16 装配，第 53 条），在 r9 基础上加了下面“AI 助手改表格”。
- 上一个：`build/full-source-run-builtin-ai-r9`（构建 `rework-7`，CTest 103 项全过；2026-11-09 装配，第 50 条），在 r8 基础上加了上面的修正。
- 上一个候选：`build/full-source-run-builtin-ai-r8`（构建 `route-4`，CTest 101 项全过；2026-11-09 装配，第 49 条），在 r7 基础上加了打字要求分流。
- 上一个候选：`build/full-source-run-builtin-ai-r7`（构建 `conv-4`，CTest 98 项全过；2026-11-09 装配，第 48 条），在 r6 基础上加了对话和 `/` 列表。
- 上一个候选：`build/full-source-run-builtin-ai-r6`（构建 `relocate-2`，CTest 95 项全过；2026-11-09 装配，第 47 条），在 r5 基础上加了上面的模型位置和迁移。
- 上一个候选：`build/full-source-run-builtin-ai-r5`（构建 `builtin-ai-6`，CTest 92 项全过，带 `ai-engine/vulkan` 和 `ai-engine/cpu`；2026-11-09 装配，第 45 条）。比 r4 多修了“改写结果行尾多两个空格”。`-builtin-ai-r4`（宿主 `05919c83…`，构建 `builtin-ai-5`，第 44 条）修了悬浮球快捷按钮被压扁（用户截图发现），没在真实编辑器里测过。`-builtin-ai-r3`（宿主 `7f5cbb10…`，构建 `builtin-ai-4`，第 43 条）含第 39 条最后修的“校对字段顺序”，但有按钮被压扁的问题。旧候选 `-builtin-ai`、`-builtin-ai-r2`、`-r3` 原样保留。
- 引擎：`dependencies/llama.cpp-b12202`（官方 Vulkan 版和 CPU 版，已核对 SHA256）。测试模型：`dependencies/local-models/download/Qwen3-1.7B-Q8_0.gguf`（1.83 GB，用户自己下载；侧边会话已与魔搭公布的 SHA256 核对一致，见第 40 条）。4B、8B 没下载（4B 下载时连接被重置）。
- 本机实测（RTX 5070 Ti Laptop 12 GB）：1.7B 模型 1.6–4.6 秒就绪，每秒约 170–185 个词；gpt-oss:20b 走 Ollama 时每秒不到 1 个词。显存空闲时，校对、润色、正式、总结每项连引擎启动 6–8 秒、每秒约 155 词（第 43 条）。
- **已知质量问题：** 1.7B 输出不稳定；显存空闲那次润色漏掉了“带好笔记本、认真听讲”一句和落款“行政部”（上一次没漏），改正式时加了原文没有的“笔和”“负责人”。值得做程序检查：结果比原文少了句子或改了实词时提醒用户（第 41、43 条）。

**AI 助手改表格（2026-11-09 用户要求，2026-11-16 完成，第 53 条）：** r10。
- 命令：读文档结构（段落 P1…、表格 T1…、光标在哪）、读表格（每格文字、加粗、对齐、底色）、改单元格、设单元格/段落/文字格式、选中；都能撤销。
- 用法：点进表格（或说“第 2 张表格”、或提到某列的列名）再说要求，例如“帮我检查一下这个表格，有错直接改”“表头加粗居中加浅蓝底色”“已取消的整行标浅灰”“日期统一写成 2026-11-16 这种”。程序读出整张表，模型列修改计划，程序核对后逐条列出，“改”一条或“全部改正”，每条都能撤销。
- 程序自己做：算术（乘积、相加、加减）、日期写法、模型开了头的一列整理、格式要求（位置×格式）、“检查”时再按列名校对一遍错别字；模型算错的数、自相矛盾的计划项会被丢掉。
- 本机 MCP 服务和测试工具：`OpenOffice.exe --mcp-port 0 [--mcp-test]`（默认不开，只听 127.0.0.1，要令牌），`scripts/assistant_live.py` 用它在真实编辑器里自动实测。
- 实测（真实编辑器、内置引擎、显卡空闲）：4B 调试 11/11、留出 8/8；1.7B 调试 8–10/11、留出 7/8，没过的都是小模型漏做或错字改错。每个要求 3–25 秒。

**AI 助手改段落和文字格式（2026-11-16，用户说“继续”，第 55 条）：** r11。
- 说“把标题加粗居中、字号改成二号”“把文中所有“截止日期”标红加粗”““一、”“二、”开头的小标题改成二级标题”“最后两段右对齐”“含有“负责人”的段落加粗”“全文字号改成小四”，程序自己读懂位置和格式，马上列出要改的地方（不用等模型），“全部改正”或一条条改，都能撤销。
- 选中文字后说“加粗”“改成红色”就是给选中的文字设格式（以前会被当成“按要求改写”）。
- 程序读不懂的格式要求才交给模型对话（旧方式，1.7B 在 7 个段落场景里只对 1 个）。
- 实测（1.7B）：调试 7/7、留出 7/7；表格两组复查 10/11、7/8（还是那两处错别字）。

**模型：本机、云端、Ollama 随时切换（2026-11-16～17，用户要求，第 57 条）：** r12。
- 推荐模型改为 4B（显卡 ≥3.5 GB 且内存 ≥6 GB，或内存 ≥7.5 GB；更小的电脑仍推荐 1.7B）。设置页标“推荐”。用户自己机器上的选择（1.7B）没有替他改。
- 助手输入框上方“新对话”左边是模型按钮（显示当前模型名），点开是分组列表：本机模型（已下载的）、云端模型（每个服务商的模型）、打开 Ollama 选项时还有 Ollama 模型；最后是“管理模型…”。
- 云端模型：设置页“云端模型（API Key）”里添加：名称、接口地址（Base URL，要 https；本机服务可用 http://127.0.0.1）、API Key、模型名称（可点“获取模型列表”）。任何兼容 OpenAI `/chat/completions` 的服务都行（DeepSeek、通义千问、Kimi、OpenAI…）。API Key 用 Windows 数据保护（DPAPI）加密保存，设置里看不到明文。第一次切到某个服务商时，助手先说明“提问、选中的文字和相关文档内容会发给它”，点“切换”才换。
- Ollama 选项的意思变了：从“改用 Ollama”变成“在模型列表里显示 Ollama 的模型”。
- 用户截图的问题（“优化样式”→ 设置单元格格式 → 命令参数无效）：模型提出的命令先检查参数，坏的直接退回给模型改，不再让人点“执行”；确认卡片写清楚改哪里、改成什么；“优化样式/美化/排版好看点”这类笼统要求由程序给一套默认样式（表头加粗居中加浅色底、数字列右对齐、序号居中；标题居中加粗加大、编号小标题加粗、落款右对齐），一条条列出，不用模型。
- 改格式、默认样式这些程序自己能做的，现在不下载模型也能用（先读文档，需要模型时才等模型）。

**找版本（2026-11-08，用户说 build 里版本太多、找不到最新版）：** 项目根目录的 `打开最新版.cmd`（最近构建的版本，可能是还没验证完的候选）、`打开稳定版.cmd`（默认入口，即 `scripts/build_installer.py` 里 `SOURCE` 指的目录）、`版本一览.cmd`（列出全部可运行版本，新的在上，标出“最新”和“稳定版·默认入口”）。见第 40 条。

**正在做（2026-11-09）：** `local_ai_smoke` 复查（第 41、43 条）、r3/r4/r5 装配和两处修复（第 43–46 条）、模型位置固定加迁移功能（第 47 条）已完成；r3 会话 `builtin-ai-session3` 的结果见第 45 条。r6 已装好（第 47 条），用户在 r6 窗口（会话 `builtin-ai-session4`，进程 35872）里试用时提出了对话方面的新要求（第 48 条），r7 已装好。接着用 r7 开会话 `builtin-ai-session4`（顺便请用户试一次迁移）：样本 `fixtures/results/office-ai-sample-6.docx`，用 r6 自带的 `ai-engine`，只设 `OPEN_OFFICE_MODEL_DIR`；本会话没有屏幕控制工具，由用户手动操作（全文校对 → 全部改正 → 选第三段润色 → 替换原文 → `/保存` → 关窗），之后用 `scripts/verify_office_ai_session.py builtin-ai-session4 --document fixtures/results/office-ai-sample-6.docx` 核对。开会话前先查显存（`nvidia-smi`）：用户另一个项目 `D:\claude视频` 会跑 Qwen3-TTS，占约 9 GB 显存，那时内置引擎只能用处理器。更早的记录：2026-11-06 已完成新建、另存为、同进程换文档：
- 宿主 `54b84083…` 通过两组 CTest（契约 21 项、界面 24 项）和 r2 真实编辑器复查（8 项全过）。
- 已设为默认入口，README 已改。

5 个 WASM 的状态（2026-11-05 已完成，默认入口在用）：

| WASM | 当前状态 |
| --- | --- |
| fonts | 已重建；WASM 与 asm.js 两版与官方差分测试全部一致，已在候选运行目录的真实编辑器里通过 DOCX 回归 |
| zlib | 已重建并修复（`out/zlib/pass8`）：补 `BUILDING_WASM_MODULE` 后不再触发空指针；zip 与图像结果与官方一致，WMF→SVG 与重建 fonts 逐字节相同（与官方 2022 版的差异来自源码演进） |
| spell | 已重建并通过（`out/spell/pass2`）：pass1 的崩溃是栈溢出（3.1.27 起默认栈 64KB），按 Emscripten 日志加 `-sSTACK_SIZE=5MB` 后，5 种语言拼写与建议词两版都与官方一致 |
| hash | 已重建并通过：两版与官方一致，摘要与 hashlib、密码哈希与 Python 独立实现一致（`hash-functional-pass1.json`） |
| drawingfile | 已重建并通过（`out/drawingfile/pass6`，`drawingfile-functional-pass2.json`）：46 个导出签名一致，两份自建 PDF 的渲染、文字、链接、目录、表单与外观、拆分/另存为、存储接口两版都与官方一致。边界：加载器 JS 模板取自官方生成文件（无公开源码），`drawingfile_native.js` 沿用官方 |

**下一步（待用户确定方向）：**
0. AI 助手（内置引擎，见第 39 条“接手先做”）：`local_ai_smoke` 复查和 r3–r6 装配已完成（第 41、43–47 条）；在真实编辑器里走完整流程（含迁移）并用 `scripts/verify_office_ai_session.py` 核对（进行中，见“正在做”）；补上 llama.cpp 的 MIT 许可证原文；之后问用户是否设为默认入口、重新生成安装包。再往后：把命令清单接成真正的 MCP 服务。
1. 在一台干净的 Windows 电脑（或虚拟机）上试装安装包；考虑代码签名。
2. XLSX/PPTX/PDF 的界面流程与回归：打开、新建（目前只开放新建文字文档）、保存、另存为。
3. 导出为其他格式：PDF 已能导出（窗口菜单“导出为 PDF…”和编辑器自己的“下载为/打印为 PDF”，第 84 条）；编辑器“下载为”里的 ODT、RTF、TXT、ODS、CSV、ODP 走同一条路，只做了代码没逐个实测。
4. 复杂文档兼容性与回归样本集；在默认入口上补测 PDF、拼写、图元在界面中的路径。
5. 许可证与源码交付清单（安装包已有，尚未正式发布）。

**不要做：**
- 不覆盖默认入口 `build/full-source-run-local-ai`，以及回退 `build/full-source-run-assistant-ball-r7`、`build/full-source-run-host-saveas-r2`、`build/full-source-run-wasm-candidate`、`build/full-source-run`、`build/native-engine-run`。样本 `fixtures/results/local-ai-*.docx`、`fixtures/results/office-ai-sample*.docx` 是证据，也不要覆盖。办公助手候选 `build/full-source-run-office-ai`、`-r2`、`-r3` 原样保留。
- 测试里不要点“下载 Ollama”“下载模型”这类按钮，除非用户批准。
- 不覆盖 `requirements.md`、`upstream`、官方 SDKJS。
- `build/full-source-run-host-saveas` 和 `fixtures/results/host-saveas-*.docx` 是回归证据，也不要覆盖。
- 不运行历史 before.py、openssl.py。
- 未经用户批准不下载新工具。

## 1. 接手时先掌握的结论

这是用户自己的 Windows 开源办公程序，底座已经选定 ONLYOFFICE v10.0.0。当前入口为 **C++17 / Qt 6 Widgets 自有宿主，嵌入真实 ONLYOFFICE 原生编辑视图**，不是启动外部官方成品，也不是用普通文本框模拟编辑器。编辑区使用 CEF 和 SDKJS 等网页技术，不改变“Windows 桌面程序、不做网页版产品”的目标。

**已完成并有证据：**Windows 原生核心、13 个格式静态库、V8、转换器、桌面核心、Qt 包装层和自有入口的源码构建；已有 DOCX 在真实界面中打开、中文编辑、原路径保存、退出，再以新进程和全新 profile 重开验证。

**尚未完成：**全部第一方引擎资产源码重建。5 个 WASM、10 个相邻生成 JS/asm.js 和 `spell.js.mem` 仍来自固定 SDKJS 上游预生成资产，其中包含 ONLYOFFICE 第一方实现；不能全部归为第三方库。CEF、Qt 是明确保留的第三方预编译依赖。这个最小 DOCX 里程碑也不等于已经完成接近 Microsoft Office 的完整产品。

**当前任务状态（2026-11-03 更新）：** 字体 WASM 已从源码重建并通过差分测试，其余 4 个正在按同样方法进行，进度见第 0 节和第 6 节。现有两个已验收运行目录没有改动。初版写于 04:53Z，当时没有启动编译、应用或回归测试。

## 2. 用户要求、阶段边界与建议

需求的权威原文是根目录 `requirements.md`。附录 A 直接嵌入本次读取的原始字节，保留原有【要求】【建议】及待决定标注。以下只是便于接手的摘要，不能取代附录或把建议升级为用户决定。

### 2.1 第一阶段 Office 要求

- 做自己的 Windows 桌面办公软件，第一版不含 AI；“完整”目标接近 Microsoft Office。具体功能差距和优先级尚需形成可核对清单。
- 开源、所有功能免费、文件兼容性高；包含文字、表格、演示及用户关注的图片/PDF 转换等能力。免费是产品目标，不能把未验证能力、收费 SDK 或外部服务当作已实现的免费功能。
- 不做微软 Office 插件；采用已经确定的 ONLYOFFICE 开源底座，保留来源标识、署名和法律文本。未通过关键门槛时先诊断此底座，不擅自切换 LibreOffice、Univer 或收费 SDK。
- 保留 Office 操作习惯：输入和光标响应、快捷键、选择和拖拽、功能区与菜单、撤销/格式刷/自动填充等细节。
- 视觉效果参考需求原文十条规范：明度分层、聚焦双环、深色字重、流式渐入、图标对齐、等宽数字、折叠动画、文本换行、弹簧动效、复制反馈。实现方式不限；经典 Office 手感加现代无边框外观是文档记录的可调整方向。
- 用户依赖 AI 编写代码，不能要求其自行手改来替代交付。原文写 Claude Code；后续用户已明确由当前 Codex 继续实际工程，保留原文而不擅改这段历史。
- 用户后来明确最低可运行验收是“启动、编辑文件、保存”，随后要求完成整个引擎源码编译。不能把下载源码、空壳窗口、接口存在或派发任务算作完成。

### 2.2 为 AI 预留接口，但不提前实现 AI

预留接口是明确要求；需求 4.1 的具体方案清单标为建议：统一命令通道、调用来源及前后值、撤销、稳定元素 ID/语义角色、主题令牌、排版度量、无界面渲染、本地样式日志。这些要逐项验证底座能力。

现有 `OfficeEngine` 是打开/保存/创建/关闭的异步宿主边界，**并不是所有文档编辑操作的统一命令总线**。不得把它描述为已完成 AI 接口、稳定元素模型、完整事务或来源追踪。缺少来源的事件应标 unknown，不能猜为人工操作。

### 2.3 第二阶段 AI 要求（大部分尚未实现）

2026-11-07 起已有本地 Ollama 对话和命令调用的候选版本（第 13 节第 32 条）；下列 MCP 服务、风格学习、记忆、多智能体仍未实现。

- 本地部署、低部署成本和资源占用，尽量让小模型也能完成任务。
- AI 通过专用 MCP 输出指令操作自己的编辑器，而不只是直接生成文件。
- 避免所有文档套同一模板；按文档主题参考用户常用颜色、字体、图表和形状，考虑带权重的候选方案及必要探索。
- 加入记忆、多智能体协同；后台分析 AI 修改后的人工修订、反复修改位置和稳定结果，学习用户风格。
- MCP 仅对外还是内置助手也走同一层，仍待决定。
- 学习信号表、稳定判定、至少 3 处/2 份文档或会话等阈值、衰减、团队/品牌优先级、临时记录升级规则都是建议或待调内容，不是已经实现或最终批准的契约。
- 文档建议只在本地记录样式而非正文，风格档案可查看、编辑、删除和暂停；建议由代码完成统计和检查，小模型做有限选择，先验证单智能体流水线再扩展多角色。这些不应在第一阶段悄悄落地。

### 2.4 用户在对话中的明确指令（按时间追加）

| 时间 | 指令 | 落实方式 |
| --- | --- | --- |
| 2026-11-01 前后 | 最低验收是自己的 Windows 程序能启动、编辑文件、保存；之后要求完成整个引擎源码编译 | 第 5 节证据 |
| 历史会话 | 禁止格式化；不得删除用户文件或清理失败目录；保护需求原文和已验收运行目录 | 第 7 节 |
| 历史会话 | 新工具、下载、协议、管理员安装需逐项批准，已有批准不能扩大解释 | 第 7 节 |
| 2026-11-03 | 回复全部用中文 | 包括摘要、问题和按钮 |
| 2026-11-03 | 按接手文档继续做 | 执行第 8.1 节 |
| 2026-11-03 | 批准下载：只下载固定版本 Emscripten 3.1.48 的 `wasm-binaries.zip`，按官方 SHA256 校验后解压到项目目录；复用已批准的 Python 3.11.8 和现有 Node 24，不装 Java，不改系统 PATH；先编译并测试字体 WASM | 已执行，见变更日志 |
| 2026-11-03 | 继续其余模块（zlib、spell、hash，再 drawingfile），全部通过后再统一装配候选运行目录 | 进行中 |
| 2026-11-03 | 维护一个 AI 接手文件，写进已完成、未完成、每次更改、用户要求和最终目标 | 本文即该文件，见“维护规则” |
| 2026-11-04 | 修复后装配（zlib 补 `BUILDING_WASM_MODULE`，再装配候选目录并做 DOCX 回归） | 第 13 节第 22–24 条 |
| 2026-11-05 | 把 WASM 候选目录设为默认入口 | 第 13 节第 25 条 |
| 2026-11-06 | 新建与另存为：做新建、另存为和同进程换文档，并做真实编辑器回归 | 第 13 节第 26 条 |
| 2026-11-06 | 第一次屏幕控制被拒后，用户选择“允许我控制屏幕”做回归；之后对第二版候选的再次申请被拒，没有再申请 | 屏幕授权只按次申请，不扩大解释 |
| 2026-11-06 | 复查后设为默认（r2 先做真实编辑器复查，通过后设为默认入口） | 第 13 节第 27 条；复查时用户批准了屏幕控制 |
| 2026-11-06 | 尝试接入 AI 助手，先做接口，做一个高级的艺术图案；随后选定：艺术图案指助手界面的视觉设计，先不接模型 | 第 13 节第 29 条；这是用户新指令，覆盖“第一版不含 AI”的历史安排，但仍未接任何模型 |
| 2026-11-06 | 样式和动效模仿苹果；后来澄清：只借鉴苹果的细节和设计，不模仿美术；要像苹果一样高级 | 悬浮球、连续曲率、模糊阴影、弹簧动效；图案为原创 |
| 2026-11-06 | AI 助手是一个球，不是侧边面板；历史对话要有背景；阴影不要僵硬，背景用连续曲率 | 第 29 条 |
| 2026-11-07 | 助手与背景的对比再强一点；暗色模式下文档页面太刺眼 | 第 29 条 |
| 2026-11-07 | 助手可以随意摆放、随文档页面显示；它被软件窗口限制住、不能移到窗口外，这是要求（中途一度被误解为缺陷） | 第 29 条：限制在窗口内的文档区域 |
| 2026-11-07 | 把 r7 设为默认入口 | 第 30 条 |
| 2026-11-06 | 问怎么打开软件、在哪找安装包；同意打成 zip 便携包；随后明确“要的是已经编译过的软件安装包” | 第 13 节第 28 条 |
| 2026-11-06 | 批准下载 Inno Setup 做安装程序：只从官网所链 GitHub 发布下载 6.x，校验签名后以便携方式装到项目目录，不要管理员权限、不改系统设置；把本机 VS 的 VC++ 运行库打进去 | 已执行 6.7.4（未用官网同时推荐的 7.x），见第 28 条 |
| 2026-11-07 | 做完后先尝试接入本地 Ollama；软件不是为这台电脑定制的，要做好通用性适配，让什么也不会的小白也能快速使用本地 AI 和这款软件 | 先用 r7 重新生成安装包（第 31 条），再做本地 AI 候选（第 32 条）；模型下载只在用户点按钮后进行，测试中没点 |
| 2026-11-07 | 把本地 AI 候选设为默认入口 | 第 33 条 |
| 2026-11-07 | 用新默认入口重新生成安装包 | 第 34 条：`…-20261107-2-win64.exe`，同日旧包保留 |
| 2026-11-07 | 把代码放入 git，在 GitHub 建仓库；选定公开 + AGPL-3.0、仓库名 `open-office-desktop`、代码和文档加小证据、GitHub 隐私邮箱 | 第 35 条 |
| 2026-11-07 | 每次更新记得同步到 git 和 GitHub | 写进“维护规则” |
| 2026-11-08 | AI 的功能还是很拉，无法满足实际办公时的需求，要结合实际来制作，在用户的角度看问题 | 第 37 条：办公助手（一键改写、全文、起草，结果先看再用） |
| 2026-11-08 | 好慢啊（看着全文校对等了几分钟） | 第 38 条：查明是模型放不进显卡；按显存选模型、慢模型提示、计秒、停止按钮 |
| 2026-11-08 | 同意下载 qwen3:8b；随后要求删除另一个中文很差的模型、新模型下到 D 盘 | 删除了 granite4.1:3b；Ollama 本来就设为 `OLLAMA_MODELS=D:\models`，没改任何设置；下载因代理 Fake-IP 失败，见第 38 条 |
| 2026-11-08 | 不要关闭 TUN，我自己稍后试试；跳过这步 | 没碰网络设置，跳过模型下载，验证改为只验证不依赖新模型的部分 |
| 2026-11-08 | 给我下载方式，我自己下，还有用中文 | 先按 Ollama 给了下载方法（错的，见下一条）；之后的回复全部用中文 |
| 2026-11-08 | 我不是说 office 不用 ollama 了吗 | 这条决定是在另一个会话（准备内置 llama.cpp 引擎）里说的，本会话之前不知道。撤回 Ollama 的下载方法，改给内置引擎测试模型的下载方式；“下一步”第 0 项已改 |
| 2026-11-08 | 侧边聊天说他已经告诉你了，你要不退回去按照他这个来 | 侧边会话的交接消息排在队列里，本会话重启时丢了，没收到。问用户后选定：保留办公功能，只把引擎换成内置 llama.cpp，Ollama 只作可选，加模型设置页（第 39 条） |
| 2026-11-08 | 赶快更新接手文档，我换个智能体继续做 | 写第 39 条并推送；未完成的事列在第 39 条“接手先做” |
| 2026-11-08 | （在侧边会话里）build 里版本太多，找不到最新版 | 侧边会话新建三个启动文件和 `scripts/open_runtime.py`，本会话核对后记入第 40 条并推送 |
| 2026-11-08 | 查看接手文档；同意装配 r3、卸载 gpt-oss:20b；截图指出悬浮球按钮显示有问题 | 第 42–44 条 |
| 2026-11-09 | 我记得我下载了一个模型，怎么没了 | 第 46 条：模型在 `dependencies/local-models/download`，软件按旧设置去 `D:/models` 找 |
| 2026-11-09 | 以后下载模型默认下载在软件本体所在的文件夹中，无法更改文件夹，但是可以去设置中迁移数据文件夹，将整个 openoffice 移动 | 第 47 条：模型固定在软件文件夹的 `models`；设置页去掉“更改…”，加“迁移到其他位置…” |
| 2026-11-09 | 开新文件后上下文不会重置；新增开启新对话的指令；关闭软件后重新打开自动创建新对话；可以选择历史对话返回原来的对话；能看见对话所在的工作文件；能管理对话；打 / 后显示指令列表 | 第 48 条；另外按“开新文件后上下文不重置”的问题，打开或新建另一份文档时也自动开新对话（已告知用户，可改成只手动） |
| 2026-11-09 | 有点问题：选中一段文字让它详细点，它却给了一大段完整的 md 字，还要在光标处插入，不符合需求 | 第 49 条：程序判定修改要求、改写结果先看再替换；写作要求走起草；Markdown 自动按格式；插入后不重复 |
| 2026-11-09 | 我让他详细一点但是他没有改动 | 第 50 条：r8 里模型原样照抄；改成明确指令＋字数、检查有无改动并自动重试 |
| 2026-11-09 | 继续加强 AI 助手：自己留测试接口自己测；做 MCP 让助手能改样式；表格没选中时也要自己规划哪里改、一点点改；样例要多样，不能针对样例适配 | 第 51 条起：先做发布流程（下一行），再按“测试接口 → 结构/样式命令和 MCP → 规划后逐条改 → 多样样例实测”的顺序做 |
| 2026-11-09 | 每次修改完都要出一版安装包，把代码和安装包推送到 GitHub，推送完删除不需要的测试文件和以前的安装包；追问后选定：用已保存凭据、GitHub 保留每个版本的安装包、本机只删旧安装包、每次装最新版 | 写进“维护规则”和记忆；第 51 条 |
| 2026-11-14 | 查看最新 | 只读核对：上一个智能体 11-09 停在 MCP 实测超时，改动没提交 |
| 2026-11-14～16 | 接着做；请再试一次（几次） | 第 53 条：修好实测超时，表格“先规划再逐格改”在真实编辑器里调到 4B 全过；用户中途叫停“程序自己做 N 位数字和空格填写”，没做 |
| 2026-11-16 | 继续（没回答“要不要把 4B 设为推荐”，保持 1.7B） | 第 55 条：段落和文字格式由程序读懂直接列出，选中文字可设格式，修字号一半的问题；装配 r11 |
| 2026-11-16 | 改为推荐4b，然后可以加入apikey，可以通过接入模型供应商的api和baseurl来增加云端模型，增加快速切换模型的模型列表，分为本机模型和云端模型，如果打开了本机ollama选项则有ollama模型 | 第 57 条：r12 |
| 2026-11-17 | （截图）“帮我优化一下样式”→“助手想要设置单元格格式”→ 执行 →“命令参数无效” | 第 57 条：坏命令先拦下、卡片写清、笼统样式要求给默认计划 |
| 2026-11-17 | 做表格会有问题，而且无法检查出来，我觉得图2的模型列表很丑，而且不符合我软件风格 | 第 59 条：r14 |
| 2026-11-17 | 连接云端模型时返回 ds：…status code 400（An assistant message with 'tool_calls' must be followed by tool messages responding to each 'tool_call_id'…） | 第 59 条：r14 |
| 2026-11-20 | 不需要，继续做吧（回答“要不要让程序自己做‘统一成 N 位数字’和‘空格都填上 X’”） | 第 61 条：不做，仍靠模型；继续发布 r14 |
| 2026-11-20 | 用中文 | 回复、中途说明和总结都用中文（记在记忆里） |
| 2026-11-20 | 接下来我们的目标是什么 | 回答：建议先补齐第一版（xlsx/pptx、导出 PDF、兼容性回归、差距清单），另一个方向是继续做 AI；用户选了 AI 审美 |
| 2026-11-20 | 尝试加入模型审美，当用户想要让ai助手创作时能有好的审美，加入之前我说的权重 | 第 62 条：r16 |
| 2026-11-20 | 开始做 | 理解为按“还没做的”顺序做第一项：学用户的排版偏好（风格档案）；第 64 条：r17 |
| 2026-11-21 | 开始做表格和演示文稿 | 第 66 条：先让表格和演示文稿能新建、打开、编辑、保存（r18） |
| 2026-11-22 | 现在再试（发布 r18） | 第 68 条 |
| 2026-11-22～23 | 继续做 / 继续 | 第 69 条：助手直接改表格和幻灯片（r19） |
| 2026-12-12 | A2 方案已批准，直接实现、编译、CTest、装配、性能及 Windows 验收。禁改 upstream 和旧目录，禁提交 | 第 99 条，已完成本机验证，保留性能差距 |

## 3. 目录、代码与运行入口

| 路径 | 作用与边界 |
| --- | --- |
| `build/full-source-run-phase2-a2/` | A2 当前默认目录，`OpenOffice.exe` 与 `openoffice_native_engine.dll` 的哈希来自同一构建记录。旧版目录只读。 |
| `app/engine/onlyoffice_engine_adapter_lazy.cpp`、`native_backend.h` | 运行依赖检查、工厂和信号转发。原生实现位于插件，首页不依赖 CEF。 |
| `app/ui/single_instance.cpp`、`app/hardware_limits.cpp` | 单实例通信与 Windows 物理内存、Job 限额检查。 |
| `build/full-source-run-host-saveas-r2/OpenOffice.exe` | 回退：上一个默认入口（2026-11-06 至 11-07），安装包装的是它；在 `build/full-source-run-wasm-candidate` 基础上只换了宿主（新建、另存为、同进程换文档、中文提示按钮）；差异见目录内 `openoffice-host-candidate.json` |
| `build/full-source-run-wasm-candidate/OpenOffice.exe` | 回退：上一个默认入口（2026-11-05 至 11-06），在 `build/full-source-run` 基础上换用源码重建的 5 个 WASM；差异清单见目录内 `openoffice-wasm-candidate.json` |
| `build/full-source-run/OpenOffice.exe` | 回退：已验收的原生源码核心版本（WASM 为官方资产）；整个目录必须保留 |
| `build/native-engine-run/OpenOffice.exe` | 官方预编译核心的已验收回退版本；与源码核心版本分开 |
| `dist/OpenOffice-0.1.0` | 早期 MinGW 界面原型，未接通编辑引擎，不能当作当前成果 |
| `build/full-source-run-host-saveas/OpenOffice.exe` | 2026-11-06 的第一版宿主候选（修正中文按钮之前），回归证据；不是入口 |
| `app/main.cpp`、`app/ui/main_window.*` | 自有入口、窗口和打开/新建/保存/另存为/关闭状态；换文档前的保存提示 |
| `app/engine/office_engine.h` | 请求 ID、受理与完成区分、dirty 状态、能力声明（含 `saveAs`、`canCreate`）、关闭握手、编辑器发起的保存位置请求 |
| `app/engine/onlyoffice_engine_adapter_native.cpp` | 真实嵌入视图与 ONLYOFFICE/CEF 事件桥；每份文档一个 CEF 视图，新文档确认后才销毁旧视图 |
| `scripts/stage_host_candidate_runtime.py` | 从默认入口复制并只替换 `OpenOffice.exe`，装配宿主候选目录 |
| `dist/OpenOffice-Setup-0.1.0-dev-20261106-win64.exe` | 安装程序（2026-11-06），由 `scripts/build_installer.py` 用 `installer/OpenOffice.iss` 生成；`evidence/installer/` 是编译与测试记录 |
| `dist/OpenOffice-portable-win64-20261106.zip` | 便携压缩包，由 `scripts/package_portable_zip.py` 生成；`evidence/portable/` 是记录 |
| `installer/` | 安装脚本、自译的简体中文向导文字 `ChineseSimplified.isl`、安装前说明 |
| `dependencies/innosetup-6.7.4` | 用户批准下载的 Inno Setup 6.7.4（`download/` 原包，`install/` 便携安装） |
| `scripts/verify_host_saveas_session.py` | 只读核对新建/另存为回归留下的文件和事件日志 |
| `evidence/host-candidate/` | 宿主候选目录的装配记录与回归结果 |
| `build/full-source-run-local-ai/OpenOffice.exe` | **默认入口**（2026-11-07 起，第 33 条）：带 AI 助手悬浮球，能接本机 Ollama；只比 WASM 候选多一个新宿主，见目录内 `openoffice-host-candidate.json` |
| `build/full-source-run-assistant-ball-r7/OpenOffice.exe` | 上一个默认入口（2026-11-07 当天），现为回退：带悬浮球和 / 指令，不接模型；2026-11-07 的安装包装的是它 |
| `app/assistant/ollama_client.*`、`app/assistant/local_assistant.*` | 本地 AI：只连本机的 Ollama 客户端、按内存选模型、对话与工具调用状态机（第 32 条） |
| `app/assistant/assistant_commands.*` | 助手命令接口：命令清单、参数校验、来源标记、MCP 形式的工具清单 JSON、斜杠指令解析；不接模型和网络 |
| `app/ui/assistant_ball.*`、`app/ui/assistant_art.*` | 悬浮球窗口；玻璃球图标、光晕、执行中弧线、连续曲率圆角、模糊阴影、弹簧曲线（全部自绘） |
| `scripts/verify_assistant_session.py` | 只读核对助手会话：编辑器回报、命令日志不含正文、保存结果 |
| `app/ui/relocation.*` | 迁移：检查目标位置、算大小、内嵌的 PowerShell 搬家脚本（等程序退出、同盘改名或跨盘复制核对、改快捷方式和卸载信息、重新打开）、读取结果并给中文说明 |
| `app/assistant/conversation_store.*` | 对话存储：每个对话一个 JSON（消息、AI 记忆、工作文件、标题），原子写入；编号只能是固定格式，不会被当成路径 |
| `scripts/check_installer_relocation.py` | 用真实安装脚本给一个小的替身程序编译安装包，走“安装 → 迁移 → 从新位置卸载”和“安装 → 卸载”，证据在 `evidence/installer/relocation-check-*.json` |
| `docs/design/` | 助手图标和形状的真实渲染预览 |
| `app/engine/onlyoffice_engine_adapter.cpp` | 未启用原生集成时的不可用基线；不能冒充真实编辑 |
| `tests/native` | 引擎契约/UI 测试；不是 CEF 文档功能回归 |
| `upstream/DesktopEditors` | 保留的固定上游源码和六个子模块，build_tools 另有固定提交 |
| `build/full-source/DesktopEditors` | 原生编译使用的隔离源码与依赖，不要覆盖原 upstream |
| `build/full-source-host`、`build/full-source-qt6` | 自有宿主、Qt 包装层构建输出 |
| `build/full-source/DesktopEditors/core/build/lib/win_64` | 原生核心 DLL/静态库/导入库 |
| `build/full-source/DesktopEditors/core/build/bin/win_64` | 转换器等可执行产物 |
| `build/wasm-source/core` | WASM 隔离工作树，固定 core `ed63e94`，与 upstream 共用 git 对象库，不要在里面 fetch 或 commit。已加入历史包装、第三方源码和 FreeType 补丁副本；唯一被改的已跟踪文件是 `DesktopEditor/cximage/png/pnglibconf.h`（历史 before.py 的同款修改） |
| `build/wasm-source/history-075052dd` | 官方 core `075052dd` 的独立稀疏检出（383 个文件），只作恢复来源，脚本不执行 |
| `build/wasm-source/toolchain` | Emscripten 配置文件 `emscripten_config`、缓存和最小测试目录 |
| `build/wasm-source/out/<模块>/<标签>` | 各次 WASM 编译的目标文件、命令日志和 `deploy/` 产物；字体当前可用产物在 `out/fonts/pass2/deploy` |
| `build/wasm-source/test/` | 差分测试的输入、输出和新建的 zip |
| `dependencies/emscripten-3.1.48` | 用户批准下载的官方 Emscripten 3.1.48 工具包（`download/` 原包，`install/` 解压结果） |
| `scripts/check_wasm_history_abi.py` | 只读接口对照：历史配方、包装源码与当前 WASM 导出签名 |
| `scripts/wasm_toolchain.py` | 项目内 Emscripten 环境和最小测试 |
| `scripts/prepare_wasm_module_source.py` | 按模块准备隔离源码，替代历史 before.py |
| `scripts/build_wasm_module.py` | 按历史配方编译，含有官方依据的配方适配和后处理断言 |
| `scripts/wasm_fonts_harness.cjs`、`scripts/test_wasm_fonts.py` | 字体引擎官方版与重建版的功能差分测试 |
| `scripts/check_handoff_doc.py` | 校验本文附录 A 与 `requirements.md` 逐字节一致 |
| `evidence/wasm-source/` | WASM 重建的全部证据（下载、准备、编译、接口、测试） |
| `fixtures/generated/text-table.docx` | DOCX 回归输入样本 |
| `fixtures/results/full-source-docx-roundtrip.docx` | 已保存的源码核心 DOCX 回归产物，保留不要复用覆盖 |
| `evidence/` | 构建、运行、语义、来源和阶段结果 |
| `docs/feasibility/` | 路线、接口、许可、来源和进展说明；注意各自日期 |

正常启动（默认入口）：双击 `build/full-source-run-local-ai/OpenOffice.exe`，选择现有 DOCX，点击“打开所选文件”，等待就绪；编辑后点顶部“保存”，等待完成，再用窗口关闭按钮退出。也可以新建、另存为，并在同一窗口打开另一份文档，操作见 README。下面的命令和 profile 说明是 2026-11-03 针对 `build/full-source-run` 写的，保留原样。

```powershell
Set-Location -LiteralPath 'D:\open office'
& '.\build\full-source-run\OpenOffice.exe'
```

默认 profile 是 `build/full-source-run/openoffice-profile`。保留整目录，不能只拷贝 EXE；当前仅在本机验收，尚未完成安装包与干净 Windows 迁移验证。本轮没有再次执行上述启动命令。

## 4. 固定源码与工具链

| 仓库 | 固定提交 |
| --- | --- |
| DesktopEditors v10.0.0 | `daf8c6948148827201b2907ac1134d222fbfa7b4` |
| core | `ed63e94de814ff1d4ea28cddfaba6939bc9df9ed` |
| desktop-apps | `332c1905a5361dd4139481827b7ad4f4a9facd85` |
| desktop-sdk | `ae6cf2a039355183c512fc314f7a9bd1a05a6a11` |
| dictionaries | `d3223bbb777883db66ac3cd249f71c6ebdc992c7` |
| sdkjs | `9d2138866d929be32f1d107e8b5bfae36156e097` |
| web-apps | `f79972a400c3a696490094961772d1f86fac1b82` |
| build_tools | `43a46b1016f48cfec1bb86f84f3cb9f2a60ecfda` |

依据 `sources.lock.json`、源码 checkout 证据及隔离构建记录。根 lock 文件还保留早期 `built_locally:false` 等阶段字段，它锁定版本，不是最新构建状态的唯一来源；最终进度由 full-source 验收记录判断。

原生工具：MSVC 14.44.35207、Qt 6.11.1 `msvc2022_64`，Qt 路径 `D:\Qt\6.11.1\msvc2022_64`。Qt SDK 是手动归档部署，未注册到 MaintenanceTool，原 MinGW 保留。主核心 SDK 28000、V8 SDK 26100 是既有记录，不能随意混用。CMake/Ninja/Jom 见既有构建脚本和环境证据。

已经单独获准的项目内工具包括 Strawberry Perl 5.40.0.1 portable、官方 depot_tools/CIPD/GN、Python 3.11.8；Python 2.7 只曾有条件授权，记录显示未安装。Qt MSVC2022 与 Multimedia 已批准并部署。不得把这些许可扩大解释为所有新工具、管理员安装、协议接受或系统设置修改都已获准。

V8 为 8.9.255.25，最终 monolith 已编译和测试。保留中文 `/showIncludes` 依赖前缀修复及 `v8.pri` 的 `PRE_TARGETDEPS`，避免头文件变化漏编或 doctrenderer 未重链最终库。AGG C++17、OpenSSL、第三方适配等以归档为准，不盲目重复打补丁。

`evidence/full-source-patches-final/` 记录 8 个主工作树、37 个依赖克隆、45 份补丁（19 份非空、41 个 tracked 文件）。已做反向可应用性与哈希检查，不代表在全新机器完整重放过。此归档不是完整离线 SDK，未穷举 untracked/generated 输入；接手需同时保留下载包、依赖清单、脚本和 receipts。

## 5. 已完成工作的可核验证据

| 已验证范围 | 证据及限制 |
| --- | --- |
| 原生核心和格式库构建 | `docs/feasibility/full-source-progress.md`，`build/full-source/module-runs/` 下各 result.json；包括格式、绘制、文档模块及最终 V8 重链 |
| V8 编译、JS/Intl/Wasm 测试 | `build/full-source/v8-evidence/monolith-smoke.json`；旧字段中的 1137/1682 不是当前仍在编译的证据 |
| SDKJS 与网页资源生成 | `evidence/full-source-js-sdk-result.json`、`full-source-web-build-result.json`；构建进展记录 419/19,861 文件，但没有重新编译五个 WASM |
| 自有宿主 | `scripts/build_full_source_host.cmd` 对应日志、两组 CTest 通过；20/17 QtTest 条目包含初始化与清理，不是 37 项业务功能验收 |
| 运行目录与 DLL 来源 | `build/full-source-run/openoffice-full-source-stage.json`，`evidence/full-source-runtime-probe-pass1.json`；20,970 文件、76 DLL 核验、21 目标实际加载 |
| DOCX 全流程 | `evidence/full-source-docx-roundtrip-result.json`；主 `docx_roundtrip_verified:true`，两个独立进程均退出 0 |
| 保存后的内容 | `evidence/full-source-docx-saved-semantics.json`；只增加一个标记段落，原文及 2×2 表格保留 |
| 独立配置重开和进程记录 | `evidence/full-source-gui/docx-first/`、`docx-reopen/` 中 session、launch-report、模块路径、stdout/stderr 和原生事件 |
| 默认首页 | `evidence/full-source-gui/default-home/result.json`、`home.png`；首页可选文件、退出 0。图片仅为 QWidget 首页，不是单独保存的原生文档截图 |

验收报告中的 nested `first_run/reopen_run.document_actions_verified:false` 或 `roundtrip_verified:false` 是启动器自身未验证文档操作的标记；主验收另外汇总 CUA 实际操作观察及 OOXML 语义检查，`launcher_scope_note` 已解释。既不能用启动成功代替编辑成功，也不能脱离字段作用域否定主验收。

本轮重新读取并核验的关键文件：

| 文件 | 字节 | SHA256 |
| --- | ---: | --- |
| `build/full-source-run/OpenOffice.exe` | 211456 | `06440c570995b41d4a1d24e6a65856f2c3c1d6a2611b5806831674e6a6db474d` |
| `build/native-engine-run/OpenOffice.exe` | 209408 | `75f5a57dc9ac46919af8933a7b2e23b3c021e78cda315ca4d46ef60d05e1dcc7` |
| `fixtures/results/full-source-docx-roundtrip.docx` | 25872 | `93b5853848245249f92862f7b632077af6177f13cbc98bb0a2991a93c051dfbe` |

样本新增段落是“自产原生核心编辑保存验证 2026-11-02”。这是合成测试样本，不能外推复杂分页、公式、图表、修订或全部 Office 文件保真。历史 `final-process-check.json` 在 2026-11-02 12:00:01 UTC 记录 0 残留进程；本轮当前进程查询因执行连接断开未完成。

CEF 109 与 Qt 没有在本项目从源码重编。字体、空白模板等非代码资源按装配白名单使用。ICU 74、V8 ICU 68.1 及 CEF 的数据位置不同，不可互相覆盖。SDKJS 未做 JS 压缩、部分预生成输入仍存在，完整来源边界见装配与审计文档。

## 6. 尚未完成的五项 WASM 与后续源码工作

下列路径相对于 `build/full-source/DesktopEditors/sdkjs/deploy/sdkjs`；本次重新计算的五份文件哈希均与旧来源审计一致，仍是上游资产。详细 SHA256 见 `evidence/full-source-wasm-provenance.json`。

| 相对路径 | 字节 | 主要作用 |
| --- | ---: | --- |
| `common/hash/hash/engine.wasm` | 65115 | 普通/Office 相关哈希 |
| `common/libfont/engine/fonts.wasm` | 3614021 | 字体解析、字形塑形及合并的 ZIP/图像/断词接口 |
| `common/spell/spell/spell.wasm` | 510644 | Hunspell 拼写检查 |
| `common/zlib/engine/zlib.wasm` | 1617419 | 压缩包及图像处理 |
| `pdf/src/engine/drawingfile.wasm` | 10868120 | PDF/绘制文件读取、渲染、编辑等 |

总计 16,675,319 字节；还要处理 10 个生成 JS/asm.js 和 `spell.js.mem`。普通桌面 DOCX 使用字体 WASM 的结论来自静态调用链审查，不是本次运行时逐模块加载追踪；最小 DOCX 回归不能证明这五组所有功能都经过测试。

**2026-11-03 更新：**
- 五组历史配方、`Common/js` 生成器和各包装源码已从 `075052dd` 恢复到 `build/wasm-source/history-075052dd`，并按模块补进 `build/wasm-source/core`。
- `075052dd` 中没有 `PdfFile/Wasm` 目录。PDF 导出层的历史版本是 `DesktopEditor/graphics/pro/js/wasm/src/drawingfile.cpp`。
- 字体模块已用 Emscripten 3.1.48 编译成功，差分测试全部一致。结果和证据见审计文档 `docs/feasibility/full-source-wasm-provenance.md` 的“2026-11-03”两节。

（初版记录：当时这些都还没恢复，也没有 emsdk/emcc。）

历史恢复来源是官方 core `075052dd3f41373affa533317d6734a0d34e0897`；相关目录后来在当前版本中删除。历史配方可作为恢复依据，不等于当前预编译资源的准确生成源码，也不保证字节可重复。

- **PDF：**旧导出缺 `_BuildPdf`、`_ClearFontsStorage`、`_ClearImagesStorage`、`_GetMacros`、`_IsImageBinaryExist`、`_SetImageBinary`。`evidence/full-source-wasm-upstream-recheck.json` 记录当前核心已有 BuildPdf、GetMacros 和图像存储实现；两个 Clear 需依据存储与缓存语义恢复包装。此前只读研究还发现 `SetScanPageFonts` 参数/返回值改变、OFD 依赖新增。不能用同名导出数量当 ABI 兼容证明，也没有证据据此断言底层功能源码未公开。
- **字体/压缩：**历史导出名称与当前 SDKJS 对应，仍需恢复共享 FreeType 准备目录、`wasm_jmp.cpp`、raster 包装和 Hyphen wrapper；仅名称匹配不等于功能通过。
- **hash：**旧 Windows OpenSSL 准备脚本会直接退出；应在隔离副本准备真实头文件，按配方逐源编译，不把退出码 0 当成功。保留全部算法并核对当前 JS 的 hash/hashOffice API。
- **spell：**保留当前 SDKJS 外围 adapter、语言表、Worker 错误处理和回退。旧准备脚本可能删除依赖，不能原样运行；仅在隔离副本重放经审查的补丁。
- **共同后处理：**旧脚本会依赖编译器输出的字符串替换并删除中间文件；必须改成可核验、保留失败产物的流程，对替换次数及初始化回调做断言，不静默跳过或删掉兼容分支。

**2026-11-03 进度：**
- **字体/压缩那一条：** 字体模块已完成。`wasm_jmp.cpp`、raster 包装和 Hyphen 包装都已恢复。共享 FreeType 副本按 9 个历史补丁准备，每个都断言只匹配一处。
- **配方适配：** 字体配方补了 `APP14cmyktorgb.cpp`，依据是官方 `DesktopEditor/graphics/pro/raster.pri:268`。
- **zlib 配方：** 比字体配方旧，引用的 `EmfClip.cpp`、`EmfPath.cpp`、`WmfClip.cpp` 在 `075052dd` 本身就不存在，编译时需要按官方构建文件适配。
- **后处理：** spell、zlib、hash 的历史后处理写的是旧版 Emscripten 的 `function getBinaryPromise(){`，而 3.1.48 生成的是 `getBinaryPromise(binaryFile)`。需要按新写法适配，并记录替换次数。
- **其余：** hash、spell、PDF 仍未编译。另有 `path-boolean-min.js` 等预生成资源边界，见审计；处理完这五项不等于完整前端依赖溯源全部结束。

## 7. 工具授权、执行连接与保护约束

**2026-11-03 更新：用户已批准并执行下面的最小方案。**
- 只下载了 `wasm-binaries.zip`，441,957,173 字节，SHA256 与固定 emsdk `revisions.bzl` 一致。
- 解压到 `dependencies/emscripten-3.1.48/install`，共 9,258 个文件。包里自带 node_modules，其中有 Closure 的 Windows 原生程序，所以不需要 Java，也没有另装 npm 依赖。
- 没有 clone emsdk，没有运行 `emsdk install/activate`，没有改系统 PATH。
- 环境变量（`EM_CONFIG`、`EM_CACHE`、`EMSDK_PYTHON`）只在子进程里设置，由 `scripts/wasm_toolchain.py` 统一提供。
- 最小测试 5 项全部通过，见 `evidence/wasm-source/toolchain-smoke-pass1.json`。

除此之外没有新增授权。以后若需要其他工具，仍须先列明再请用户批准。

初版记录的方案（已按此执行）：

1. 项目内部署 **Emscripten 3.1.48** 配套 LLVM/Binaryen/wasm2js。固定 emsdk 提交 `f677ef915645c09794f0ae88f21d3cba2886459f`，构建 ID `694434b6d47c5f6eff2c8fbd9eeb016c977ae9dc`。
2. 官方包：[Windows wasm-binaries.zip](https://storage.googleapis.com/webassembly/emscripten-releases-builds/win/694434b6d47c5f6eff2c8fbd9eeb016c977ae9dc/wasm-binaries.zip)。官方 SHA256：`9276435ea7c402c18572a4301d6a26426eac73414b0ed5cb3e721044a50f651d`；依据 [固定校验表](https://github.com/emscripten-core/emsdk/blob/f677ef915645c09794f0ae88f21d3cba2886459f/bazel/revisions.bzl)。这是此前官方只读核验结果，不是已经下载校验过本地包。
3. 缺失时补齐该版本官方 lockfile 的生产 npm 依赖，包括 **Closure Windows 原生版 20230802.0.0**；保留原有编译级别、ECMASCRIPT5_STRICT 与许可头处理。固定依据为 [Emscripten 3.1.48 lockfile](https://github.com/emscripten-core/emscripten/blob/3.1.48/package-lock.json)。
4. 计划复用已批准的 Python 3.11.8 和现有 Node 24；版本检查满足要求，但实际 smoke 未运行。历史默认 SDK 依赖 Node 16.20/Python 3.9.2/Java 8.152，不是已经证明都必须另装；历史 min.py 用 Java，计划改用同版 Closure 原生程序后可避免新增 Java，仍需实测。
5. 只用项目内工具、独立 EM_CONFIG 与缓存，不运行 install latest、不永久激活、不改系统 PATH。若出现不同工具、额外权限或协议要求，应列明后再处理。

这是此前会话中的后续研究方案；旧落盘审计仍保留默认依赖清单及 Closure 版本未定的历史结论，需按时间区分。以上没有替用户作出批准。

用户已明确禁止格式化；不得删除用户文件、清理失败目录、覆盖需求或已验收运行目录。保护 `requirements.md`、原 upstream、`build/full-source-run`、`build/native-engine-run` 和现有证据；不得擅改账号、网络或安全配置。普通源码获取与既有工程授权不等于付费、发布、管理员安装或新协议授权。

执行连接会间歇返回 `exec-server transport disconnected`；这不是 DNS 错误，也不是自动审批拒绝。遇到结果不确定先查目录/进程/日志，不重复启动或覆盖。当前正文编写前的小型 shell 连接测试成功，当前进程清点未完成。

此前 Library 传输未完成。本轮核查两个 `openoffice-library-transfer-*` 临时目录和 `.library-handoff-6gd98x4t` 均为空，未删除。本文由项目现有材料直接生成，不声称与 Library 文件 ID `libfile_e58b050db29c8191a6996541a41334c7` 的最新版内容一致，也不声称已经回写 Library。

## 8. 未完成清单与接手顺序

A2 已在 Windows 11 本机完成验证。后续关注首页工作集和新二进制首次进程创建延迟。当前打包使用 `scripts/gold_runtime.py` 统一候选目录和旧源筛选。继续保留渲染、媒体、CRT、全 CPU 后端及编辑功能，安装文件独立展开。无本轮待决项。跨机验证仍需真实无 AVX2、驱动异常及 exFAT 环境。用户要求本轮不得执行 git commit。

### 8.1 下一工程目标：补齐源码资产

1. **【已完成 2026-11-03】** 先读取本文、当前需求、最新验收 JSON、WASM 来源审计及补充复核。检查连接、当前进程、工具与工作树状态，复用已有成果，不重新下载八个完整仓库。
2. **【已完成 2026-11-03】** 在 `build/wasm-source` 隔离目录恢复官方历史包装、公共脚本和依赖，逐项对照当前 core 与 SDKJS ABI；保持已验收目录原样。
3. **【已完成 2026-11-03】** 在收到上述新工具明确授权后，按固定官方来源校验部署，先做编译器、Node、WASM 与 asm.js smoke。独立记录命令、版本、源提交、补丁、哈希和失败日志。
4. **【基本完成 2026-11-04：5 个模块都已重建；fonts、spell、hash、drawingfile 差分通过；zlib 仅 WMF→SVG 有源码演进差异和一处上游空指针缺陷待定】** 分模块编译并同步生成 JS/回退资源；不得用 stub、删功能、旧版不匹配产物或回填上游预编译文件掩盖失败。
5. **【已完成 2026-11-05：候选目录 DOCX 回归通过，经用户同意设为默认入口】** 模块测试通过后在新的候选运行目录装配，记录来源清单，再执行 DOCX 基本回归和受影响路径测试。完成后才更新整体状态与默认入口，不覆盖当前回退。

### 8.2 产品与扩展能力仍未完成

- 新建、另存为、同进程替换文档：DOCX 已完成并回归，已是默认入口（第 13 节第 26、27 条）。多文档会话（标签页、多窗口）未做；新建表格、新建演示未开放。
- 导出为其他格式（PDF、ODT 等）：编辑器自己菜单里的导出会被宿主取消，只支持同格式另存为。
- XLSX/PPTX/PDF 的宿主界面流程和真实打开—修改—保存—重开；底层库编译成功不代表这些交互已经验收。
- 打印、多媒体、图片/PDF 转换、OCR、离线依赖及质量逐项验证。
- 复杂 DOCX 及三类格式的广泛兼容、版式/分页/公式/图表/字体/多显示器验证；需保留输入输出与参考基线。
- 干净机器运行、许可/署名与对应源码交付清单、代码签名、正式发布。安装/卸载包已有（第 13 节第 28 条），只在本机测过。当前没有发布完成声明。
- 全操作命令通道、稳定 ID、语义角色、主题令牌、排版度量、headless 导出、撤销事务、来源与前后值实验。
- 第二阶段 AI：命令接口和悬浮球已有第一版（第 13 节第 29 条）；模型、MCP 服务、风格档案、记忆、后台学习与多智能体都还没做。

`docs/feasibility/editor-interfaces.md` 的 IF-01 至 IF-06 是实验计划/源码依据，不能因为 CLI 或头文件存在就记为通过。桌面插件、Docs Automation API、Document Builder 是不同产品边界，不得默认收费接口免费可用。

## 9. 后续验收与安全复现

下列是接手后的操作说明，本轮均未执行。

只读复核已有 DOCX 样本语义：

```powershell
Set-Location -LiteralPath 'D:\open office'
python -B scripts/verify_full_source_docx_sample.py
```

该脚本只输出结果，验证正文和表格；它不启动 CEF，不代表新的一次界面回归。实际新回归应使用原始样本的新副本、新证据标签和独立 profile，避免覆盖现有保存结果。

既有宿主重编入口是 `scripts/build_full_source_host.cmd <新的标签>`。既有 GUI 记录器为 `scripts/run_full_source_gui_session.py <新的标签> --document <测试副本完整路径>`。运行前阅读脚本、确认标签和目标均未占用，记录实际手动/受支持 GUI 自动化观察；启动器 false 标记的作用域见第 5 节。

`scripts/stage_full_source_runtime.py` 已完成当前运行目录装配，默认拒绝覆盖。不要对已有目录盲目重跑或删除后重来；接手新增 WASM 候选需要先审查新的装配目标方案。详见 `docs/feasibility/full-source-runtime-staging.md`。

| 验收层次 | 至少需要的证据 |
| --- | --- |
| 来源 | 新资产来自哪个固定源码、依赖、补丁、命令；实际产物哈希；无旧核心偷偷回填 |
| WASM 与 JS | 导出名称、参数/返回值、初始化与内存管理；加载错误处理；asm.js/JS 回退行为 |
| hash | 已知算法向量、盐/迭代、空值、中文和非 BMP 字符、Worker 消息 |
| spell | 实际词典加载、正确词/错词与建议、Unicode、移除与重复创建销毁 |
| fonts/zip/image | 实际字体与塑形、归档往返和字节比较、图像路径及异常输入 |
| PDF | 打开、渲染、生成/编辑、保存重开、字体/图像缓存生命周期、新 ABI；不执行文件内宏来证明读取接口 |
| DOCX 回归 | 新进程/新 profile 打开、输入中文、保存、退出码与关闭事件、独立 XML/ZIP 检查、再次重开观察 |
| 完整 Office | 三类文件的结构与视觉、复杂样本和真实参考输出；小样本不外推全面兼容 |

失败要保留输入、日志和未完成清单。测试替身、编译退出码、进程启动、截图、保存文件和来源核验分别证明不同事情，不能互相替代。

## 10. 文档时效、许可与冲突处理

- `TASK.md`、`docs/feasibility/STATUS.md` 保留 2026-11-01 早期阶段；2026-11-02 full-source 增补和实际验收是原生源码阶段依据。
- `sources.lock.json` 中旧的 built_locally 状态、状态 JSON 中 V8 中间进度都不能覆盖最终完成证据。本轮不修改这些历史文件。
- WASM 初始审计的“旧 PDF 配方缺六接口”仍属实，但后续已找到对应核心实现；不能升级成“必要源码未公开、无法完成”的结论。构建成功与兼容测试仍未发生。
- `licensing-and-features.md` 是 2026-11-01 的固定版本研究，指出需求原文中关于旧 logo 条款/争议的描述不能直接当作当前精确法律要求。保留来源、法律文本、修改记录；品牌方案、独立商标政策全文及全部依赖许可仍需核对。本文不新增法律结论，不把产品宣传当作本机功能或许可验收。
- 用户最新明确指令优先于历史建议；需求变动应明确记录，不能静默修改附录或把产品目标写成已交付。

## 11. 本文校验方式

本文仅新建根目录接手文档和独立验证记录。写入使用排他创建：若目标已存在即停止，避免覆盖。需求附录以 `read_bytes()` 读取后直接拼接，不经编码、换行或格式转换；写入后从边界标记提取，再与当时及再次读取的 `requirements.md` 做字节比较。

生成时的输入文件 SHA256、读取时间、附录偏移/长度、最终文件 SHA256、检查结果保存在同次 `evidence/ai-handoff-verification-*.json` 中。最后的校验记录才能证明落盘成功；正文中的历史工程通过项仍指向各自已有证据，不伪称本轮重跑。

**持续维护后的校验（2026-11-03 起）：**
- `evidence/ai-handoff-verification-20261103T045307436201Z.json` 只证明初版文件（SHA256 `67136086…e19`）的生成过程；本文改动后，其中记录的整份文件哈希不再适用。
- 此后每次修改，用 `python -I scripts/check_handoff_doc.py` 校验附录 A 与 `requirements.md` 逐字节一致。正文改动记录在第 13 节。


## 12. 本次输入文件指纹

以下是 2026-11-03T04:53Z 初版生成时的文件快照，用于识别后续变化，不代表重新执行了其中的构建或验收。之后改过的文件（如 WASM 来源审计）以第 13 节记录为准。

| 路径 | 字节 | SHA256 |
| --- | ---: | --- |
| `requirements.md` | 14275 | `1e7d43e339deb30766561fb315e87585ea3bb06c32cb11678f84059d379c19ff` |
| `README.md` | 4767 | `0d557e140330782aad10b8cfe1a36b2ac48dd7216bab93eda202b8ce64edeea0` |
| `TASK.md` | 8789 | `e846a975888f2adfd9255841adb345098d4298db75f74acf33045726a4f7af5c` |
| `sources.lock.json` | 3799 | `e2bddfeef79cf14bdd9b71ad467d537567c77f404dff5ba5ae80725489e2f069` |
| `docs/feasibility/STATUS.md` | 11897 | `d32c4119c0e30172a51f5d81f3bae02ad5593fedad42f7df1c41656fd1a74e23` |
| `docs/feasibility/full-source-progress.md` | 4319 | `7a6732dac8f2c473fe583490774f7eb8d788af19cd57f18ad7e568ba70195e17` |
| `docs/feasibility/full-source-runtime-staging.md` | 4275 | `c0243bdb805cf27353d8caa6c382930c73091c56dcee1f2d891f809374047fb0` |
| `docs/feasibility/full-source-wasm-provenance.md` | 14684 | `435fbb325aae8573ae0a978e2f7dfc8573325cdd660bd32b53600e3cab294779` |
| `docs/feasibility/licensing-and-features.md` | 6017 | `207d92e4e0373df1975c0bfd57ec147d03632a62f8878bf58f8ed9cd4905ffd4` |
| `docs/feasibility/editor-interfaces.md` | 11301 | `ad3822570df3b9d52b9831d9f269ee49a527da908f51e22a20ae8e8ee0146f57` |
| `evidence/full-source-build-status.json` | 3180 | `8a818db708adf3e89525b22c933124553b5d7c0103d3207b2958c8a456a50074` |
| `evidence/full-source-checkpoint-current.json` | 1224 | `77b5163711d67624bd7d49a730505c31fa3824d06101f8fac5122d21aeebc311` |
| `evidence/full-source-docx-roundtrip-result.json` | 7137 | `2accb6546e11b009d4fa32aa543c49932318d6345dd9ec932259576da70d909e` |
| `evidence/full-source-docx-saved-semantics.json` | 1484 | `0ebc548868ddf71928afe3ade3d0e55c418e329492006ee64c579dd8a2692b0c` |
| `evidence/full-source-runtime-probe-pass1.json` | 59429 | `51e63b3d71abaab50c933d7d1c0f2f938b0622f44099260db9275236f900f19f` |
| `evidence/full-source-wasm-provenance.json` | 150735 | `6a241d06deb5498997991a9ee24a4f55c1e47de8213a1de6b7d533a85f8f5067` |
| `evidence/full-source-wasm-upstream-recheck.json` | 2145 | `d8d01c9f962f1c06a26d4a6f872952e6814322e2227feb3191e86b30dc36b4c2` |
| `evidence/full-source-patches-final/README.md` | 3682 | `bf5e9354452245fa7e77c525d5e969f2e552191fe979eb49c2593e9810f19f39` |
| `evidence/full-source-patches-final/manifest.json` | 67691 | `a45b5db26c0535f19cbba727f09d90112aa9fab1083c15de974c4104f3e6e192` |
| `evidence/full-source-gui/default-home/result.json` | 643 | `06423c20808102c7556bd849f667f7dc1ce06fcd9afdc25cb8bb756038f62e32` |
| `evidence/full-source-gui/final-process-check.json` | 103 | `47aefd4ff9dfe1bc106b16026be4cf48f0bd2187f065371566e59adf8e3944be` |
| `app/engine/office_engine.h` | 3409 | `4b4b55a2d15760fff67147f68e0591431642afd5dcb1d43b42a716cb8df4478d` |
| `scripts/verify_full_source_docx_sample.py` | 1505 | `a2e919671149bfb31e2af7ce2a9793cb786e6b49cd4ce13f20065fb2fc73b0ea` |

## 13. 变更日志（只追加，最新在最后）

每条写明：时间、执行者、做了什么、改了哪些文件、证据在哪、结果。

**2026-11-02，Claude Code**
- 只读复核上游 WASM 配方：固定 core 就是上游 master 当前 HEAD；PDF 新接口中有 4 个在 `doctrenderer/drawingfile.h` 有实现。
- 新增 `evidence/full-source-wasm-upstream-recheck.json`，审计文档加“2026-11-02 上游复核补充”。

**2026-11-03 04:53Z，Codex**
- 生成本文初版和 `evidence/ai-handoff-verification-20261103T045307436201Z.json`。

**2026-11-03，Claude Code**
1. **恢复历史源码：** 用户要求“按照接手文档继续做”。用独立稀疏仓库恢复官方 core `075052dd` 的 383 个文件到 `build/wasm-source/history-075052dd`，没有动 upstream 的对象库。
2. **接口对照：** 新增 `scripts/check_wasm_history_abi.py`，生成 `evidence/wasm-source/history-abi-check-20261103.json` 和 `history-checkout-075052dd.json`。
   - 结论：fonts、zlib、spell、hash 的接口与历史包装一致。
   - PDF 的 6 个新接口在公开源码中都有对应；两个 Clear 接口可以由 `GetFontsStorage()`、`GetImagesStorage()` 加 `Clear()` 实现；`SetScanPageFonts` 改为 `(pFile, int* pages, int count)` 并返回指针。
   - 审计文档加“2026-11-03 历史包装恢复与接口对照”。
3. **下载工具链：** 用户批准下载 Emscripten 3.1.48，范围见第 2.4 节。下载、校验、安全解压到 `dependencies/emscripten-3.1.48`；记录在 `evidence/wasm-source/emscripten-3.1.48-download.json`。
4. **最小测试：** 新增 `scripts/wasm_toolchain.py`，5 项全部通过（`evidence/wasm-source/toolchain-smoke-pass1.json`）。
5. **准备字体源码：** 新增 `scripts/prepare_wasm_module_source.py`。字体模块：补回 83 个历史文件，复制 HarfBuzz、Brotli、hyphen，应用 9 个 FreeType 补丁，改 `pnglibconf.h` 一处（`evidence/wasm-source/fonts-prepare-pass1.json`）。
6. **编译字体模块：** 新增 `scripts/build_wasm_module.py`。
   - pass1 链接失败：缺 `ima_jpeg_cmyk_to_rgb`（`fonts-build-pass1.json`）。
   - 依据官方 `raster.pri:268` 加配方适配 `APP14cmyktorgb.cpp` 后，pass2 成功（`fonts-build-pass2.json`）。`fonts.wasm` 3,641,996 字节，50 个导出签名、83 个导入与官方一致。
7. **字体差分测试：** 新增 `scripts/wasm_fonts_harness.cjs`、`scripts/test_wasm_fonts.py`。
   - 第一次（标签 pass2）是校验脚本自身出错，没有生成证据；pass3、pass4 也是测试脚本的问题（`GetPaths` 长度含头、空文件期望），证据保留，结论为未通过。
   - pass5 全部通过（`evidence/wasm-source/fonts-functional-pass5.json`）：FreeType 3,628 次字形加载、HarfBuzz 5 组、4 张图片、3 种断词词典、zip 读写，WASM 与 asm.js 两版都与官方一致。
   - 顺带发现：官方版和重建版的 `Zlib_GetPaths` 都不列空文件、都不设 UTF-8 文件名标志。
   - 审计文档加“2026-11-03 字体 WASM 源码重建与差分测试”。
8. **准备其余模块：** 用户要求“继续其余模块”。准备脚本改为按模块配置并可在同一棵树上重复执行，新增 zlib、spell（验证原生树 Hunspell 的改动与历史 before.py 逐字相同）、hash（OpenSSL 1.1.1f + Perl Configure linux-generic32）配置。尚未运行。
9. **改造本文：** 用户要求维护一个 AI 接手文件。本文改为持续维护版：新增维护规则、第 0 节速览、第 2.4 节用户指令表、本节变更日志，并更新第 1、3、6、7、8、11、12 节中过时的说法。新增 `scripts/check_handoff_doc.py`。
**2026-11-03（新会话），Claude Code**
- 用户要求查看接手文档和文件夹，了解进度和目标。只读核对磁盘状态，没有编译或运行程序。
- 更正第 0 节：zlib 准备其实已在 10:45:33Z 运行过（`evidence/wasm-source/zlib-prepare-pass1.json`），上一条日志写成“尚未运行”是因为文档先于这次运行落盘。结果：60 个历史文件已存在、0 个新增、无第三方复制、无改动，已跟踪改动仍只有 `pnglibconf.h`。zlib 尚未编译；`build/wasm-source/out/` 下仍只有 fonts。

**2026-11-03 至 11-04，Claude Code（主会话，续第 9 条）**
10. **zlib 编译：** 准备无需新文件（`zlib-prepare-pass1.json`）。编译共 6 次，配方适配全部写在 `scripts/build_wasm_module.py` 的 `RECIPE_ADAPTATIONS["zlib"]`，每条都引用官方构建文件：
    - 删去 `EmfClip.cpp`、`EmfPath.cpp`、`WmfClip.cpp`（在 075052dd 时已不存在）。
    - 补 `Common/CPath.cpp`、`Common/CClip.cpp`、`EmfPlusObjects.cpp`（`metafile.pri:72-73,84`）。
    - 补 `APP14cmyktorgb.cpp`（`raster.pri:268`）、`PICFile.cpp`（`raster.pri:319`）。
    - 补 `Matrix.cpp`、`GraphicsPath.cpp`、`agg_trans_affine.cpp`、`agg_bezier_arc.cpp`（`graphics.pro:77,80,90,111`）。
    - 加定义 `IMAGE_CHECKER_DISABLE_XML`（XML 只用于按文件路径检测 SVG，WASM 用不到；同快照字体配方也这样定义）。
    - 第 5 次在拼接 JS 时停下：模板没有 `//polyfill` 占位符。按历史 make.py 改为“只要求 `//module` 必须存在”，并让失败时也写证据。第 6 次成功：`zlib.wasm` 1,917,249 字节（官方 2022 版 1,617,419）。
11. **spell、hash 准备：** `spell-prepare-pass1.json`，Hunspell 原生树的 3 处改动已证实与历史 before.py 逐字相同。hash 的 OpenSSL 准备失败 4 次，半成品都保留在 `build/wasm-source/failed/hash-openssl-prepare-pass1..4`：
    - Strawberry Perl 被 Configure 拒绝（不产生 Unix 路径），改用 Git for Windows 自带的 MSYS Perl（本机已装，未下载新东西）。
    - 该 Perl 缺 `Pod::Usage`：加只在被调用时报错的替身 `build/wasm-source/toolchain/perl-shim/Pod/Usage.pm`，并通过 `PERL5LIB` 传给子进程。
    - 头文件清单改为从生成的 Makefile 的 `GENERATED_MANDATORY` 读取。
    - 第 5 次成功（`hash-prepare-pass5.json`），目标 `linux-generic32 no-shared no-asm no-threads no-dso`。
12. **spell、hash 编译：** 都一次成功（`spell-build-pass1.json`、`engine-build-pass1.json`）。
    - spell 模板把 `return getBinaryPromise2();` 改为转发参数，依据是官方 `Common/js/desktop_fetch.js:48` 的同款写法。
    - 三个模块的后处理把旧版 `getBinaryPromise(){` 改为匹配 `getBinaryPromise(`，因为 3.1.48 生成的函数带参数。
    - hash 的 after.py 改写为逐步断言的 `post_process_hash`，插入的是固定 SDKJS 的 `stringserialize.js`。
13. **差分测试：** 新增通用测试 `scripts/wasm_engine_harness.cjs` 和 `scripts/test_wasm_engines.py`。
    - hash pass1 全部通过：两版与官方一致；36 个摘要与 hashlib 一致；20 组密码哈希与 Python 独立实现一致。
    - spell pass1 未通过：重建版 WASM 在 `Spellchecker_Load` 内存越界，asm.js 版虚函数指针无效；官方版正常。证据 `spell-functional-pass1.json`，排查中。
14. **2026-11-04：** 应用中途退出后继续。核对产物、证据都在，无残留编译进程。
15. **本文换行事故：** 用 Python `write_text` 回写本文时被改成 CRLF，附录校验失败；已改回 LF，并在维护规则里加了提醒。另一会话写的“2026-11-03（新会话）”条目原样保留，并把本会话第 10–14 条移到它之后，保持时间顺序。
16. **spell 崩溃定位与修复：**
    - 给 `build_wasm_module.py` 加了只用于诊断的 `--extra-flag`，并记入证据。用法要写成 `--extra-flag=--xxx`。
    - 诊断构建 `spell-build-diag-stackcheck.json`（`STACK_OVERFLOW_CHECK=2`）直接报栈溢出：上限 64KB。原因见 Emscripten `ChangeLog.md` 3.1.27：默认栈从 5MB 降到 64KB；官方 spell（2021）、zlib（2022）都是在旧默认值下构建的。
    - 新增配方适配类型 `add_flags`，spell 与 zlib 加 `-s STACK_SIZE=5MB`，重编为 `spell-build-pass2.json`、`zlib-build-pass7.json`。
    - spell 差分 pass2 全部通过（`spell-functional-pass2.json`）：en/de/ru/fr/es 五种词典，拼写判断与建议词两版都与官方一致。
17. **zlib 差分测试：**
    - pass1 中止：官方版和重建版把 GIF/JPEG 重新编码为 PNG 时都抛 C++ 异常。测试脚本改为逐步记录“抛出了异常”并重载新实例；环境变量 `HARNESS_STACK=1` 时打印堆栈。
    - pass2（`zlib-functional-pass2.json`）：zip 读写、4 个 Office 样本与 Python zipfile 一致；PNG/GIF/JPEG 结果和抛异常的行为都与官方相同。只有 4 个 WMF 转 SVG 不同。
    - 四方对照见 `zlib-wmf-svg-analysis.json`：3 个 WMF 的重建 zlib 与重建 fonts 输出逐字节相同，差异来自源码演进。
    - `image10.wmf` 在重建 zlib 中中止。`--profiling-funcs` 诊断构建（`zlib-build-diag-funcs.json`）定位到 `CInterpretatorSvgBase::WriteText`：`Raster_Encode` 用 `MetaFile::Create(NULL)` 创建对象，字体管理器为空，`CInterpretatorSvgBase.cpp:336` 和 `CEmfInterpretatorSvg.cpp:1255` 不判空就调用虚函数。这是 075052dd 已存在的上游缺陷，重建 fonts 对该文件的输出同样不可信。
    - 未打补丁，待用户决定。
18. **2026-11-04 再次退出后继续：** 开始准备 drawingfile。只读分析结论：
    - 当前 48 个导出中，42 个与历史 `drawingfile.cpp` 一一对应。
    - 需补写或改写 7 个：`BuildPdf`、`GetMacros`、`SetImageBinary`、`IsImageBinaryExist`、两个 Clear、`SetScanPageFonts`。参数含义按当前 SDKJS 加载器的调用方式确定。
    - 图片存储由 `PdfWriter.cpp:141` 在 WASM 下读取，导出层需要在 Open 时初始化（按字体存储的既有生命周期类推）。
19. **drawingfile 准备与编译设置：**
    - **准备结果（`drawingfile-prepare-pass2.json`）：**
      - ICU 74.2 的 `source/common` 从已按 SHA512 校验的 `icu4c-74_2-src.tgz` 解出 430 项，再按历史 before.py 改 `udata.cpp`。
      - libxml2 取自原生树 `Common/3dParty/libxml/libxml2`（`39b66eb`），3 处改动已证实与当前 `fetch.py` 逐字相同。075052dd 时它还内置在 `DesktopEditor/xml/libxml2`，现已移出。
      - OpenSSL 1.1.1f 另解压一份到 `Common/3dParty/openssl/openssl`，因为 `PdfFile/lib/xpdf/Decrypt.cc` 直接 include 了 `sha512.c`、`mem_clr.c`。用 linux-generic32 配置，`sha512.c` 的历史类型转换修改全部 3 处。
      - pass1 因“预期 1 处”断言失败，半成品保留在 `build/wasm-source/failed/drawingfile-prepare-pass1/`。
    - **导出层：** 由准备脚本从历史 `drawingfile.cpp` 生成 `drawingfile_reconstructed.cpp`，共 6 步有依据的修改（`DRAWINGFILE_RECONSTRUCTION` 表），历史文件本身不动。
    - **配方适配（`RECIPE_ADAPTATIONS["drawingfile"]`）：** 换成重建的导出层；xml 改为原位编译；libxml 按 `libxml.pri` 的 39 个源文件和包含目录；补 6 个导出名。
    - **加载器 JS 模板的边界：**
      - 第一方模板 `wasm/js/*.js` 已于 2026-05 从公开 core 删除。075052dd 版缺 BuildPdf、GetMacros、图片存储和新版 SetScanPageFonts，而当前 PDF 编辑器要用到这些。
      - 因此 drawingfile 的 `drawingfile.js`、`drawingfile_ie.js` 用官方生成加载器中的模板部分：先剥去许可证头，再把 Emscripten 胶水代码（从 `var Module=` 到 preInit 后的 `run();`）换成重建的胶水代码。
      - `drawingfile_native.js` 不含胶水代码，沿用官方文件，不重新生成。
      - 结论应表述为“drawingfile.wasm 与胶水代码从源码重建，第一方模板 JS 取自官方生成文件（无公开源码）”。
20. **drawingfile 编译 pass1–5：**
    - pass1：配方里 cryptopp `eprecomp.cpp` 列了两次，脚本改为“完全相同的条目去重并记录，不同文件同名才报错”。
    - pass2：只有历史 `metafile.cpp` 编译失败——当前 `IMetaFile` 多了纯虚的缓冲区版 `ConvertToRaster`。准备脚本据此生成 `metafile_reconstructed.cpp`（同样的空实现风格，记入 `drawingfile-prepare-pass3.json`）。
    - pass3、pass4：链接缺符号，按官方构建清单补源文件：`APP14cmyktorgb.cpp`（`PdfFile.pro:99`）、`OverlapOutputDev.cpp`（`PdfFile.pro:234`）、WASM 专用 `FontsWasm.cpp`、OFDFile 全部 32 个源文件（`OFDFile.pro`）、`ProcessEnv.cpp`（`kernel.pro:126`）。
    - pass5：867 个源文件全部编译，WASM 链接成功（`drawingfile.wasm` 10,611,404 字节，官方 10,868,120），但拼接加载器时自检失败。
    - 原因：官方压缩时 Closure 把 IIFE 内所有函数声明提到了顶部（保留相对顺序），胶水代码因此分成两段：函数区（`locateFile` 到第一个后段模板函数 `CBinaryReader` 之前）和语句区（`var Module=` 到 preInit 后的 `run();`）。
    - 切分改为两段式，并断言边界唯一、顺序正确，且函数区内没有任何 075052dd 模板函数名。WASM 版去掉 137 个胶水函数，asm.js 版去掉 140 个；asm.js 版前段那些短名字函数（`pb`、`qb`…）已核实来自 `Common/js/polyfill.js`，属于模板，予以保留。
21. **drawingfile pass6 与差分测试：**
    - **pass6 成功（`drawingfile-build-pass6.json`）：** 两版各 867 个源文件，后处理计数与历史 after.py 一致。产物：`drawingfile.js` 115,294 字节（官方 114,976），`drawingfile.wasm` 10,611,404 字节，`drawingfile_ie.js` 18,989,147 字节。46 个导出签名与官方完全一致。
    - **测试样本：** 新增 `scripts/make_test_pdfs.py`，只用标准库生成确定的样本到 `build/wasm-source/test/pdf-inputs/`，不使用用户个人文件。
      - `document.pdf`：2 页，嵌入 OpenSans TrueType，含矢量图形、JPEG、URI 链接、书签目录。
      - `form.pdf`：文本框、复选框、便签注释。
    - **测试脚本：** `wasm_engine_harness.cjs` 加入 PDF 用例，`test_wasm_engines.py` 加入 drawingfile。拆分和另存为生成的 PDF 只比较重新打开后的渲染，原始字节以 `info_` 字段仅作记录。
    - **pass1：** 只有表单外观不同。原因是 `CAnnotAP::ToWASM`（`PdfAnnot.cpp:3591`）把外观位图的堆地址直接写进了结果。
    - **pass2（`drawingfile-functional-pass2.json`）：** 按格式解析后，用指针所指的 `4×宽×高` 像素哈希代替地址，WASM 与 asm.js 两版全部与官方一致；两边的独立检查（打开无误、生成的 PDF 可重开、存储写入与清空）也都通过。
    - **复核：** 需求文件、两个 `OpenOffice.exe`、upstream、官方 SDKJS 的 5 个 WASM 与 PDF 加载器哈希均未变。
    - **临时补丁程序：** 留在 `build/wasm-source/tmp/`，是一次性修改脚本用的，不参与构建。
22. **用户选择“修复后装配”（2026-11-04）：**
    - **更正上一轮判断：** 那两处字体查找代码其实包在 `#ifndef BUILDING_WASM_MODULE` 里。字体和 PDF 配方都定义了这个宏，所以字体引擎的 `image10.wmf` 输出是可信的；只有 2022 年那一代的 zlib 配方漏了这个宏。
    - **修复方式：** 给 zlib 配方补 `BUILDING_WASM_MODULE`（配方适配，不改上游源码）。在 zlib 范围内它还关闭了 CxImage 的异常处理，与字体引擎一致。
    - **结果（`zlib-build-pass8.json`、`zlib-functional-pass3.json`、`zlib-wmf-svg-fix.json`）：**
      - `image10.wmf` 不再中止；4 个 WMF 转 SVG 都与重建 fonts 逐字节相同。
      - GIF/JPEG 重新编码为 PNG 改为正常返回“无数据”，与官方和重建的 fonts 引擎一致，只有官方 2022 版 zlib 会抛异常。
      - zip 与其余图像结果仍与官方一致。fonts 无需重编。
23. **候选运行目录：**
    - 新增 `scripts/stage_wasm_candidate_runtime.py`，装配出 `build/full-source-run-wasm-candidate`（`candidate-runtime-full-source-run-wasm-candidate.json`，目录内标记 `openoffice-wasm-candidate.json`）。
    - 从已验收的 `build/full-source-run` 复制，不含其 `openoffice-profile`。替换前先确认 18 个原引擎文件与官方 SDKJS 逐字节相同。
    - 替换 5 个模块共 15 个文件；删除不再被引用的 `spell.js.mem`；保留官方 `fonts_native.js`、`drawingfile_native.js`。其余 20,956 个文件逐一核对与原运行目录相同。
    - 第一次装配的复核计数漏算了删除项，暂存目录移至 `build/wasm-source/failed/candidate-runtime-staging-pass1`。
    - DOCX 回归见第 24 条。
24. **候选运行目录的真实编辑器 DOCX 回归（2026-11-05）：通过（`evidence/wasm-source/candidate-docx-roundtrip-result.json`）。**
    - **准备：**
      - `run_full_source_gui_session.py` 加了可选 `--runtime`，非默认目录必须带候选标记；`verify_full_source_docx_sample.py` 加了可选 `--after`、`--marker`。不传参数时两者行为与原来相同，已验收结果复查仍通过。
      - 测试文档是 `fixtures/results/wasm-candidate-docx-roundtrip.docx`，从 `fixtures/generated/text-table.docx` 新复制。
    - **中断的一次：** 第一次会话 `wasm-candidate-docx-first` 启动后应用退出，进程以退出码 1 结束，没有正常关闭事件。文档已经加载完成但没有编辑，文件未变。保留为中断记录，换新标签重做。
    - **`wasm-candidate-docx-first-r2`：**
      - 用桌面操作工具点进正文，按 Ctrl+Home，输入标记“源码重建WASM编辑保存验证 2026-11-05”并回车。
      - 点程序的“保存”，界面确认保存完成；用标题栏关闭，关闭事件与已验收版一致，退出码 0。
    - **OOXML 独立检查（`candidate-docx-saved-semantics.json`）：** 4 项全过——包有效、只加一段标记、原段落和 2×2 表格保留、文件已改写。
    - **`wasm-candidate-docx-reopen`：**
      - 新进程加全新配置重开，截图 `reopen-window.jpg` 可见标记、原文、粗斜体和表格。
      - 由测试计时器正常关闭，退出码 0，无残留进程。
    - **副作用：** 桌面工具输入中文时经过剪贴板，用户剪贴板被替换成了标记文字。桌面操作授权只针对候选目录的 `OpenOffice.exe`（Windows 下要用 `OpenOffice.exe` 这个名字申请）。
    - **范围：** 只验证了一个 DOCX 在一个进程内的中文编辑、保存和重开。PDF、拼写、哈希、WMF/EMF 在界面中的路径没有测，复杂文档也没有测。
    - **默认入口：** 仍是已验收的 `build/full-source-run`。是否把候选目录设为默认入口，需要用户决定。
25. **设为默认入口（2026-11-05，用户要求“设为默认入口”）：**
    - 在候选目录做默认首页启动测试（`evidence/full-source-gui/wasm-candidate-default-home`）：退出码 0，引擎已连接，可选择本地文件。
    - README 的启动说明、验证命令和证据链接改为指向 `build/full-source-run-wasm-candidate`；构建边界改为“5 个 WASM 已重建，PDF 模板 JS 与两个原生桥 JS 取自官方”。`build/full-source-run` 与 `build/native-engine-run` 列为回退，原样保留。
    - 候选目录内的 `OPEN_OFFICE_THIRD_PARTY_NOTICES.md` 写的是“WASM 等预生成资产并非全部重编”，依然准确，未改，以免与验收记录的文件内容不一致。
    - `docs/feasibility/STATUS.md`、`TASK.md` 加了日期说明。脚本默认值（如 GUI 会话脚本默认运行 `build/full-source-run`）未改，需用 `--runtime` 指定默认入口。
26. **新建、另存为、同进程换文档（2026-11-06，用户要求“新建与另存为”）：**
    - **查源码定方案：**
      - 新建用 `CCefViewEditor::CreateLocalFile`，空白样本是运行目录的 `converter/empty/zh-CN/new.docx`。语言由 `InitAdditionalEditorParams(L"lang=zh-CN")` 决定，上游宿主也这样设。
      - 另存为走上游菜单命令同一路径：`ASC_MENU_EVENT_TYPE_CEF_EXECUTE_COMMAND_JS` 发送 `file:saveas`，到 web-apps `Desktop.js` 后调用 `asc_DownloadAs()`。编辑器随后发 `LOCALFILE_SAVE`，宿主回 `LOCALFILE_SAVE_PATH`；空路径表示取消。
      - 关闭最后一个浏览器会结束原生消息循环（`OnDestroyWindow` 计数到 0）。所以换文档时先在新视图里加载，新文档确认就绪后才 `DestroyCefView` 旧视图。
    - **顺带修复的缺陷：** 没有修改时点“保存”，编辑器直接忽略（`asc_isDocumentCanSave` 为假），不发任何事件。旧宿主会一直等到 180 秒超时，然后停止接受操作。现在同路径、无修改时直接报告“文档没有新的修改，无需再次写入。”，GUI 回归已验证。
    - **改动：**
      - `app/engine/office_engine.h/.cpp`：接口和契约注释。
        - `EngineCapabilities.saveAs`、虚函数 `canCreate(kind)`、`cancelSaveDestination()`、信号 `saveDestinationRequested`、`classifyFileName()`（只按扩展名）。
        - `requestOpen` 加 `discardCurrentChanges`；`requestCreate` 加 `title`、`discardCurrentChanges`。
      - `app/engine/onlyoffice_engine_adapter_native.cpp`：多视图模型。
        - 一个容器（`QStackedLayout`）里有当前视图、加载中的新视图和待销毁视图，事件按视图 ID 分流。
        - 新视图加载失败、超时或崩溃时只销毁它，原文档保留可用，不把会话标为故障；第一份文档的失败仍按原规则处理。
        - 旧视图销毁前先隐藏浏览器窗口，因为上游 `DoClose` 会把它挂到桌面。
        - 同一文件重复打开会被拒绝（避免文件锁冲突）；只允许保存为与文档相同的格式；目标文件夹必须已存在。
        - 完成事件带上真实的文档类型（原来固定报 Text）。启动检查加 `converter/empty/zh-CN/new.docx`。
        - 只开放新建文字文档。
      - `app/engine/onlyoffice_engine_adapter.h/.cpp`：不可用基线跟随新接口。
      - `app/ui/main_window.h/.cpp`：
        - 新增“另存为…”（Ctrl+Shift+S）、“编辑器”（从首页回到当前文档）。新文档命名为“文档1.docx”“文档2.docx”（按类型分别计数），首次保存弹出保存对话框（默认“文档”文件夹，自动补扩展名，覆盖时确认）。
        - 换文档前如有修改，提示“保存 / 不保存 / 取消”。选“保存”时，等保存完成且编辑器报告文档已干净后再继续，沿用关闭流程的等待和 5 秒超时。
        - 编辑器自己发起的保存（编辑器内 Ctrl+S、编辑器菜单另存为）也弹出同一对话框，取消时回告编辑器。
        - 提示框按钮改为中文（程序没有附带 Qt 翻译，原来显示 Save/Discard/Cancel；关闭提示同样受益）。
      - 测试：`tests/native/engine_contract_test.cpp`（21 项）、`tests/native/native_ui_test.cpp`（24 项，新增新建与首次保存、取消保存、另存为、换文档提示与失败保留、先保存再换、编辑器发起保存、未开放类型、中文按钮、首页状态）。
      - 新脚本 `scripts/stage_host_candidate_runtime.py`、`scripts/verify_host_saveas_session.py`；`scripts/run_full_source_gui_session.py` 支持宿主候选标记，按标记里的宿主哈希校验，并在 `session.json` 记录标记哈希。一次性补丁脚本在 `build/wasm-source/tmp/`。
    - **构建：** `build_full_source_host.cmd` 标签 `new-saveas-1`：编译通过，测试有 3 处失败，都是新代码的问题（未初始化时 `requestSave` 返回了线程错误；新建完成时先刷新标题、后记录名称），日志保留。`new-saveas-2`、`new-saveas-3` 全部通过。
    - **装配：** 两个候选目录都从默认入口复制（不含 profile），只替换 `OpenOffice.exe`。20,972 个文件中其余 20,971 个逐字节一致。装配记录在 `evidence/host-candidate/candidate-runtime-*.json`。
    - **真实编辑器回归（`host-saveas-session1`，宿主 `9119d202…`）：** 全部通过，见 `evidence/host-candidate/host-saveas-session1-result.json`，8 项检查。用桌面操作工具在同一个进程里依次：
      1. 新建 → 文档1.docx，输入第一段。
      2. 点“保存” → 系统保存对话框 → `fixtures/results/host-saveas-new.docx`。
      3. 输入第二段 → 另存为 → `host-saveas-copy.docx`，标题随之切换。截图 `evidence/full-source-gui/host-saveas-session1/saveas-window.jpg`。
      4. 回首页打开 `host-saveas-open-source.docx`（`text-table.docx` 的新副本）：同进程换文档，进程没有退出。
      5. 在它末尾输入“放弃的修改” → 新建 → 提示里选“不保存” → 文档2.docx。
      6. 编辑器内 Ctrl+S → 取消 → 再 Ctrl+S → `host-saveas-editor.docx`。
      7. 未修改时点“保存”，立即提示无需写入。
      8. 关闭窗口，退出码 0。
    - **核对结果：**
      - new 只含第一段；copy 含两段；editor 只含它自己那段。
      - 被“不保存”丢弃的源文档与原样本逐字节相同。
      - 事件日志：旧视图 1、2 各自退役并收到销毁事件；编辑器发起的保存位置请求 2 次、取消 1 次；8 个请求全部完成，无失败、无超时。
    - **回归中发现的问题：** 已在 r2 修正，CTest 覆盖。
      - 提示按钮是英文。
      - 新建完成时，首页选择卡片在没选文件时也显示“文件已选择 · 尚未打开”。
    - **r2 复查：** 用户拒绝了第二次屏幕授权，没有再申请。r2 只验证了启动和正常关闭（`host-saveas-r2-prompts`）：测试窗口用不带 `/F` 的 `taskkill` 发送关闭消息，没有打开过文档，退出码 0。
    - **副作用：** 中文和路径通过剪贴板输入，用户剪贴板被替换。
    - **未改动：** 默认入口、两个回退、需求原文的哈希均未变。
    - **未做：**
      - 新建表格、新建演示，以及 XLSX/PPTX 的打开。
      - 导出为其他格式（编辑器菜单里的 PDF 等导出会被取消）、多文档标签页。
      - 把候选设为默认入口（待用户决定）。
27. **r2 复查并设为默认入口（2026-11-06，用户选择“复查后设为默认”）：**
    - **复查授权：** 用户批准了对 `build/full-source-run-host-saveas-r2/OpenOffice.exe` 的屏幕控制。
    - **校验脚本：** `scripts/verify_host_saveas_session.py` 加了 `--prefix`、`--same-path-marker`、`--close-discarded` 三个参数。不加参数时行为不变。
    - **真实编辑器复查（`host-saveas-r2-recheck`）：** 8 项全过，见 `evidence/host-candidate/host-saveas-r2-recheck-result.json`。在同一进程里依次：
      1. 新建并首次保存，得到 `host-saveas-r2-new.docx`。
      2. 另存为 `host-saveas-r2-copy.docx`。
      3. 首页确认没选文件时显示“等待选择”（上一轮发现的问题已修正）。
      4. 打开 `host-saveas-r2-open-source.docx`（`text-table.docx` 的新副本）。
      5. **新增：** 另起一段输入“原路径保存验证”，点“保存”写回原路径。
      6. 再改动后新建，提示按钮为“保存 / 不保存 / 取消”，选“不保存”。截图 `evidence/full-source-gui/host-saveas-r2-recheck/replace-prompt-chinese.jpg`。
      7. 编辑器内 Ctrl+S：先取消，再保存为 `host-saveas-r2-editor.docx`。
      8. 无修改时保存，立即提示无需写入。
      9. **新增：** 输入“关闭时放弃”后关闭窗口，关闭提示也是中文按钮，选“不保存”，退出码 0。
    - **文件核对：**
      - 原路径保存的文档只多了一段标记，原段落和表格单元格都在；之后被“不保存”丢弃的修改没有写入。
      - 关闭时放弃的文字不在 editor 文件里。
      - 两个旧视图都退役并销毁，没有失败或超时。
    - **首页启动测试（`host-saveas-r2-default-home`）：** 9 秒后由计时器正常关闭，退出码 0；引擎已连接，可选择本地文件。
    - **设为默认：**
      - README 的简介、启动步骤、PowerShell 命令、目录来历、未开放功能、证据与回退列表都改为以 `build/full-source-run-host-saveas-r2` 为默认入口，并写清新建、另存为、换文档的用法。
      - `build/full-source-run-wasm-candidate` 改列为回退，原样保留。
      - `scripts/stage_host_candidate_runtime.py` 的说明补了“源目录是 WASM 候选”。
      - 默认值没改：GUI 会话脚本的默认运行目录仍是 `build/full-source-run`，需用 `--runtime` 指定。
    - **副作用：** 中文和路径通过剪贴板输入，用户剪贴板被替换。复查期间桌面上另有一个资源管理器窗口，未操作它。
    - **未改动：** 两个回退目录与需求原文。
28. **便携压缩包与安装程序（2026-11-06）：**
    - **用户要求：** 先问怎么打开软件、在哪找安装包。我说明当前没有安装包，并提出打 zip，用户同意。随后用户明确：“我要的是已经编译过的软件安装包”。本机没有 Inno Setup、NSIS、WiX、Qt 安装器框架；Windows 自带的 IExpress 应付不了 1.6 GB、两万多个文件。所以提出三种做法，用户选“下载 Inno Setup 做”。
    - **便携 zip（`scripts/package_portable_zip.py`）：**
      - 产物 `dist/OpenOffice-portable-win64-20261106.zip`，757,500,827 字节，SHA256 `5874d211…2304`。
      - 内容：默认入口原样（不含 profile）放在 `OpenOffice/` 下，另加 `使用说明.txt`。
      - 校验：逐项 CRC 与大小比对通过。解压到 `build/portable-check/` 后，用最精简的 PATH、换一个工作目录启动：引擎已连接，在程序文件夹里自动建了 profile，退出码 0。
      - 记录在 `evidence/portable/OpenOffice-portable-win64-20261106.json`。
    - **依赖检查：** 读了全部 EXE/DLL 的导入表（临时脚本 `build/wasm-source/tmp/pe_imports.py`）。目录外只缺 Windows 10/11 系统 DLL 和 VC++ 运行库（`msvcp140*`、`vcruntime140*`，69 个文件依赖）；目录里不带运行库。最长相对路径 121 字符，没有非 ASCII 文件名。
    - **Inno Setup 6.7.4：**
      - 官网下载页链接到 GitHub 不可修改的发布 `is-6_7_4`。官网同时推荐 7.1.1，因用户批准的是 6，只用 6.7.4。
      - 下载到 `dependencies/innosetup-6.7.4/download/`，SHA256 `a5499293…0e8c` 与 GitHub 公布值一致；Authenticode 有效，发布者 Pyrsys B.V.，与官网说明一致。
      - 用其官方脚本里的便携模式安装到 `install/`（`/PORTABLE=1 /CURRENTUSER /VERYSILENT /NOICONS`）：无卸载程序、无卸载登记、无快捷方式。日志 `install.log`。
    - **中文向导：** Inno Setup 6.7.4 官方语言里没有简体中文。我把 `Default.isl` 的 296 条全部翻译为 `installer/ChineseSimplified.isl`，核对过键名一一对应、`%1`/`[name]` 占位符一致，没有下载第三方译文。
    - **VC++ 运行库：**
      - 本机 VS 带 14.44 与 14.51 两版。选 14.51.36231 目录下的文件（版本 14.51.36247），与本机系统装的完全相同。
      - 依据微软 VS 2026 Distributable Code 清单：`VC\Redist` 下文件（`debug_nonredist` 除外）可不加修改地随程序分发。
      - 只打包被导入的 5 个文件，放在 `{app}` 和 `{app}\converter` 各一份；签名均有效。
    - **安装脚本 `installer/OpenOffice.iss`：**
      - 按当前用户安装（`PrivilegesRequired=lowest`，默认 `%LOCALAPPDATA%\Programs\OpenOffice`），因为程序把 profile 写在自己文件夹里，安装目录必须对用户可写。
      - 只允许 x64、Windows 10 及以上；安装前显示 `installer/安装前说明.txt`。
      - 开始菜单建“Open Office”和卸载项，桌面快捷方式可选；装完可直接运行。
      - 文件用 lzma2/max 固实压缩；卸载时保留 `openoffice-profile`。
      - `.iss`、`.isl`、说明文本由构建脚本补 UTF-8 BOM（否则 Inno Setup 按 ANSI 读取）。
    - **构建（`scripts/build_installer.py`）：**
      - 先检查编译器签名、默认入口宿主哈希、运行库签名与版本。
      - 编译用时 216 秒。产物 `dist/OpenOffice-Setup-0.1.0-dev-20261106-win64.exe`，594,438,784 字节，SHA256 `9c6b4d02587407a8f9aac6f917e2c980fedd6d25e66a4f5f145baa3839242763`，没有签名。
      - 编译日志与记录在 `evidence/installer/`。
    - **第一次测试未通过（保留记录）：** 安装、逐文件比对、启动、卸载都正常，但有两项检查没过，都是测试脚本自身的问题：
      - 查询进程加载了哪个运行库的 PowerShell 命令，被字符串拼接多带了一个 `}`，返回空。
      - 安装后立即查卸载登记项没查到。安装日志显示已创建，原因未能查明。
      - 修正后加了 `--retest`（复用同一安装程序，按记录核对哈希，不重新编译），查询登记项改为最多等 60 秒。
    - **重测 `retest-1`：通过（`evidence/installer/OpenOffice-Setup-0.1.0-dev-20261106-win64-retest-1.json`）。**
      - 静默安装到 `build/installer-check/…-retest-1/app`，不建快捷方式，用时 50 秒，安装结束时已能查到登记项。
      - 20,985 个文件与源文件逐个 SHA256 一致，多出的只有 `unins000.exe/.dat`。
      - 用最精简的环境启动：引擎已连接，退出码 0；5 个运行库都从安装目录加载。
      - 静默卸载后登记项已移除，只剩程序生成的 `openoffice-profile`；开始菜单没有残留。
    - **未删除：** 两个测试安装目录（`build/installer-check/` 下，只剩 profile）和 `build/portable-check/` 的解压副本都保留了，没删。
    - **未做：** 在其他电脑或干净虚拟机上安装；代码签名；SmartScreen 信誉。

29. **AI 助手：接口与悬浮球（2026-11-06～07）：**
    - **用户要求的演变：** 详见第 2.4 节，按顺序为：
      1. 先做接口，并做一个高级的艺术图案（定为助手界面的视觉设计，先不接模型）。
      2. 模仿苹果的样式和动效；后来澄清只借鉴细节和设计、不模仿美术。
      3. 助手是一个球；历史对话要有背景；阴影要柔和、背景用连续曲率。
      4. 要像苹果一样高级；加强与背景的对比；暗色模式下文档页面太刺眼。
      5. 可随意摆放、随文档页面显示、限制在窗口内。
    - **命令接口：**
      - `app/assistant/assistant_commands.*`：8 条命令。
        - 宿主侧：`assistant.listCommands`、`document.status`、`document.create`、`document.save`。
        - 编辑器侧：`text.insert`、`selection.getText`、`edit.undo`、`edit.redo`。
      - 严格的参数校验：多余、缺失、类型错误、超长都拒绝。来源标记为 user/assistant/external/unknown，不猜。`commandCatalogJson()` 生成 MCP `tools/list` 形式的清单，但还没有 MCP 服务。斜杠指令支持中英文别名和全角斜杠。
      - 宿主侧命令复用窗口原有流程，保存、不保存的提示仍由用户决定。编辑器侧命令走新增的 `OfficeEngine::requestEditorCommand` / `editorCommandFinished`。
      - 原生实现：用 `ExecuteEditorScript` 执行编辑器自己导出的 API（`asc_PasteData`、`asc_GetSelectedText`、`Undo`/`Redo`）。脚本参数全部转成纯 ASCII 的 JS 字面量。编辑器通过 `AscDesktopEditor.execCommand("openoffice:command")` 回报，宿主按请求编号匹配；10 秒没回报按超时处理，不把会话标为故障。
      - 命令日志 `assistant-commands.jsonl` 写在 profile 目录，只记时间、来源、命令名和结果码，不记正文；`verify_assistant_session.py` 会核对这一点。
    - **悬浮球（`app/ui/assistant_ball.*`）：**
      - 是主窗口拥有的独立透明小窗口，所以能浮在嵌入的 CEF 编辑器上面。
      - 用独立窗口还有一个原因：最早的侧边面板版里，点了 Qt 输入框后 Win32 键盘焦点仍留在 CEF 窗口，打的字进了文档。侧边面板源码移到 `build/wasm-source/tmp/superseded-assistant-panel/` 保留。
      - 只在打开文档的编辑页面显示。在文档区域内可任意摆放、不吸边；拖出区域会弹回边缘内；位置按比例记，窗口缩放后保持相对位置。
      - 点击展开输入胶囊，按位置自动选择向左或向右、向上或向下；点别处或按 Esc 收起。对话历史在一张跟随主题的连续曲率卡片上。
    - **视觉（`app/ui/assistant_art.*`，全部自绘、原创图案）：**
      - 玻璃球：菲涅尔边缘、镜面高光、底部焦散光斑；内有三片弧形玻璃叶瓣（蓝、薄荷绿、琥珀，对应文档、表格、演示）和发光球心。
      - 白底上加一圈均匀的蓝色光晕和接触投影，提高辨识度；执行中有渐变弧线扫过。
      - 连续曲率圆角按 Figma 公开的 corner smoothing 构造实现，平滑度 0.6。阴影用三遍盒式模糊近似高斯，并缓存结果。
      - 弹簧缓动；系统关闭动画效果时（`SPI_GETCLIENTAREAANIMATION`）全部静止。
      - 预览图在 `docs/design/`，由测试用同一套绘制代码导出。
    - **深色外观同步到编辑器：**
      - 新增 `OfficeEngine::setEditorAppearance(bool)`。原生侧调用 web-apps 的 `Common.UI.Themes`：切深色时记住当前浅色主题、换成配套的深色主题（White 配 Night，其它配 Dark），并打开 `setContentTheme('dark')` 暗色文档；切回时恢复原主题。
      - 新文档加载完成后也会套用。只改显示，不改文件。样式库预览格仍是编辑器自己的白底渲染。
    - **过程中修掉的问题：**
      - 重叠命令被拒时清掉了正在执行的状态。
      - 原生侧在无可编辑文档时也报告支持编辑器命令。
      - 气泡颜色不随主题、气泡过窄。
      - 球靠上时向上展开、伸出窗口。
    - **候选目录：** 都从 `build/full-source-run-wasm-candidate` 复制，只替换宿主。
      - `-assistant`：侧边面板版，有焦点缺陷。
      - `-assistant-r2`：修了焦点的侧边面板版，已作废。
      - `-assistant-ball`、`-ball-r2`～`-r6`：悬浮球各轮迭代。
      - `-ball-r7`：当前推荐。
      - `-ball-r8`：可拖出窗口的版本，是对用户意思的误解，作废；源码已恢复到 r7。
      - 两个中途中断或停掉的暂存目录 `build/.full-source-run-assistant-r2.staging-*` 按规矩保留，没有删。
    - **验证：**
      - CTest：命令接口 15 项、契约 21 项、界面 31 项，全过。
      - 真实编辑器会话（`evidence/host-candidate/*-result.json`）：`assistant-ball-session1`、`-r2-session`、`-r3-session`、`-r5-session`、`-r6-session`（深色）、`-r7-session`，各 6 项全过。`-r4-session` 只完成了插入、撤销、重做、读取选中：桌面工具误操作把测试样本内容替换了，已选“不保存”关闭，样本哈希未变。
      - r7 截图：拖到侧边栏后弹回、放在页面中间停住、回首页隐藏。
    - **测试工具的注意事项：**
      - 中文输入法开着时，桌面工具逐字敲中文或英文都可能乱码；改用剪贴板粘贴，用户剪贴板会被替换。
      - 每次工具调用后 Claude 窗口会抢回焦点，所以点击和输入要放在同一批操作里。
    - **未改动：** 默认入口、各回退目录、需求原文的哈希均未变。

30. **设为默认入口（2026-11-07，用户要求“设为默认入口”）：**
    - **首页启动测试（`assistant-ball-r7-default-home`）：** 9 秒后由计时器正常关闭，退出码 0；引擎已连接，可选择本地文件，宿主 `039299d6…`。
    - **README：** 简介、默认入口说明、启动步骤（加了"AI 助手"一步）、PowerShell 命令、AI 助手一节、回退列表、脚本表都改为以 `build/full-source-run-assistant-ball-r7` 为默认入口。
    - **回退：** `build/full-source-run-host-saveas-r2` 改列为回退，原样保留。
    - **安装包：** 另一个会话生成的安装包和便携包装的仍是 r2，没有重新生成，README 已写明。
    - **未改动：** 各回退目录、安装包与需求原文。

31. **用默认入口 r7 重新生成安装包（2026-11-07，属于用户“做完后……”要求的一部分）：**
    - **命令：** `python -I scripts/build_installer.py --test`。`build_installer.py` 的默认来源改成 `build/full-source-run-assistant-ball-r7`，并新增 `--source` 参数。
    - **产物：** `dist/OpenOffice-Setup-0.1.0-dev-20261107-win64.exe`，594,548,035 字节，SHA256 `219a8ae236d7ef9fd2a487e5c8cb0144f2f43a3bf92c7722dd6cf2afc8c00ccf`，编译 196 秒，未签名。记录在 `evidence/installer/OpenOffice-Setup-0.1.0-dev-20261107-win64.json`。
    - **本机测试通过：**
      - 静默安装到 `build/installer-check/OpenOffice-Setup-0.1.0-dev-20261107-win64`，用时 45 秒，退出码 0，能查到卸载登记项。
      - 20,985 个文件与来源逐个一致，多出的只有 `unins000.exe/.dat`。
      - 启动：引擎已连接，退出码 0。
      - 静默卸载后登记项移除，profile 以外没有残留。
    - **未删除：** 测试安装目录保留。
    - **未做：** 便携包没有重新生成（仍是 r2）；没在别的电脑上装过；没签名。

32. **本地 AI：接入 Ollama（2026-11-07，用户要求“尝试先接入本地 ollama……做好通用性适配，让什么也不会的小白也能快速使用”）：**
    - **新代码：**
      - `app/assistant/ollama_client.*`：Ollama REST 客户端。
        - 用到 `/api/version`、`/api/tags`、`/api/chat`（流式 NDJSON，含 `tool_calls`）和 `/api/pull`（流式进度）。
        - 只连本机回环地址，`QNetworkProxy::NoProxy`。地址取 `OPEN_OFFICE_OLLAMA_URL`，再看 `OLLAMA_HOST`，不是本机地址一律忽略，默认 `http://127.0.0.1:11434`；`0.0.0.0` 按本机处理。
        - 带 `remote_host`/`remote_model` 或名字以 `:cloud` 结尾的云端模型直接丢掉。
        - 内存用 `GlobalMemoryStatusEx` 读取。
        - 选模型 `pickInstalledModel`：能调用工具 +100，qwen +30、glm +25、deepseek +20、gpt-oss +18、llama/gemma/mistral +10，大小（到 9 GB 为止）最多 +20；超过内存 55% 和嵌入模型不选。
        - 推荐下载 `recommendDownload`：内存不到 7.5 GB 用 `qwen3:1.7b`，不到 15 GB 用 `qwen3:4b`，否则 `qwen3:8b`。
      - `app/assistant/local_assistant.*`：状态机，状态为 未检测 / 检测中 / 未安装 / 未运行 / 无模型 / 下载中 / 就绪 / 思考中。
        - 找 Ollama 程序：`%LOCALAPPDATA%\Programs\Ollama\ollama app.exe`、`%ProgramFiles%\Ollama`、PATH。“启动 Ollama”用 `QProcess::startDetached`。
        - 选中的模型记在 `QSettings`（`Open Office Project/Open Office` 的 `ai/model`）。
        - 中文系统提示里带文档名、类型和是否有未保存修改；历史最多 16 条；一次只执行一个工具，最多 4 轮。
        - gpt-oss 用 `think: "low"`，其他推理模型关掉推理以加快回答。
        - 命令目录转成 Ollama 工具（`.` 换成 `_`，不含 `assistant.listCommands`）。执行结果以 `role: tool` 消息回给模型。
      - 悬浮球（`assistant_ball.*`）：
        - 新增带按钮的卡片 `showCard`，每张卡的按钮只能点一次。
        - 流式回复 `beginReply/appendReply/replaceReply/endReply`。
        - 欢迎区状态行 `setStatus`。
        - 原“重做”快捷按钮换成“本地 AI”。
        - 不以 / 开头的话交给本地 AI，原来“没有发送到任何地方”的回复去掉。
      - 主窗口（`main_window.*`）：
        - 球第一次展开时才检测 Ollama，不在启动时检测。
        - 按状态给出卡片：未安装 → 打开 `https://ollama.com/download/windows` + 重新检测；未运行 → 启动 Ollama + 重新检测；无模型 → 下载推荐模型（写明大小）+ 重新检测；就绪 → 可改用本机其他模型。
        - 检测中提的问题，检测完自动回答。
        - 模型提出的 `text.insert`、`document.save`、`document.create` 先出确认卡片（执行 / 不要）。读取类命令直接执行；不认识的命令交给校验拒绝并回告模型。
        - 命令结果回给模型；“执行中”状态同时考虑命令和模型。
      - CMake：`office_assistant` 加入两个新文件并链接 `Qt6::Network`。运行目录本来就有 `Qt6Network.dll`。
    - **测试：**
      - `tests/native/fake_ollama.h`：用 `QTcpServer` 模拟 Ollama，记录每个请求体。
      - `assistant_test` 新增 7 项：
        - 地址只认本机；
        - 按内存选模型和推荐下载；
        - 工具清单与命令目录一致；
        - 连不上时进入“未安装/未运行”；
        - 完整对话：云端模型被过滤；首个请求带文档上下文、工具、`think:false`；工具调用变成 `text.insert` 提议；结果以 tool 消息回传后流式收尾；
        - 拒绝执行会告诉模型，gpt-oss 用 `think:"low"`；
        - 只有嵌入模型时进入“无模型”，且不会自动下载。
      - `native_ui_test`：
        - 新增“模型改文档必须先确认”：执行后引擎才收到命令；点“不要”引擎收不到。
        - 原自由文本用例改为期望出现 Ollama 配置卡片。
        - 测试启动时把 `OPEN_OFFICE_OLLAMA_URL` 指向一个没有监听的本机端口。
      - 构建 `local-ai-1` 编译失败：`QPointer<QNetworkReply>` 只有前置声明。失败记录保留，改为包含头文件后，`local-ai-2` 通过：契约 21、界面 32、助手 22，共 75 项。
    - **候选目录：** `build/full-source-run-local-ai`，由 `stage_host_candidate_runtime.py` 从 `build/full-source-run-wasm-candidate` 复制，只换宿主（`3eb9a92a…`），记录在 `evidence/host-candidate/candidate-runtime-full-source-run-local-ai.json`。
    - **真实编辑器验证（这台电脑：内存 31.5 GB，Ollama 0.40.15，本机有 `gpt-oss:20b`、`granite4.1:3b` 和云端 `deepseek-v4-pro:cloud`）：**
      - `local-ai-session1`：自动选中 `gpt-oss:20b`，云端模型没出现。
        - 提问“请在光标处插入这句话，原样插入，不要加标点：你好，本地 AI 助手”后，出现确认卡片，点“执行”插入，模型随后说明结果；再用 `/保存` 保存。
        - `verify_assistant_session.py` 6 项全过（`evidence/host-candidate/local-ai-session1-result.json`）：日志里 `text.insert` 来源为 `assistant`、`document.save` 来源为 `user`；日志里不含正文；保存的文档在原内容后多了这一段。
        - 对话里还有一条不是本次操作发出的“你好”及回答，推测是用户在两次操作之间自己试用的。
      - `local-ai-session2`：把地址指向没有监听的端口启动。欢迎区显示“Ollama 已安装，但现在没有运行”，提问后出现“启动本地 AI 引擎”卡片，不编造回答。没点“启动 Ollama”；样本未改动，哈希与原始样本相同。
      - `verify_assistant_session.py` 新增 `--editor`、`--host`、`--from-assistant` 参数，默认行为不变。
    - **测试工具的注意事项：**
      - `open_application("Openoffice")` 会另开一个 `build/full-source-run-wasm-candidate` 的实例；已用 WM_CLOSE 正常关闭，它没有打开文档。
      - 把窗口提到前台用 PowerShell `AppActivate(进程号)`；之后球会收起，要在同一批操作里重新展开。
    - **未做：**
      - 没在没装 Ollama 的电脑上走过新手流程；“打开下载页”“下载模型”“启动 Ollama”按钮没在真实界面点过（只有单元测试）。
      - 没有设为默认入口，安装包里没有这个版本。
      - 还没有 MCP 服务、记忆和风格学习。
    - **未改动：** 默认入口 r7、各回退目录、两个安装包、需求原文的哈希均未变。

33. **把本地 AI 版设为默认入口（2026-11-07，用户要求“设为默认入口”）：**
    - **首页启动测试（`local-ai-default-home`）：** 9 秒后由计时器正常关闭，退出码 0；引擎已连接，可选择本地文件，宿主 `3eb9a92a…`。
    - **README：** 简介、默认入口说明（加了本地 AI 的验证记录）、启动步骤、PowerShell 命令、目录来历、AI 助手一节、回退列表、脚本表都改为以 `build/full-source-run-local-ai` 为默认入口。
    - **脚本：** `scripts/build_installer.py` 的默认来源改为 `build/full-source-run-local-ai`。
    - **回退：** `build/full-source-run-assistant-ball-r7` 改列为回退，原样保留。
    - **安装包：** 没有重新生成。现有 `…-20261107-win64.exe` 装的是 r7（不含本地 AI），README 已写明。
    - **未改动：** 各运行目录、两个安装包、便携包与需求原文。

34. **用本地 AI 版重新生成安装包（2026-11-07，用户要求“重新生成”）：**
    - **命名：** 当天已有 `…-20261107-win64.exe`（r7），脚本按规矩拒绝覆盖。给 `scripts/build_installer.py` 加了 `--same-day N`（N ≥ 2），日期后加 `-N`，安装程序里的版本说明也随之带编号。
    - **命令：** `python -I scripts/build_installer.py --test --same-day 2`，来源是默认入口 `build/full-source-run-local-ai`（宿主 `3eb9a92a…`）。
    - **产物：** `dist/OpenOffice-Setup-0.1.0-dev-20261107-2-win64.exe`，594,635,602 字节，SHA256 `aa91dbeba5dbd7eda1796a8669c5d3005a15e6b798b45b81dc3f7ea18afc2656`，编译 183 秒，未签名。记录在 `evidence/installer/OpenOffice-Setup-0.1.0-dev-20261107-2-win64.json`。
    - **本机测试通过：** 静默安装 44 秒、退出码 0；20,985 个文件逐个一致，多出的只有 `unins000.exe/.dat`；启动时引擎已连接、退出码 0；静默卸载后登记项移除，profile 以外没有残留。
    - **未做：** 便携包没有重新生成；没在别的电脑上装过；没签名。
    - **未改动：** 两个旧安装包、各运行目录、需求原文。

35. **代码放进 git、准备 GitHub 仓库（2026-11-07，用户要求“把代码放入 git 和在 GitHub 建立仓库”）：**
    - **用户的选择（问答）：** 公开并加 AGPL-3.0；仓库名 `open-office-desktop`（避开 Apache 的 OpenOffice 商标）；放代码、文档和 5 MB 以下的证据；提交邮箱用 GitHub 隐私邮箱（全局 git 邮箱像手机号，不公开）。
    - **本机工具：** Git 2.55 已装，全局身份 `rzk` 保持不动；没有 GitHub CLI（`gh`），也没有安装。仓库在内置浏览器里建。
    - **新文件：**
      - `LICENSE`：标准 AGPL-3.0 原文。取自本地 ONLYOFFICE 源码的 LICENSE 前 661 行（7 个子仓库的 LICENSE 完全相同），换成 LF 后 34,523 字节，SHA256 以 `0d96a4ff` 开头，与 FSF 的 `agpl-3.0.txt` 一致。ONLYOFFICE 在后面附加的版权和附加条款没有放进本项目的 LICENSE。
      - `licenses/ONLYOFFICE-LICENSE.txt`：ONLYOFFICE 的完整 LICENSE（AGPL-3.0 加 Ascensio 附加条款），逐字节复制，因为安装包分发了 ONLYOFFICE 组件。
      - `.gitignore`：排除 `build/`、`dist/`、`upstream/`、`dependencies/`、`.library-handoff-*/`，以及 evidence 里的两个下载残包目录和 5 个超过 5 MB 的文件。
      - `.gitattributes`：`* -text`，所有文件按字节原样存，不转换换行（证据里记了脚本和样本的 SHA256，本文也必须保持 LF）。
    - **README：** 安装一节改为第二次生成的安装包，并写明安装包不进 git；新增“许可证”一节，按 ONLYOFFICE 附加条款列出署名、修改说明、界面声明和商标要求。
    - **本地仓库：** `git init -b main`，暂存 763 个文件，约 6.8 MB（压缩后），最大单个文件 4.2 MB。扫描暂存内容：没有 GitHub/OpenAI/AWS 密钥或私钥；“password”“token”只出现在 ONLYOFFICE 文件名、构建日志和哈希测试用例里；没有用户的邮箱或手机号。约 23 个证据文件里的本机路径含 Windows 用户名 `18268`，用户已知情并选择公开。
    - **未完成：** 内置浏览器里 GitHub 还没登录（需要用户自己登录），所以还没查到隐私邮箱，也还没提交、建仓库、推送。

36. **GitHub 仓库建好并推送（2026-11-07，接第 35 条；用户登录 GitHub 后说“继续”）：**
    - **账号：** 内置浏览器里登录的是 GitHub 账号 `renzhekai`。隐私邮箱 `279273193+renzhekai@users.noreply.github.com` 只写进本仓库的 `git config --local user.email`；全局 git 配置和 GitHub 账号的邮箱隐私设置都没改。
    - **首次提交：** `ac630cf`（“Open Office：首次提交”），763 个文件，作者 `rzk <隐私邮箱>`，带 Claude 共同作者行。
    - **建仓库：** 在 github.com/new 建了 `renzhekai/open-office-desktop`：公开，无描述，不让 GitHub 生成 README、.gitignore、许可证。第一次输入仓库名时页面元素没初始化，文字没进输入框，页面也被切到了仓库列表（可能是用户在浏览器里点了）；重新打开后用表单填写，没有建出别的仓库。
    - **推送：** `git remote add origin https://github.com/renzhekai/open-office-desktop.git`，`git push -u origin main` 成功（Git Credential Manager 已有凭据，没弹窗）。远端 `main` 与本地同为 `ac630cf…`。
    - **网页核对：** 仓库显示为 Public，GitHub 识别出 AGPL-3.0 许可证，README 正常显示。
    - **之后的规矩：** 每次更新都提交并推送（已写进“维护规则”）。

37. **办公助手：常用活一键完成（2026-11-08，用户要求“结合实际来制作，在用户的角度看问题”）：**
    - **原来的问题（从用户角度）：** 模型看不到文档内容；只会在光标处插纯文本，模型写的 `#`、`**` 会原样进文档；不能改选中的文字；什么都要自己写提示词；每次操作要“模型 → 工具 → 模型”两轮。
    - **先查清编辑器能做什么（调试通道，只用于开发）：**
      - 一次性的实验 profile 里写 `data/settings.xml` 的 `ascdesktop-support-debug-info-keep=1`，ONLYOFFICE 自己就会打开 127.0.0.1:8080 调试端口；`build/wasm-source/tmp/devtools_probe_launch.py` 启动这种实例，`cdp_eval.mjs`（Node 自带 WebSocket）在 `frameEditor` 里执行脚本。正式运行目录和用户 profile 都没改。
      - 实测结论：`AscBuilder.Word.Api.GetDocument()` 能读全文；`ToMarkdown` 在有选区时只转选区，读全文要逐段读；`_pluginMethod_PasteHtml` 能把 `<h1>`、列表、表格贴成真正的样式；`pluginMethod_ReplaceTextSmart` 替换选区时保留粗斜体，新段落比选中段落少时会留空段（这时改用 HTML 粘贴）；纯文本粘贴会丢格式；`logic.Search` + `ReplaceSearchElement` 能查找替换；每种操作都只占一步撤销。
    - **新代码：**
      - `app/assistant/markdown_html.*`：模型写的 Markdown 转成编辑器能粘贴的 HTML（标题、段落、粗斜体、列表、表格、代码），文字全部转义，去掉 `<think>`；`cleanRewrite` 去掉改写结果里的“以下是……：”开头、整段引号和 Markdown 符号。
      - `app/assistant/assistant_tasks.*`：15 个任务——选区 6 个（润色、纠错、精简、扩写、正式、翻译，翻译自动判断方向）、全文 3 个（总结、待办表格、校对）、起草 6 种（通知、会议纪要、工作总结、邮件、请假条、活动方案，没给的信息用【】标出）。校对要求结构化输出，`parseCorrections` 只保留文档里真找得到、确实改了、长度合理、不重复的条目，最多 30 条。文档超过 12000 字只发前面部分并告诉模型；上下文长度按内容估算（4096 到 32768）。
      - 命令目录：新增 `selection.replace`（可带 `expected` 核对原文）、`document.getText`、`document.replaceText`；`text.insert` 增加 `format`（plain / markdown）和 `position`（cursor / after），上限 20000 字；参数类型新增“选项”。
      - 引擎侧：每条编辑器命令有自己的参数表并再校验一次；新脚本见上；超时改为 15 秒。`build/wasm-source/tmp/check_editor_scripts.py` 用 Node 检查脚本语法，`run_editor_scripts.py` 把宿主源码里的脚本原样拿到真实编辑器执行。
      - `LocalAssistant`：`runTask` 一次生成、不带工具、流式；`warmUp` 在打开球时预先装载模型（同一模型 10 分钟内不重复）；请求都带 `keep_alive: 30m` 和 `num_ctx`；系统提示改为“附有文档内容和选区”，并说明每个工具什么时候用。
      - 窗口：为 AI 做的读取不弹气泡（仍记日志）；读取和用户命令撞上时排队，用户自己的两条命令仍然互斥；打开球时读选区决定按钮；直接提问前先读全文和选区一起发给模型；结果卡片按任务给出替换、插入、复制、重写；校对结果逐条可改，也可全部改正。
      - 悬浮球：尺寸 500×580；输入框上方常驻一排随情况变化的按钮和说明；起草模式（Esc 退出）；回复里的 Markdown 显示成格式；校对列表卡片。
    - **测试：** 助手 28 项、界面 33 项、契约 21 项。新增端到端测试：选中润色 → 替换原文（带 expected）、全文校对 → 只给文档里有的错 → 改一条、起草通知 → 带格式插入（HTML 里有 `<h1>`）。
    - **候选：** `build/full-source-run-office-ai`（宿主 `0def1f43…`，构建 `office-ai-3`）。
    - **真实会话 `office-ai-session1`：** 打开球后按钮正确（起草…、总结全文、提取待办、全文校对、本地 AI）；点全文校对后 gpt-oss:20b 6 分钟没出结果，关闭会话（样本未保存，哈希未变）。原因见第 38 条。
    - **未改动：** 默认入口、各回退目录、安装包、需求原文。

38. **慢的原因和改进（2026-11-08，用户：“好慢啊”）：**
    - **查明原因：**
      - 这台电脑：内存 31.5 GB，显卡 RTX 5070 Ti Laptop 12 GB。原来只按内存选模型，选中了 gpt-oss:20b（13 GB）。Ollama 只能把其中 9.6 GB 放进显卡，其余在处理器上算，实测每秒约 0.8 个词，两句话的校对要 150 秒。
      - gpt-oss 不能关掉推理，加上结构化输出（`format`）时整个请求卡住，6 分钟没有结果，还挡住了后面的请求。
      - 另一个模型 granite4.1:3b 很快（4.6 秒），但中文弱，校对找不出错。
    - **用户的决定：** 同意下载 qwen3:8b；随后要求删除中文很差的模型、新模型放 D 盘；之后说不要关闭 TUN、跳过下载这步。
      - 已通过 Ollama 接口删除 granite4.1:3b（D:\models 从 15 GB 降到 13 GB）。
      - Ollama 本来就设置了用户环境变量 `OLLAMA_MODELS=D:\models`，C 盘的模型目录是空的，所以新模型本来就会下到 D 盘；没有改任何设置。
      - 下载 qwen3:8b 失败：`redirect target not allowed: …r2.cloudflarestorage.com resolves to non-public 198.18.1.56`。Clash Verge 的 Fake-IP 模式把模型库的下载地址解析成 198.18.x.x，Ollama 出于安全拒绝下载。没有改代理和网络设置；用户说稍后自己处理。
    - **改进（候选 `-r2` 宿主 `4dcf47f8…`，`-r3` 宿主 `76ab8d1a…`）：**
      - `totalVideoMemory()` 用 DXGI 读最大独立显卡的显存（小于 3 GB 视为没有）；`runsSlowly()`：放不进 85% 显存的模型（没有显卡时大于 3.5 GB 的）算慢。
      - `pickInstalledModel` 加入显存：放得进显卡 +60、放不进 -60，gpt-oss -25，大小加分到 40。这台电脑上装了 qwen3:8b 就选它，只有 gpt-oss 和 granite 时选 granite，24 GB 显卡上选 gpt-oss。
      - `recommendDownload` 按显存：7.5 GB 以上 qwen3:8b，4.5 GB 以上 qwen3:4b，没有显卡时按内存 qwen3:4b 或 1.7b。
      - 慢模型：状态行加“较慢”；回答（或任务）结束后每次会话弹一次“回答有点慢？”，说明原因并给“下载 X”或“改用 X”；“本地 AI”卡片里也有。实测速度低于每秒 5 个词也算慢（来自 Ollama 的 `eval_count / eval_duration`）。
      - 等待：“正在思考… N 秒”，超过 15 秒附说明；本地 AI 工作时发送键变成 ■，点一下停止，显示“已停止。”和“重试”。
      - gpt-oss 这类停不了推理的模型不再使用结构化输出。
      - 下载失败用中文说明：Fake-IP / 内网地址、磁盘满、找不到模型、网络不通各给一句可以照做的话。下载成功后自动改用新模型。
    - **测试：** 助手 30 项（新增：按显存选模型和推荐、下载失败说明、停止、gpt-oss 不用结构化输出）、界面 33 项、契约 21 项，共 84 项全过。
    - **真实会话 `office-ai-session2`（候选 r2，样本 `office-ai-sample-2.docx`）：**
      - 选中一句话后打开球：状态“本地模型 gpt-oss:20b · 只在本机运行 · 较慢”，按钮变成润色、纠错、精简、扩写、正式、翻译，说明行显示选中的字数和开头。
      - 点润色：发送键变 ■；点 ■ 后显示“润色 · 没有完成 / 已停止。”和“重试”，发送键恢复。
      - 回复刚出现时，按钮那一排有约一秒被裁掉一半，之后自己恢复正常（入场动画时的重绘），没有改。
      - 之后用户自己在这个窗口里拖动悬浮球、改选区试用；窗口留给用户，没有关闭。启动它的脚本在上一次运行结束时被终止，所以 `session.json` 没有退出记录。
      - r3 只比 r2 多一行：任务结束后也会弹“回答有点慢？”，由界面测试覆盖，没有再做真实会话。
    - **新增脚本：** `scripts/verify_office_ai_session.py`：等下载好合适的模型后，用来核对完整的办公助手会话（两个错别字已改、润色已替换、起草带标题样式、日志不含正文）。
    - **未做：** 完整的校对、润色、起草真实会话；没设为默认入口，没打安装包。

39. **内置 AI 引擎：llama.cpp 取代 Ollama（2026-11-08）：**
    - **用户的决定（侧边会话“btw: 有没有办法让一个轻量ai也能快速达到我的目前…”里做的，交接消息没送到本会话，后来用户转告）：** 改用内置引擎，Ollama 只作可选；本地模型是可选项，做一个设置页：列出支持的模型，能下载、删除、选存放位置；安装包不自带模型；默认不放 C 盘；按电脑实测分档；能用程序做的不交给 AI，交给 AI 的活要短。用户选择保留第 37、38 条的办公功能，只换引擎。
    - **侧边会话做的准备：** `scripts/fetch_local_ai_dependencies.py`（逐项批准的下载：llama.cpp b12202 官方 Windows 版、魔搭上 Qwen 官方 GGUF；校对 SHA256）、`evidence/local-ai-engine/`；引擎在 `dependencies/llama.cpp-b12202/{win-vulkan-x64,win-cpu-x64}`。它提醒：官方压缩包里没有 llama.cpp 的 MIT 许可证原文，随软件分发前要补上。
    - **先查清楚的事实：**
      - Ollama 存的 gpt-oss 是它自己的变体格式（架构名 `gptoss`），官方 llama.cpp 读不了。
      - `llama-server` b12202 提供 OpenAI 兼容接口；`--device` 选设备，`--fit on` 自动适配显存，`--offline` 不联网，`--api-key` 防止本机别的程序调用，`--reasoning-budget` 限制推理长度。本机看到两个设备：Vulkan0 是 NVIDIA 12 GB，Vulkan1 是 Intel 核显（显示 18 GB 共享内存）；只用独显。
      - 1.7B 模型实测（关推理）：普通回答 0.1 秒、每秒约 173 词；工具调用正确；带 JSON 结构的校对 0.5 秒。但关推理时润色会原样照抄、校对漏字；开推理（约 900 字的推理，2.5–6 秒）后润色合格、两个错别字都找到。
    - **新代码：**
      - `app/assistant/chat_client.h`：两种引擎共用的对话接口（`LocalModel`、`ChatOptions` 也移到这里）。
      - `app/assistant/engine_client.*`：内置引擎客户端，流式回答、工具调用（参数分片拼接）、JSON 结构回答、`timings.predicted_per_second` 记速度；消息格式在助手格式和 OpenAI 格式之间转换（工具结果对上 `tool_call_id`）。
      - `app/assistant/local_engine.*`：启动和停止 `llama-server`。程序目录的 `ai-engine/vulkan`、`ai-engine/cpu`（开发时可用 `OPEN_OFFICE_AI_ENGINE` 指到 `dependencies/llama.cpp-b12202`）；有独显时先 `--list-devices`，按 Windows 报的显卡名选设备，不用核显；没有独显用 CPU 版（`-c 8192`，一半线程）；只听 127.0.0.1 随机端口、一次性密钥、`--offline`、`--reasoning-budget 1024`、不弹控制台窗口；每 0.5 秒查 `/health`，4 分钟没好算失败；失败原因翻成中文；程序退出时结束引擎。测试用 `OPEN_OFFICE_AI_ENGINE_URL` 直接连已有的服务。
      - `app/assistant/model_catalog.*`：支持的模型 Qwen3 1.7B（Q8_0，1.8 GB）、4B（Q4_K_M，2.5 GB）、8B（Q4_K_M，5.0 GB），来自魔搭 `Qwen/Qwen3-*-GGUF`；推荐沿用第 38 条按显存的分档；存放位置：`OPEN_OFFICE_MODEL_DIR` > 设置 `ai/modelFolder` > 默认（系统盘以外、可用空间最大且超过 12 GB 的盘上的 `OpenOffice-AI/models`，没有才放用户数据目录）；`ai/builtinModel` 记住选的模型；`ai/useOllama`（或 `OPEN_OFFICE_AI_BACKEND=ollama|builtin`）切换引擎。
      - `app/assistant/model_downloader.*`：先查魔搭文件信息（大小、SHA256），写 `.part`、断点续传（Range）、下载前查磁盘空间、下完在后台线程算 SHA256，对上才改名；出错用中文说明。
      - `LocalAssistant` 重写：默认内置引擎；第一次用时启动引擎（状态显示“正在启动内置引擎…”），请求等引擎好了再发；打开球时预先启动；下载、删除、改用模型；停止键在等引擎时也能停。推理开关：小模型（< 3.5 GB）在快的引擎上（有独显，或实测每秒 40 词以上）开推理，否则关；gpt-oss 仍是 Ollama 那套。
      - `app/ui/ai_settings_dialog.*`：“本地 AI 设置”：引擎和显卡、启动状态、上次速度；存放位置（更改、打开，放在 C 盘时提示）；三个模型的大小、用途、“适合这台电脑”标记、下载/暂停/使用/删除（删除先确认）；高级里的“改用本机已安装的 Ollama”。悬浮球的“本地 AI”按钮和卡片里的“打开设置”都打开它。
      - 卡片：内置引擎有自己的“找不到内置引擎 / 下载一个本地模型（推荐、大小、存放位置）/ 本地 AI 已就绪”。
      - `scripts/stage_host_candidate_runtime.py` 加 `--ai-engine`：把两个版本复制成 `ai-engine/vulkan`、`ai-engine/cpu`，逐个核对 SHA256，记进标记文件。
      - `tests/manual/local_ai_smoke.cpp`（目标 `local_ai_smoke`，不进 CTest）：用真实引擎和真实模型跑一个任务，打印原始回答和程序的理解。
    - **真实会话发现并修掉的问题：**
      - `builtin-ai-session1`（候选 `-builtin-ai`，宿主 `6c5caf26…`）：设置页显示正确（独显、已启动、1.7B 正在使用、8B 标“适合这台电脑”）；校对给出“按排人员 → 按排”这种只删字的错改，润色原样照抄；起草菜单换两行按钮时按钮那一排被压扁。修法：只删字的改正只在删掉重复字（“的的→的”）时才给；校对说明里加一个例子；小模型开推理；按钮行先排版再算高度。会话里一次失误把“/保存”粘进了文档，已撤销，样本哈希未变。
      - `builtin-ai-session2`（候选 `-builtin-ai-r2`，宿主 `18bed569…`）：校对说“没有发现”。用 `local_ai_smoke` 查到原因：Qt 的 `QJsonObject` 会把键按字母排序，结构里 `corrected` 排在 `original` 前，引擎按结构顺序生成，小模型先写“改正”再写“原文”，就把错字原样抄进了改正。已把字段改名为 `error`、`fix`、`reason`（排序后顺序正确），解析时兼容旧名，并加了测试锁住顺序。这个修复在构建 `builtin-ai-4` 里，**还没装配、没在真实会话里验证**。
      - 另外：两个引擎同时占用显卡时会慢到 90 秒以上（只是测试时的情况）。
    - **测试：** 助手 36 项、界面 34 项、契约 21 项，共 91 项全过（构建 `builtin-ai-4`）。新增：消息格式转换、真实格式的流式回答和工具调用、设备选择、模型目录与存放位置、内置引擎首次使用即启动并回答、下载续传与 SHA256、设置页、校对字段顺序。原有 Ollama 测试改为显式 `OPEN_OFFICE_AI_BACKEND=ollama`。
    - **接手先做：**
      1. 复查四个任务（在项目根目录、Git Bash 里）：
         `export PATH="/d/Qt/6.11.1/msvc2022_64/bin:$PATH"; export OPEN_OFFICE_AI_ENGINE="D:/open office/dependencies/llama.cpp-b12202" OPEN_OFFICE_MODEL_DIR="D:/open office/dependencies/local-models/download"; ./build/full-source-host/bin/local_ai_smoke.exe proofread build/wasm-source/tmp/smoke-document.txt`（再换 `polish`、`formal`、`summary`）。期望校对给出“按排→安排”“笔计本→笔记本”。交接时校对已复查通过：原始回答字段顺序正确，程序得到这两条改正；但用了 52 秒、每秒约 10 个词，因为当时 Ollama 还占着 9.5 GB 显存（较早的 Ollama 版候选窗口把 gpt-oss:20b 载入了），显卡只剩约 0.6 GB，引擎大部分只能用处理器算。测速前先确认显存空闲（`nvidia-smi`；Ollama 的模型可用 `curl --noproxy '*' http://127.0.0.1:11434/api/generate -d '{"model":"gpt-oss:20b","keep_alive":0}'` 卸载，先问用户是否还在用）。润色、正式、总结三项交接时还在跑，结果在 `build/wasm-source/tmp/smoke-*.out`。以后可以考虑：显存被别的程序占满时，在界面上说明原因。
      2. `python -I scripts/stage_host_candidate_runtime.py --target build/full-source-run-builtin-ai-r3 --build-label builtin-ai-4 --ai-engine dependencies/llama.cpp-b12202`，再用 `run_full_source_gui_session.py`（加环境变量 `OPEN_OFFICE_MODEL_DIR`，或在设置页里选文件夹）走完整流程，样本复制 `fixtures/results/office-ai-sample.docx` 成新文件；用 `scripts/verify_office_ai_session.py` 核对。
      3. 往 `ai-engine` 补 llama.cpp 的 MIT 许可证原文（需要用户批准下载或给出来源），并写进第三方说明。
      4. 1.7B 模型的 SHA256 还没和魔搭公布值核对（魔搭接口连接被重置）。
      5. 问用户：是否把内置引擎版设为默认入口、重新生成安装包（安装包会带 `ai-engine`，约多 60 MB，不带模型）。
    - **桌面操作注意：** 每次工具调用之间 Claude 窗口会抢焦点，悬浮球随之收起；点球和往输入框粘贴要放在同一批操作里，否则会粘进文档。设置页第一次点击只会把它提到前面。
    - **没提交的文件：** 交接时 `打开最新版.cmd`、`打开稳定版.cmd`、`版本一览.cmd`、`scripts/open_runtime.py` 来源不明，没有提交；后来查明是侧边会话按用户要求建的，见第 40 条。
    - **未改动：** 默认入口 `build/full-source-run-local-ai`、各回退目录、安装包、需求原文。

40. **一键找到版本的启动文件（2026-11-08，侧边会话按用户要求新建，本会话核对后提交）：**
    - **用户的问题：** build 里版本太多，找不到最新版。
    - **新文件（都在项目根目录或 scripts，不改任何共用文件）：**
      - `打开最新版.cmd`：启动 build 里最近构建的 `OpenOffice.exe`，可能是还没验证完的候选版。
      - `打开稳定版.cmd`：启动默认入口，也就是 `scripts/build_installer.py` 里 `SOURCE` 指的目录（现在是 `build/full-source-run-local-ai`）。
      - `版本一览.cmd`：列出所有可运行的版本，新的在上，标出“最新”和“稳定版·默认入口”。
      - 背后是 `scripts/open_runtime.py`（`--list`、`--newest`、`--default`）：每次现算，只列出和启动，不移动、不改名、不删除任何目录。启动方式和双击 `OpenOffice.exe` 一样（用运行目录里自己的 profile）。
    - **以后换默认入口：** 照旧改 `build_installer.py` 的 `SOURCE`，“稳定版”会跟着变。
    - **注意：** 用这些文件打开内置引擎版时，模型默认找 `D:\OpenOffice-AI\models`（这台电脑的默认位置），而用户下载的 1.7B 在 `dependencies\local-models\download`。第一次要在“本地 AI 设置 → 更改…”里选那个文件夹，或把模型文件移过去。
    - **侧边会话同时告知：** `Qwen3-1.7B-Q8_0.gguf` 已下载完并核对 SHA256 无误（补充第 39 条“接手先做”第 4 点：已核对）；`Qwen3-4B-Q4_K_M.gguf` 下载时连接被重置、还没开始，重新运行 `python -I scripts/fetch_local_ai_dependencies.py models` 可续上（下载前确认仍在用户批准范围内）。

41. **交接时的真实引擎复查结果（2026-11-08，`local_ai_smoke`，构建 `builtin-ai-4`，Qwen3 1.7B，当时显存被 Ollama 占着，每秒约 8–10 词）：**
    - 校对：52 秒，给出“按排→安排”“笔计本→笔记本”，字段顺序正确（第 39 条的修复有效）。
    - 润色：68 秒，两个错别字都改了，语句更正式，段落保留。
    - 正式：47 秒，整体合格，但把“笔记本”写成了“笔记本电脑”（小模型编造）；可考虑在这类任务后用程序比对，提醒“改动了原文的实词”。
    - 总结：56 秒，主旨和要点（时间、地点、要求、截止）都对；`markdownToHtml` 不支持缩进的子列表，子项被摊平成同一层，可改进。
    - 结果原文在 `build/wasm-source/tmp/smoke-*.out`（不在 git 里）。显存空闲时同样的任务应在几秒内完成（见第 39 条）。

42. **新会话只读核对，改正速览里过时的说法（2026-11-09T04:20Z，本机时间 2026-11-08 20:20，Claude Code）：**
    - **用户要求：** 查看接手文档。
    - **核对结果：** git 工作区干净，与 `origin/main` 同步（最新提交 `8be528b`）；`build/full-source-run-builtin-ai-r3` 还不存在；`build/full-source-host/bin` 是 20:13 的构建（`builtin-ai-4`）；`smoke-*.out` 四份都在；模型目录只有 1.7B；`build_installer.py` 的 `SOURCE` 仍是 `build/full-source-run-local-ai`。
    - **显存：** Ollama（`ollama serve`，20:06 启动）载着 gpt-oss:20b，约 10 GB 显存，到 20:43 自动卸载；显卡共用 11.8/12.2 GB。进程列表里的 `llama-server.exe` 是 Ollama 自己的（路径在 Ollama 安装目录、父进程是 `ollama serve`），不是本软件的内置引擎。没有卸载、没有结束任何进程。
    - **改动：** 只改本文。第 0 节“正在做”和“下一步”第 0 项：复查已完成（第 41 条），并加了显存提醒；第 0 节模型说明：1.7B 的 SHA256 已核对（第 40 条）；顶部“最后更新”时间。没有编译、运行或装配任何东西。

43. **显存空闲时重跑复查，装配 r3（2026-11-08 本机时间 20:22–20:30，Claude Code）：**
    - **用户要求：** 回答“可以”，同意接着装配 r3，并同意把 gpt-oss:20b 从显存卸载。
    - **卸载：** `curl --noproxy '*' http://127.0.0.1:11434/api/generate -d '{"model":"gpt-oss:20b","keep_alive":0}'`，回 `done_reason: unload`；`/api/ps` 为空；显存 11.8 GB → 2.6 GB。Ollama 进程没动。
    - **重跑 `local_ai_smoke`（构建 `builtin-ai-4`，Qwen3 1.7B，`OPEN_OFFICE_AI_ENGINE` 指向 `dependencies/llama.cpp-b12202`）：** 输出在 `build/wasm-source/tmp/smoke-vram-free/*.out`（不在 git 里）。
      - 校对：8 秒（含引擎启动），每秒 153 词，得到“按排→安排”“笔计本→笔记本”，原始回答字段顺序为 `error`、`fix`、`reason`。
      - 润色：7 秒，每秒 154 词，两个错别字都改了，**但漏掉了“大家要带好笔计本，认真听讲”这句和落款“行政部”**。第 41 条那次没漏，说明是小模型抽样不稳定。
      - 正式：7 秒，每秒 158 词，结构完整；加了原文没有的“笔和”（携带笔和笔记本）和“负责人”（各部门负责人）。
      - 总结：6 秒，每秒 154 词，要点全对；“参加要求”里照抄了原文的错字“笔计本”；这次是平的列表。
      - 结论：显存空闲时速度没问题，比第 41 条快 7–9 倍。质量问题主要是漏句和添词，建议加程序检查（对比原文句子和实词，结果缺句或改实词时提示），而不是只靠提示词。
    - **装配：** `python -I scripts/stage_host_candidate_runtime.py --target build/full-source-run-builtin-ai-r3 --build-label builtin-ai-4 --ai-engine dependencies/llama.cpp-b12202`。复制 20,972 个文件，20,971 个逐个与 `build/full-source-run-wasm-candidate` 一致（另一个是被替换的 `OpenOffice.exe`），宿主 SHA256 `7f5cbb10659da14fd1fbcbd84aaa192b371d1a2ee7a0efe6af8214e7f49d8e1c`；记录 `evidence/host-candidate/candidate-runtime-full-source-run-builtin-ai-r3.json`。
    - **真实编辑器会话：** 已启动 `builtin-ai-session3`（进程 35580），样本 `fixtures/results/office-ai-sample-5.docx`（从 `office-ai-sample.docx` 新复制，SHA256 `ff48031c…7d7f` 与原样本相同）。没有屏幕控制工具，由用户手动操作；结果见下一条。
    - **未改动：** 默认入口 `build/full-source-run-local-ai`、各回退和旧候选目录、安装包、需求原文。

44. **r3 会话里发现两个问题；修好按钮被压扁，装配 r4（2026-11-08 本机时间 20:32–20:55，Claude Code）：**
    - **问题 1：打开悬浮球时 Ollama 又载入了 gpt-oss:20b（显存又满，r3 的内置引擎只能用处理器）。** Ollama 日志 `%LOCALAPPDATA%\Ollama\server.log` 显示：20:32:38 r3 依次请求 `/api/version`、`/api/tags`、`/api/generate`（预热），20:32:54 又查了一次，20:32:59 r3 才启动内置引擎。说明 r3 启动时共用设置 `HKCU\Software\Open Office Project\Open Office\ai\useOllama` 是开着的，几秒后又被关掉（多半是用户在设置页取消了“改用 Ollama”，已问用户确认）。代码里只有设置页的勾选会写这个值；测试进程在 `initTestCase` 里用环境变量指定引擎，不读写它。所以不是程序缺陷，是之前某次真实会话留下的设置。现在是 `false`。同一处还存着 `ai/modelFolder = D:/models`（Ollama 的模型目录，里面没有 GGUF），用启动文件直接打开内置引擎版时会显示“没有模型”，要在设置页改位置或设环境变量。已再次卸载 gpt-oss:20b（仍在用户同意的范围内）。
    - **问题 2（用户截图）：悬浮球里“已选中 114 字：……”那行和下面一排快捷按钮被压扁，只露出上半截。** 根因：新按钮是在已显示的按钮区里创建的，Qt 要到下一轮事件循环才真正显示它们；排版不算隐藏的部件，所以按钮区的高度只算了说明文字那一行，按钮显示出来后只能挤进过矮的区域。第 39 条“按钮行先排版再算高度”的修复没覆盖这种情况。
      - 新测试 `quickActionBarFitsChipsThatArriveWhileOpen`（`tests/native/native_ui_test.cpp`）：打开悬浮球后换三次按钮，检查说明文字和每个按钮都不比自己需要的高度矮、也不超出按钮区。修复前构建 `ui-bar-red-1` 失败：说明文字被压到 3 像素（需要 12），按钮全部超出按钮区（`build/full-source/host-evidence/ui-bar-red-1`）。
      - 修复（`app/ui/assistant_ball.cpp`）：新按钮量尺寸前先套用样式（`ensurePolished`），放进行后立刻 `show()`；换下的旧按钮先隐藏再删除；按钮区装事件过滤器，内容变化（`LayoutRequest`）时重新摆放。
      - 构建 `builtin-ai-5`：CTest 3 组全过，共 92 项（助手 36、契约 21、界面 35）。
    - **装配 r4：** `python -I scripts/stage_host_candidate_runtime.py --target build/full-source-run-builtin-ai-r4 --build-label builtin-ai-5 --ai-engine dependencies/llama.cpp-b12202`：复制 20,972 个文件，20,971 个逐个一致，宿主 `05919c83931b3e150c539fbaa65b154d5d5fa9b9a4c048f2fe91f219972b11d2`；记录 `evidence/host-candidate/candidate-runtime-full-source-run-builtin-ai-r4.json`。新样本 `fixtures/results/office-ai-sample-6.docx`（SHA256 与原样本相同）。
    - **`builtin-ai-session3`：** 作废，不用于验收；用户正在关窗口，关后证据留在 `evidence/full-source-gui/builtin-ai-session3/`。
    - **未改动：** 默认入口、各回退和旧候选目录（含 r3）、安装包、需求原文。

45. **r3 会话结果；修掉改写结果的行尾空格；装配 r5（2026-11-08 21:11 至 2026-11-09，Claude Code）：**
    - **`builtin-ai-session3` 结果（r3，退出码 0，`evidence/host-candidate/builtin-ai-session3-result.json`，9 项检查 7 项过）：** 用户选中全文点“纠错”再“替换原文”（`selection.replace` 1 次），没有用“全文校对”；保存是在助手里让 AI 执行的（日志里 `document.save` 来源是 `assistant`），不是 `/保存`。所以“AI 改动与用户保存”一项不过，这是操作路径不同，不是程序缺陷。两个错别字都改对了，38 条编辑器命令全部有回报，日志不含正文。
    - **发现的缺陷：** 另一项不过是因为保存后的前四段末尾都多了两个空格（如“关于开展安全培训的通知␣␣”）。这是模型按 Markdown 习惯在行尾加的强制换行，`cleanRewrite` 没去掉就写进了文档。修法（`app/assistant/markdown_html.cpp`）：清理改写结果时去掉每行末尾的空格、制表符和不换行空格。`tests/native/assistant_test.cpp` 的清理测试加了这个例子（没有先在旧代码上单独跑一次失败，按代码逻辑旧版会保留这些空格）。另外注意：`cleanRewrite` 最后的 `trimmed()` 会去掉开头的全角空格缩进，这次没改。
    - **显存：** 关窗后显存仍是 11.6 GB，占用者是用户另一个 Claude 会话在 `D:\claude视频` 跑的 Qwen3-TTS 批处理（`qwen_tts_batch.py`），没有动它；2026-11-09 再查时已跑完，显存 1.7 GB。
    - **构建 `builtin-ai-6`：** CTest 3 组全过，共 92 项。
    - **装配 r5：** 第一次运行被用户中途打断，留下没复制完的 `build/.full-source-run-builtin-ai-r5.staging-c4129cb8f17345599b7b2d51498ec7e5`（约 1.6 GB），按规则不删除。随后重新运行同一命令（`--target build/full-source-run-builtin-ai-r5 --build-label builtin-ai-6 --ai-engine dependencies/llama.cpp-b12202`），因为用户另一个项目同时在渲染、硬盘忙，超过 10 分钟，转后台继续；结果见下一条或 `evidence/host-candidate/candidate-runtime-full-source-run-builtin-ai-r5.json`。
    - **未改动：** 默认入口、各回退和旧候选目录（含 r3、r4）、安装包、需求原文。

46. **r5 装好；用户问“下载的模型怎么没了”（2026-11-09，Claude Code）：**
    - **r5：** 后台重跑的装配成功，`build/full-source-run-builtin-ai-r5`，记录 `evidence/host-candidate/candidate-runtime-full-source-run-builtin-ai-r5.json`。这次的临时目录 `.staging-a76a56fe…` 已正常改名成 r5；第一次被打断留下的 `.staging-c4129cb8…` 仍原样保留。
    - **模型没丢：** `dependencies/local-models/download/` 里有 `Qwen3-1.7B-Q8_0.gguf`（1,834,426,016 字节）和 `Qwen3-4B-Q4_K_M.gguf`（2,497,280,256 字节，2026-11-08 21:04）。4B 是用户在 r3 会话窗口的设置页里下载的：那个窗口带着 `OPEN_OFFICE_MODEL_DIR` 指向这个目录，所以下到了这里；下载器核对 SHA256 后才把 `.part` 改名，文件完整。用户还选了它（注册表 `ai/builtinModel = qwen3-4b`）。
    - **为什么“没了”：** 用户随后用启动文件直接打开 r4（01:56，没有环境变量），程序按注册表 `ai/modelFolder = D:/models` 找模型。那是 Ollama 的模型目录，没有 GGUF，所以显示没有模型。
    - **产品问题（还没改）：** 测试用的环境变量会悄悄改变下载位置，设置页存的目录又是另一个地方，用户看不出模型去了哪里。可以考虑：所选目录里找不到模型时，顺便查一下其他已知位置（上次下载的目录、默认目录），找到就提示“在 X 找到 N 个模型，要改用这个位置吗”。（第 47 条按用户的决定改成了固定位置，这条建议不再需要。）

47. **模型固定放在软件文件夹，加“迁移”功能（2026-11-09，Claude Code）：**
    - **用户要求：** “以后下载模型默认下载在软件本体所在的文件夹中，无法更改文件夹，但是可以去设置中迁移数据文件夹，将整个 openoffice 移动”。
    - **模型位置（`app/assistant/model_catalog.*`）：** `modelFolder()` 改为 `程序目录/models`；`OPEN_OFFICE_MODEL_DIR` 仍可覆盖（开发和测试用）。删掉 `defaultModelFolder()`、`setModelFolder()`，注册表 `ai/modelFolder` 不再读。
    - **设置页（`app/ui/ai_settings_dialog.*`）：** “模型存放位置 / 更改…”换成“软件位置”：显示程序目录，按钮“打开”“迁移到其他位置…”；说明里写模型在 `models`、现有多少 GB，在 C 盘时提示可以迁移到其他盘，有开发环境变量时直说。悬浮球“下载一个本地模型”卡片的文字同步改了。
    - **迁移流程（`app/ui/main_window.*`、`app/main.cpp`、`app/ui/relocation.*`）：** 正在下载、文档操作没结束、文档没保存时先拒绝并说明原因；选文件夹（目标是“所选文件夹/程序文件夹名”）；检查：不能是网络位置、不能在自己里面、目标不能已存在、要能写；跨盘时检查空间（程序加模型再多 512 MB）；确认框写明大小、来源和去向。确认后正常关闭窗口；关闭失败或在保存提示里取消时作废。程序完全退出后，`main()` 才启动搬家脚本（`powershell.exe -EncodedCommand`，不受脚本执行策略限制，无窗口，尝试脱离作业对象）。
    - **搬家脚本（内嵌在 `relocation.cpp`，只用 ASCII）：** 最多等 2 分钟，等程序及其目录里启动的所有进程（编辑器辅助进程、AI 引擎）退出；同盘用改名，跨盘用 robocopy 复制，再核对文件数和总字节，不一致就删掉这次复制出来的东西、原文件夹不动；然后删旧文件夹（删不干净报 `moved-leftover`）；把开始菜单程序和桌面里指向旧位置的快捷方式改到新位置；把卸载信息里 `Inno Setup: App Path` 等于旧位置的那一项的路径值改掉；最后在新位置（失败时在原位置）用 `--relocation-log` 重新打开，程序据此弹出中文结果。
    - **安装脚本（`installer/OpenOffice.iss`）：** 加 `[UninstallDelete]`，卸载时删 `openoffice-profile` 和 `models`（以前卸载会留下配置）；加 `[Code]`：卸载开始时读卸载信息里的 `Inno Setup: App Path`，卸载结束后如果那里还有 `OpenOffice.exe`（说明搬过家、安装记录里是旧路径），就整个删掉那个文件夹。
    - **开发启动文件（`scripts/open_runtime.py`）：** 启动时若 `dependencies/local-models/download` 存在且没设环境变量，就设 `OPEN_OFFICE_MODEL_DIR` 指向它，所以 `打开最新版.cmd` 等打开的开发版本都能用已下载的 1.7B 和 4B。
    - **测试：** 构建 `relocate-2`，CTest 3 组共 95 项全过（助手 36、契约 21、界面 38）。新增：模型位置默认在程序目录；设置页没有“更改…”、有“迁移…”、说明写出开发环境变量；`relocationPlanChecksTheChosenFolder`（目标、同盘、各种拒绝）；`relocationHelperMovesTheFolderShortcutsAndUninstallEntry`（用真实脚本搬一个带中文名的替身文件夹：同盘一次、跨盘一次（临时目录在 C 盘，构建目录在 D 盘），核对文件、空文件夹、快捷方式三项、卸载信息四项、无关的卸载项不动，测试注册表项清理掉）；`relocateAsksConfirmsAndClosesWithThePlan`（取消选文件夹、取消确认、确认后窗口关闭并带着计划，且还没移动任何东西）。第一次构建 `relocate-1` 因一个字符串里混入了真换行而编译失败。
    - **真实安装包检查：** `python -I scripts/check_installer_relocation.py inno-1` 通过（`evidence/installer/relocation-check-inno-1.json`）：替身程序的安装包用真实 `.iss` 和真实 AppId 编译（这台电脑没装安装版，先核对过），静默安装、放入假模型和配置、用脚本迁移（同盘改名）、卸载信息四项都指向新位置、从新位置静默卸载后新旧位置都没有残留、卸载信息删除；不搬的那一组卸载后模型和配置也删掉了。跨盘复制在安装版上没有单独测，CTest 里测过。
    - **还没做：** 在真实编辑器里点一次“迁移”（要用户操作）；用大文件夹（约 2 万个文件、带模型）实测跨盘复制的时间；README 还写着 Ollama 版，等内置引擎版设为默认入口时一起改。
    - **装配 r6：** `python -I scripts/stage_host_candidate_runtime.py --target build/full-source-run-builtin-ai-r6 --build-label relocate-2 --ai-engine dependencies/llama.cpp-b12202`：复制 20,972 个文件，20,971 个逐个一致，宿主 `b37743e348aa645e56147be1371f0ecf7fe8690e08f1ec2930e25269a8d909c8`；记录 `evidence/host-candidate/candidate-runtime-full-source-run-builtin-ai-r6.json`。
    - **迁移的真实界面测试打算：** 不在 r6 本身上点迁移（会把候选目录搬出 build）；另复制一份 r6 当一次性副本，让用户在副本里点“迁移”。

48. **对话：新对话、历史对话、工作文件、`/` 指令列表（2026-11-09，Claude Code）：**
    - **用户要求：** “开新文件后上下文不会重置，我需要你新增一个开启新对话的指令，关闭软件后重新打开会自动创建一个新对话，也可以选择历史对话返回原来的对话，也可以看见对话所在的工作文件，也可以管理对话，增加打/后显示指令列表”。
    - **我做的选择（已告知用户，可推翻）：** 打开或新建另一份文档时也自动开新对话（旧的进历史）；另存为只改工作文件名，不换对话；打开的文档就是对话的工作文件时不换。对话内容存本机（含用户和 AI 说的话，可能有文档片段），与只记元数据的命令日志分开。“新对话”“历史”是悬浮球自己的指令，不进 AI 的工具清单。
    - **存储（`app/assistant/conversation_store.*`）：** `程序配置文件夹/conversations/<编号>.json`（`main.cpp` 用 `openoffice-profile` 下的 `conversations`；没有文件夹时只在内存里，测试用）。内容：标题（用户改过的不再自动替换）、工作文件路径和名称、创建/更新时间、气泡（角色、标题、文字、成败、是否 Markdown）、AI 的上下文 `modelHistory`。`QSaveFile` 写入；编号必须是 `yyyyMMdd-HHmmss-6位十六进制`，`../` 之类直接拒绝。空对话不保存。
    - **AI 记忆（`LocalAssistant::conversation()` / `setConversation()`）：** 新对话传空，打开旧对话传它保存的上下文；只在没有回答进行时切换（按钮在忙时禁用）。
    - **悬浮球（`app/ui/assistant_ball.*`）：** 快捷按钮那一行的说明文字右边加“新对话”“历史”两个文字按钮（显示历史时“历史”变“返回”）。每个要保留的气泡通过 `messageRecorded` 报给主窗口：用户的话、AI 最终回答（带标题和 Markdown 标记）、指令结果（选中文字的引文最多 600 字）、校对清单（逐条写成文字）、无法识别的指令；设置卡片和“正在思考”不记。历史列表临时替换滚动区里的气泡（`takeWidget`/`setWidget`，原气泡原样保留），每条是一张卡：标题、“当前对话 · 工作文件：… · 今天 14:30 · N 条”、打开/重命名/删除；重命名就地编辑（回车保存，Esc 取消且不收起悬浮球）；删除和“删除其他所有对话”都要点两次（第一次变“确认删除”，3 秒后复原）。恢复旧对话时不再重复记录。新气泡到来时自动回到对话。
    - **`/` 列表：** 输入框里以 `/`（或全角 `／`）开头、还没有空格时，在胶囊上方弹出列表：“/新对话”“/历史”在前，然后是 `/命令 /状态 /新建 文档 /保存 /插入 文字 /选中 /全文 /撤销 /重做`，每条带说明；继续打字按开头筛选；↑↓ 选择，回车：要跟文字的（插入、新建）补全成“/插入 ”等着打字，不要的直接执行；Tab 只补全；Esc 只关列表；点选同回车。说明来自新加的 `slashHints()`（`app/assistant/assistant_commands.*`），`/命令` 的列表也加上了这两条。
    - **主窗口（`app/ui/main_window.*`）：** 启动时建一个空对话；打开/新建/保存完成后按上面的规则跟随文档；打开旧对话时，如果它的工作文件不是当前文档，显示一张“工作文件”卡片说明，文件还在就给“打开 文件名”按钮（打开后因为文件一致，不会再换对话）；删除当前对话会清空并开新对话。
    - **测试：** 构建 `conv-4`，CTest 3 组共 98 项全过（助手 37、契约 21、界面 40）。新增：`conversationsAreKeptOnePerFile`（存取、排序、Markdown 和 AI 上下文往返、标题截短、重命名、非法编号、删除其他、内存模式）；`conversationsStartOverKeepHistoryAndFollowTheDocument`（用假的 Ollama：新对话后 AI 请求里没有上一个对话的话；历史列表顺序、当前标记、工作文件；打开旧对话后 AI 请求里有旧对话的问答、没有新对话的；重命名；两次点击删除且文件被删；换文档自动开新对话；新窗口是新对话、旧对话仍在）；`slashListOffersCommandsAndCompletesThem`（全部列出、筛选、回车补全、↓ 回车执行“历史”、Esc 只关列表、未知词和不在开头时不弹）。中间几次失败都是测试写法：Qt 的模拟按键不支持中文字符（`conv-1` 整个界面测试因此中断）；新对话后快捷按钮会马上读一次选区，测试要等空闲；测试引擎异步完成打开，第二次打开要等完成消息。
    - **装配 r7：** `python -I scripts/stage_host_candidate_runtime.py --target build/full-source-run-builtin-ai-r7 --build-label conv-4 --ai-engine dependencies/llama.cpp-b12202`：复制 20,972 个文件，20,971 个逐个一致，宿主 `e8ca75428506a60324f316ed7eaaab4ce4414ab3647eff94f10c2021e1293cd2`；记录 `evidence/host-candidate/candidate-runtime-full-source-run-builtin-ai-r7.json`。
    - **r6 会话 `builtin-ai-session4` 的结果（`evidence/host-candidate/builtin-ai-session4-result.json`）：** 退出码 0，5 条编辑器命令（4 次读选区、1 次读全文）全部回报，日志不含正文；用户只是试用（提问），没有改正、润色或保存，样本 `office-ai-sample-6.docx` 哈希不变，所以 9 项检查有 3 项不过。用户在这次试用中提出了本条的要求。不算 AI 改文档流程的验收。
    - **还没做：** 真实编辑器里看对话列表和 `/` 列表的样子；对话数量和单个对话长度没设上限（悬浮球只显示最近 40 个气泡）。
    - **r7 会话 `builtin-ai-session5`（`evidence/host-candidate/builtin-ai-session5-result.json`）：** 2026-11-09 11:14:14–11:16:41 UTC，退出码 0；没有任何助手命令、没有保存的对话、样本 `office-ai-sample-7.docx` 哈希不变。不算验收。
    - **更正：** 起初以为用户没用悬浮球。实际上用户 11:14:48 UTC 自己又开了一个 r7 窗口（`build/full-source-run-builtin-ai-r7/OpenOffice.exe`，不经会话记录器，用 r7 目录里的默认配置 `openoffice-profile`），关掉的是我开的那个；11:17:35 内置引擎在用户的窗口里启动（1.7B）。用户关窗后可以从 `build/full-source-run-builtin-ai-r7/openoffice-profile` 的 `assistant-commands.jsonl` 和 `conversations/` 查看试用情况。

49. **打字提的要求由程序分流（2026-11-09，Claude Code）：**
    - **用户反馈：** “有点问题，我选中一段文字让他详细点，他却给了我一大段完整的md字，还要在光标处插入，这不符合我的需求”（在自己打开的 r7 窗口里，见第 48 条更正）。
    - **查到的原因（r7 的 `openoffice-profile/assistant-commands.jsonl` 和 `conversations/`）：** “详细点”被当成普通对话交给带工具的模型；1.7B 没用 `selection_replace` 而用了 `text_insert`（默认插在光标处）；其中两次插入没带 `format`，`###`、`**` 原样进了文档；插完后回答又把整篇重复一遍（系统提示里“工具执行后用一句话告诉用户结果”没被遵守）。之前“写一篇文章”也被拆成三次插入、位置不一。
    - **改法（用程序判定，不交给小模型）：**
      - `classifyRequest()`（`app/assistant/assistant_tasks.*`）：以 `/` 开头→对话；问题（以？/?/吗/呢/么结尾，或含 什么/为什么/意思/解释/是否/有没有/哪些/多少 等）→对话；“好的/谢谢/收到”等→对话；有选中文字且不超过 60 字→`ReworkSelection`；以（请/帮我/给我）写/起草/拟/撰写/编写/生成 开头→`Write`；其余→对话。
      - 两个不在快捷按钮里出现的任务（`TaskSpec::offered = false`）：`rework`“按要求改写”（选中文字＋用户原话，沿用改写任务“不用 Markdown、按原文分段、不编造事实”的约束，结果走“替换原文/插到后面/复制/重写”）；`write`“按要求起草”（Markdown，用 `##` 小标题分节，只有必须由用户补充的具体信息才用【】，结果走“插入文档/复制/重写”）。`MainWindow::askLocalAi` 读完全文和选区后按分类启动任务或对话。
      - 模型提议的 `text.insert` 没带 `format` 但内容像 Markdown（`looksLikeMarkdown`：标题、两条以上列表、**粗体**、表格分隔线）时，按 Markdown 转成真格式插入；只对模型的插入这样做，用户自己 `/插入` 的不变。
      - `LocalAssistant` 记下这一轮成功插入/替换的文字；这一轮最后的回答若重复了其中两行以上（去掉 Markdown 标记后比较），用 `withoutEchoedText` 去掉重复部分和前面“内容如下：”一类的引导行，什么都不剩时改成“已经写进文档了，可以在文档里查看。需要调整的话告诉我。”；保存进 AI 记忆的也是删减后的。
    - **测试：** 构建 `route-4`，CTest 3 组共 101 项全过（助手 39、契约 21、界面 41）。新增：`typedRequestsGoWhereThePersonMeant`（17 种说法的分类，两个任务不在快捷按钮里、提示里带上用户原话和原文）；`modelMarkdownAndEchoesAreTidied`（Markdown 识别；用真实会话里的重复回答做例子）；`typedRequestsUseTasksAndModelInsertsAreTidy`（假 Ollama：选中后“详细点”的请求不带工具、“替换原文”发 `selection.replace` 并核对原文；“写一篇…”不带工具、“插入文档”带 `<h1>`；普通对话里模型不带格式的 Markdown 插入变成 `<h2>`，重复的回答变成一句话）。`tests/manual/local_ai_smoke.cpp` 加了第三个参数（用户原话）。
    - **真实模型（1.7B，显卡，`build/wasm-source/tmp/smoke-route/`，不在 git 里）：** “详细点”5.3 秒，结果是更具体的普通文字、没有 Markdown；“写一篇关于高效学习的短文”第一版提示下 6.4 秒，内容好但把【】当小标题用；改提示后再跑两次（6.4、7.3 秒）：都用 `##` 分节，一次完全干净，一次仍有几处把普通词放进【】并在末尾加了【需补充】——小模型不稳定，结果先给用户看、可“重写”。
    - **装配 r8：** `python -I scripts/stage_host_candidate_runtime.py --target build/full-source-run-builtin-ai-r8 --build-label route-4 --ai-engine dependencies/llama.cpp-b12202`：复制 20,972 个文件，20,971 个逐个一致，宿主 `4e8fe0a774bf69b5f8c47252bc4b7755f11efc893d2ff2a3a51e6a9ab16bdc61`；记录 `evidence/host-candidate/candidate-runtime-full-source-run-builtin-ai-r8.json`。
    - **还没做：** 真实编辑器里复查；没有选中文字时的“详细点”仍走对话（不知道指哪段）；分类规则是关键词，遇到没覆盖的说法会走对话。

50. **改写结果和原文一样时的处理；更清楚的改写指令（2026-11-09，Claude Code）：**
    - **用户反馈：** “我让他详细一点但是他没有改动”（r8，用户自己打开的窗口）。
    - **查到的原因（r8 的 `openoffice-profile`）：** 分流是对的（“详细一定啊”→`rework`），但 1.7B 把选中的三行（“6. 结语”和两个“·”项）几乎原样还回来，用户点“替换原文”等于原样替换。
    - **改法：**
      - `presetForInstruction()`：把说法对应到快捷操作（翻译/译成/英文；精简/简短/短一点/压缩；详细/具体/展开/充实/扩写/多写/长一点/补充；纠错/错别字/语病/标点；正式/书面/得体/专业；润色/通顺/流畅），`rework` 用那个操作的指令。
      - 扩写和精简写明字数（按原文非空白字符数）：扩写到 2 倍（至少 60 字）、最多 3 倍（至少 100 字）；精简到一半。扩写的指令改为“可以解释含义、补充理由、举一般性的例子，但不要加入原文没有的具体数字、年份、人名、机构、法规或文件名称”。
      - 短要求（能对应到快捷操作且不超过 8 个字）不再把用户原话放进提示；长的放进去并标明“这只是要求，不是要修改的文字”；原文用【原文开始】【原文结束】框起来。
      - `rewriteUnchanged()`：去掉空白、标点、符号后文字相同，或只差不到一成且互相包含，或扩写后长度不到原文 1.15 倍，算“没改动”。`MainWindow::finishTask` 遇到没改动：纠错→“没有发现需要改的地方。”；第一次→“这次的结果和原文几乎一样，换个说法再改一次…”并带 `insist` 重跑（提示里加“上一次和原文几乎一模一样，这次必须明显不同”）；第二次还一样→说明原因和建议（“扩写成两倍长”“加上具体的例子”或用快捷按钮），给“重试”，不给“替换原文”。
      - `cleanRewrite` 去掉结尾的“（注：…）”“说明：…”等附注行。
    - **真实模型（1.7B，用户的原文和原话，`build/wasm-source/tmp/smoke-route/conclusion-*.out`）：** 加指令后先跑 4 次（`conclusion-1..3`、`-insist`）都改了，但写了 700–1000 字并编造“全球 70% 研发资金”“新加坡智慧交通 2030”等，有一次加了“（注：…）”；加字数和“不编造”后跑 3 次（`-v2`），有两次扩写的是用户原话“详细一定啊”本身——因为原话被放进了提示；去掉短原话、加原文框后跑 3 次（`-v3`）：都扩写原文，5.1–6.5 秒，153–229 字（目标 116、上限 174），没有编造具体数字或机构，例子是一般性的；两个“·”项被合成一段（改写结果不用列表符号）。
    - **测试：** 构建 `rework-7`，CTest 3 组共 103 项全过（助手 40、契约 21、界面 42），界面测试另连跑 3 遍都过。新增：`reworkInstructionsAreMadePlainAndCheckedForChange`（说法对应、字数、短原话不进提示、长原话带标注、原文框、`insist`、用真实会话的输出判“没改动”）；`reworkThatChangesNothingIsTriedAgainThenExplained`（假 Ollama：第一次原样→自动再试→只出现一个“替换原文”；两次都原样→说明且不新增“替换原文”、编辑器零命令）；`cleanRewrite` 去附注。中间失败：`rework-1` 是试验程序里变量先用后声明；`rework-3` 是界面测试还在找旧指令的“两倍”；`rework-5/6` 是界面测试在结果刚出来的瞬间点按钮，正赶上快捷按钮读选区被判“正忙”（真人不会这么快，测试里改为先等空闲；“执行”那一步本来就在等确认，不能等空闲）。
    - **装配 r9：** `python -I scripts/stage_host_candidate_runtime.py --target build/full-source-run-builtin-ai-r9 --build-label rework-7 --ai-engine dependencies/llama.cpp-b12202`：复制 20,972 个文件，20,971 个逐个一致，宿主 `0ae28b21edb39c8c6bb1b79a48c27696707b00a1d89f9e87958b1788356c2d60`；记录 `evidence/host-candidate/candidate-runtime-full-source-run-builtin-ai-r9.json`。
    - **还没做：** 真实编辑器复查；改写结果不保留“·”列表格式；1.7B 仍可能超字数；4B 效果应更好但没测。

51. **每次修改都出安装包并发布；补 llama.cpp 许可证；默认入口改为 r9（2026-11-09，Claude Code）：**
    - **用户要求：** “每次修改完都要出一版安装包并将代码和安装包推送至github，推送完后都要删除不需要的测试文件以及以前的安装包”。追问后选定：用 Git 已保存的凭据发布；GitHub 上保留每个版本的安装包；本机只删旧安装包（测试版本目录、测试会话等没选，不删）；每次装最新版。同时用户提出了 AI 助手加强的新需求（见第 2.4 节和 `交接文档.md` 第 6 节），排在这之后做。另：用户全局规则要求项目根目录有 `交接文档.md`，已新建。
    - **为什么用 Releases：** 安装包约 600 MB，GitHub 仓库单文件上限 100 MB；Releases 单文件上限 2 GB。本机 `gh` 2.103.3 没登录，用 `git credential fill` 取 Git 凭据管理器里已存的 github.com 凭据，只放进那一次 `gh` 调用的环境变量（账号 renzhekai）。
    - **许可证：** 公开发布就是分发，llama.cpp（MIT）要求附许可证原文。b12202 的 `llama-server.exe` 不支持 `--license`；改用 Ollama 自带的 `LLAMA_CPP_VENDORS_LICENSE`（llama.cpp 和它内置的 cpp-httplib、nlohmann json 等库的许可证原文合集），加一段说明后存为 `installer/third-party/llama.cpp-LICENSES.txt`；`installer/OpenOffice.iss` 在有 `ai-engine` 时把它装进 `{app}\ai-engine`；`scripts/build_installer.py` 的安装测试把它列为预期多出的文件并核对哈希。ONLYOFFICE（AGPL）的署名照旧，源码就是本仓库，底座版本见 `sources.lock.json`。
    - **默认入口：** `scripts/build_installer.py` 的 `SOURCE` 改为 `build/full-source-run-builtin-ai-r9`（`打开稳定版.cmd` 跟着变）；README 改了入口、安装、卸载说明，加了“AI 助手（当前版本）”一节。
    - **安装包：** 第一次 `build_installer.py --test` 被用户打断，留下 366 MB 的不完整安装包（没有记录、没有测试安装），删掉后重编。第二次通过：`dist/OpenOffice-Setup-0.1.0-dev-20261109-win64.exe`，627,732,938 字节，SHA256 `974460e3…c0d7`，编译 199 秒；静默安装 51 秒，21,091 个文件无一不符，多出的正好是卸载程序两件和许可证，许可证哈希一致；装好后启动退出码 0、引擎连上、VC++ 从程序目录加载；卸载后卸载信息删除、目录里一个文件也不剩。记录 `evidence/installer/OpenOffice-Setup-0.1.0-dev-20261109-win64.json`。
    - **发布脚本 `scripts/publish_release.py`：** 核对安装包和 `.sha256.txt`；标签 `v<版本>-dev-<日期>`，已存在就停；建预发布并上传；上传后按名称核对大小；记录到 `evidence/releases/<标签>.json`。
    - **补传旧安装包：** 11-06（附便携包）、11-07、11-07-2 三个以前从没上过 GitHub，直接删就没了；按“GitHub 保留每个版本”先各建一个发布补传（说明里注明“补传、构建时还没有代码仓库/挂在 11-09 的代码上”），确认后再删本机的。结果见下一条。
    - **整理：** 详细接手文档用户指令表最后几行之前被我插成了倒序，已理成时间正序。

52. **四个版本都已发布到 GitHub Releases，本机旧安装包已删（2026-11-09，Claude Code）：**
    - 用 `scripts/publish_release.py` 发布（都是预发布，记录在 `evidence/releases/`，上传后核对每个文件的大小都一致）：`v0.1.0-dev-20261109`（r9，最新）、`v0.1.0-dev-20261107-2`、`v0.1.0-dev-20261107`、`v0.1.0-dev-20261106`（附便携包）。地址 <https://github.com/renzhekai/open-office-desktop/releases>。
    - 确认都上传完整后，删除本机 `dist/` 里的 11-06、11-07、11-07-2 安装包和各自的 `.sha256.txt`、11-06 便携包及其 `.sha256.txt`。`dist/` 现在只剩 11-09 安装包和两个早期原型文件夹（`OpenOffice-0.1.0`、`native-prototype`，不是安装包，没动）。
    - 测试版本目录、测试会话、安装测试目录按用户的选择保留。

53. **AI 助手改表格：测试接口、MCP、先规划再逐格改，真实编辑器实测；装配 r10 并发布（2026-11-14～16，Claude Code）：**
    - **起点：** 用户“查看最新”。上一个智能体 11-09 20:45 停下：7 条结构/样式命令、MCP 服务（`app/ui/mcp_server.*`）、表格计划任务、9 份样例和 11 个场景都写了但没提交；`probe-2` 显示命令在真实编辑器里基本能用，`tables-1` 等了 15 分钟超时。用户说“接着做”。
    - **超时原因：** 外部程序（MCP）调用“保存/新建”这类宿主命令时，`startHostCommand` 没把回调存下，命令做完也不回复，客户端一直等。改为存下回调和是否静默，完成时回复；`McpServer::callTool` 另给每条命令 120 秒兜底，超时也回一条“没有完成”。`probe-4`：24 条命令（读结构、读表格、改格、格式、选中、撤销、各种出错情况、保存）全过。
    - **测试工具像人一样用：** 打开悬浮球时它会读一下选区，那一刻输入会被忽略（第一轮全部“什么都没说”就是这个原因）：`test.ask`/`test.quick` 先展开、等空闲（`MainWindow::assistantBusy()`：命令、排队的读取、等 AI 就绪、AI 在答）再输入，没被接收就报 `not_taken`；结果卡片通过新信号 `cardShown` 也记进“说了什么”；报告带模型原始回答 `lastTaskAnswer`。`OPEN_OFFICE_AI_MODEL` 环境变量让测试选模型、不动用户设置；`assistant_live.py` 加 `--model`、每次调用有上限、出错保留部分记录、每个场景用自己的文档副本（同一文档开着时被锁）。
    - **按模型原始回答逐个找原因并改（能用程序做的交给程序）：**
      - 1.7B 常把计划写成 `"bold: true"`、`"align: center"`、`"浅蓝色"`、`"R3C3,R5C3"`、一项里写两个格式、`"value":"序号"`（重复格子文字），也会写出 `change:bold,value:"单价"` 这种自相矛盾的项或 `text:'小计';bold:True` 这种“文字”：解析器接受这些说法，矛盾和串了格式的项丢掉；`fill` 没写颜色时用请求里的颜色，请求里根本没颜色时当作“填入文字”（填上未到）。
      - 算术：`tableFormulas` 在表里找成立的关系（两列之积、前几列之和、前几列加减，至少 3 行有数、至少 2 行成立且占六成以上，带减号的至少 3 行成立），把结果作为事实写进提示；模型改错的数和改动“已经算对的数”被丢掉；用户要“检查”时程序补上漏改的。数字保留原来的写法（¥、小数位、千分位）。
      - 日期：请求里给了写法（“11月3日”“2026-11-16 这种”）时，程序把整列日期按这个写法改（没写年份的用这一列常见的年份），模型抄例子写错日期的项丢掉。
      - 一列整理：模型开始去掉某列的空格横线后，同列其余形状相同（位数、全是数字）的格由程序补齐。
      - 格式：程序按分句自己读“位置×格式”：位置有表头、第 N 行/列、某某列（列名去掉括号单位）、“某某的那几行/整行”（按格子文字找行）、整张表；格式有加粗、斜体、对齐、底色、文字颜色、字号（含“小四”）；没写位置的分句沿用上一句的位置。全读懂时用程序的格式、丢掉模型的格式项；没读懂时退回模型的计划，并把模型只放在一格上的格式按“行/列”的说法扩到整行整列、把请求点名却漏掉的格式补上。
      - 找表格：请求里提到某张表的列名（“总分有没有算错”）也算表格请求；“写一段…”不算。
      - 错别字：用户要“检查”时，计划之后再把各格文字（带列名，如“品名：笔计本”）用校对任务过一遍，改法和计划合并；模型引用了列名或“改成原样”的条目会处理掉。
    - **样例：** 调试用 9 份文档、11 个场景（`fixtures/assistant-samples/*.docx`、`fixtures/assistant-live/tables/`）；规则写完后另写 5 份文档、8 个留出场景（`holdout/`，报销单、值班表、库存表含减法、会议室预约、英文销售表；还有“没有错别字时不要改”），只用来看能不能推广。`scripts/make_assistant_samples.py` 重新生成时原有 9 份逐字节不变。
    - **最终实测（构建 `live-13`，`evidence/assistant-live/`）：** 4B：调试 `tables-10` 11/11、留出 `holdout-5` 8/8。1.7B：调试 `tables-9` 8/11（上一轮 `tables-7` 10/11）、留出 `holdout-4` 7/8。1.7B 没过的：检查时把“笔计本”改成“笔本/笔尖本”、漏了“办工用品”；有一轮漏做手机号整理、漏填一个空格。中间各轮（`tables-2…8`、`holdout-1…3`）的问题和改法见上。显卡空闲时每个要求 3–25 秒；有一次用户另一个程序（Python，约 9 GB 显存）占着显卡，1.7B 每秒只有约 4 个词、一次要 80 秒。
    - **用户中途叫停的：** 打算让程序自己做“统一成 N 位数字”和“空着的格子都填上 X”（不靠模型），写头文件时用户拒绝了这次修改并说“继续”，没有做，记为待用户决定。
    - **测试：** 构建 `live-13`，CTest 3 组共 112 项全过（契约 21、界面 45、助手 46）。新增：`tableArithmeticIsTheProgramsJob`、`aCleanUpTheModelBeganIsFinished`、`theRequestDecidesWhereAndHow`、`theProgramReadsFormatRequestsItself`，扩充了表格计划解析和界面里的表格流程（已加粗的表头不再提议、普通表头由程序提议加粗）。界面测试里两处“点按钮后立刻数命令”改为等待（偶发：命令排在一次读选区后面）。中间失败的构建：`live-5`（新测试的期望文字多了一个空格）、`live-7/9`（上面的偶发）、`live-11`（界面测试按旧行为写）。
    - **装配 r10：** `python -I scripts/stage_host_candidate_runtime.py --target build/full-source-run-builtin-ai-r10 --build-label live-13 --ai-engine dependencies/llama.cpp-b12202`：复制 20,972 个文件，20,971 个逐个一致（另一个是换上的新宿主），宿主 `7934fe8bdbe17e1734d8ccddebf0fca6abb2f78c40f2d245c801dd266808eb6b`；记录 `evidence/host-candidate/candidate-runtime-full-source-run-builtin-ai-r10.json`。在 r10 上（用它自带的 `ai-engine`）复跑命令探测和两个 AI 场景（`evidence/assistant-live/r10-check.json`）全过，r10 里没有留下配置或模型文件。
    - **安装包和发布：** `scripts/build_installer.py` 的 `SOURCE` 改为 r10；`OpenOffice-Setup-0.1.0-dev-20261116-win64.exe`，627,409,948 字节，SHA256 `11380a9365c90775e3e8d17a310b33a7fcb11fb0a9b2ff752402c8afba695ca7`；编译 74 秒；静默安装 44 秒，21,091 个文件无一不符，多出的正好是卸载程序两件和许可证；装好后启动退出码 0、引擎连上；卸载后卸载信息删除、目录里一个文件也不剩；记录 `evidence/installer/OpenOffice-Setup-0.1.0-dev-20261116-win64.json`。代码推送后用 `scripts/publish_release.py` 发布为 `v0.1.0-dev-20261116`，见第 54 条。
    - **开发工具（`build/wasm-source/tmp/`，不进 git）：** `mcp_dev.py`、`quick_build.cmd`、`summarize_live.py`；`build/full-source-run-dev` 是开发用运行目录（r9 副本换最新 `OpenOffice.exe`，不打包）。

54. **r10 已发布到 GitHub Releases，本机旧安装包已删（2026-11-16，Claude Code）：**
    - 代码提交 `c566125` 推送后，`scripts/publish_release.py` 发布 `v0.1.0-dev-20261116`（预发布，<https://github.com/renzhekai/open-office-desktop/releases/tag/v0.1.0-dev-20261116>），安装包和 `.sha256.txt` 上传后大小核对一致，记录 `evidence/releases/v0.1.0-dev-20261116.json`。说明里写了改表格的用法，以及“1.7B 偶尔漏改或改错字，4B 可在设置里下载”。
    - 先用 GitHub 接口确认 11-09 的安装包（627,732,938 字节）仍在 Releases，再删除本机 `dist/` 里的 11-09 安装包和 `.sha256.txt`。`dist/` 现在只剩 11-16 安装包和两个早期原型文件夹。
    - 项目根目录有两张不是本会话生成的图片（`assistant-ball-preview.png`、`assistant-shapes-preview.png`，11-16 03:43），没有提交也没有动。

55. **AI 助手改段落和文字格式；修字号只有一半；装配 r11（2026-11-16，Claude Code）：**
    - **用户：** “继续”。没有回答第 53 条后提的“要不要把 4B 设为推荐模型”，设置保持 1.7B。接着做用户 11-09 要求里“让助手能改样式”的普通文档部分（表格已在第 53 条完成）。
    - **新命令和读回：** `document.outline` 每段带上整段一致的格式（加粗、斜体、下划线、字号、颜色、对齐，用 `ApiRange.private_GetTextPr()` 读，只有整段一样才写）；新的只读命令 `format.read {find}`（读出前 20 处的格式）；新的修改命令 `format.selection`（给选中内容设文字格式，对齐和样式作用于选中内容所在的段落）。刚改完立刻读结构时对齐可能还是旧的（编辑器还没重算），测试都在助手空闲后再读。
    - **修了一个老问题：** 编辑器的文档构建接口 `SetFontSize` 要的是半磅，原来直接传磅数，“字号 16”实际变成 8 磅；表格、段落、文字三种格式命令都受影响（第 53 条的表格“字号改成小四”会变成 6 磅）。改为传两倍，`format.read` 读回 16 已核对。
    - **基线（旧的对话方式，模型自己调工具、每步点“执行”）：** 7 个段落场景只对 1 个（`documents-0`）；确认卡片也只显示命令的通用说明，看不出要改哪里。
    - **程序读格式要求（`requestedDocumentFormats`）：** 按分句读位置和格式，没写位置的分句沿用上一句。位置：标题（第一个有字的段落；“小标题”“二级标题”里的“标题”不算）、第 N 段、第 N 到 M 段、最后 N 段、倒数第 N 段、“X”开头的段落（也认不带引号的“（一）”“一、”“1.”）、含有“X”的段落、文中所有“X”、全文、英文 title / paragraph N / every "X"；什么都没说时用选中的文字。格式：加粗、斜体、下划线、对齐、字号（含“小四”“二号”）、文字颜色、突出显示、一/二/三级标题、正文样式。段落按人数（只数有字的段）。同一处的几项合成一条；已经是这样的不列；整段的下划线、突出显示没有对应命令，算“没读懂”。全读懂就直接列出，不调用模型；有一处没读懂就照旧交给模型。提问和“写一篇…”不走这里。
    - **测试接口：** `assistant_live.py` 新增段落检查（第 N 段、倒数第 N 段、开头是、含有；样式、加粗、对齐、字号、颜色）、文字检查（用 `format.read`，每一处都要符合）、`textSnapshot`/`textUnchanged`（`document.getText` 给的是 Markdown，标题前多了“# ”，比较前去掉这些标记），`{"apply": true}`（有“全部改正”就按，没有就逐个按“执行”）。
    - **样例：** `fixtures/assistant-samples/documents/`（通知、会议纪要、英文报告）7 个调试场景；`documents-holdout/`（培训安排、客户信）7 个留出场景。留出场景和调试场景同时写好，但规则只按调试组的结果调，留出组只在最后跑了一次。
    - **实测（1.7B，`evidence/assistant-live/`）：** `documents-1` 5/7，没过的两项都是检查本身写错（没改的段落读回来是 “Normal” 而不是空；标题前的“# ”被当成文字变了）；修好检查后 `documents-2` 7/7、留出 `documents-holdout-1` 7/7。表格复查 `tables-11` 10/11、`holdout-6` 7/8，没过的仍是“笔计本”“办工用品”两处错别字（1.7B 能力，第 53 条）。段落格式请求读懂时 1 秒左右出结果。
    - **测试：** 构建 `live-14`，CTest 3 组共 113 项全过（契约 21、界面 45、助手 47）。新增 `theProgramReadsDocumentFormatRequestsItself`（标题已加粗时只列其余、空段不计数、开头/含有/最后、文字的颜色和突出显示、选中内容、读不懂时交给模型、英文）。
    - **装配 r11：** `python -I scripts/stage_host_candidate_runtime.py --target build/full-source-run-builtin-ai-r11 --build-label live-14 --ai-engine dependencies/llama.cpp-b12202`：复制 20,972 个文件，20,971 个逐个一致（另一个是换上的新宿主），宿主 `44a4911cd991fc3016030d5d1d86b888e011d2174ff416e4fe375d43e0b3c387`（和实测用的开发程序一模一样）；记录 `evidence/host-candidate/candidate-runtime-full-source-run-builtin-ai-r11.json`。在 r11 上复跑命令探测、一个段落场景和一个表格场景（`evidence/assistant-live/r11-check.json`）全过，r11 里没有留下配置或模型文件。
    - **安装包和发布：** `SOURCE` 改为 r11；`OpenOffice-Setup-0.1.0-dev-20261116-2-win64.exe`，627,241,227 字节，SHA256 `cb4f6a0038b26144d0132dc1cc15161fbbef64e23aa47c7ae96d431e8d1eac20`；同日第二版，用 `--same-day 2`；编译 76 秒；静默安装 46 秒，21,091 个文件无一不符，多出的正好是卸载程序两件和许可证；启动退出码 0、引擎连上；卸载后一个文件也不剩；记录 `evidence/installer/OpenOffice-Setup-0.1.0-dev-20261116-2-win64.json`。代码推送后发布为 `v0.1.0-dev-20261116-2`，见第 56 条（已完成）。

56. **r11 已发布；用户新要求：推荐 4B、云端模型、快速切换模型；用户反馈“优化样式”失败（2026-11-16～17，Claude Code）：**
    - 代码 `707cddf` 推送后发布 `v0.1.0-dev-20261116-2`（<https://github.com/renzhekai/open-office-desktop/releases/tag/v0.1.0-dev-20261116-2>），安装包和 `.sha256.txt` 上传后大小核对一致，记录 `evidence/releases/v0.1.0-dev-20261116-2.json`。用 GitHub 接口确认 r10 安装包（627,409,948 字节）还在 Releases 后，删了本机那份；`dist/` 只剩 r11 安装包和两个早期原型文件夹。
    - **用户新要求（原话）：** “改为推荐4b，然后可以加入apikey，可以通过接入模型供应商的api和baseurl来增加云端模型，增加快速切换模型的模型列表，分为本机模型和云端模型，如果打开了本机ollama选项则有ollama模型”。这是用户自己改了“AI 只在本机运行”的边界：云端模型会把提问和相关文档内容发给服务商，界面要讲清楚，切换前问一次；API Key 用 Windows 数据保护加密保存。
    - **用户反馈（截图）：** 在 r11 里说“帮我优化一下样式”，走了旧的对话方式，模型提出“设置单元格格式”，卡片只显示命令的通用说明，点“执行”后“命令参数无效”。要改：模型提出的命令先检查参数，不对就让模型改、不让用户确认坏命令；确认卡片写清楚要改什么；“优化样式/美化/好看一点”这类笼统要求由程序给一套默认的格式计划。
    - 这些在做，见第 57 条。

57. **推荐 4B、云端模型、模型列表；修“优化样式”失败；装配 r12（2026-11-16～17，Claude Code）：**
    - **用户要求（原话见第 2 节表格）：** 推荐 4B；能加 API Key、通过服务商的 API 和 Base URL 增加云端模型；助手里能快速切换模型，分本机模型和云端模型，打开 Ollama 选项时还有 Ollama 模型。另外截图反馈“帮我优化一下样式”失败（第 56 条）。
    - **当前模型（`model_catalog`）：** 一个设置 `ai/activeModel`：`builtin:<id>`、`ollama:<名称>`、`cloud:<服务商 id>/<模型>`。没设过时按旧设置推出来（以前开了“用 Ollama”就是 Ollama）。测试可用 `OPEN_OFFICE_AI_ACTIVE`；旧的 `OPEN_OFFICE_AI_BACKEND=builtin|ollama` 仍有效。`aiSettings()` 统一取设置；`OPEN_OFFICE_SETTINGS_FILE` 让测试把设置写进自己的 INI 文件——两组测试的 `initTestCase` 现在都这样做，不再碰用户的注册表（以前下载、选模型的测试会写用户的设置）。
    - **云端服务（新文件 `app/assistant/cloud_models.*`）：** `ai/cloudProviders`（JSON：id、名称、Base URL、模型名）；Key 存 `ai/cloudKey/<id>`，值是 `dpapi:` 开头的 CryptProtectData 密文（带本程序的附加熵，`crypt32` 链接）；`ai/cloudConfirmed/<id>` 记“已同意发给它”。Base URL 必须 https，只有 127.0.0.1/localhost 可以 http。删除服务商同时删 Key 和同意记录。
    - **请求（`EngineClient::setCloud`）：** 同一个兼容 OpenAI 的客户端，云端模式下：地址是 `<Base URL>/chat/completions`；请求带 `model`；不发引擎专用的 `chat_template_kwargs`、`reasoning_effort`、`response_format`（各家支持不一，程序本来就会从回答里取 JSON）；走系统代理（内置引擎仍然不走代理）。错误按状态码说人话（401/403 Key 不对或没权限、404 地址或模型名不对、402/429 额度或太频繁、5xx 服务问题、连不上、超时、安全连接失败），后面附服务商原话。`fetchModels()` 读 `<Base URL>/models` 给“获取模型列表”。
    - **助手（`LocalAssistant`）：** `AiBackend { Builtin, Ollama, Cloud }` 取代原来的“是否内置”；`modelChoices()` 给分组列表；`chooseModel(key)` 切换并记住（回答中不能切）；`setOllamaEnabled()` 取代 `setBackend()`：只是让 Ollama 的模型出现在列表里，关掉时如果正用 Ollama 就回到内置模型。云端时系统提示改成“你通过云端服务运行，用户已同意…”，不调整推理设置，不预热。换了模型来源（本机↔云端↔Ollama）对话上下文从头开始（各家的消息格式不同），界面会说。
    - **界面：** 悬浮球“新对话”左边的模型按钮和分组菜单（`showModelMenu`、`chooseModel`、`modelChoices` 是测试接口）；切到云端前问一次；设置页改名“AI 模型设置”，加“云端模型（API Key）”一节（列表、修改、删除、添加）和 `CloudProviderDialog`（名称、接口地址、API Key 密码框、模型名、获取模型列表、说明发送范围；修改时 Key 留空就不改）。本机模型的“使用”按钮在用云端或 Ollama 时也能直接换回本机。MCP 的 `test.state` 多了 `modelKey`、`backend`，测试工具多了 `test.model`（不弹确认）。
    - **截图问题：** `validateCommand` 现在还查：格式命令至少给一种格式；`selection.select` 只能给一种位置；`rows/columns/paragraphs` 要写成 1、2-4、1,3 或 all。`handleProposedCommand` 先查，不合格的悄悄退回模型（模型能看到原因），不出“执行”卡片；合格的卡片用 `describeCommand()` 写清（例如“第 1 张表格第 1 行、第 1–4 列：加粗、底色 #D9E2F3、居中”）。“优化/美化/调整…样式/格式/排版”“好看点”等不点名格式的要求（`vagueStyleRequest` 且没有 `namesAFormat`）由 `offerDefaultStyle` 给默认计划：光标所在或点名的表格；说到“表格”就每张表；否则整篇文档加每张表。
    - **顺序调整：** 打开了文档时，先读文档（全文、选区、结构），程序能做的（默认样式、段落和文字格式）直接做；要模型的（表格计划、改写、起草、对话）才等模型就绪。所以没下载模型也能用改格式。
    - **测试：** 构建 `live-15`、`live-16`，CTest 3 组共 122 项全过（契约 21、界面 49、助手 52）。新增：`cloudProvidersKeepTheirKeysSealed`（地址规则、模型名拆分、id、DPAPI 往返且设置文件里没有明文、篡改后取不出、改时不丢 Key、删除连带 Key 和同意记录）、`cloudRequestsAreOpenAiShaped`、`aCloudModelAnswersThroughItsService`（假服务：路径、Bearer Key、模型名、系统提示、401 的说法、切回本机、Ollama 分组）、`badCommandsAreCaughtAndChangesDescribed`、`vagueStyleRequestsGetTheProgramsDefaults`；界面 `theModelListSwitchesAndAsksOnceBeforeCloud`、`cloudServicesAreAddedInTheSettings`、`badCommandsNeverReachThePersonAndChangesAreDescribed`（截图的情形）、`vagueStyleRequestsGetDefaultsWithoutAModel`。旧测试按新行为改了两处（设置页标“推荐”且是 4B；宿主命令测试的假编辑器要回答读取）。
    - **真实编辑器实测：** 默认样式两个场景（`style-1`：采购清单“帮我优化一下样式”列出 5 处并全部生效；通知“帮我优化一下排版”3 处）全过。云端路径：在本机用 llama.cpp 起一个兼容 OpenAI 的服务（4B，只听 127.0.0.1，测试完已关），设成云端服务商，跑 4 个表格场景（`cloud-1`）全过，最终状态 `cloud:local/qwen3-4b`。全部回归（1.7B，`final-*`）：调试表格 `final-tables` 10/11（没过的那项：只要求“已完成的行标浅绿底色”，1.7B 又顺手把“完成/done”改成“已完成”），留出表格 8/8，段落调试 7/7，段落留出 7/7，默认样式 2/2。加上“只要求格式时丢掉模型的文字改动”（`asksForTextChanges`）后重编 `live-16`，两组表格复跑 `final2-tables` 11/11、`final2-holdout` 8/8。
    - **装配 r12：** `python -I scripts/stage_host_candidate_runtime.py --target build/full-source-run-builtin-ai-r12 --build-label live-16 --ai-engine dependencies/llama.cpp-b12202`：复制 20,972 个文件，20,971 个逐个一致（另一个是换上的新宿主），宿主 `2404848b3e10fc43c372214c61f2a438ad92270c2b8111241c3918074c92bb90`（和实测用的一模一样）；记录 `evidence/host-candidate/candidate-runtime-full-source-run-builtin-ai-r12.json`。在 r12 上复跑命令探测、默认样式（采购清单）、成绩表三个场景（`evidence/assistant-live/r12-check.json`）全过，r12 里没有留下配置或模型文件。
    - **安装包和发布：** `SOURCE` 改为 r12；`OpenOffice-Setup-0.1.0-dev-20261117-win64.exe`，627,172,291 字节，SHA256 `d9be5391c10aa810d614edddca42f03c9b59ae638d3b2411967e65eed1723e70`；编译 73 秒；静默安装 46 秒，21,091 个文件无一不符，多出的正好是卸载程序两件和许可证；启动退出码 0、引擎连上；卸载后一个文件也不剩；记录 `evidence/installer/OpenOffice-Setup-0.1.0-dev-20261117-win64.json`。代码推送后发布为 `v0.1.0-dev-20261117`，见第 58 条（已完成）。
    - **没做/要注意：** 没有接真正的外网服务商测试（不替用户填 Key）；设置页和模型菜单的样子没有在屏幕上看过（测试接口都验证了）；云端模型不支持 JSON schema 约束，表格计划靠从回答里取 JSON；用户机器上的模型选择仍是 1.7B，要用 4B 在模型列表里点一下（安装版要先在设置里下载 4B）。

58. **r12 已发布；用户反馈：做表格有问题且查不出来、模型列表很丑不合软件风格（2026-11-17，Claude Code）：**
    - 代码 `333f465` 推送后发布 `v0.1.0-dev-20261117`（<https://github.com/renzhekai/open-office-desktop/releases/tag/v0.1.0-dev-20261117>）。前两次 `gh release create` 在连 `api.github.com` 时超时（走的是用户代理的 TUN 地址 198.18.x，按用户要求没动代理）；第一次 GitHub 自己撤掉了半成品草稿，用 `gh api` 列过发布确认没有残留；第三次成功，上传后大小核对一致，记录 `evidence/releases/v0.1.0-dev-20261117.json`。确认 r11 安装包还在 Releases 后删了本机那份。
    - **用户反馈（原话）：** “做表格会有问题，而且无法检查出来，我觉得图2的模型列表很丑，而且不符合我软件风格”。截图 1：让助手做表格，模型写的 Markdown 表格表头是空的（先写了“|”再写分隔线），程序照原样粘贴，结果第一行是空的一格，列宽很窄（“项目”竖着断成两行）；确认卡片里显示的是原始的“|------|”；插入后助手说“已经写进文档了”，没发现问题。截图 2：模型列表用的是系统默认菜单，分组标题没显示出来，和悬浮球的样子不一样。
    - 正在改，见第 59 条。

59. **修 DeepSeek 400、做表格出错且查不出来、模型列表改成悬浮球风格；实测误用了用户的 DeepSeek（已改）；装配 r14（2026-11-17～20，Claude Code）：**
    - **DeepSeek 400（用户贴的报错）：** OpenAI 式的服务要求模型的每个工具调用后面都有对应的工具结果。我们只执行第一个工具（一次一个），却把模型一次要的所有调用都存进对话；用户打断、到轮数上限时也会留下没回复的调用。改法：`EngineClient::toOpenAiMessages` 发送前补齐——下一条非工具消息之前，每个还没回复的调用补一条“没有执行”的结果；没有对应调用的工具结果丢掉。`LocalAssistant`：对话里只存真正要执行的那一个调用；到轮数上限不存调用；用户在调用待确认时又说话，先补一条“用户没有执行”。测试 `aCloudModelAnswersThroughItsService` 里加了一个像 DeepSeek 一样严格的假服务（有没回复的调用就返回 400），模型一次要两个工具，执行一个后再问，修好前会失败；`engineMessagesUseTheOpenAiShape` 加了补齐的各种情况。
    - **做表格（截图 1）：** 在真实编辑器里复现：模型写的 Markdown 表格在分隔线前多了一行“|”、表头在分隔线后面，程序照原样转成 HTML，结果第一行是空的一格，表格没有宽度（编辑器按内容挤窄，“项目”一字一行）。在编辑器里试了三种写法：表格加 `width:100%` 就按整页宽排。改法：
      - `markdownTables()` 先把表格整理规整：丢掉只有竖线的行，分隔线在哪都行，第一行有字的当表头，每行补齐/合并到表头的列数；
      - 输出整页宽的表格，表头浅蓝底加粗、各列等宽；
      - 插入后读回核对（`insertedTableProblems`）：在 `document.outline` 里按行数、列数、表头找这张表，并看它占页面宽度多少（大纲里的表格现在带 `width`，按网格宽度与版心宽度算）；不对就把结果改成失败（`table_mismatch`）告诉人和模型，对了就加一句“插入后核对：表格的行数、列数和表头都对”；
      - `text.insert` 加了 `position: end`（文档最后）；用户的话里有“文末/末尾/最后”时程序把位置改成 end（截图里说“文末”却插在标题后面）；
      - 确认卡片里用格式预览（表格就是表格），不再显示“|---|”。
    - **模型列表（截图 2）：** 原来是系统菜单，分组标题都没显示。改成悬浮球自己的样子：圆角卡片（和气泡一样的底色、细边、阴影）、灰色小号分组标题、行像快捷按钮那样悬停变色、当前模型用强调蓝加粗加 ✓ 并有浅蓝底、推荐模型带蓝色小标签、大小或服务商名靠右、底部蓝色“管理模型…”；深色外观跟着变；显示在按钮上方。在屏幕上看过。测试接口 `modelMenuLines()`。
    - **实测用错了模型（要记住的坑）：** 用户在自己的设置里把 DeepSeek（服务商 `ds`）设成了当前模型。`assistant_live.py` 以前读用户本人的设置，`--model` 只决定“用哪个本机模型”，不改“用本机还是云端”。所以 11-17 晚上 r13 的那轮实测（记录 `make-table-qwen3-4b`、`make-table-qwen3-1.7b`、`r13-tables`、`r13-holdout`、`r13-documents`、`r13-documents-holdout`、`r13-style`、`r13-make-table`、`r13-check`，共 9 次）其实都是用户的 DeepSeek 回答的（用了用户的 Key 和额度；发出去的只是 `fixtures` 里的示例文档，没有用户的文件），记录里的 `tokensPerSecond` 是 0、`modelKey` 是 `cloud:ds/deepseek-flash` 可以看出来。之前说的“1.7B 全过、4B 3/3”不成立，那些记录只能算“用 DeepSeek 跑过 r13，全过”。改法：`assistant_live.py` 现在总是用自己的设置文件（`OPEN_OFFICE_SETTINGS_FILE` 指到本次的工作目录）、`OPEN_OFFICE_AI_BACKEND=builtin`、`--model` 默认 `qwen3-1.7b`；开始前查 `test.state`，不是本机模型就停下、什么都不问；结束时再查一次，答案不是来自指定的本机模型就算失败。
    - **用真正的本机模型才发现的问题：** 1.7B 做表格时把表格写成 HTML（`<table><tr><td>…`）放在 `text.insert` 里，程序把这些标签当文字插进了文档，模型还说“已成功插入表格”；插入后核对只认 Markdown 表格，所以没查出来。改法（程序做，不靠模型）：新函数 `htmlAsMarkdown()` 把模型写的 HTML 表格变成 Markdown 表格（`<tr>`、`<td>` 没闭合也行，实体字符照读，格子里的“|”换成全角），标题、加粗、列表项、段落也变成 Markdown，其他标签去掉；没有这些标签的文字原样不动（“a < b”不受影响）。助手要插入的文字里有 HTML 表格、或者标着 plain 却是表格，程序都改成 Markdown 再走预览、整页宽、插入后核对。
    - **文档里已有表格时“在文末加一个表格”：** 以前只有句首是“做/画/列一个表格”才算新建；“在文末加一个表格”“在后面再加一张新表格”“整理成表格”在有表格的文档里会被当成改原来的表格。现在 `tableRequest` 认出这些是新建（“增加表格的行高”“表格加一个表头”“把表格做成三列”仍是改原表格）。选中了文字时，说到“文末/文档最后/全文末尾”也不再当成改写选中的文字（“这段末尾加一句”仍是改写选中的文字）。
    - **用户说了列名、模型却漏了表头：** 4B 做“两列：姓名、电话”的表格时第一行直接是“张三 | 13800000001”，插入后核对只和模型自己的表格比，所以说“表头都对”。改法：`requestedColumns()` 从要求里读出列名（“两列：姓名、电话”“列为项目、数值、单位”“三列，分别是…”“表头是…”；“列出温度…”不算），`withTableHeader()` 在模型的第一行明显是数据（没有任何一个列名，且某一列和下一行一样带数字）时把列名补成表头；表头换了说法（“名字 | 手机号”）或全是文字的表格不动。
    - **表头前的“| - | |”：** 4B 有一次在表格最前面写了一行“| - | |”，程序把它当成了表头（第一格“-”、第二格空）。现在只有竖线、横线、冒号、空白的行都不算行（以前只丢掉全空的行）；丢掉后，用户说了列名的就补上表头。
    - **只要求改文字时不改格式：** 1.7B 在“手机号统一写成11位数字，邮箱写错的改正”里给一个手机号格子计划了“加粗”（理由“需加粗显示”）。现在要求只说改文字（统一、改正、填上、检查……）、没提格式时，程序去掉模型计划里的格式修改（和“只说格式时去掉模型的文字修改”对称；笼统的“优化样式”不受影响）。原来的界面测试里“检查一下这个表格”会顺带给表头加粗，现在改为不加。
    - **能查出来：** `assistant_live.py` 加了 `tableShape` 检查（行数、列数、表头、表头不能有空格、占页宽比例、是否在文档最后）、“插入文档”按钮和 `unchangedExcept` 的 `sameSize`（原表格不能多行少行）；场景 `fixtures/assistant-live/make-table/`：t1 截图那种坏表格直接插入，t2 在文末做三列表格，t3 做两列联系人表格，t4 文档里已有表格、光标在表格里，说“在文末再加一个表格”（原表格不能动）。对照：同一坏表格在旧的 r12 上检查出“5 行、表头是空的、没有宽度”。
    - **测试：** CTest 122 项全过（构建 `live-23`；新断言加在原有的测试函数里；中间的 `live-18`～`live-22` 是修改过程中的构建，`live-20`、`live-21` 有一个界面测试没过——测试里沿用了上一步的计数，没等新计划出来就点按钮，已改测试）。真实编辑器回归，确认是本机模型回答的（记录里 `modelKey` 是 `builtin:…`、有每秒字数）：本机 1.7B（构建 `live-23`）：做表格 4/4、改表格 9/11、留出表格 6/8、段落 7/7、留出段落 7/7、默认样式 2/2；4B：做表格 4/4（`live-23`），改表格 11/11、留出表格 8/8（`live-22`；和 `live-23` 只差读 Markdown 表格的一处，改表格的计划不经过它）。没过的都是模型自己的错，程序没拦住：1.7B 把“笔计本”改成“笔本”、漏了“办工用品”、手机号没统一成 11 位（要不要让程序做，等用户决定），留出值班表那次 1.7B 把一个本来对的号码改少了一位（同一场景在 `live-22` 上过了）。修改过程中的 `live-19`（1.7B）：改表格 9/11、留出 7/8，同样的错。记录在 `evidence/assistant-live/` 的 `live19-*`、`live22-*`、`live23-*`。
    - **装配 r14：** `python -I scripts/stage_host_candidate_runtime.py --target build/full-source-run-builtin-ai-r14 --build-label live-23 --ai-engine dependencies/llama.cpp-b12202`：复制 20,972 个文件，20,971 个逐个一致（另一个是换上的新宿主），宿主 `b2dfbe48a9e9a1a549973c251fc7de406b3d0b255b2977efdf6097396b83386e`（和实测用的一模一样）；记录 `evidence/host-candidate/candidate-runtime-full-source-run-builtin-ai-r14.json`。在 r14 上用本机 1.7B 复跑命令探测、坏表格直接插入、让模型做联系人表格、默认样式四个场景（`evidence/assistant-live/r14-check.json`，开始和结束都核对了是本机模型）全过，r14 里没有留下配置或模型文件。
    - **安装包和发布：** `SOURCE` 改为 r14；`OpenOffice-Setup-0.1.0-dev-20261120-win64.exe`，627,140,366 字节，SHA256 `139b49ac5f4a68f4c6d146c789e6cf7d40fe38ea3fa30e342b6233644d46a0d9`；在这台电脑上静默安装 58 秒，装了 21,091 个文件，逐个比对 0 处不同，启动正常，卸载后不留文件（`evidence/installer/OpenOffice-Setup-0.1.0-dev-20261120-win64.json`）。发布到 GitHub Releases 见第 60 条。
    - **还要注意：** 模型做的表格内容（比如“25℃”和单位列又写了“℃”）是模型自己写的，程序不改内容。云端只有这次误用 DeepSeek 跑过 r13（全过），以后测试不会再用用户的 Key。

60. **r14 安装包发布失败（网络），本机安装包都先留着（2026-11-20，Claude Code）：**
    - 代码、文档、记录已提交并推送（`79b1aa0`）。
    - `python -I scripts/publish_release.py dist/OpenOffice-Setup-0.1.0-dev-20261120-win64.exe --notes <说明>` 试了 5 次，每次都在上传安装包时断开：第 1 次 `EOF`，后 4 次 `write tcp 198.18.0.1:… -> 198.18.0.212:443: wsasend: An existing connection was forcibly closed by the remote host`（198.18.x 是用户的 TUN 代理；用户说过不要关 TUN，没有动）。每次失败后 `gh` 都删掉了半成品，查过 GitHub 上没有留下 `v0.1.0-dev-20261120` 的草稿或标签；r12（`v0.1.0-dev-20261117`）和更早的版本都还在。
    - 因为 r14 还没发布，按“发布核对后才删本机旧安装包”的规则，`dist/` 里的 r12（`…-20261117-win64.exe`）、没发布的 r13（`…-20261117-2-win64.exe`）和 r14（`…-20261120-win64.exe`）都先留着。
    - **接手要做：** 网络通了以后重跑上面的发布命令（说明文字在 `build/wasm-source/tmp/release-notes-r14-final.md`，不在仓库里，内容就是第 59 条的要点）；发布成功、核对大小后删掉本机的 r12、r13 安装包和它们的 `.sha256.txt`，在这里记一条。

61. **用户决定：程序不做“统一成 N 位数字”和“空格都填上 X”；再试发布仍失败（2026-11-20，Claude Code）：**
    - 用户回答“不需要，继续做吧”。我理解为回答第 59、60 条里留着的问题“要不要让程序自己做‘统一成 N 位数字’和‘空着的格子都填上 X’”：不需要，这两类继续交给模型（1.7B 会漏改或改错，见第 59 条的实测），以后不要再加这一步；“继续做吧”是接着把 r14 发布完。
    - 第 6 次发布又失败：`read tcp 198.18.0.1:… -> 198.18.0.212:443: wsarecv: A connection attempt failed because the connected party did not properly respond…`（超时，仍走用户的 TUN 代理，没有动）。查过 GitHub 上没有留下 `v0.1.0-dev-20261120`，最新的仍是 r12。连续 6 次都在上传 627 MB 的安装包时断开，像是这条网络对大文件上传不稳定；没有再试。
    - 本机 `dist/` 的 r12、r13、r14 安装包都还留着。发布成功后的步骤见第 60 条。

62. **起草的排版风格：风格包＋权重＋模型挑选（“模型审美”）；装配 r16（2026-11-20，Claude Code）：**
    - **用户要求（原话）：** “尝试加入模型审美，当用户想要让ai助手创作时能有好的审美，加入之前我说的权重”。对应 `requirements.md` 5.3（预先规定常用的格式、颜色等并附上权重，让不常见的也能在需要时被选中）、7.2（得分＝通用先验＋用户偏好＋场景匹配＋少量探索，加权求和并设下限；先由代码筛 5 到 8 个，再由模型挑；权重挂在整套搭配上；颜色用算法生成并保证对比度；目录用 JSON 并校验，可做成风格包）、7.3（模型只做小而明确的决策）。
    - **风格包（`app/assistant/style_packs.json`，编进程序，Qt 资源 `:/style_packs.json`）：** 9 个，每个是一整套搭配：配色（色相 hue＋鲜艳度 chroma，颜色由算法生成）、标题/正文字体、四级字号、标题对齐、小标题下是否画线、正文行距/首行缩进/段后距、强调方式（强调色或只加粗）、表格（实色表头/浅色表头/三线表，是否隔行底色）。有 `prior`（通用权重）和 `scenes`（各场景 0–1）。现有：稳重蓝、公文黑白、简约灰蓝、科技青、清新绿、活力橙、喜庆红、典雅紫、学术三线表。读取时逐项校验（字体名只许字母、数字、空格、连字符，防止塞进样式；色相、字号、行距有范围；场景名要认识；id 不能重复），不合格的包丢掉并说明原因。
    - **打分和挑选（`app/assistant/document_style.{h,cpp}`，程序做）：** 场景由起草类型（通知→公文、纪要→会议、总结→汇报、邮件/请假条→书信、方案→活动）和要求、草稿标题里的词（节日、财务、教学、技术、求职……）判断；得分＝0.30×通用权重＋0.55×场景匹配＋0.15×用户偏好（−1～1）＋探索（0～0.12 的随机数），最低 0.05。取前 4 个，再从其余里按权重抽 1 个，共 5 个候选交给模型（任务 `styleChoice`，输出用 JSON 枚举限定只能是这 5 个 id，不推理，温度 0.3）；模型没答或答错时按权重抽。“换个风格”按权重从没看过的里抽（不调模型）。**用户偏好这一项现在是空的（都为 0）**：学用户风格（需求 5.5、第六节）还没做，需要“风格档案”能看、能改、能删、能暂停，留给以后。
    - **配色算法：** 由 hue/chroma 用 HSL 生成，每种颜色都按 WCAG 对比度调到达标：主色（标题、实色表头）对白色 ≥ 7:1，强调色 ≥ 4.5:1，隔行底色上正文 ≥ 12:1，浅色表头上正文 ≥ 7:1、主色 ≥ 4.5:1；chroma 为 0 时是黑灰。测试里对每 15° 色相、5 种鲜艳度都核对了。没有用 QColor（助手库只连 Qt Core）。
    - **套用到文档（`markdownToHtml(..., style)`）：** 第一行一级标题是标题（居中/左对齐、标题字体和字号、主色、加粗）；`#`/`##` 是小节（主色、可选下边线），`###` 起是小小节；正文段落（正文字体、字号、深灰 #262626、行距、段后距、首行缩进两字）；列表项同正文字体；`**加粗**` 用强调色；表格按包（实色/浅色/三线表、隔行底色、纯数字列右对齐）；最后一两行如果是落款单位或日期就靠右。在真实编辑器里先测过粘贴会保留哪些样式（颜色、字体、字号、对齐、行距、首行缩进、段落下边线、单元格底色、边框颜色、三线表的单元格上下边线都保留）；不传风格时输出和以前一样。
    - **草稿的层级由程序整理（`draftMarkdown`）：** r15 复查时 1.7B 把标题写成“## 中秋节游园活动方案”、小节写成“###”，整篇降了一级（标题被当成小节）。现在插入前程序把第一行（任何级别的标题，或单独一行的短标题如“关于召开安全会议的通知”）变成“# ”，下面最高一级的小节对齐成“##”。
    - **界面：** 起草结束后显示一张“排版：<风格名>”卡片：一句说明（如“中国红标题、宋体正文、红色实色表头，喜庆隆重（模型从 5 个候选里挑的）”）＋草稿开头按这个风格的预览，按钮“插入文档 / 换个风格 / 重写 / 复制”。插入后这份文档记住这个风格：之后在这份文档里起草沿用它（仍可换），对话里插入的内容（比如做的表格）也用它。没起草过的文档还是原来的样子。
    - **测试接口：** `test.state` 多了 `documentStyle`（风格 id、名称、主色、强调色、标题对齐和字号、小节和正文字号、字体）；`assistant_live.py` 加了 `draftLook` 检查（标题的对齐、颜色、字号、加粗，小节颜色和字号，正文字号；颜色按文字读，因为整段读时标题样式自带的颜色会让结果变成“自动”）；场景 `fixtures/assistant-live/create/`（中秋游园活动方案、安全会议通知、新版本上线总结、学习方法文章先换风格再插入），空白文档 `fixtures/assistant-samples/create/blank.docx`（`make_assistant_samples.py` 生成，原有示例重新生成后逐字节不变）。
    - **测试结果：** CTest 125 项全过（构建 `live-27`；助手测试新增 3 项：风格包校验和配色对比度、权重挑选、按风格生成 HTML 和层级整理；两个界面测试改为走风格卡片，并测了“换个风格”）。真实编辑器（本机 1.7B）：起草 4/4（活动方案→喜庆红、通知→公文黑白、上线总结→科技青、学习文章换风格后→公文黑白），做表格 4/4、默认样式 2/2 也没受影响。用编辑器自己的调试接口截图看过活动方案（稳重蓝）和两种表格（三线表、实色表头隔行底色）的样子。
    - **测试时的环境问题：** 用户自己的 ComfyUI（`--port 8188`）占着 12 GB 显卡里的 11.4 GB，内置引擎第一次报“内存或显存不够”。没有动 ComfyUI；实测改用一份只有 CPU 版的引擎（`build/wasm-source/tmp/engine-cpu-only`，用 `OPEN_OFFICE_AI_ENGINE` 指过去，每秒约 17 字）。用户拒绝了这次的屏幕控制，所以截图是用开发实例的调试端口（`cdp_shot.mjs`，只截我们程序的编辑页面）。开发工具 `mcp_dev.py` 也改成用自己的设置文件和本机模型。
    - **装配：** `live-25` 的程序在完整构建前已用快速编译生成过、没有重新链接，装配脚本拒绝（“the host executable is not from the named build”），删掉构建产物后用 `live-26` 重新链接装配了 r15；r15 复查发现上面的层级问题，修好用 `live-27` 装配 r16：`python -I scripts/stage_host_candidate_runtime.py --target build/full-source-run-builtin-ai-r16 --build-label live-27 --ai-engine dependencies/llama.cpp-b12202`：复制 20,972 个文件，20,971 个逐个一致（另一个是换上的新宿主），宿主 `2c82246db9daef692263292f2827fe4ad3bf8d790fa784e9782c2acbf82155bb`（和实测用的一模一样）；记录 `evidence/host-candidate/candidate-runtime-full-source-run-builtin-ai-r16.json`。在 r16 上用本机 1.7B（CPU 引擎）复跑命令探测、坏表格插入、中秋活动方案、安全会议通知、默认样式 5 个场景：第一次（`r16-check`）活动方案报“没有正文段落”——那篇草稿全是标题和列表，是检查写得太严；改成没有普通段落时看列表项字号，重跑（`r16-check-2`）5 个全过。r16 里没有留下配置或模型文件。
    - **安装包和发布：** `SOURCE` 改为 r16；`OpenOffice-Setup-0.1.0-dev-20261120-3-win64.exe`，627,228,347 字节，SHA256 `b45ad8af30a66e3b5e7e4bb86422723e8aa39c147e034d2f2373b965788c7eb5`；在这台电脑上静默安装 57 秒，装了 21,091 个文件，逐个比对 0 处不同，启动正常，卸载后不留文件（`evidence/installer/OpenOffice-Setup-0.1.0-dev-20261120-3-win64.json`）。发布到 GitHub 的结果见第 63 条。
    - **还没做：** 学用户的风格（偏好项为 0）、图表和形状（文档命令还不能插图表）、从文件夹读社区风格包、表格和演示文稿的风格；1.7B 起草时会把用户给过的信息也用【】括起来（提示词的问题，没改）。

63. **r16 已发布；本机旧安装包已删（2026-11-20，Claude Code）：**
    - 代码和文档已推送（`dcc52c9`）。`python -I scripts/publish_release.py dist/OpenOffice-Setup-0.1.0-dev-20261120-3-win64.exe --notes <说明>` 第一次就成功：<https://github.com/renzhekai/open-office-desktop/releases/tag/v0.1.0-dev-20261120-3>（预发布），安装包 627,228,347 字节和 `.sha256.txt` 都上传完整（`evidence/releases/v0.1.0-dev-20261120-3.json`）。用 `gh api` 核对过：r16 的两个文件状态都是 uploaded、大小一致；r12（`v0.1.0-dev-20261117`）还在。
    - 说明文字写了 r16 的排版风格，以及 r14 的修复（r14、r13、r15 都没有单独发布）。
    - 按“发布核对后删本机旧安装包”的规则，删掉了 `dist/` 里的 `…-20261117-win64.exe`（r12）、`…-20261117-2-win64.exe`（r13，没发布）、`…-20261120-win64.exe`（r14，没发布）、`…-20261120-2-win64.exe`（r15，没发布）和它们的 `.sha256.txt`；本机只留 r16 的安装包。r13、r14、r15 的运行目录还在 `build/` 里，需要时可以用 `build_installer.py --source` 重新出包。

64. **排版风格档案：学用户的排版偏好，可查看、可设、可暂停、可清除；装配 r17（2026-11-20，Claude Code）：**
    - **用户要求：** “开始做”。我理解为按上一轮“还没做的”顺序做第一项——学用户的排版偏好（打分公式里“用户偏好”一项此前为 0）。按 `requirements.md` 5.5 和第六节（学习信号表，原是【建议】，用户这次让开始做）做了一个保守、看得见的版本。图表和形状、表格和演示文稿的风格还没做。
    - **学什么（`app/assistant/style_profile.{h,cpp}`）：** 只学“起草时选哪套风格”。信号：插入时用的是第一次给出的风格（保留 AI 的选择）+0.3；换过风格后插入的（用户自己换的）+1.0；被“换个风格”换掉的 −0.5。撤销插入、导出/打印这些信号还没接（编辑器里的撤销不经过助手的命令）。
    - **规则：** 同一套风格至少 3 次、来自至少 2 份文档才算数（之前只是“还在观察”）；时间衰减，60 天减半；按场景分开：草稿的主场景下有几次记录就以它为主，少时向总体倾向靠（权重 3）；偏好 = tanh(加权和/3)，在 −1～1；最多保留最近 300 次。用户在档案里设的“常用”（+1，并且总会放进候选）和“不用”（不再推荐，打分前就去掉）优先于学到的。暂停时不再记录，已学到的照样参考。
    - **存什么：** 存在设置里（`style/profile`，和其他 AI 设置一样，测试时是测试自己的设置文件）：风格 id、场景、文档键的 SHA-1 前 12 位（只为区分“两份文档”，不存路径）、动作、时间；不存任何文档文字。
    - **界面：** “AI 模型设置”最下面加了“排版风格档案”一行（已记录几次、几个风格设了常用/不用）和“查看和修改…”，打开“排版风格档案”窗口（`app/ui/style_profile_dialog.{h,cpp}`）：说明怎么学、存在哪；“暂停学习”；每套风格一行（名称、样子、学到的情况：还没有记录 / 还在观察（N 次，M 份文档）/ 你常选它 / 你常换掉它 / 你设为常用 / 你设为不用），右边“自动 / 常用 / 不用”；“清除学到的记录…”（先问一次，手动设的保留）。离屏画成图片看过（`OPEN_OFFICE_TEST_SNAPSHOTS` 设了才画，平时不产生文件）。
    - **起草流程：** 打分时带上偏好（`stylePreferences`），设为“不用”的风格不进候选、文档记住的风格如果被设为“不用”也不再沿用；设为“常用”的不在前 5 时补进候选（最多 8 个）。“换个风格”记一次 rejected，“插入文档”记 kept 或 chosen。
    - **测试：** CTest 127 项全过（构建 `live-30`）。新增：`styleProfileLearnsSlowlyAndCanBeSet`（门槛、跨文档、按场景、衰减、手动优先、暂停、保存读回且只存散列、最多 300 条、主场景）和 `styleProfileShowsWhatWasLearnedAndCanBeSet`（窗口的每一行、设常用/不用、暂停、清除）；起草的界面测试里核对了“换个风格→插入”记下的两条信号；设置窗口测试里打开了档案窗口。（`live-28` 编译失败：界面测试少了一个头文件，`live-29` 修好；`live-30` 是加了截图开关后的完整重建。）
    - **装配：** `python -I scripts/stage_host_candidate_runtime.py --target build/full-source-run-builtin-ai-r17 --build-label live-30 --ai-engine dependencies/llama.cpp-b12202`：复制 20,972 个文件，20,971 个逐个一致（另一个是换上的新宿主），宿主 `a4da7ff961eefaddf74118d45025ad9d88b8fcd98573bcbf2555ed69c3db53c2`（和 `live-30` 构建出的一模一样；构建前删掉了旧的程序文件，保证是这次链接的）；记录 `evidence/host-candidate/candidate-runtime-full-source-run-builtin-ai-r17.json`。在 r17 上用本机 1.7B（CPU 引擎，显卡仍被用户的 ComfyUI 占着）复跑命令探测、坏表格插入、中秋活动方案（喜庆红）、学习文章先换风格再插入（科技青）、默认样式 5 个场景，全过（`evidence/assistant-live/r17-check.json`）；r17 里没有留下配置或模型文件。
    - **安装包和发布：** `SOURCE` 改为 r17；`OpenOffice-Setup-0.1.0-dev-20261120-4-win64.exe`，627,250,592 字节，SHA256 `20c982f663b9b5b71c6eca062f981238596db5319bcc7f959e707969544f0556`；在这台电脑上静默安装 56 秒，装了 21,091 个文件，逐个比对 0 处不同，启动正常，卸载后不留文件（`evidence/installer/OpenOffice-Setup-0.1.0-dev-20261120-4-win64.json`）。发布到 GitHub 的结果见第 65 条。
    - **发现：** 仓库根目录那两个没提交的图片（`assistant-ball-preview.png`、`assistant-shapes-preview.png`）是界面测试 `continuousCornersStayInsideTheirRect`、`assistantBallArtRendersBothThemes` 存到“当前目录”的预览图（在仓库根目录跑测试时就会生成），不是用户的文件；仍然没有动它们。
    - **还没做：** 从用户已有的文档里提取颜色字体做冷启动；撤销、导出、打印这些信号；学风格包以外的细节（字号、颜色微调）；图表和形状；表格和演示文稿的风格。

65. **r17 已发布；本机只留 r17 的安装包（2026-11-20，Claude Code）：**
    - 代码和文档已推送（`02afb44`；第一次推送 TLS 握手失败，第二次成功）。`publish_release.py` 第一次就成功：<https://github.com/renzhekai/open-office-desktop/releases/tag/v0.1.0-dev-20261120-4>（预发布），安装包 627,250,592 字节和 `.sha256.txt` 都上传完整（`evidence/releases/v0.1.0-dev-20261120-4.json`）；`gh api` 核对过 r17 两个文件都是 uploaded、大小一致，r16（`v0.1.0-dev-20261120-3`）还在。
    - 删掉了本机 `dist/` 里 r16 的安装包和 `.sha256.txt`，只留 r17 的。

66. **表格（XLSX）和演示文稿（PPTX）能用了：新建、打开、编辑、保存、另存为；修演示编辑器一打开就只读；装配 r18（2026-11-21，Claude Code）：**
    - **用户要求：** “开始做表格和演示文稿”。理解为先让软件能真正用表格和演示文稿（第一版的要求，也是给它们做排版风格和 AI 的前提）。
    - **之前挡住的地方：** 原生适配层 `requestOpen` 只认 DOCX、`canCreate` 只认文字、`requestCreate` 固定用文字编辑器（`etDocument`）；保存/另存为本来就按文档类型处理。改法：打开时按扩展名认三种并核对引擎识别的格式（`editableFormat`）；新建三种，按类型选编辑器（`etSpreadsheet`、`etPresentation`），空白模板 `converter/empty/zh-CN/new.xlsx|pptx` 存在才算能建；提示文字改为三种。助手的编辑命令都是按文字编辑器的 API 写的，`supportsEditorCommand` 只在当前是文字文档时给。
    - **演示编辑器一打开就只读（重要）：** 在真实编辑器里打开或新建演示文稿都会弹“使用文档时出错，使用另存为备份副本”并转成只读（`isViewMode` 为真）。用编辑器调试端口抓到两处：①运行目录缺 `editors/sdkjs/slide/themes/themes.js` 和主题缩略图——官方打包时会跑 `converter/allthemesgen` 生成，我们装配运行目录时漏了；②上游 v10.0.0 的中文语言包 `presentationeditor/main/locale/zh.json` 比英文少 107 条，“视图”页的 `tipOutlineView` 等没有，`ViewTab.js` 又没写默认值，按钮更新提示时读 `hint[0]` 报错，编辑器把它当成编辑错误转为只读。上游源码本身就这样（中文缺这些条目），不是我们的构建弄坏的。
    - **补充脚本 `scripts/complete_runtime_extras.py <运行目录>`：** 用运行目录自带、从源码编译的 `allfontsgen`、`allthemesgen` 在运行目录外（`build/runtime-extras/`）生成主题，再把 `themes.js`、`theme1`–`theme36`、`themes_thumbnail*.png` 加进运行目录（已有的文件不覆盖）；把各编辑器 `main/locale/zh.json` 缺的条目用英文原文补上（文字 41、表格 35、演示 107、PDF 259 条）。每个新增或改动的文件都记了 SHA-256（`evidence/host-candidate/runtime-extras-<运行目录>.json`）。**以后每次装配新版本都要在装配后跑它**；`build_installer.py` 加了检查：来源目录没有 `themes.js` 就拒绝出包。（装配脚本 `stage_host_candidate_runtime.py` 还是从 `full-source-run-wasm-candidate` 原样复制，没有改动已验收的运行目录。）
    - **助手在表格和演示文稿里：** 快捷栏写明“在表格里，助手能回答问题、起草文字（可以复制过去），还不能直接改单元格”（演示文稿同理），只有“起草…”和“本地 AI”；打字提问不读文档文字、不给模型改文档的工具（`LocalAssistant::setDocumentTools`）；“写一份……”起草后只有“复制”“重写”（不出排版卡片）。另修：助手面板开着时换了文档，快捷栏会立刻按新文档刷新。
    - **测试接口：** `document.create` 三种都可以；新增 `test.saveAs`（代替保存对话框给出路径，另存为并等它完成）。
    - **真实编辑器验证（自动，不点屏幕）：** `scripts/verify_office_kinds.py <标签> --runtime <运行目录>`：启动程序（自己的配置和设置、打开调试端口），对 XLSX 和 PPTX 各做：打开示例→确认可编辑→用编辑器自己的方法改（表格：选中 D2 粘贴文字；演示：加一页再粘贴文字）→保存→在保存的文件里找到文字；新建→确认可编辑→改→`test.saveAs`→文件里找到文字；再打开→在编辑器里读回。改内容通过 `scripts/editor_eval.mjs`（经调试端口在编辑器页面执行）。r18 上 18 步全过（`evidence/office-kinds/kinds-r18.json`）。开发时还用调试端口截图看过演示编辑器改好后的样子（工具栏可用，新加的页上有文本框）。
    - **测试：** CTest 128 项全过（构建 `live-35`）。新增界面测试 `spreadsheetsAndPresentationsGetAnAssistantThatAnswersAndDrafts`（表格里快捷栏和说明、提问不带工具且上下文写着“XLSX 表格”、起草只给复制、不读文档；演示文稿同样；回到文字文档功能都在）。中间：`live-31`、`live-32` 这个测试没过——测试里窗口没显示，换文档后悬浮球被收起，测试改为先显示窗口、换文档后再展开；`live-34` 没有重新链接程序（之前快速编译过），删掉产物后 `live-35` 装配。
    - **装配：** `python -I scripts/stage_host_candidate_runtime.py --target build/full-source-run-builtin-ai-r18 --build-label live-35 --ai-engine dependencies/llama.cpp-b12202`：复制 20,972 个文件，20,971 个逐个一致（另一个是换上的新宿主），宿主 `e3bea2b2c4aaa2422160189a1c83e76ea193215453e35e96e22f571d8cb63aea`（和 `live-35` 构建出的一模一样）；记录 `evidence/host-candidate/candidate-runtime-full-source-run-builtin-ai-r18.json`。随后 `python -I scripts/complete_runtime_extras.py build/full-source-run-builtin-ai-r18`：新增 562 个主题文件、补 4 个中文语言包（`evidence/host-candidate/runtime-extras-full-source-run-builtin-ai-r18.json`）。在 r18 上：`verify_office_kinds.py kinds-r18` 18 步全过；助手复查（命令探测、坏表格插入、中秋活动方案、默认样式，本机 1.7B、CPU 引擎）全过（`evidence/assistant-live/r18-check.json`）；r18 里没有留下配置或模型文件。
    - **安装包和发布：** `SOURCE` 改为 r18；`OpenOffice-Setup-0.1.0-dev-20261121-win64.exe`，663,920,326 字节（比上一版大约 36 MB，多了主题）；SHA256 `e88bcfe81c600192307fb10ab8849acc2d41df84801f8a1599d7cc35d7d88321`；在这台电脑上静默安装 46 秒，装了 21,655 个文件，逐个比对 0 处不同，启动正常，卸载后不留文件（`evidence/installer/OpenOffice-Setup-0.1.0-dev-20261121-win64.json`）。发布到 GitHub 的结果见第 67 条。
    - **还没做：** 助手直接改表格和幻灯片（这版 sdkjs 里没有表格和演示的 Builder API，要用编辑器内部的方法另写命令）；表格和演示文稿的排版风格；导出 PDF；docx/xlsx/pptx 兼容性回归测试集；和官方桌面版打包对比还缺哪些步骤（这次发现了主题和语言包两处）。

67. **r18 安装包发布失败（网络），本机安装包都先留着（2026-11-21，Claude Code）：**
    - 代码和文档已推送（`3eeba57`；第一次推送 TLS 握手失败，第二次成功）。
    - `publish_release.py` 试了 3 次，每次都在上传 664 MB 的安装包时断开：`write tcp 198.18.0.1:… -> 198.18.1.14:443: wsasend: An existing connection was forcibly closed by the remote host`（经过用户的 TUN 代理，没有动）。每次失败后都查过，GitHub 上没有留下 `v0.1.0-dev-20261121` 的草稿或标签；r17（`v0.1.0-dev-20261120-4`）还在。
    - 本机 `dist/` 里 r17 和 r18 的安装包都留着，发布成功、核对后再删 r17 的。
    - **接手要做：** 网络通了重跑 `python -I scripts/publish_release.py dist/OpenOffice-Setup-0.1.0-dev-20261121-win64.exe --notes <说明>`（说明在 `build/wasm-source/tmp/release-notes-r18.md`，内容是第 66 条的要点）。

68. **r18 已发布；本机只留 r18 的安装包（2026-11-22，Claude Code）：**
    - 用户说“现在再试”。`publish_release.py` 这次第一次就成功：<https://github.com/renzhekai/open-office-desktop/releases/tag/v0.1.0-dev-20261121>（预发布），安装包 663,920,326 字节和 `.sha256.txt` 都上传完整（`evidence/releases/v0.1.0-dev-20261121.json`）；`gh api` 核对过两个文件都是 uploaded、大小一致，r17（`v0.1.0-dev-20261120-4`）还在。发布前查过没有前几次留下的半成品。
    - 删掉了本机 `dist/` 里 r17 的安装包和 `.sha256.txt`，只留 r18 的。

69. **助手直接改表格和演示文稿：读表、写内容和公式、设格式；读幻灯片、加一页、改标题和正文；装配 r19（2026-11-22～23，Claude Code）：**
    - **用户要求：** “继续做”（接着上一轮列的“表格和演示文稿接下来能做的”第一项：让助手直接改单元格和幻灯片）；中途用户打断过一次，又说“继续”。
    - **编辑器里现成的接口：** 这版 sdkjs 其实带了表格和演示的编程接口，在 `AscBuilder.Cell.Api`、`AscBuilder.Slide.Api`（不是挂在 `Asc.editor` 上，所以之前以为没有）；文字用的 `AscBuilder.Word.Api` 也在同一处。改动套在编辑器跑插件命令的那一层里（`runBuilderScript`、`_beforeEvalCommand`、`_afterEvalCommand`、`onEndBuilderScript`），一次命令是一步可撤销的改动，并标记文档已修改——在调试实例里试过。
    - **新命令（`assistant_commands.cpp`，每个命令标明适用的文档：text、spreadsheet、presentation 或 any）：** 表格 `sheet.read`（已用范围或指定范围里每格的值、公式、加粗和底色、选区，最多 60 行 × 26 列）、`cells.set`（从 start 起按行写入，以 = 开头是公式）、`cells.format`（加粗、斜体、字号、文字颜色、底色、水平对齐、数字格式、细边框）；演示 `slides.read`（每页标题、副标题、正文各行、其他文字）、`slide.add`（有要点用“标题和内容”版式，只有副标题用标题页版式，没有合适版式就用文本框；默认加在当前页后面）、`slide.setText`（改第几页的标题、副标题或正文）；`edit.undo`、`edit.redo` 改为任何文档都能用。新参数类型：单元格地址（A1、A1:C10）、一块单元格（二维文字数组，最多 200 行 × 50 列）、几行文字（最多 12 行）。命令目录和编辑器各自校验一遍。
    - **演示文稿里的位置怎么认：** 版式里的占位框类型——“标题和内容”的内容框类型是 `unknown`（对象占位框）；页面上没有占位框（很多现成文件和我们的测试文件都是普通文本框）时，第一个有文字的形状当标题，第二个当正文；读回文字时不带项目符号。
    - **助手：** `LocalAssistant::setDocumentKind`：按当前文档类型只给模型对应的命令，系统提示也换成表格或演示的说明（例子：整列公式要和表头在一次写入里写完）；在表格和演示文稿里打字，先用 `sheet.read`/`slides.read` 读内容（整理成带列号、公式写在值旁边的文字，或每页一行），再直接对话（“写一页……”就是加一页）。确认卡片预览要写入的表格、要加的那页（标题加要点）。快捷栏说明改成一行放得下的“读表、写公式、设格式；改前先给你看”（原来那句太长被截断，是在测试里发现的）。
    - **程序替模型改正的：** 1.7B 常把表头和整列公式写低一行（D2 写“乘积”、D3 写 `=A2*B2`）：`alignedFormulaStart` 看要写的公式引用的是哪一行，如果都只引用落点的上一行（或下一行）就把整块挪过去；引用多行的（合计）不参与，正常引用上一行的累加公式（`=D2+B3`）引用两行也不会被误改。
    - **测试：** CTest 129 项全过（构建 `live-38`）。新增 `spreadsheetAndSlideCommandsAreChecked`（校验、适用文档、确认说明、表格和幻灯片整理成文字、挪行），界面测试 `spreadsheetsAndPresentationsGetTheirOwnCommands`（表格里先读表、只给表格命令、写入前给人看表格、执行的是 cells.set；演示文稿里加一页同样；回到文字文档功能都在）。`verify_office_kinds.py` 加了直接调用新命令的步骤（读、写公式、设格式、撤销、保存查文件；读幻灯片、文本框上改标题、没有版式和有版式时加一页、改标题、撤销、另存为查文件），开发目录上 29 步全过。实测（真实编辑器、本机模型听人话改）：新场景 `fixtures/assistant-live/office/`（D 列算乘积、表头加粗加底色、最后加一页带要点、改第 1 页标题），1.7B 第一次 3/4（只写了表头），在提示里加例子后模型一次写完整列但三次里两次低一行，加了挪行后 1.7B 6/6（乘积三次都对），4B 4/4。
    - **装配：** `python -I scripts/stage_host_candidate_runtime.py --target build/full-source-run-builtin-ai-r19 --build-label live-38 --ai-engine dependencies/llama.cpp-b12202`：复制 20,972 个文件，20,971 个逐个一致（另一个是换上的新宿主），宿主 `841babdbef7c38d741b013682fca392096bf3d27cff758c779da24ad438ff5d4`（程序文件比 `live-38` 的构建日志早约 2 分钟：之前快速编译过同一份代码，完整构建没有重新链接，在装配脚本允许的 10 分钟以内）；记录 `evidence/host-candidate/candidate-runtime-full-source-run-builtin-ai-r19.json`。随后 `complete_runtime_extras.py`：新增 562 个主题文件、补 4 个中文语言包（`evidence/host-candidate/runtime-extras-full-source-run-builtin-ai-r19.json`）。在 r19 上：`verify_office_kinds.py kinds-r19` 29 步全过（含新命令）；助手复查 8 个场景（命令探测、坏表格插入、中秋活动方案、默认样式、D 列算乘积、表头加粗加底色、加一页、改第 1 页标题；本机 1.7B、显卡）全过（`evidence/assistant-live/r19-check.json`）；r19 里没有留下配置或模型文件。
    - **安装包和发布：** `SOURCE` 改为 r19；`OpenOffice-Setup-0.1.0-dev-20261123-win64.exe`，663,885,181 字节，SHA256 `325d834e92cebab0b3b72a115823ae78fe7a605b52b50db15da7b2a76af1e402`；在这台电脑上静默安装 46 秒，装了 21,655 个文件，逐个比对 0 处不同，启动正常，卸载后不留文件（`evidence/installer/OpenOffice-Setup-0.1.0-dev-20261123-win64.json`）。发布到 GitHub 的结果见第 70 条。
    - **还没做：** 表格里多个工作表、插图表、排序筛选；演示文稿里插图片、改版式和主题；表格和演示文稿的排版风格；导出 PDF；兼容性回归测试集。

70. **r19 已发布；本机只留 r19 的安装包（2026-11-23，Claude Code）：**
    - 代码和文档已推送（`a3b06d3`）。`publish_release.py` 第一次就成功：<https://github.com/renzhekai/open-office-desktop/releases/tag/v0.1.0-dev-20261123>（预发布），安装包 663,885,181 字节和 `.sha256.txt` 都上传完整（`evidence/releases/v0.1.0-dev-20261123.json`）；`gh api` 核对过两个文件都是 uploaded、大小一致，r18（`v0.1.0-dev-20261121`）还在。
    - 删掉了本机 `dist/` 里 r18 的安装包和 `.sha256.txt`，只留 r19 的。

71. **助手在表格里排序、筛选、删除重复的行、插图表、管理工作表；公式写前先检查；装配 r22（2026-11-27，Claude Code）：**
    - **用户要求：** 上下文压缩后说“继续”。按本文和 `交接文档.md` “未完成”里排在第一的“表格：多个工作表、插图表、排序筛选”做。
    - **编辑器里现成的接口（都在 `AscBuilder.Cell.Api`，先在调试实例里用脚本试过，再写进程序）：** `ApiRange.SetSort`（同“数据 > 排序”）、`ApiRange.SetAutoFilter`（筛选，值列表、比较条件、最大/最小几项；不传参数时去掉筛选）、`ApiRange.RemoveDuplicates`（10.0 新加，同“删除重复项”）、`ApiWorksheet.AddChart`（图表）、`Api.AddSheet`、`ApiWorksheet.SetName`、`SetActive`。都套在原来的一步可撤销的改动里，撤销一次全部回去（排序、筛选、加工作表、改名都试过）。
    - **新命令（`assistant_commands.cpp`、编辑器各校验一遍）：** `cells.sort`（by 列、order asc/desc、表头不动）、`cells.filter`（values / condition（>1000 这种）/ top / bottom 只给一种，再筛别的列会叠加）、`cells.clearFilter`、`cells.removeDuplicates`（每组留第一行，可只比较某几列）、`chart.add`（range 可以是不相邻的几块，例如 `A1:A9,C1:C9`；柱形、条形、折线、饼、圆环、面积、散点）、`sheet.add`、`sheet.rename`；`sheet.read`、`cells.set`、`cells.format` 加了 `sheet`（别的工作表，改的时候切过去让人看到）。`sheet.read` 还返回所有工作表名、当前工作表、这张表上的图表（标题）、筛选（范围、隐藏了几行）和隐藏的行号，给模型的文字里都写出来。新参数类型：列（列字母或表头上的名字）、几块范围。工作表名按 Excel 的规矩校验（1–31 个字，不能有 `[ ] : * ? / \`）。
    - **怎么放、怎么看：** 新工作表放在最后；图表放在已用范围右边空一列，已有图表时放在它下面；没给标题时，只有一组数据就用它的表头当标题（例如“销售额”）；只有一组数据不显示图例，饼图图例在右边。快捷栏说明改为“写公式、排序筛选、图表；改前先给你看”（界面测试核对一行放得下）。
    - **发现并修好：** 写错的公式（引用不存在的工作表、括号不配对、中文函数名）会让编辑器弹出“函数引用不存在的工作表”警告框，格子留空。现在 `cells.set` 写之前用编辑器自己的公式解析（`AscCommonExcel.parserFormula`，并查 `cUnknownFunction`）逐个检查，有一个不对就一格也不写，告诉模型和用户哪一格、哪里不对（例如“没有“求和”这个函数，函数名要用英文”）。
    - **程序替模型改正的（先用 1.7B 实测发现，`sheets-1` 5/7）：** 1.7B 把“销售额”数成了 D 列（成本）；改别的工作表时只看到了当前那张，给了 `A1:Z1` 这种一行的范围。于是：列可以直接写表头上的名字；用户的话里只提到一个表头而模型选了别的列时，按用户说的列（`sheetColumnFor`）；筛选的值只在某一列里出现而模型选了别的列时，用那一列；用户提到两个以上表头做图而模型的范围列不对时，按表头拼出范围（`chartRangeFor`）；用户提到别的工作表时，程序把那张表也读给模型（`sheetsNamedIn`）；排序、筛选、删重复给的范围只有一行时当作没给（用整张表）。
    - **复查时发现的起草问题（和表格无关，r19 就有）：** r21 复查里 1.7B 起草“中秋游园活动方案”时把“一、活动背景”这类小节写成普通行（没有 `##`），插进文档后都是正文，没有小节样式（r19 那次模型写了 `##`，所以过了）。`draftMarkdown` 现在在标题下面没有 Markdown 小节时，把单独成行、不以句号逗号结尾的“一、…”（至少两个）当成小节，“（一）…”当成下一级。
    - **测试：** CTest 129 项全过（构建 `live-41`）。单元测试补了新命令的校验、确认说明、改正列和图表范围、多工作表和筛选写成文字；界面测试里表格加了“排序”“饼图”两步（先给人看说明，点执行才调用）。`verify_office_kinds.py` 加了 15 步（新样例 `fixtures/generated/sales-regions.xlsx`，由 `scripts/make_sheet_samples.py` 生成：排序和撤销、按值筛选、叠加比较条件、取消筛选、在另一个工作表删重复、插图表、不给标题的图表、加工作表、跨工作表 SUMIF、错公式一格不写、改名、保存后查文件、重新打开核对），开发目录上 44 步全过。实测（真实编辑器、本机模型听人话改，`fixtures/assistant-live/office/` 7 个场景，含原来 2 个）：改正前 1.7B 5/7，改正后 1.7B 7/7（`sheets-2`）；之后想到并加上的 `x8`（只看华东的销售额）连同排序、筛选两个场景 1.7B 3/3（`sheets-3`）；留出场景（规则写完后才写的另一份文件 `class-scores.xlsx`，`fixtures/assistant-live/office-holdout/`，5 个）1.7B 5/5（`sheets-h1`）；4B 两组 调试 7/7、留出 5/5（`x8` 是之后加的，4B 没跑它）（`sheets-4b-1`）。
    - **没有发布的两个版本：** r20（构建 `live-39`）装配后想到“只看华东的销售额”这种话：模型筛“区域”列是对的，但句子里还有表头“销售额”，按表头改列会把筛选改到销售额列、所有行都被隐藏；改成有要保留的值时以值所在的列为准（`x8` 场景）。r21（构建 `live-40`）在复查里发现上面的起草问题。两个目录都留着（r20 没补主题和语言包，演示文稿会只读，不要拿来用；r21 补过，在它上面 `kinds-r21` 44 步全过）。
    - **装配：** `python -I scripts/stage_host_candidate_runtime.py --target build/full-source-run-builtin-ai-r22 --build-label live-41 --ai-engine dependencies/llama.cpp-b12202`：复制 20,972 个文件，20,971 个逐个一致（另一个是换上的新宿主），宿主 `75e25f82796cb0b4551abd8b8642a51c14488423ec860bac6766bbb1db377a21`（`evidence/host-candidate/candidate-runtime-full-source-run-builtin-ai-r22.json`）；随后 `complete_runtime_extras.py`：新增 562 个主题文件、补 4 个中文语言包（`evidence/host-candidate/runtime-extras-full-source-run-builtin-ai-r22.json`）。在 r20 上：`verify_office_kinds.py kinds-r22` 44 步全过；助手复查（`r22-check`，本机 1.7B）18 个场景全过（命令探测、坏表格插入、4 个起草、默认样式、8 个表格、2 个演示文稿；`evidence/assistant-live/r22-check.json`），r22 里没有留下配置或模型文件。
    - **安装包：** `SOURCE` 改为 r22；`OpenOffice-Setup-0.1.0-dev-20261127-win64.exe`，663,925,904 字节，SHA256 `14c9820def440b2c67b8133e6fbef330c6475f9f7b5af93f0ca62e5f5ebb3387`；在这台电脑上静默安装 50 秒，装了 21,655 个文件，逐个比对 0 处不同，启动正常，卸载后不留文件（`evidence/installer/OpenOffice-Setup-0.1.0-dev-20261127-win64.json`）。发布到 GitHub 的结果见下一条。
    - **还没做：** 数据透视表、条件格式、冻结窗格、按多列排序；演示文稿里插图片、改版式和主题；表格和演示文稿的排版风格（图表配色还用编辑器默认）；导出 PDF；兼容性回归测试集。

72. **r22 安装包还没发布到 GitHub：上传 4 次都被网络断开（2026-11-27、12-01，Claude Code）：**
    - 代码和文档已推送（`a448e61`）。`publish_release.py dist/OpenOffice-Setup-0.1.0-dev-20261127-win64.exe --notes <说明>` 11-27 试了 2 次，用户 12-01 说“继续”后又试了 2 次，都是上传安装包时连接被对方断开（`wsasend: An existing connection was forcibly closed by the remote host`，大约传了 160 秒；走的是 TUN 代理，用户说过不要关）。每次失败后都用 `gh` 查过：没有留下草稿发布，也没有 `v0.1.0-dev-20261127` 标签；GitHub 上最新的仍是 r19（`v0.1.0-dev-20261123`）。
    - 本机 `dist/` 里 r19 和 r22 的安装包都先留着，发布核对后再删 r19 的。网络通了重跑同一条命令即可（发布说明在 `build/wasm-source/tmp/release-notes-r22.md`，不进 git；脚本会拒绝已存在的标签和记录，不会重复发布）。

73. **新版前端 HTML 视觉原型（独立目录 `frontend-v2-prototype/`，零改动老代码；2026-12-03，Antigravity）：**
    - **用户要求：** 查看文件夹及接手文档后，要求“先不要动所有的老代码，看看前端，帮我优化或重做一版，新建一个文件夹，不要动老代码”；经方案 Review，用户确认“1. 先给我一个 html 视觉原型，2. 布局方向（无边框一体化标题栏 + 编辑时自动收窄左侧轨 + AI 悬浮球/右侧停靠双形态）可以”。
    - **现状说明：** 工作区 `app/` 下另有上一轮于 2026-12-01 04:01 遗留的 10 个未提交修改（表格美化与 `cells.fit` 自动列宽），遵照用户指示完全未动。
    - **产物文件（全部位于 `frontend-v2-prototype/`，离线双击 `index.html` 可直接运行）：** `index.html`、`styles/tokens.css`、`styles/app.css`、`js/physics.js`、`js/catalog.js`、`js/app.js`。
    - **核心实现：**
      - 砍掉老前端顶部“标题栏 + 菜单栏 + 工具栏 + 编辑页两行标题”叠层，整合为 42px 现代无边框一体化标题栏；进入编辑器后左侧栏自动平滑收窄为 52px 图标轨，取消冗余底栏改用悬浮 Toast；
      - 完整落地 `requirements.md` 第二节全部 10 条视觉打磨规范（1%–3% 无边框明度阶梯且无纯黑、双层聚焦环阴影、深色字重 −40、90ms/字＋30ms 错开流式模糊渐入、图标 −0.125em 对齐、tabular-nums 等宽数字、grid 0fr→1fr 折叠、text-wrap: pretty、二阶弹簧物理 1200/80 过阻尼拖拽与 380/18 欠阻尼点赞勾选、2.5 秒自动淡出复制勾选），并在顶栏提供「视觉规范」抽屉逐条现场交互检验；
      - AI 助手支持 Canvas 重绘的 3 瓣玻璃悬浮球（1200/80 过阻尼拖拽归位）与 368px 右侧停靠 Copilot 侧栏一键无损切换、多行 `Shift+Enter` 输入框、真实 `/` 指令补全与执行（`/状态`、`/全文`、`/选中`、`/插入`、`/保存` 等）、模型快速切换与本地历史对话；
      - 重做深浅色完全适配、可滚动的侧栏分页设置中心（常规与外观 / 本机模型 / 云端模型 / Ollama / 排版风格档案），其中 9 套风格包直接来自 `app/assistant/style_packs.json` 并按 `app/assistant/document_style.cpp` 同源 WCAG 算法实时生成 5 枚可复制色块，3 项本地模型目录来自 `app/assistant/model_catalog.cpp`；
      - 严格零假数据：最近文件、历史对话、云端模型列表、排版风格自动学习计数、软件路径均初始留空；新建文档/表格/演示均为空白可编辑画布，支持拖入真实本地文件读取真实元信息。
    - **验证结果：** 三个 JS 文件通过 `node --check`；使用本机已装 Edge + Playwright 对 `file://` 与本地预览地址执行全流程自动化截图验证（浅色首页、Word 沉浸编辑＋悬浮球、AI 停靠右侧栏＋`/状态` 流式输出、深色设置中心 9 套风格包、10 条视觉规范抽屉、深色表格与演示视图），修完发现的 CSS `[hidden]` 优先级、SVG 主题图标切换属性、多行消息换行、按钮防换行、Toast 高度 5 处细节后复测通过，**0 控制台报错**。未修改任何老代码，未触发打包或 GitHub 推送，待用户评审视觉原型后决定下一步（调整原型或落地为独立 Qt 6 宿主 `frontend-v2/`）。

74. **新版前端 HTML 原型动效升级：Q 弹物理、丝滑转场与 AI 思考态（仅 `frontend-v2-prototype/`；2026-12-03，Antigravity）：**
    - **用户要求：** “可以多做点qq弹弹的动效以及让交互和加载更加丝滑，ai思考时也可以加”，经方案 Review 确认后实施，依然零改动老代码、严守零假数据。
    - **改动内容：**
      - **AI 思考态：** 悬浮玻璃球在思考/流式期间亮起脉冲呼吸光晕、双反向流光能量弧、三色花瓣加速与轻柔果冻呼吸；发送后先呈现 AI 思考气泡（3 颗带真实 squash-and-stretch 挤压拉伸的跃动果冻圆点＋微光扫过状态文＋`tabular-nums` 实时计秒＋呼吸条，不虚构推理文本），约 760ms 后无缝衔接 90ms/30ms 模糊渐入流式输出；发送按钮弹簧形变为停止方块（`■`）支持随时打断，完成后弹簧恢复并轻弹悬浮球。
      - **Q 弹物理与滑动指示器（`js/physics.js`）：** 新增 `SPRING_BOUNCE`（330/15.5）、`SPRING_SLIDE`（390/21）、`SPRING_JELLY`（420/16.5）与 `animateJellyPop`、`attachJellyPress`、`syncSlidingIndicator`、`setAnimatedVisible`；顶栏「首页 | 文档」、Ribbon 标签下划线、设置中心与风格档案全部分段控件均改用原地真物理滑动弹簧指示器；首页卡片、快捷芯片、按钮加入果冻按压回弹；开关 Switch 升级为按压拉伸的液态拨片；悬浮球拖拽随速度产生克制的果冻微形变，松手按 1200/80 过阻尼归位。
      - **丝滑加载与弹层进出场：** 所有菜单、斜杠列表、悬浮 AI 浮窗、右侧停靠栏、设置中心与视觉规范抽屉均改为锚点弹簧缩放＋柔焦渐入进出场；首页支持 40ms 级联上浮入场；切入编辑器触发 220ms 柔焦画布浮现＋微光扫过过渡；「视觉规范」抽屉顶部新增 AI 思考态长时预览开关、滑动弹簧胶囊与液态开关互动区，且全部动效尊重减弱动态开关。
    - **验证结果：** 三个 JS 文件通过 `node --check`；Edge + Playwright 自动化验证 `file://` 打开、首页级联、Ribbon 滑动下划线、发送 `/状态` 后中段思考态（思考气泡、停止键变形、悬浮球发光双弧）、思考→流式完成自动复原、右侧停靠、深色风格档案原地滑动分段切换、规范抽屉思考态预览全部通过，截图人工复核无瑕疵，**0 控制台报错**。

75. **新版前端 HTML 原型创作体验升级：关键帧出字、长按平滑选区与全套创作手感引擎（仅 `frontend-v2-prototype/`；2026-12-03，Antigravity）：**
    - **用户要求：** “优化用户的创作体验，比如打字时要用关键帧输出字，长按左键拖动时选中区域也要以关键帧平滑选中，不止如此其他的我没有想到的你也去寻找一下”，经方案 Review 后确认实施；仍保持老代码零改动、零假数据。
    - **新增模块与改动（`frontend-v2-prototype/js/writing_fx.js` 及原型 CSS/HTML/JS）：**
      - **关键帧出字与轻烟退格（零污染文档 DOM，兼容中文 IME）：** 在独立 `pointer-events: none` 光学叠加层上精确捕获 `input`/`compositionend` 字符坐标，播放 145ms 柔焦上浮微弹关键帧（含极淡墨迹余晕），退格删除时播放轻烟微缩淡出；不改动正文 DOM、不干扰中文拼音选词与 `Ctrl+Z`。
      - **长按左键拖动平滑选区：** 压制浏览器原生硬跳选区，改为多行几何合并＋高帧率平滑插值液态荧光选区层（`.fx-sel-box`），跨行拖选如水流延展。
      - **液态滑动光标：** 隐藏原生硬闪竖线，自绘圆角光标由 1150/74 弹簧丝滑滑行并随字号自适应高度，静止 480ms 后柔和呼吸闪烁。
      - **选区浮动格式条＋「✨ 问 AI」：** 拖选松手后在选区上方 Q 弹浮出 B/I/U/H1/H2/居中/高亮及一键「✨ 问 AI」（直接把真实选中文本带入 AI 助手输入框）。
      - **专注段落聚光灯与打字机居中滚动：** 底栏一键开启专注写作，当前段落 100% 清晰、上下文柔化至 34%；打字机模式保持当前写作行位于视口中上部。
      - **无感 Markdown 快转与行首 `+` 插入：** 支持 `# `、`## `、`- `、`1. `、`> `、`---` 回车及中英文引号成对补全；纸张左侧页边距浮动 `+` 手柄随活跃行滑行，一键插入标题/引用/列表/表格/分隔线。
      - **表格与演示创作手感同步升级：** 表格新增双 `Spring2D` 驱动的平滑选框（带经典右下角填充柄小圆点）、方向键/`Tab`/`Enter` 滑行导航、长按拖选多格（如 `A1:B2`）并在底栏实时显示基于真实数字的计数/求和/均值；演示文稿支持方向感翻页过渡，文字框共享关键帧出字与平滑选区；编辑器新增 `Ctrl+滚轮` 平滑缩放 HUD 与实时选中/总字数/段数/阅读时长统计；底栏新增「创作手感」面板可独立开关全部 7 项手感特性。
    - **验证结果：** 4 个 JS 文件通过 `node --check`；Edge + Playwright 自动化实测 `file://` 打开、Markdown `# ` 转 H1、连续打字验证平滑光标与 DOM 零污染、真实鼠标长按拖选验证多行 `.fx-sel-box` 与浮动格式条及 `已选` 实时统计、深色专注段落聚光灯与 7 项创作手感开关、表格输入 `120`/`80` 后长按拖选 `A1:B2` 验证平滑选框与 `求和 200 · 均值 100`、演示文稿新建翻页全部通过并复核截图，**0 控制台报错**。
76. **新版前端视觉原型全链路响应速度与跟手度调校（2026-12-03，老代码零改动）：**
    - **用户反馈与方案：** 用户反馈“感觉光标移动还有别的移动有点慢了，不是很跟手”；提供 5 项全链路提速调校方案并经用户确认（`可以`）后实施，仍保持老代码零改动、严守 `requirements.md` 规范 4（流式 `90ms/30ms`）与规范 9（拖拽归位 `1200/80`、点赞勾选 `380/18`）。
    - **具体调校（`frontend-v2-prototype/`）：**
      - **文字光标（`js/writing_fx.js`）：** 弹簧参数从 `1150/74` 提至 `3200/108`（`precision: 0.35`），移除 `input` 与 `compositionend` 上多余的 `requestAnimationFrame` 1 帧延迟改为同帧立即驱动，高度过渡从 `140ms` 收紧至 `85ms`，行首 `+` 手柄滑行从 `220ms` 收紧至 `110ms`。
      - **长按拖动平滑选区（`js/writing_fx.js`）：** 几何插值速率由 `24/s` 提至 `55/s`（`0.35px` 吸附阈值），并补充 `pointermove` 事件实时采样以消除指针拖尾感。
      - **悬浮玻璃球与规范抽屉拖拽滑块（`js/app.js`、`js/physics.js`）：** 为 `Spring2D` 新增 `setConfig()` 与可配置像素级收敛精度 `precision`；按住拖拽期间改为 1:1 零延迟直跟指针（`setImmediate`），松手回弹或触边约束严格维持规范 9 的 `1200/80` 过阻尼弹簧。
      - **电子表格选框（`js/app.js`）：** 弹簧参数由 `950/64` 提至点选态 `2600/94`、按住拖选态动态切至 `3600/116`（`precision: 0.35`）。
      - **全局微动效与面板节奏（`js/physics.js`、`styles/app.css`、`index.html`）：** `SPRING_SLIDE` 提至 `760/32`、`SPRING_BOUNCE` 提至 `580/23`、`SPRING_JELLY` 提至 `620/24`；关键帧出字从 `145ms` 收紧至 `100ms`（同步更新创作手感菜单说明为 `100ms 柔焦浮现`）、轻烟退格至 `105ms`；左侧轨 `240ms -> 170ms`、右侧 AI 停靠栏 `320ms -> 210ms`、弹层与浮动格式条 `320ms -> 185–205ms`、弹窗与规范抽屉 `340–360ms -> 225–240ms`、首页级联入场与画布切换柔焦过渡 `320ms -> 210ms`。
    - **验证结果：** 4 个 JS 文件通过 `node --check`；Edge + Playwright 复跑全部两组回归（`qa_v2.py` 与 `qa_v3_creation.py`）均 `PASSED` 且 `CONSOLE_ERRORS=0`。
77. **编写供另一 AI 快速合并的新版前端接入说明与展示文案清除清单（2026-12-04，老代码零改动）：**
    - **用户要求：** “写好说明文档，要让另一个ai能够快速合并，然后合并后要去除所有给我展示以及说明的文字”。
    - **新增文档：** `frontend-v2-prototype/AI合并接入说明.md`，面向接手执行合并的 AI 一次提供全部关键信息：
      - **文件与架构映射：** 逐一对应原型 7 个文件与现有 `app/ui/`、`app/engine/`、`app/assistant/` 代码；明确提示保护工作区 12-01 遗留的 10 个未提交改动，说明悬浮球独立透明窗口与右侧停靠栏共享内嵌面板的 CEF 焦点/层级边界，以及真实编辑画布应直接由 ONLYOFFICE CEF 接管（勿照搬 HTML 模拟画布，`writing_fx.js` DOM 逻辑不直接套用于 CEF `<canvas>`）。
      - **测试契约清单：** 完整列出 `tests/native/native_ui_test.cpp` 与 `mcp_server.cpp` 所依赖的全部 `QAction`/控件 `objectName` 和公有 seam 方法，避免重构壳层时破坏 129 项 CTest。
      - **视觉令牌与物理参数速查表：** 汇总浅/深色 1%–3% 明度阶梯、无纯黑、字重 `-40` 及第 76 条调校后的最终高跟手弹簧参数（拖拽 1:1 跟手 + 松手 `1200/80`、`380/18`、`760/32`、`580/23`、`620/24`、`3200/108` 等）。
      - **强制展示与说明文案清理清单：** 全量正则扫描 `frontend-v2-prototype/`，逐行列出须彻底删除的 6 块演示/检验模块（顶部「视觉规范」按钮、10 条规范抽屉、`__demo_stream__` 演示芯片、`buildRealPrototypeReply` 与「查看交互说明」、离线模拟画布、未接入真实编辑器的模拟开关）、全部 28 处展示/原型/跨端/源码名/物理参数说明文字的替换规则、绝对禁止残留的 6 类词汇，以及合并后可直接运行的 PowerShell 零残留扫描命令（目标 0 命中）；同时标明必须保留 ONLYOFFICE 合规署名。
      - **合并步骤与验证命令：** 给出 6 步合并路线与本仓库真实构建、CTest、装配运行目录、`complete_runtime_extras.py`、实测与交接校验命令。
    - **边界核对：** 未改动任何老代码与原型展示代码，保持 `Open_Office_AI接手文档.md` LF 换行并通过 `check_handoff_doc.py` 校验。

78. **修用户截图里表格的四个问题：边框只画了一部分、列太窄挡字、改完又贴一遍整张表、悬浮球说明被截断；“美化表格”由程序按风格给方案（2026-12-01 起草，2026-12-04 完成，Claude Code）：**
    - **用户要求：** 12-01 发来截图（4B 模型“美化”一张两列书目表）说“有几个问题，你自己看看”；12-04 先“查看文件夹了解最新进展”，再定“先把问题修完再合并前端”。12-01 写的改动一直没编译、没提交，Antigravity 合并原型期间没动它（第 73–77 条），这次在它基础上做完。
    - **查到的原因：**
      1. **边框只有一部分：** `cells.format` 的 borders 按上、下、左、右、内横、内竖分 6 次调 `ApiRange.SetBorders`，而编辑器每次都会把格子的整套边框换掉，最后只剩内竖线（r19 起就有，之前的实测只查加粗和底色，没查边框）。改成一次 `SetBorders('All', ...)`。
      2. **文字被挡：** 没有调列宽的命令，“美化”也不调。
      3. **改完又贴整张表：** 命令执行后模型的收尾话把整张表用 Markdown 又列了一遍，还说“已加细边框和深灰色字体”。
      4. **悬浮球说明“写公式、排序筛选、图表；改前先给你看”被截成“…给你”：** 算宽度时没减去后来加的模型按钮（“Qwen3 4B ▾”）；之前的界面测试用的是很短的说明，没测出来。
    - **改了什么：**
      - `cells.format` 新参数：`borderColor`（边框颜色）、`wrap`（自动换行）、`bandFill`（范围里第 2、4、6…行填浅色）。新命令 `cells.fit`：列宽调整到能放下内容（`ApiRange.AutoFit`），超过约 50 个字宽的列限宽并自动换行。`sheet.read` 还报每格是否四边都有边框（`border`）和各列宽度（`widths`），实测用它核对。
      - **“美化表格”由程序做（`defaultSheetStyle`，不用模型）：** 在表格里说“美化一下这个表格”“好看点”“漂亮点”“优化一下样式”（`lookRequest`）就先读表，按风格包的权重（这份文档用过的风格优先，否则按表名和表头算场景、加上用户的风格档案，选得分最高的、不抽随机）给方案：整张表浅色细边框（风格的线条色）、表头加粗居中（solid：主色底白字；tint：浅色底主色字；line：只加粗）、风格要求隔行底色时数据行隔行浅色、列宽适应。一条条列出，可逐条改或全部改正，每条可撤销。
      - **改完后的收尾话（`briefRemark`）：** 表格和演示文稿里，命令执行后模型的那段话去掉表格行，最多两行、160 字。
      - **悬浮球说明：** 宽度扣掉模型按钮和两个链接（按各自最大宽度算）；放不下就折到第二、三行，三行还放不下才加“…”。说明文字改短：表格“公式、排序筛选、图表、美化”，演示“加一页、改标题和正文”。
      - **筛选时选错列的又一种写法：** 4B 这次把“只看华东的销售额”写成 `condition: "=华东"`（不是 values），程序没认出来，筛到“销售额”列、全部隐藏。`filterValues` 把“=华东”“<>华东”这类文字条件也当成要找的值，再按值所在的列改正；筛完一行都不剩时提示“可能选错了列”。确认卡片里“=华东”写成“是“华东””。
    - **测试：** CTest 129 项全过（构建 `live-43`；`live-42` 时界面测试在 CTest 的 offscreen 平台上失败：那里字体更宽、模型按钮的期望宽度超过上限，选中文字的预览被截掉，改成按最大宽度算并允许三行后通过）。单元测试补了新参数的校验和说明、`defaultSheetStyle`（实心表头和三线表两种风格、空表）、`briefRemark`、`lookRequest`、`filterValues`；界面测试补了表格里“美化一下这个表格”不问模型、全部改正依次执行 2 条 `cells.format` 和 1 条 `cells.fit`。真实编辑器 `verify_office_kinds.py` 加了 2 步（36 格四边都有边框；列宽变宽、超长列限宽换行），开发目录上 46 步全过（`kinds-dev-fix1`、`kinds-dev-fix2`）。新样例 `fixtures/generated/books-list.xlsx`（用户截图那张表）和场景 `x9-beautify`。本机模型实测（9 个表格场景）：1.7B 9/9（`fix-17-1`）；4B 8/9（`fix-4b-1`，没过的就是上面的“=华东”），改好后 4B 3/3、1.7B 2/2（`fix-4b-2`、`fix-17-2`）；最后用完成的程序 4B 再跑美化、筛选、表头三个场景（`fix-4b-3`）。在调试实例里实际看过“美化”后的样子：表头加粗居中浅蓝底，全表浅灰细边框，“《白香词谱》”“《资治通鉴》”整列显示。
    - **没有出新版本：** 按用户 12-01 的要求（表格、演示文稿和 AI 助手做完一批再出版），这次只编译测试、提交推送，不装配新版本、不出安装包；开发测试用 `build/full-source-run-dev`。
    - **下一步：** 用户定的“合并新版前端”（`frontend-v2-prototype/AI合并接入说明.md`）；之后是 12-01 查清的编辑器功能（插图片、打印、导出 PDF、全屏放映、打开链接，见第 72 条后的调查）和演示文稿、AI 生成整份演示。

79. **把新版前端（`frontend-v2-prototype/`）合进程序：配色、首页、侧栏、顶栏、助手停靠和思考动效、设置中心（2026-12-04，Claude Code）：**
    - **用户要求：** “先把问题修完再合并前端”（第 78 条之后）。照 `frontend-v2-prototype/AI合并接入说明.md` 分步合并，每步编译、跑界面测试、截图看过再提交推送。没有出新版本（用户 12-01 的出版节奏）。
    - **第一步（`915b9de`）配色和首页：** 新文件 `app/ui/theme_tokens.{h,cpp}`（原型 `tokens.css` 的浅色/深色令牌：明度差 1–3% 的层次代替边框、不用纯黑、一个强调色、文档/表格/演示三色，深色字重 -40）；`applyTheme` 全部改用令牌。首页按原型重排：“从一份文档开始”和“打开本地文件”主按钮；新文件 `app/ui/home_widgets.{h,cpp}` 画三张新建卡片（DOCX/XLSX/PPTX 徽标和几何示意，不写假内容，悬停上浮、“+”转成强调色）和“最近使用”（只记打开或保存过的真实文件，存在设置 `recent/documents`，开始为空，最多 12 个）；文件拖到窗口就打开；选了文件直接打开（“已选文件”卡片只在还打不开时出现）；底部本地 AI 状态胶囊（点开设置）；引擎提示只在引擎有问题时出现。侧栏改成导览轨：开始、打开文件、编辑器、AI 与设置、收起侧栏、“基于 ONLYOFFICE”；进编辑器自动收成 52 像素图标栏（170 ms），回首页展开，手动收起/展开后不再自动变。
    - **第二步（`3f48d39`）顶栏：** 菜单栏和工具栏合成一条：左边“Open Office”主菜单（新建三种、打开、保存、另存为、侧栏、助手、外观、设置、关于、退出）、首页、当前文档（类型图标和颜色、文件名、未保存圆点）、有文档时撤销/重做/保存/另存为；右边外观切换、AI 助手、设置。编辑页去掉标题和提示两行（文件名在顶栏、提示在状态栏），编辑器四边不留白。窗口标题“文件名 - Open Office”。保留了 Windows 自己的标题栏：原型的“无边框标题栏”（自画最小化/最大化/关闭、WM_NCHITTEST 拖动）和嵌入的编辑器窗口一起做风险较大，留到以后。
    - **第三步（`30ac4a5`）助手：** 同一个助手窗口可以“停靠”到右侧（主窗口让出 400 像素，编辑器变窄而不被挡住；面板整高：顶部小球、“AI 助手”和“浮出”，中间对话，快捷操作，底部输入框；点别处不收起；选择记在设置 `ui/assistantDocked`），也可以“浮出”回悬浮球；悬浮面板上多了“停靠”。等回答第一个字时，三颗彩色小点依次跳动（落地压扁、起跳拉长，相隔 0.15 秒）和“正在思考 · 3.4 秒”（等宽数字），不编造思考内容；减弱动效时不动。
    - **第四步（`ba1105e`）设置中心：** 设置窗口改成左侧分页：常规与外观（新加深色外观开关，和窗口同步；引擎；软件位置和迁移）、本机模型、云端模型、Ollama、排版风格档案；跟随浅色/深色；面向用户的文字去掉了 DPAPI 这类底层词。
    - **测试和检查：** 每步都跑界面测试（offscreen，51 项全过）；完整构建 `live-44` CTest 129 项全过。新增 MCP 测试工具 `test.screenshot`（把窗口、助手、打开的对话框存成图片，可先切外观、切页面、触发动作）和 `test.dock`，每步的浅色/深色、首页、编辑页、停靠面板、思考动效、设置中心都实际截图看过（停靠面板挡住的区域、编辑器让位、等待时的小点和计秒、答案“《资治通鉴》是司马光写的”）。合并说明里的残留文字扫描：`app/ui` 0 处。真实编辑器回归：开发目录上 verify_office_kinds 46 步全过（kinds-dev-front1）；本机 1.7B 6 个场景全过（命令探测、坏表格插入、起草活动方案、美化表格、排序、加一页，front-17-1）。
    - **还没合的（以后按需要做）：** 原型里的流式文字逐字模糊渐入、弹簧物理（拖动 1:1 跟手、松手 1200/80、点赞勾选 380/18）、果冻按压、滑动高亮胶囊、复制勾选 2.5s 自动淡出、首页级联入场动画；编辑区里的“创作手感”（ONLYOFFICE 正文是 CEF 里的 canvas，原型的 DOM 脚本不能直接用，合并说明第 2.2 节）。（无边框/一体化标题栏已于第 80 条完成。）
80. **确立监督员＋`codex-cli` 分工模式，完成 Windows 42px 一体化标题栏收尾（2026-12-04，Antigravity 监督审查，`codex-cli` `gpt-6.2-astra` / `high` 执行）：**
    - **用户要求与协作规范：** 用户确立新协作机制——Antigravity 始终只任监督员（负责项目规划、需求梳理、视觉/美化/Bug 修复建议、审查代码 diff 与截图、维护交接文档），具体编程与执行任务统一交给 `codex-cli`（当前使用 `gpt-6.2-astra` 模型、`high` 思考强度），遇到模型不可用或环境阻塞时监督员绝不代工、直接向用户汇报；并确认按监督方案收尾工作区未提交的一体化标题栏改动。
    - **改动文件：** `CMakeLists.txt`（Windows 链接 `dwmapi`）、`app/ui/main_window.h`、`app/ui/main_window.cpp`；同步清理了 `app/ui/mcp_server.cpp` 中的临时 safeArea/布局诊断字段（恢复至仓库基线 0 差异）。
    - **核心实现与三轮监督把关：**
      - **高度与层级：** 新增固定 42 逻辑像素的 `QWidget#integratedTitleBar`（`setMenuWidget(header)`），内放 `QToolBar#mainToolBar` 与右侧独立避让容器 `m_captionSpace`，将顶栏从基线 53px 收紧至精确 42 逻辑像素（150% DPI 实测 63 物理像素）；设置 `Qt::AA_DontCreateNativeWidgetSiblings` 与 `m_editorPage->setAttribute(Qt::WA_DontCreateNativeAncestors)`，避免嵌入 CEF 原生子窗口遮挡 Qt 分层标题三键。
      - **拖动、双击最大化与缩放命中：** 移除按下即调 `startSystemMove()` 的草稿逻辑，改为 `MainWindow::nativeEvent` 处理 `WM_NCHITTEST`：普通窗口顶部/左右 5px 保留给系统缩放（`HTTOP`/`HTTOPLEFT`/`HTTOPRIGHT`/`HTLEFT`/`HTRIGHT`），右侧三键命中区（含最大化显示器溢出 `overhang`，本机实测 3 物理像素）交还 Qt/Windows，按钮区沿控件父链判定 `QAbstractButton` 返回 `HTCLIENT`，其余空白区（含设了 `WA_TransparentForMouseEvents` 的中间 `spacer`）返回 `HTCAPTION`，原生支持拖动、双击最大化/还原与拖顶贴靠。
      - **浅/深色跟随与去重：** `applyTitleBar()` 对 `DwmSetWindowAttribute(DWMWA_USE_IMMERSIVE_DARK_MODE)` 按句柄和主题去重并移出高频 `resizeEvent`；监听 `DevicePixelRatioChange` / `WindowStateChange` / `ScreenChangeInternal` 更新三键避让宽度；浅/深色通过 `QGuiApplication::styleHints()->setColorScheme(...)` 驱动原生三键颜色（浅色黑键、深色白键）。
      - **消除焦点蓝框：** 首轮截图发现点击主题按钮后右上角留蓝框，二轮改为 `Qt::TabFocus` 后蓝框转移至启动首焦点 `Open Office` 品牌按钮，三轮统一改为顶栏全部 `QToolButton` 使用 `Qt::NoFocus`，启动首帧与点击切换深/浅色均彻底无蓝框（首页/侧栏/编辑区键盘焦点不受影响）。
    - **验证与已知限制：**
      - **真机整窗截图（`build/wasm-source/tmp/titlebar-check/`）：** `startup-home-v3.png`、`light-home-v3.png`、`dark-home-v3.png`、`light-editor-docked.png`、`dark-editor.png`（配合 `light-editor-renderer.png`、`light-editor-docked-qt-assistant.png`）全部经监督员目视复核：顶栏精确 42px、浅/深色三键清晰对齐、零蓝框、无裁切；最大化三键边界实测 `[HTCAPTION(2), HTCLIENT(1), HTCLIENT(1)]`。
      - **构建与 CTest（`build/full-source/host-evidence/titlebar-3/`）：** 编译通过，最新 `OpenOffice.exe`（SHA-256 `A2AA9E4C…2ED37AD`）已同步到 `build/full-source-run-dev/OpenOffice.exe`；`app/ui/` 残留展示文案扫描 **0 命中**，`git diff --check` 通过。初跑 `workspace-write` 沙盒下因禁止写 `HKCU\Software` 报 1 项迁移测试 `WinError 5`，经用户授权非受限模式复跑 `ctest --test-dir build/full-source-host`：**129/129 全过**（`engine_contract` 21/21、`native_ui` 51/51 含 `relocationHelperMovesTheFolderShortcutsAndUninstallEntry`、`assistant` 57/57）。真实桌面连续拖动与三键实点待用户在交互桌面亲手复核。
    - **暂不出新版本：** 继续按用户 12-01 出版节奏，待后续批次完成后再统一装配出安装包。
81. **根治深色模式下标题三键偶发不变亮（改用 Qt 矢量自绘 46×42 全高 Win11 三键＋HTMAXBUTTON 鼠标接管）（2026-12-04，Antigravity 监督审查，`codex-cli` `gpt-6.2-astra` / `high` 执行）：**
    - **用户反馈：** 实机体验一体化标题栏后截图反馈，深色模式下右上角 `— □ ×` 三键有时不变亮成白色，仍显示为暗底黑字，直到鼠标移上去才重绘变亮。
    - **根因实测：** 使用不触发 `WM_PAINT` 的真实输入桌面截屏，在鼠标全程不进入三键区域的条件下定位到根因——Qt 6.11.1 将原生三键绘制在独立的 `_q_titlebar` 分层子窗口中，切换深/浅色更新了主窗口背景与 DWM 边框，但不保证重建分层三键位图；实测方案 1（强制原生重绘）在失焦切深色的第 4 轮依然复现出黑色旧帧。
    - **最终修复（方案 2，`app/ui/main_window.{h,cpp}`）：**
      - 去掉窗口标志里的原生三键提示（不让 QPA 再画第二套 `_q_titlebar` 三键），保留 `ExpandedClientAreaHint | NoTitleBarBackgroundHint` 及 Win32 `WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_THICKFRAME`；
      - 新增与 42px `integratedTitleBar` 共用同一 backing store 的矢量自绘 `CaptionButton`（`46×42` 全高垂直居中，关闭键全高红底白叉悬停，`Qt::NoFocus` 无蓝框），切深/浅色跟随 `themeTokens(m_darkTheme)` 同帧 100% 同步重绘；
      - `MainWindow::nativeEvent` 对最大化键返回 `HTMAXBUTTON`（保留 Win11 分屏悬停），并完整接管 `WM_NCLBUTTONDOWN` / `WM_NCLBUTTONDBLCLK` / `WM_NCLBUTTONUP` 以及 `WM_NCMOUSEMOVE` / `WM_NCMOUSELEAVE` / `WM_CAPTURECHANGED` / `WM_CANCELMODE` / `WM_ACTIVATE(WA_INACTIVE)`，防止 `DefWindowProcW` 闪出旧按钮或卡住按下态。
    - **验证结果：**
      - 无悬停 4 路径（失焦切深色、顶栏切深色、设置中心切深色后关闭、顶栏切回浅色）× 7 轮共 **28/28 通过**；监督员复核 `v2-dark.png` 与 `v2-light.png`（`build/wasm-source/tmp/titlebar-fix/`）：深色背景灰度 30、三键笔画 234/234/215，浅色背景 237、笔画 36/36/54；150% DPI 实测每键 `69×63` 物理像素（精确 `46×42` 逻辑像素），三键笔画中心 `32.5px` 垂直居中对齐全顶栏；
      - 真实桌面物理鼠标点击最大化→还原→再最大化→还原、orphan UP 与移出/失焦/捕获取消均无误触发、物理最小化/关闭、空白区拖动、双击、顶边缩放与 `OPEN_OFFICE_CLASSIC_TITLE=1` 经典回退全部通过；
      - 完整构建 `titlebar-caption-fix-2` 通过，**CTest 129/129 全绿**（21 + 51 + 57），`app/ui/` 残留文案扫描 0 命中，开发版 `build/full-source-run-dev/OpenOffice.exe` 已同步（SHA-256 一致），已提交并推送至 `origin/main`（`f062dad`）。
    - **下一步路线（用户确认“都要”）：** ① 阶段 1 补齐新版前端剩余动效与 10 条规范收口（见第 82 条）；② 阶段 2 编辑器 5 项缺口功能（插图片、打印、导出 PDF、全屏放映、打开链接）＋表格/演示助手进阶；③ 阶段 3 Gemini 提升 AI 助手审美方案。
82. **完成阶段 1：前端二阶弹簧动效与 10 条视觉规范全面收口（2026-12-04，Antigravity 监督审查，`codex-cli` `gpt-6.2-astra` / `high` 执行）：**
    - **背景与范围：** 用户测试 `f062dad` 无误后放行阶段 1。在保留 42px 一体化标题栏、`46×42` 矢量自绘三键与全部 129 项既有测试契约的前提下，补齐 `frontend-v2-prototype` 中尚未落地的二阶弹簧物理、流式渐入、复制 2.5 秒淡出、玻璃球双能量弧、滑动高亮胶囊、卡片果冻与错峰入场及持久化减弱动态开关。
    - **改动文件（17 个，含新增 2 个）：** `CMakeLists.txt`、新增 `app/ui/spring_physics.{h,cpp}`、`app/ui/assistant_art.{h,cpp}`、`app/ui/assistant_ball.{h,cpp}`、`app/ui/ai_settings_dialog.{h,cpp}`、`app/ui/style_profile_dialog.{h,cpp}`、`app/ui/home_widgets.{h,cpp}`、`app/ui/main_window.{h,cpp}`、`app/assistant/conversation_store.cpp`（消除既有 `QHash::remove() > 0` MSVC 警告）、`tests/native/native_ui_test.cpp`。
    - **核心实现：**
      - **二阶弹簧引擎（`spring_physics.{h,cpp}`）：** 子步进半隐式欧拉积分（`dt <= 2ms`），内置五组已调校常量：`kSpringDrag(1200/80)`、`kSpringPop(380/18)`、`kSpringBounce(580/23)`、`kSpringSlide(760/32, precision=0.35)`、`kSpringJelly(620/24)`；`Spring2DAnimator` 在 `prefersReducedMotion()` 或 `offscreen` 下即时落位触发 `onRest()`。
      - **减弱动态开关与全子弹窗深浅色：** `art::reducedMotionPreference()` / `setReducedMotionPreference(bool)` 持久化到 `aiSettings()`（`ui/reducedMotion`），支持 `OPEN_OFFICE_REDUCED_MOTION=0/1` 覆盖；设置中心「常规与外观」新增 `settingsReducedMotion` 开关并同步刷新 `AssistantBall` 计时器；为 `StyleProfileDialog`、`CloudProviderDialog` 增加 `setDark(bool)` 随设置中心同步切换。
      - **玻璃球思考态（`assistant_art.cpp`）：** `paintBall` 新增蓝→靛双色呼吸光晕、液态果冻呼吸形变、花瓣绽放与旋转提速及发光核心脉动；`paintActivityArc` 升级为顺时针主弧＋逆时针伴随彗星弧双流光能量弧。
      - **AI 助手交互与视觉（`assistant_ball.{h,cpp}`）：** `colorsFor` 切换至 `themeTokens`（含 `weightSemibold` 与双环焦点 `focusOuter 4.5px / focusInner 1.5px`）；拖拽 1:1 跟手＋速度果冻拉伸（`±7%` 上限）＋松手 `kSpringJelly` 回弹与 `kSpringDrag(1200/80)` 边界过阻尼归位；`ThinkingDots` 新增流光扫字与 2 条柔光呼吸条；`SendButton` 发送⇄停止键采用 `kSpringPop(380/18)` 弹性变形为 `danger` 红底白块；`StreamingReplyLabel`（继承 `QLabel`，保留 `objectName("assistantBody")` 与即时 `text()`/`lastMessageText()` 契约）实现 `90ms/30ms` 模糊渐入并在落定或拖选时无缝切回原生绘制；`CopyFeedbackButton` 实现 `380/18` 勾选弹入＋`2500ms` 保持＋`380ms` 自动淡出；展开/折叠与右侧停靠宽度（`210ms OutCubic`）平滑过渡。
      - **首页与导览交互（`home_widgets.{h,cpp}`、`main_window.{h,cpp}`、`ai_settings_dialog.cpp`）：** `CreateCard` 新增按压微压与点击释放 `kSpringBounce` 果冻回弹及首页 `0/40/80ms` 错峰入场；`SpringNavList`（设置导航）与 `SpringSidebarFrame`（主侧轨）接入 `kSpringSlide(760/32)` 滑动高亮胶囊（含速度纵压）。
    - **两轮监督视觉 QA 与修复：** 首轮实机截图审查发现 5 项视觉/绘制缺陷并由 `codex-cli` 二轮全部修毕：① 助手快捷芯片 `chip` 与面板底色 `history` 同为 `surface1` 导致隐身→改为 `surface2`；② `StyleProfileDialog` 的 `QCheckBox { background: transparent; }` 令深色复选框方框消失→仅对 `QLabel` 设透明并补齐下拉框与滚动条深色令牌；③ `StreamingReplyLabel` 与 `CopyFeedbackButton` 显式跟随控件前景色，防止深色 QSS 下闪黑；④ `MainWindow::applyTheme()` 末尾调 `updateTopBar()` 并同步刷新 `m_settingsAction` 齿轮配色，根治首页切深色后太阳图标滞留与齿轮偏暗；⑤ 侧栏胶囊补齐速度纵压、卡片卡内释放补轻果冻初速度及中途切减弱动态立即落位。
    - **验证与证据（`build/full-source/host-evidence/stage1-motion-polish-2/`、`build/wasm-source/tmp/stage1-polish/`）：**
      - 清理宿主目标后全量重编 **0 警告、0 错误**；
      - CTest **133/133 全绿**（`engine_contract` 21/21、`native_ui` 55/55 含 4 项新增动效/时序/持久化/流式单测、`assistant` 57/57），且 4 项新增动效测试在 Windows 原生显示后端复跑 **4/4 通过**；
      - `app/ui/` 展示文案正则扫描 **0 命中**，`git diff --check` 通过；
      - 5 张真实桌面隔离配置截图（`home-light.png`、`home-dark.png`、`settings-dark.png`、`style-profile-dark.png`、`assistant-dark.png`）全部经监督员复核通过；
      - 构建产物已同步至 `build/full-source-run-dev/OpenOffice.exe`（SHA-256 `E5AF56A26FD35D8BC8CB54FE0674789A722D98A8483E38A712C3501630F91D2B`），待用户确认体验后提交推送，再启动阶段 2。
    - **Claude Code 验收（12-04，用户“查看最新进程，验收更改”）：** 逐个看了 17 个文件的改动；用正式脚本 `scripts\build_full_source_host.cmd accept-82` 重新配置、全量编译 0 警告，CTest 3 组全过（engine_contract、native_ui 55 项、assistant 57 项）；浅色/深色首页和设置中心截图核对无误（`build/wasm-source/tmp/accept82/`）。加固两处后再编译、CTest 全过：① `art::reducedMotionPreference()` 原来每次都新开一次 `aiSettings()`（Windows 上读注册表），而动画每帧、拖动每次移动都会问它，现在只读一次，开关改动时同步更新；② 回复气泡对 `StreamingReplyLabel` 的 `static_cast` 改成 `dynamic_cast`，不是这种标签时退回直接 `setText`。
    - **用户反馈和处理：** 用户先说鼠标从“新建文档”“新建表格”划到“新建演示”会卡顿，随后说清：另外两张卡片都有放大等 hover 效果，“新建演示”上经常没有。已排除：卡片绘制（每次重绘不到 1.1 ms，三张一样）；进程内依次给三张卡片发进入/离开事件，事件循环最长停顿约 5 ms；`WM_NCHITTEST`（卡片区域都是 client）；卡片上没有别的控件盖着，首页也没有绝对定位的浮层；用户实例里助手窗口是隐藏的；用户窗口上方没有置顶或透明的外部窗口（`build/wasm-source/tmp/overlay_scan.py`，只读，只看类名和进程名）；标题栏的 `TrackMouseEvent(TME_NONCLIENT)` 只在鼠标停在最大化键上时起作用，管不到卡片。没能复现。加固：`CreateCard` 打开鼠标跟踪，鼠标在卡片上移动也算在上面，漏掉进入事件或收到多余的离开事件时也能补上（`m_hovered` 记状态，不重复启动动画）；新测试 `createCardHoverFollowsMouseMovesWithoutEnter`（不发进入事件只发移动，“+”底色要变；离开后复原）。全量编译 0 警告、CTest 全过（native_ui 56 项、assistant 57 项）。用户自己开着 `build/full-source-run-dev/OpenOffice.exe`，覆盖不了，新版本放在同目录的 `OpenOffice-hovertest.exe`（SHA-256 `B6C260BD9C9C061F194B03BDB966C278984F7956CFE3CC26C3549F9ABE6342B2`，离屏启动验证无效，见下一条）；用户复测没问题后换成正式的 `OpenOffice.exe` 并删掉它。等用户用新版本复测：没好的话问清是否开着文档、窗口是否最大化、鼠标从哪边进、点击是否正常。
    - **12-05 用户录屏（8 秒，旧版 `OpenOffice.exe`，刚启动不久）：** 逐帧分析（`build/wasm-source/tmp/rec1205/`）：鼠标在“新建文档”“新建表格”上是手形，前 5 秒里四次横着进入“新建演示”都是**箭头**、没有 hover，在卡片里怎么移动都一直是箭头；后 3 秒三次进入都正常，之后往下移到前面失效的位置 hover 也保持。三张卡片底色相同（`#F9FBFB`，是启用状态的颜色），说明卡片没被禁用。当时用户窗口只有顶栏的 `_q_titlebar` 一个子窗口（透明、不接收鼠标），窗口上方没有别的程序的窗口，`WM_NCHITTEST` 扫全窗口在卡片处都是 client（`hittest_map.py`、`window_tree.py`，都是只读查询）。结论：是**某一段时间**里鼠标没交到这张卡片，上一条“鼠标移动也触发”的加固治不了。做了临时诊断：`app/ui/hover_probe_tmp.h`＋`app/main.cpp` 里两行（标了 TEMPORARY 12-05），设 `OPEN_OFFICE_HOVER_LOG=<文件>` 时记录原生鼠标消息、Qt 进入/离开、光标下的控件、Windows 实际显示的光标；诊断版放在 `build/full-source-run-dev/OpenOffice-hovertest.exe`（SHA-256 `3B14EB916556420EC2B98C8E46AAE2BD3D6402BB72DE5DC4F6AFE0F4D798F445`），等用户复现后看日志。**提交前必须删掉这个头文件和 main.cpp 里的两行。**更正：上面说的“隔离设置离屏启动正常”不成立：离屏模式下编辑器引擎（CEF）起不来，进程只是挂着，旧版也一样；和用户开着的实例共用 `openoffice-profile` 时也会初始化失败（要另给 `--engine-profile`）。
    - **12-05 诊断日志结论（用户用诊断版复测后说“应该已经修复了”）：** 用户的日志（`build/wasm-source/tmp/hover-user.log`，`build/` 不进 git）里，“新建演示”卡片收到 6 次离开、**0 次进入**；光标停在这张卡片上时，Qt 认定光标下的控件就是它（`widgetAt=createPresentationButton`），但 Windows 显示箭头，窗口光标也是箭头。也就是 Qt 把鼠标交给了这张卡片，却没给它发进入事件，也没换上它的手形光标；另外两张卡片的进入、离开都成对。诊断版带着上一轮的加固（鼠标在卡片上移动也算在上面），所以 hover 恢复了。**更正上一条：**“加固治不了”的判断不对，录屏用的是没有加固的旧版。Qt 为什么跳过进入事件还没查明：试过“150% 缩放下卡片左边缘在奇数坐标、鼠标落在边缘外不到一像素”的猜想，用 Qt 自己的鼠标分发（`qt_handleMouseEvent`）做实验，Qt 6.11 照样发进入事件，猜想不成立，实验测试已删。补了一处：漏掉进入事件时光标也换成卡片的手形（`CreateCard::mouseMoveEvent` 里照 Qt 进入时的做法设窗口光标，下一个控件的进入事件会换掉它）；测试 `createCardHoverFollowsMouseMovesWithoutEnter` 改成把卡片放在窗口里（和首页一样），并检查光标从箭头变成手形。临时诊断代码（`app/ui/hover_probe_tmp.h`、`app/main.cpp` 里两行）已删，`app/main.cpp` 和提交版本一致。全量编译 0 警告、CTest 全过（native_ui 56 项、assistant 57 项、engine_contract）。`build/full-source-run-dev/OpenOffice.exe` 换成这一版（SHA-256 `5F492C536A2B8BB5602905882721523B09D3FF744BF2CF550141743DF1266DCF`），原来的（第 82 条验收版）改名 `OpenOffice.before-hover-fix.exe`，诊断版 `OpenOffice-hovertest.exe` 已删。
    - **已提交推送：** 12-05 用户说“可以”后，只提交了第 82 条的文件、hover 修复、两份交接文档和 README（根目录两张预览图没提交），提交 `483f157` 并推送到 GitHub；没有出新版本。

83. **用 Gemini 做第一轮“审美蒸馏”（只产出数据，没改程序；2026-12-04，Claude Code）：**
    - **用户要求：** 12-04 提出“让 agy 里的 Gemini 帮 AI 助手提升审美，本地模型也受益”，随后定“开发用 Gemini”“用 xhigh”。做法：开发时让 Gemini 评审并产出数据和规则，审核后写进程序，随程序发布、离线生效；运行时不调用 agy。
    - **调用方法：** `%LOCALAPPDATA%\agy\bin\agy.exe -p "<提示>" --model gemini-4-neon-xhigh --mode plan --print-timeout 1800s`，在只放材料的空目录 `build/gemini-design/` 里运行（agy 是能读写文件的智能体，这样它碰不到项目代码）。材料由 `build/wasm-source/tmp/gemini_brief.py` 生成：现有 9 个风格包、`paletteFor` 的 Python 移植算出的实际颜色和对比度（`gemini_palette.py`）、风格包字段约束、三种文档现在怎么套样式、表格命令清单、12-01 用户反馈。不含任何个人信息。
    - **产出（`build/gemini-design/answer-1.json`，可读摘要 `answer-1-summary.md`；`build/` 不进 git）：** 9 个现有包的修订（steady-blue 保留，其余调色相/彩度、行距、段距、场景权重；公文包行距 1.75 贴近 GB/T 9704）和 5 个新包（财税松绿、求职靛蓝、暖棕信笺、极简墨黑、学院酒红），`gemini_check.py` 按程序的 `readPack` 规则检查 14 个全过、字体都是 Windows 自带；表格检查 9 条、文档检查 9 条、演示检查 8 条（带阈值和能用的修复命令，缺的命令单独列出）；表格美化计划改进 10 条（按列类型对齐、统一小数位和千分位、日期格式、识别总标题行、三线表只画三条线、合计行加粗、清理杂乱字号、行高和冻结首行要新命令、`cells.fit` 留白）；6 个 16:9 演示版式（封面、章节、标题+要点、两栏对比、三个大数字、结尾，带区域坐标和字数规则）。
    - **还没做：** 把这些落进程序（风格包写进 `app/assistant/style_packs.json`、表格美化计划改进写进 `defaultSheetStyle`、检查规则做成本地检查、版式留给“一句话生成整份演示”）。先做哪些等用户点头；Gemini 给的命令参数有几处和程序实际不符（例如 `borders` 是布尔值），落地时逐条核对。

84. **阶段 2：编辑器五项功能——插入图片、打印、导出 PDF、演示全屏放映、打开链接（2026-12-05，Claude Code）：**
    - **用户要求：** 12-05 问“现在开始阶段 2 的编辑器五项功能吗？”，用户答“可以”。这五项是 12-01 调查列出的缺口：以前编辑器发来的这些请求宿主都不处理，编辑器就一直等或直接取消。
    - **做法（按上游 desktop-apps 的流程，`app/engine/`、`app/ui/`）：**
      - **引擎接口（`office_engine.h`）：** 新增 `EditorAction{Print, ExportPdf}`、`supportsEditorAction/triggerEditorAction`（窗口菜单“打印…”“导出为 PDF…”）、四个回答函数 `answerOpenFiles/answerExportDestination/answerPrint/stopSlideshow`，信号 `openFilesRequested`、`exportDestinationRequested`、`exportFinished`、`printRequested(printer, 页数, 当前页, systemDialog)`、`printFinished`、`slideshowChanged`、`linkActivated`；`parsePageRanges` 读编辑器写的页码范围（“1-3,5”）。office_engine 因为信号里有 `QPrinter*` 改为公开链接 `Qt6::PrintSupport`（运行目录本来就有 `Qt6PrintSupport.dll`）。
      - **插入图片：** 编辑器的打开文件请求（7015 和 7010）交给窗口：弹系统文件框（图片筛选和上游一致，记住上次的文件夹），把选中的文件按同一种事件回给编辑器；取消、文档不对、正忙都回空列表，编辑器不会卡住。
      - **导出：** 窗口菜单“导出为 PDF…”让编辑器走自己的 `asc_DownloadAs(PDF)`；编辑器问保存位置（7008）时，不可编辑的格式（pdf、odt、rtf、txt、ods、csv、odp）走导出：窗口选位置→回给编辑器。编辑器导出成功也回 `IsCancel=true`（上游行为），所以成功与否由宿主检查文件：存在、大于 0、原来就有的话修改时间要变；180 秒没结果算超时。当前文档的路径不变；不能导出到当前文档本身、只读文件、扩展名不对的路径。
      - **打印：** 窗口菜单“打印…”（Ctrl+P）打开编辑器自己的打印面板（`file:print`），面板里选打印机、页码、份数、纸张、单双面；按“打印”后编辑器排好版（5001–5003），引擎按面板选项设好 `QAscPrinterContext` 的打印机，**只有用户在面板里点“系统对话框”（或没有能用的打印机）才弹系统打印对话框**，否则直接按面板的选择打（和上游一样）；然后逐页让编辑器画进打印机，结束时一定发 `PRINT_END`。“打印为 PDF”就是导出。
      - **打印机列表：** 面板要宿主发 `printer:config` 才会列出打印机、启用“打印”按钮（第一次实测时按钮是灰的，查上游 `cprintdata.cpp` 才知道）。现在每份文档就绪时，引擎在后台线程用 `EnumPrinters/DeviceCapabilities` 读一次（名称、单双面、彩色、纸张毫米数，网络打印机可能慢几秒，不卡界面），读完发给编辑器。
      - **演示全屏放映：** 编辑器开始放映（3101）时窗口藏起顶栏、侧栏、状态栏和助手，全屏；结束（3102）时恢复原来的最大化或普通窗口。用别的办法离开全屏（Win+↓ 等）时，窗口发 `editor:stopDemonstration` 让编辑器也结束放映（`endSlideshow()`）。
      - **打开链接（1015）：** `linkDecision`：http/https（要有主机名）和 mailto 直接打开；本机的文档、图片、媒体文件和文件夹**先问再开**（白名单：docx/doc/odt/rtf/txt/md/pdf/xlsx/xls/ods/csv/pptx/ppt/odp、常见图片和音视频）；程序、脚本、安装包（msix、appinstaller）、快捷方式、加载项（xll）、磁盘映像（iso/vhd 打开会挂载）、带宏文档（docm）、其他协议（javascript:、ms-settings: 等）一律不开；**网络共享路径（`\\server`、`file:////server`）在碰文件系统之前就拒绝**（Windows 连共享时会发出登录凭据的哈希）。0.5 秒内连发的链接只处理第一个（防宏刷屏）。编辑器自己对非网页链接也会先警告一次。
      - **测试接口：** 窗口的四个替身（插入的文件、导出位置、打印设置、链接打开）和请求记录 `editorRequestLog`（最多 50 条，只在内存）；MCP 测试工具 `test.editor`（`insertFiles`、`exportTo`、`printTo`+`printPages`、`captureLinks`、`endSlideshow`、`action: print|exportPdf`、`reset`），`test.state` 多了 `slideshow` 和 `editorRequests`。
      - **开发启动参数 `--background-window`：** 窗口放到屏幕外、不抢焦点，放映时也不全屏，给自动验证用，不会盖住用户的屏幕。`build/wasm-source/tmp/mcp_dev.py start <标签> --background` 会带上它。
    - **测试：** 全量编译 0 警告；CTest 全过：界面 59 项（新增 3 项：编辑器请求都有回答、放映藏栏和恢复加链接判断、MCP `test.editor`）、契约 23 项（新增 2 项：基线引擎不提供编辑器动作、页码范围解析）、助手 57 项。其中一次全量运行里旧测试 `badCommandsNeverReachThePersonAndChangesAreDescribed` 偶发失败（“执行”按钮数 0），单独连跑 6 次、全量再跑 2 次都过，和本次改动无关，是已有的时序问题。
    - **真实编辑器验证（离屏窗口、全新配置、内置模型，没用用户的设置；`build/assistant-live/dev-s84a`～`s84d`，`build/` 不进 git）：**
      - 插入图片：文字文档里点编辑器的插入图片→回给它 PNG→文档里的图片 0→1；演示文稿里幻灯片对象 2→3。编辑器问的筛选名是 `images`。
      - 导出 PDF：文字文档 0.6 秒导出 130 KB 的 PDF 2.0，渲染核对有图片、文字、表格，当前文档仍是 docx；表格导出整本（2 个工作表 2 页）。
      - 打印（测试替身改成打印到 PDF，没有打到真打印机）：打印面板列出本机 3 台打印机，按“打印”→“已打印 1 页”，渲染核对内容正确；默认打印机报告不支持彩色，所以面板选了黑白，和上游一致。表格的打印面板（按钮 id 不同）也通过，按面板默认只打当前工作表。
      - 放映：演示里开始放映→窗口进入放映状态；编辑器结束放映→窗口恢复；窗口 `endSlideshow`→编辑器真的退出放映。
      - 链接：从编辑器里打开 https、mailto→打开；本机 docx 和文件夹→先问；setup.exe、setup.msix、ms-settings:→拒绝。网络共享路径只在单元测试里验证（真实环境里试会去连那台机器）。
    - **没做 / 没验证：** 没在可见窗口里看全屏放映的样子（会弹到用户屏幕上）；没打到真打印机；系统打印对话框只做了代码；ODT/RTF/TXT/ODS/CSV/ODP 导出没逐个实测；`--background-window` 下 Chromium 照常渲染（导出、打印都对），但没测长时间运行。
    - **改动文件：** `CMakeLists.txt`、`app/engine/office_engine.{h,cpp}`、`app/engine/onlyoffice_engine_adapter.{h,cpp}`、`app/engine/onlyoffice_engine_adapter_native.cpp`、`app/ui/main_window.{h,cpp}`、`app/ui/mcp_server.cpp`、`app/main.cpp`、`tests/native/native_ui_test.cpp`、`tests/native/engine_contract_test.cpp`；文档：`README.md`（新增“编辑器功能”一节，删掉过时的“表格、演示不能打开”，开发用法里写了 `test.editor` 和 `--background-window`）、两份交接文档。开发用的补丁脚本在 `build/wasm-source/tmp/patch_*_84.py`（不进 git）。
    - **状态：** 还没提交、没推送、没出新版本（按 12-01 起的规则，功能做完一批再出包）。下一步等用户决定：提交推送；之后是阶段 2 的助手进阶（数据透视表、条件格式、冻结窗格、多列排序、幻灯片图片/版式/主题、一句话生成整份演示）或阶段 3 把第 83 条的 Gemini 审美数据写进程序。

85. **用户问“为什么没有融合完整我之前说的前端，打字优化都没了”：查明原因，给出在真实编辑器里补做的方案（2026-12-05，Claude Code，只查没改代码）：**
    - **原因：** “打字优化”是第 75、76 条 Antigravity 在 `frontend-v2-prototype/js/writing_fx.js` 里做的“创作手感”（关键帧出字、轻烟退格、液态光标、平滑拖选、选区浮动格式条和“问 AI”、专注段落、打字机居中、Markdown 快转、行首“+”、表格平滑选框、演示翻页过渡）。它只作用在原型的 HTML 模拟画布上（`contenteditable` 和 `Range.getClientRects()`），而真实的 ONLYOFFICE 正文是 CEF 里的 canvas 自己画的。第 77 条的合并说明第 2.2 节写明“不能直接注入 `writing_fx.js`”，建议先合壳层、以后再通过编辑器脚本做叠加层；第 79 条合并照此把它列进“还没合的”，第 82 条阶段 1 也只补了壳层动效。所以这些手感从来没进过真实程序（`app/`、`tests/` 里搜不到任何相关代码）。当时没有在回复里跟用户讲清楚这一点，只写在交接文档里。
    - **真实编辑器里能做到什么（看了上游 sdkjs `word/Drawing/DrawingDocument.js`）：**
      - 文字光标是叠在 canvas 上的单独小元素 `#id_target_cursor`，位置用 `style.left/top` 设：可以做成平滑滑行（风险低）。
      - 正文字形画在 canvas 上，不能逐字做动画；但可以在刚打出的字的位置（光标移动前后之间）盖一层和纸面同色的薄层，100 ms 内淡出、轻微上浮，看起来就是“关键帧出字”；退格可以先取下要删的那块像素再淡出（中等）。
      - 选区浮动条和“问 AI”：监听编辑器的选区变化、取选区位置，显示小工具条，“问 AI”把选中文字交给助手（中等）。
      - Markdown 快转：编辑器本来就会把“- ”“1. ”变成列表，“# ”变标题要另加（中等）。
      - 平滑拖选（选区画在编辑器的叠加 canvas 上，要拦它的绘制）、专注段落、打字机居中、表格平滑选框、演示翻页过渡：风险高，放最后；Ctrl+滚轮缩放编辑器本来就有。
    - **状态：** 只查明原因、提出方案，等用户决定先做哪些；没改代码。第 84 条的改动也还没提交。

86. **把第一批“写作手感”做进真实的文字编辑器（2026-12-05，Claude Code）：**
    - **用户要求：** 第 85 条之后问“先把能做的第一批打字手感做进真实编辑器吗？”，用户答“可以”。第一批：光标滑动和柔和闪烁、关键帧出字（100 ms）、退格淡出（105 ms）、选区小工具条（B/I/U/H1/H2/问 AI）、段首 Markdown 变标题/引用。只做文字文档；要有设置开关、减弱动态效果时关掉、真实编辑器验证。
    - **做法：**
      - **编辑器里的脚本 `app/engine/writing_feel.js`（新文件，编进程序资源 `:/writing_feel.js`）：** 只在文字编辑器（不含 PDF）里装一次。正文是 canvas，所以都是叠在上面的小层，文档本身只经编辑器自己的操作改（能撤销）。
        - 光标：给 `#id_target_cursor` 加类名，打字或点击后 400 ms 内移动时用 80 ms 过渡滑过去，跳得远（横 700、竖 300 像素以上）或旋转的文字不滑；闪烁从硬切换成 110/180 ms 淡入淡出。
        - 出字：包住 `asc_enterText`、`asc_correctEnterText` 和输入法的开始/结束，记下光标打字前后的位置；编辑器画完这一帧后（包住 `WordControl.OnPaint`），从画布读出新字那一小块，盖一层纸面色，再把字的像素做成透明底的副本，100 ms 从小、低、模糊浮到清晰，220 ms 后两层都拿掉，和编辑器自己画的一模一样。纸面色取那块里最多的颜色，字和纸差别太小（深色页面也一样处理）就不做。
        - 退格：按下 Backspace 时先取下光标左边约一个字宽的像素，删掉后在原处 105 ms 上浮淡出。
        - 小工具条：编辑器自己吃掉了 mousedown/mouseup，只能听 pointerdown/pointerup。鼠标在正文里松开且有选中文字时，在选区上方（放不下就下方）弹出；加粗、斜体、下划线按当前格式显示按下状态，用 `put_TextPrBold/Italic/Underline` 切换，选区和焦点都不丢；H1/H2 对整段用 `SetParagraphStyle`（包在 `StartAction/FinalizeAction` 里，一步撤销；再按一次变回正文）。用 `put_Style` 的话只选了半段时会套成“标题字符样式”，第一次实测踩到。打字、滚动、点别处、窗口失焦都会收起；深色外观有深色样式。
        - Markdown：段落原来是空的、光标在段尾，打出“#”“##”“###”“>”再打空格时，删掉这几个字符并套标题 1/2/3 或“引用”样式，作为一步，撤销一次就回到“## ”。
        - `window.__openOfficeFeel.configure({typing, toolbar, markdown, reduced, dark})` 改开关，`state()` 给测试看计数和错误。
      - **引擎（`office_engine.h`、`onlyoffice_engine_adapter*.cpp`）：** 新增 `WritingFeel{typing, toolbar, markdown, reducedMotion}`、`setWritingFeel()`、信号 `assistantRequested()`。文字文档每次就绪（含同窗口换文档）时在深浅色之后执行整份脚本加 `configure`，以后开关或深浅色变了只发 `configure`。脚本里的中文在读入时统一转成 `\uXXXX`（脚本要经过 std::string 和 CEF 字符串转换，非 ASCII 会坏）。“问 AI”发 `openoffice:feel` `{"action":"askAi"}`，宿主只认这一种，引擎日志记 `writing_feel_installed`、`writing_feel_ask_ai`。
      - **窗口和设置（`main_window.cpp`、`ai_settings_dialog.cpp`、`mcp_server.cpp`）：** “常规与外观”新加“写作手感（文字文档）”三项开关，默认开，存 `ui/writingFeel/typing|toolbar|markdown`；减弱动态效果（含 Windows“显示动画”关掉）时打字动效和工具条弹出动画不放。“问 AI”让助手出来（藏起来了也拿回来）、展开、按选区换成润色/纠错/翻译这些操作，选区不变。MCP `test.state` 多了 `writingFeel`，`test.editor` 能用 `writingFeel` 像在设置里一样开关。
    - **测试：** 全量编译 0 警告；CTest 全过：界面 60 项（新增：三个开关和减弱动态效果都传到编辑器、“问 AI”没文档时不动、有文档时把藏起来的助手拿回来并展开）、契约 24 项（新增：没有编辑器时开关无害、脚本确实编进了程序）、助手 57 项。
    - **真实编辑器验证（离屏窗口、全新配置、内置模型，`build/assistant-live/dev-f86a`；脚本由程序自己注入，不是手动注入）：** 装好且 0 错误；打“中”45 ms 时盖层和浮现层都在、约 350 ms 后都拿掉；退格有淡出层；新段落打“## ”变标题 2，撤销一次回到“## ”；拖选后工具条出现在选区上方；点“问 AI”后窗口记下 `assistant.fromEditor`，助手展开并显示“已选中 12 字：en Office 兼容”和润色、纠错、精简、扩写、正式、翻译（截图 `build/assistant-live/feel86/window-askai-assistant.png`）；切深色后 `dark` 传到编辑器，工具条变深色（`toolbar-dark.png`）；三个开关关掉后不再有动效层、光标恢复原样、“# ”保留为文字、拖选不出工具条，再打开又恢复。手动注入阶段（第 85 条之后、接宿主之前）还看过逐帧冻结图：出字从淡、模糊到清晰，最后一帧和编辑器原样一致。
    - **没做 / 没验证：** 没在可见窗口里亲眼看手感（会弹到用户屏幕上），请用户自己试；表格单元格、页眉页脚、缩放很大或旋转的文字里没专门试；减弱动态效果只在单元测试里验证传到了引擎，没在真实编辑器里开关；长文档里的性能没量（每次按键只读光标附近一小块像素）；快速连打时只给最后一个字做浮现（空格不算字，会把前一个的浮现取消）；表格、演示文稿没有手感（第一批只做文字）。第二批（平滑拖选、专注段落、打字机居中、表格平滑选框、演示翻页过渡）风险高，等用户决定。
    - **改动文件：** 新增 `app/engine/writing_feel.js`；改 `CMakeLists.txt`（资源）、`app/engine/office_engine.h`、`app/engine/onlyoffice_engine_adapter.{h,cpp}`、`app/engine/onlyoffice_engine_adapter_native.cpp`、`app/ui/main_window.{h,cpp}`、`app/ui/ai_settings_dialog.{h,cpp}`、`app/ui/mcp_server.cpp`、`tests/native/native_ui_test.cpp`、`tests/native/engine_contract_test.cpp`；`README.md`、两份交接文档。开发用的验证步骤在 `build/wasm-source/tmp/f86_steps*.json`（用 `cdp_steps.mjs` 跑），文档脚本 `doc_86.py`。
    - **状态：** 已和第 84 条一起提交推送（`6e832ff`），没出新版本。

87. **第二批“写作手感”：平滑选区、专注模式、打字机滚动、表格选框、演示换页（2026-12-05，Claude Code）：**
    - **用户要求：** 用户答“可以，继续做”：先把第 84、86 条提交推送（`6e832ff`，已推送），再做第 86 条留下的第二批——平滑拖选、专注段落、打字机居中、表格平滑选框、演示翻页过渡。要求同第 86 条：有设置开关、减弱动态效果时不动、在真实编辑器里验证、更新文档。
    - **做法（都在 `app/engine/writing_feel.js` 里，脚本按编辑器类型分成 `word()`、`cell()`、`slide()` 三部分，PDF 不装）：**
      - **平滑选区（文字文档，跟“打字动效”开关）：** 编辑器每次画选区是 `private_StartDrawSelection` → 每一行一次 `AddPageSelection(页, x, y, 宽, 高)`（毫米）→ `private_EndDrawSelection`。脚本拦下这些矩形，不让编辑器画到叠加 canvas 上，改在 `id_viewer_overlay` 之后插一层 div 画同样的矩形（同色 rgb(51,102,204)、0.2 透明度）；拖选时每行的框按同页、竖直距离不到半行配对，用 `1-exp(-55·dt)` 追到新位置，新行从窄、淡长出来，去掉的行 95 ms 淡出；停下后的像素位置照编辑器自己的取整公式算，和原样一致。旋转的文字（`TextMatrix` 不是单位矩阵）、一次超过 400 行、减弱动态效果或开关关掉时，交回编辑器自己画。`OnUpdateOverlay` 里没画选区就把框淡出。
      - **专注模式（文字文档，默认关）：** 光标所在段落（有选区时是选区范围）上下各留 1.5 mm 作为亮带，其余部分在每个可见页上盖纸面色的遮罩（0.64 透明度，纸面色从页面左上角读像素，深色页面也对），亮带移动时 280 ms 缓动跟过去；文本框里的段落不算。光标移动（`CheckTargetDraw`）和重画后都会更新。
      - **打字机滚动（文字文档，默认关）：** 只在打字、回车、退格、删除后 0.4 s 内看光标；光标中心离窗口 42% 处超过 22 像素就用编辑器自己的 `m_oScrollVerApi.scrollByY` 在 200 ms 内缓动滚过去（减弱动态效果时一步到位）。点鼠标、拖滚动条、方向键不触发。
      - **表格选框（跟“表格选框、演示换页”开关）：** 包住 `WorksheetView` 的 `_drawSelectionRange`，只在“单个选区、没冻结窗格、不在拖动区域、不是从右到左”时接管：编辑器照常画选区底色和别的元素，只是不画外框和填充柄（`selectionLineType` 去掉描边位），脚本在叠加 canvas 之上的裁剪层里用 div 画同样的 2 像素外框、1 像素内浅色圈和右下角填充柄，用弹簧（平时 2600/94，按住鼠标拖时 3600/116）滑到新位置。停下后尺寸和颜色照编辑器公式算，深色模式下颜色要经 `darkModeCorrectColor2` 转换（第一次测时深色下框色不对，就是少了这步）。隐藏超过 400 ms、换工作表、缩放变了、跳太远或动效关掉时直接到位。
      - **演示换页（跟同一个开关）：** 包住 `WordControl.GoToPage`，只有最外层、不是缩放、不是滚动、不是放映、确实换了页、装好超过 800 ms 时才放：`#id_viewer` 和叠加层 190 ms 从左右各偏 22 像素、略缩小、略模糊回到原位（往后翻从右来，往前翻从左来）。编辑器的重画是延后的，所以先“按住”旧画面，等 `OnPaint` 画完新页再放（90 ms 兜底）。背景用编辑器皮肤色（浅色 #f3f3f3、深色 #555555），和画布一致。
    - **宿主：** `WritingFeel` 多了 `focus`（默认关）、`typewriter`（默认关）、`motion`（默认开），`configure` 一起发；`applyWritingFeel` 现在对文字、表格、演示文稿都装。设置“常规与外观”的小标题改成“写作手感”，打字动效说明里加了“选区平滑跟随”，新加三个开关（`ui/writingFeel/focus|typewriter|motion`）。MCP `test.editor` 的 `writingFeel` 和 `test.state` 都认这三个新键。
    - **测试：** 全量编译 0 警告（`build/full-source/host-evidence/feel-87-2/`）；CTest 3 组全过（契约、界面、助手）：界面测试检查新默认值并把六个开关都切一遍再切回，契约测试检查默认值、三个新字段影响比较、资源里有三部分脚本。
    - **真实编辑器验证（离屏窗口、全新配置、内置模型；先手动注入试，最后由程序自己注入再验）：**
      - 文字：拖选时编辑器叠加 canvas 上 0 像素、脚本的框在动，松开后停在编辑器原样的位置，点别处淡出；减弱动态效果时交回编辑器画（叠加 canvas 有选区像素、没有框），再打开马上接回；专注模式遮罩和亮带跟着光标和方向键走（截图 `build/assistant-live/feel87/word-focus1.png`、`real-word-focus.png`）；打字机：回车后滚了 49 像素，光标中心正好在 42%，改动小于 22 像素不滚。
      - 表格：单击换格时 16 ms 在动、约 300 ms 停稳；拖选 B2:D5 正常；停下后单格和区域在浅色、深色下都和编辑器原样逐像素一致（`cell-native.png`/`cell-layer.png`、`dark-cell-*.png`、`light-cell-*.png`）。
      - 演示：新建幻灯片、跳回第 1 页（从左来）、方向键下翻都有过渡，滚轮翻页不放；动效关掉后不放；深色背景 rgb(85,85,85) 和画布角落一致（`slide-mid.png`）。
      - 程序自己装好的三种文档引擎日志各有一条 `writing_feel_installed`，`test.editor` 改开关后脚本里的配置跟着变。
    - **没做 / 没验证：** 没在可见窗口里亲眼看（请用户自己试）；表格冻结窗格、多选区、从右到左、拖动区域时保持编辑器原样（不接管）；文字里旋转的文字、超过 400 行的选区不平滑；专注模式没给文本框和表格单元格单独处理（按整段算）；长文档和大表格的性能没量；演示放映模式里不放过渡（放映有自己的切换）。
    - **改动文件：** `app/engine/writing_feel.js`、`app/engine/office_engine.h`、`app/engine/onlyoffice_engine_adapter_native.cpp`、`app/ui/ai_settings_dialog.cpp`、`app/ui/main_window.cpp`、`app/ui/mcp_server.cpp`、`tests/native/native_ui_test.cpp`、`tests/native/engine_contract_test.cpp`；`README.md`、两份交接文档。开发用的脚本片段和拼装脚本在 `build/wasm-source/tmp/feel87/`（`assemble.py` 由第 86 条的备份加四个片段拼出 `writing_feel.js`，以后直接改 `writing_feel.js` 就行），验证步骤 `build/wasm-source/tmp/f87_*.json`，文档脚本 `doc_87.py`。
    - **状态：** 已提交推送（`112f706`，和第 88、90、92 条一起），没出新版本。

88. **补完第二批写作手感的验证（2026-12-05，Claude Code）：**
    - **用户要求：** 第 87 条做完后用户说“验证完”。理解为把第 87 条列为“没做 / 没验证”的场景尽量在真实编辑器里验证完，发现问题就修；可见窗口里的手感仍要用户自己看（不弹窗口到用户屏幕上）。
    - **测试文件（开发用，`build/assistant-live/feel87b/`，由 `build/wasm-source/tmp/feel87/make_docs.py` 生成）：** 53 页长文档（开头一张 3×3 表格，中间一格竖排文字，有页眉页脚）；5000 行×30 列的大表，另一张工作表冻结在 B3。
    - **文字文档（离屏实例，程序自己注入的脚本）：**
      - 表格单元格拖选：拖动时平滑，停下后和编辑器原样逐像素比最大差 2/255（没有超过 8 的像素）；竖排单元格里的文字交回编辑器画。
      - 53 页长文档里拖到窗口外自动滚动、选了 260 行：开平滑和关掉相比，帧时间中位 33 vs 29 ms、95% 37.5 vs 50 ms，选区重画平均 3.37 vs 3.30 ms（主要是编辑器自己画文档），停下后和原样一致；全选超过 400 行时交回编辑器（按设计）。
      - 放大 200%、缩小 65% 时停下的选区和原样一致（最大差 1–3/255）。
    - **表格：** 方向键连按、翻页、拖选自动滚动时和关掉动效帧时间相当；接管时一次选区重画 0.46 ms（关掉 0.06 ms，多出来的是读画布尺寸和位置触发浏览器排版，量很小，没改）；冻结窗格和 Ctrl 多选时交回编辑器，和关掉动效逐像素一致；选框停着时切深色、切浅色，颜色马上对（逐像素一致）；单元格里打字时选框在编辑框外圈，回车后滑到下一格，停下一致。
    - **演示：** 放映中翻页不放过渡。**发现并修好：** 退出放映时编辑器会跳回放映停下的那页，原来这一跳也放一次滑入过渡（不是用户自己翻页）；现在包住放映管理器的 `End`，结束后 1 秒内不放。按 Esc 退出和接口退出都验证了，之后正常翻页照样有过渡。
    - **真实设置里的“减弱动态效果”：** 新写的 `build/wasm-source/tmp/feel87/start_seeded.py` 在启动前给测试实例自己的设置文件写 `ui/reducedMotion=true`（不碰用户设置），三种文档都验证：脚本收到 `reduced:true`；文字选区交回编辑器画、专注遮罩没有过渡、打字机滚动一步到位（连按 8 次回车后光标中心在 45%）；表格选框交回编辑器；演示不放过渡。
    - **专注模式发现并修好的四个问题：**
      1. 段落的 `Bounds` 本身已经首尾相接（含段前段后距），原来上下各多留 1.5 mm，会露出上一行字的下沿和下一行字的上沿（表格里、段距为 0 时明显）→ 去掉留白，选区亮带也一样。
      2. 表格单元格里原来整行都亮 → 只亮这一格的这一段（左右各多 1.5 mm，单元格边距约 1.9 mm，不会盖到边框外）。
      3. 被挤到下一页开头的段落在上一页留一个空的页部分，原来亮带从上一页底部算起，上一页页脚和下一页页眉都没变淡 → 跳过空的页部分（`IsEmptyPage`）；真正跨页的段落，两部分之间的页脚、页眉也盖上。
      4. 竖排单元格里段落的 `Bounds` 是单元格自己的坐标，原来亮带落在页面左上角一带 → 用 `Get_ParentTextTransform()` 把四个角转到页面上，按转出来的矩形亮（不留边，竖排段落是左右挨着的）。
      修完先在没有内置脚本的旧版本里注入新脚本逐项看，再全量编译 feel-87-3 由程序自己注入复验（截图 `build/assistant-live/feel87b/y-focus-*.png`）。
    - **测试里踩到的（不是脚本问题）：** 一次拖动正好从表格左上角的移动柄开始，把表格挪到了第 1 段后面（撤销记录只有一条“移动表格”），文档没保存；Ctrl+PageUp 在表格里是换工作表，一组性能数据因此跑在了冻结窗格那张表上，已重测；文档改过后 `test.open` 不会换文档，要换新实例。
    - **测试：** 全量编译 0 警告（`build/full-source/host-evidence/feel-87-3/`），CTest 3 组全过；`node --check` 通过。
    - **还没验证：** 可见窗口里的实际手感（要用户自己看）；Windows“显示动画”关掉这条路（和程序设置走同一个开关，只验证了程序设置）；文本框里的段落专注模式不亮（保持原设计）；竖排单元格里有选区时的亮带没专门试。
    - **改动文件：** `app/engine/writing_feel.js`（专注亮带、退出放映）；两份交接文档。开发用：`make_docs.py`、`start_seeded.py`，`cdp_steps.mjs` 加了修饰键、`clickCount`、`hover` 和 PageUp/PageDown/Tab，验证步骤 `build/wasm-source/tmp/f87{v,x,s,r,i,j,k,y,z}_*.json`，文档脚本 `doc_88.py`。
    - **状态：** 已和第 87 条一起提交推送（`112f706`），没出新版本。

89. **查明用户为什么看不到写作手感（2026-12-05，Claude Code）：**
    - **用户要求：** 上一轮用户问“我怎么看效果”，回答是双击 `build/full-source-run-dev/OpenOffice.feel-87-3.exe`、在设置里打开专注模式和打字机滚动。这一轮用户说“为什么打开最新版没有”。
    - **查了什么：**
      - 当时没有 Open Office 在运行。用户真实设置（注册表 `HKCU\Software\Open Office Project\Open Office`）里 `ui/reducedMotion=false`，没有写作手感的键（全按默认）；Windows“显示动画”开着，也没有 `OPEN_OFFICE_REDUCED_MOTION` 环境变量。设置没问题。
      - run-dev 目录下所有程序共用 `build/full-source-run-dev/openoffice-profile/native-events.log`（时间是 UTC，不记录是哪个程序）。用户 09:15Z（北京 17:15）那次启动打开了一份文档，但没有 `writing_feel_installed`；开发实例每次加载文档后都有这一行。
      - 用户终端里留着的命令是 `& "D:\open office\build\full-source-run-dev\OpenOffice.feel-86.exe"`。
      - 第 86 条版本的 `applyWritingFeel` 只在文字文档里装脚本（`currentKind != DocumentKind::Text` 就返回）；第 87 条起才包括表格和演示。`OpenOffice.exe`（12-04 18:59）里根本没有 `writing_feel_installed` 这个字符串。
    - **原因：** 用户打开的是 feel-86（不是 feel-87-3），而且那次打开的是表格或演示（不是文字文档），所以连第一批也没有。第二批（平滑选区、专注、打字机、表格选框、演示换页）只在 feel-87-3 里。
    - **另外要提醒用户的：** 专注模式和打字机滚动默认关，要在“AI 与设置 → 常规与外观 → 写作手感”里打开。
    - **可以改进（等用户决定）：** run-dev 目录里有十来个 `OpenOffice.*.exe`，名字容易拿错。可以在用户同意后把 `OpenOffice.exe` 换成 feel-87-3（旧的改名留底），以后双击 `OpenOffice.exe` 就是最新版。没征得同意不动用户的 `OpenOffice.exe`。
    - **改动文件：** 只有两份交接文档；代码没改。开发用：`build/wasm-source/tmp/doc_89.py`。
    - **状态：** 第 87、88 条仍等用户确认后提交推送。

90. **阶段 3 开始：用 Gemini neon xhigh 看真实渲染当审美顾问（2026-12-05，Claude Code，进行中）：**
    - **用户要求：** “要”（把 run-dev 的 `OpenOffice.exe` 换成最新版），“然后开始让 gemini 辅助提高审美”；随后纠正“不是接入，而是用 gemini 的 neon xhigh 辅助”。理解为：不是把 Gemini 接进程序，也不是我拿第 1 轮数据自己审完直接写进去，而是让 Gemini（agy 里的 `gemini-4-neon-xhigh`）在开发时看真实效果、拿审美主意；我负责做材料、核对它的结论能不能执行、执行得对不对，再改程序。
    - **换 exe：** 确认没有 Open Office 在运行后，`build/full-source-run-dev/OpenOffice.exe` 改名为 `OpenOffice.before-feel-87-3.exe`，复制 feel-87-3 为 `OpenOffice.exe`（sha256 和 `OpenOffice.feel-87-3.exe` 一致，含 `writing_feel_installed`）。
    - **新测试接口 `test.style`（只在 `--mcp-test` 实例里有）：** `MainWindow::setDocumentStyleId` 给当前文档定风格包，像用户选过一样；之后 `text.insert`（format=markdown）和“美化表格”都按它。`native_ui_test` 加了检查（定上 tech-teal、未知 id 返回 unknown_style 并清空）。
    - **渲染流水线（开发用，`build/wasm-source/tmp/stage3/`）：** `render_samples.py <名字> <exe> [doc|sheet|both] [包...]`：每个包用编辑器自带的中文空白文档插入同一份样稿 `sample.md`（标题、两级标题、长段落、列表、加粗、带合计行的表格），再对 `make_sheet.py` 做的原始样表说“美化一下这个表格”并按“全部改正”，都由编辑器导出 PDF 再转 PNG，另出总览图；`measure_pitch.py` 从 PDF 量正文实际行距。输出在 `build/assistant-live/stage3/<名字>/`。
    - **装进测试版的是 Gemini 第 1 轮的 14 个包原样（stage3-1 编译）：** `app/assistant/style_packs.json` 现在是这份（用 `write_packs.py` 按文件原来的排版写）；最终用哪份等第 2 轮。原来的 9 个包存了一份在 `build/wasm-source/tmp/stage3/packs_shipped.json`。stage3-1 的 CTest 里 native_ui 有两条失败：测试写死了旧风格包描述（“黑体标题、仿宋正文”“绿色标题”），定稿后一起改。
    - **实测发现（已写进第 2 轮材料）：** ① 程序把 lineHeight 写成无单位 CSS line-height，编辑器粘贴成 Word“多倍行距”，基数是字体单倍行距：宋体/仿宋约 1.30 个字高、等线约 1.35、微软雅黑约 1.72。所以公文包 1.75 实际行距 36.3 pt（GB/T 9704 约 28.9 pt），雅黑正文的科技青、极简墨黑实际行距是字号的 2.66、2.75 倍，过松。② 活力橙改到 hue 16 后主色 #8D3617 和喜庆红 #8C1C18 几乎撞色。③ 极简墨黑（prior 0.85、general 0.95）会在识别不出场景时排第一，普通文档和美化表格默认变黑白。④ 美化表格把第 1 行总标题当表头刷色、真正的列名行没处理，执行率是长小数、金额没千分位、日期和备注两列打印溢出到第 2 页，合计行没区分；文档里的 Markdown 表格合计行也没区分。
    - **第 2 轮材料：** `gemini_brief2.py` 生成 `build/gemini-design/round2/`（brief.md + 23 张图：总览、14 张样稿第 1 页、几张第 2 页和样表、色板），只含项目内容。调用：在该目录运行 `agy.exe -p ... --model gemini-4-neon-xhigh --mode plan --print-timeout 2400s`，回答存 `build/gemini-design/answer-2.md`。
    - **状态：** 第 2 轮已在第 92 条写进程序并验证；`test.style` 等改动已提交推送（`112f706`）。

91. **按用户要求打本机安装包 r23（新版前端，没发布；2026-12-05，Claude Code，从第 90 条的会话分出来的旁支对话）：**
    - **用户要求：** “先把上个版本的安装包给我”（给了 r22），装上后问“为什么我用这个安装包安装还是这个页面”（截图是老首页、系统标题栏）；说明 r22 是 11-27 打的、新版前端 12-04 才合进程序（第 79–82 条）后，用户选“打新安装包”（只给自己装，不发布）。
    - **为什么不直接打开发目录：** `build/full-source-run-dev` 是 r9 的临时副本（`openoffice-dev-runtime.json` 写明“never packaged”），三个中文语言包比 r22 的旧（r22 补过）。所以以 r22 为底。新主程序的依赖逐个查过：新增的 `Qt6PrintSupport.dll` r22 里有，`WINSPOOL.DRV`、`dwmapi.dll` 是系统自带；`qt6-plugins` 两边文件一样（Qt 6 的 Windows 打印不需要单独插件，第 84 条在同样的插件下验证过打印）。
    - **装配：** `build/wasm-source/tmp/stage_r23.py`（开发用，不进 git）：复制 r22（不含 `openoffice-profile`）到同级暂存目录，只把 `OpenOffice.exe` 换成 `build/full-source-run-dev/OpenOffice.feel-87-3.exe`（构建 `feel-87-3`，CTest 3/3 全过），逐个 SHA-256 核对：21,641 个文件里 21,640 个与 r22 一致，另一个是新主程序 `35fda0125ebd1db2d0dd882d3f58d544cf8c4bc5d0d953f784bef2006188adfb`；标记 `openoffice-host-candidate.json` 记下这一处不同（`build/full-source-host/*-results.txt` 已被后来的 stage3-1 构建覆盖，改记 feel-87-3 的 CTest 日志），记录 `evidence/host-candidate/candidate-runtime-full-source-run-builtin-ai-r23.json`。没碰 r22 和开发目录。
    - **安装包：** `python -I scripts/build_installer.py --source build/full-source-run-builtin-ai-r23 --test` → `dist/OpenOffice-Setup-0.1.0-dev-20261205-win64.exe`，664,223,422 字节，SHA256 `9070777260479809f2a1980d636bd24ba09f3cf5b2018483dd6d4054e94be579`；编译 90 秒；在 `build/installer-check` 静默安装 59 秒、21,655 个文件逐个比对 0 处不同，启动后连上编辑器引擎、运行库从程序目录加载，卸载后不留文件（`evidence/installer/OpenOffice-Setup-0.1.0-dev-20261205-win64.json`）。已在资源管理器里选中给用户。
    - **用户机器上的情况：** 用户刚装的 r22 在 `%LOCALAPPDATA%\Programs\OpenOffice`（当时正开着），但当前用户下**没有**卸载登记（`HKCU\...\Uninstall\{ABE6780B-…}_is1` 查不到，原因没查），所以 `--test` 没有拒绝；试装用 `/DIR` 装到 `build/installer-check`、`/NOICONS`，卸载只删试装那份，用户那份核对过没动（主程序仍是 r22 的 `75e25f82…`）。用户用 r23 安装包装时，关掉正在运行的 Open Office 再装。
    - **没做的：** 没发布到 GitHub（用户说只给自己装；12-01 起的规矩是一批功能做完再发）；`build_installer.py` 的 `SOURCE`（默认入口、“打开稳定版.cmd”）仍是 r22；r23 不含阶段 3 正在改的风格包（主程序是 feel-87-3，在第 90 条的改动之前）。

92. **阶段 3：把 Gemini 第 2 轮的审美结论核对后写进程序（2026-12-05，Claude Code）：**
    - **用户要求：** 问“要不要接着按 Gemini 第 2 轮的意见改程序”时答“是的”。仍按第 90 条的分工：Gemini 看真实渲染拿主意，我核对它的结论能不能执行、前提对不对，再改程序；前提不对的不照搬，记下实测事实留给下一轮。
    - **风格包定稿：** `app/assistant/style_packs.json` 换成 Gemini 第 2 轮的 14 个包（`write_packs.py build/gemini-design/check-2/packs-2.json`，全部通过程序的字段和对比度检查）。行距按“字体单倍行距 × 倍数”重定：稳重蓝 1.35、公文 1.4、灰蓝 1.35、科技青 1.05、清新绿 1.35、活力橙 1.3、喜庆红 1.4、典雅紫 1.45、学术 1.35、财税 1.3、简历 1.2、暖信 1.45、墨黑 1.1、绛红 1.35；活力橙 hue 25（主色 #874617，不再撞喜庆红）；极简墨黑 prior 0.65、general 0.75（不再在认不出场景时排第一）；典雅紫 prior 0.35、letter 0.9；简历靛蓝字号 20/14/12/10.5；几个包的描述改了（清新绿改成“清新叶绿全等线排版……”）。
    - **配色：** `StylePalette` 加 `ink`（标题和强调文字：有彩包就是主色，灰阶包是 #1A1A1A，解决“标题比正文浅”）和 `rule`（标题下的细线：有彩包用强调色，灰阶包 #404040）。
    - **文档排版（`markdown_html.cpp`）：** 标题用 ink；二级标题上 16 pt、下 10 pt，下面 1 pt 细线；公文类（二级与一级同字号、黑体标题、仿宋正文）三级标题改楷体，层级分得开；列表项段后 3 pt、整个列表结束后至少 6 pt。表格分三线表、浅色表头、深色表头三种画法：单元格字号取正文和 11 pt 小的那个，表头用标题字体，正文格用正文字体；列宽按内容算（中文算 2 个宽，取表头和正文 90% 分位，6–36 之间，6 列以上最少 8%，否则 12%）；数字列右对齐（表头跟着），其余左对齐；“合计/总计/小计/汇总/总额/Total/Subtotal”行加粗、用 ink、加底色和上边线，不参与隔行底纹；三线表和浅色表头只画横线。
    - **美化表格（`defaultSheetStyle`，11 步）：** ① 认出总标题行（只有第 1 格有文字、下一两行是多数为文字的列名行）：14 pt 加粗、ink、左对齐、不画框；② 从列名行到表尾 10 pt、画框；③ 列名行加粗 11 pt 居中，深色/浅色/三线三种填色；④ 至少 4 行数据才隔行底纹，跳过合计行；⑤–⑨ 按列：日期（列名像日期、值是日期序号）`yyyy-mm-dd`（有时间才带时分）居中，比率（列名像比率、不是汇率、绝对值 ≤ 5、有小数或一半以上是除法公式）`0.0%` 右对齐，其他数字 `#,##0` 或 `#,##0.00`（整列含合计都是整数才不带小数）右对齐，编号类列（编号、序号、电话、年份、ID 等）不设数字格式，短标签（宽 ≤ 8，非首列）居中，其余左对齐、超过 30 宽折行；参数相同的相邻列合成一条；⑩ 合计行（第一格是合计类字样，或这一行有 ≥2 个 SUM/SUBTOTAL/AVERAGE 而上一行没有）加粗、ink、加底色；⑪ 列宽适配只从列名行量到表尾。
    - **`cells.fit` 修了两处（`kCellsFitScript`）：** `ApiRange.AutoFit` 走 `autoFitColumnsWidth`，永远量整列，所以总标题把第一列撑到 38.6 字宽、把日期和备注挤到第 2 页；改用工作表视图的 `_autoFitColumnsWidth`，只量范围内的行。视图认为“刚好放下”的宽度打印出来日期变 `########`，所以每列再加 1 个字宽（超过 50 的仍封顶 50 并折行）。另外列宽还是默认值时 `getColWidth` 返回 -1，原写法会把这一列设成 0 宽藏起来，改为从视图读。读源码确认：编辑器的 `asc_canPaste` 已开事务，视图适配里自己的 `Create_NewPoint` 不生效；实测 `probe_undo.py`：连续适配两次列宽完全一样，撤销一次回到上一次适配前，再撤销一次回到默认列宽，即每次适配正好一步撤销。
    - **没照搬的：** Gemini 让表格单元格设固定行距——前提不对：编辑器粘贴时单元格段落一律是单倍行距（保存的 docx 里 `w:spacing line=240`），和正文行距无关，没改，留给第 3 轮说明。它列的 8 项缺失命令（合并单元格、行高、垂直对齐、单边框、打印缩放到一页宽、字体、列宽留白、冻结窗格）都没做，所以电子表格还画不出三线表。
    - **测试：** `assistant_test` 的美化表格计划按新方案重写（书目表 6 条、学术包表头用浅色和 ink、新加带总标题/合计/公式的费用样表 13 条，“年份”列不加数字格式），Markdown 期望改为新标题间距、行距、表格样式、合计行、列宽、对齐、楷体；`native_ui_test` 改了写死的风格包描述和“美化表格”的条数（4 处）。
    - **编译和验证：** stage3-2 编译后用 `render_samples.py s3r2` 渲染 14 个包：正文行距实测和预计一致（公文 29.05 pt，国标约 28.9；科技青 1.80 倍、墨黑 1.89 倍，不再是 2.7 倍），公文样稿整张表回到第 1 页，楷体三级标题、浅色表头只画横线、合计行突出、列表收紧都对；样表发现上面 `cells.fit` 的两个问题。修好后 stage3-3：全量编译 0 警告，CTest 3 组全过（界面 60、契约 24、助手 57）；`render_samples.py s3r3 ... sheet` 和 `check_fit.py`：14 个样表都只有 1 页、PDF 里没有 `########`，A 列 38.6 → 8.1 字宽，总宽 110.3 → 90.1；看图核对标题、表头、千分位、百分比、日期、合计行都对。主程序 `build/full-source-run-dev/OpenOffice.stage3-3.exe`（sha256 前 16 位 `fa92b6b1d70e40e2`）。
    - **留给第 3 轮的：** 单元格本来就是单倍行距；列宽留白取 1 个字宽（它建议 2.5，会让 7 列表超出纸宽）；简约灰蓝的浅色表头格子之间有细白缝；8 项缺失命令做不做、先做哪几项。
    - **状态：** 第 2 轮已写进程序并验证，12-05 用户说“推送”后已提交推送（`112f706`），没出安装包；`build/` 下的开发脚本（`build/wasm-source/tmp/stage3/`）和渲染不进 git。

93. **第 87–92 条提交推送；查看文件夹里 Antigravity 新加的审美验收报告和审美标杆库（2026-12-06，Claude Code）：**
    - **用户要求：** 看完成品预览后说“推送”；之后说“查看最新文件夹改动”。
    - **提交推送：** 12-05 只暂存相关文件（第 87、88 条写作手感、第 90 条 `test.style`、第 92 条风格包和表格排版、第 91 条 r23 的装配和试装记录、两份交接文档、README），根目录 `assistant-ball-preview.png`、`assistant-shapes-preview.png` 没提交；提交 `112f706`（作者 rzk，仓库自己的 noreply 邮箱），推送后 `origin/main` 与本地一致。README 同时改了：排版风格 9 套 → 14 套（列出名字），加一条第 92 条的“开发中”说明。没出安装包。
    - **文件夹里的新东西（都没进 git，Antigravity 加的，交接文档原来没写）：**
      - 根目录 `审美验收与优化建议.md`（Antigravity 当监督员，以 `112f706` / stage3-3 为基线）：文档排版 8.5 分、美化表格 7.2 分、演示 0 分（还没接入）；6 处问题：电子表格行高紧、文字贴底、三线表退化成满网格、字体不跟风格包、总标题没合并；深色表头被浅色竖线切开、浅色表头格间有细白缝；有序列表编号比正文小；活力橙被 7:1 对比度压成暗棕；标题没有“与下段同页”、宽表没有打印缩放兜底；演示没接入审美。建议分 A 档（文档 4 处收口＋电子表格补 6 项命令：行高、垂直居中、单边框、字体、合并总标题、打印缩放到一页宽）、B 档（把 stage3-3 换成 `OpenOffice.exe`、改掉文档里残留的“还没提交”）、C 档（演示接入）。写明改代码前由用户确认范围。
      - `aesthetic-benchmarks/`（99 个文件、约 15 MB）：用 Python 脚本生成的 10 份标杆样例（4 份 docx、3 份 xlsx、3 套 16:9 pptx），经 ONLYOFFICE 引擎导出的 PDF 和逐页 PNG、5 张总览图；`审美特征与版式规范卡.md`（每份样例的页边距、字体、字号、行距、表格画法和提炼出的规则）；`logo/` 里 3 套 Logo 提案（A 琉璃折角、B 三层玻璃、C 建筑折页，各有概念图、SVG、16–512 px PNG 和 `.ico`，`OpenOffice-Logo-设计提案总览板.png`、`brand-showcase.html`）。`slides/` 里留着 ONLYOFFICE 的锁文件 `.~lock.03-现代深色主题发布会.pptx#`，内容带本机用户名路径，不能提交。
    - **核对了报告里的几条：** 公文黑白第 2 页的有序列表编号确实只有约 10 pt，正文 16 pt（`s3r2/doc-official-classic-p2.png`）；深色表头 `<th>` 确实用的是浅色 `1px solid border` 边框（`markdown_html.cpp`）；浅色表头的白缝和我留给第 3 轮的记录一致；`paletteFor` 主色确实按 7:1 压暗（`document_style.cpp` 第 254 行）。“还没提交”的残留字样这次一起改了（第 84、86、87、88、90、92 条的状态和两份文档的速览）。
    - **没动的：** 报告的 A/B/C 档都没开始做（等用户定范围）；`OpenOffice.exe` 没换；`aesthetic-benchmarks/` 和报告没提交（要不要进 git、Logo 选哪个都等用户决定）。

94. **做审美验收报告的 A 档：文档 4 处收口和电子表格 6 项命令（2026-12-06，Claude Code）：**
    - **用户要求：** “做 A 档”（Antigravity 的 `审美验收与优化建议.md` 里的 A 档）；中途用量到上限，恢复后让我接着做。
    - **文档（A1）：**
      - 深色表头：`<th>` 的边框改成填充色本身（`border:1px solid <填充色>`），一整条深色带，不再被浅色竖线切开。
      - 浅色表头、隔行底色和合计行：有底色的格子左右边用自己的底色画 0.5pt，格间不再露白缝（`markdown_html.cpp`）。放大 3 倍时横线在格子交界处有约 1 像素的接缝，正常看不出。
      - 列表编号跟正文字号：根因不在我们的 HTML。编辑器的 HTML 粘贴（`sdkjs/common/wordcopypaste.js` 的 `_set_pPr`，约第 9460–9480 行）给新段落的段落标记设字体、字号时是直接赋值，不写修改记录；桌面版保存和导出 PDF 是把修改记录重放到原文件上（`AscDesktopEditor.LocalFileSave`，修改记录经 `LocalFileSaveChanges` 交出），所以编辑器里看是对的，保存、导出后段落标记的格式全丢，编号（取段落标记的格式）退回文档默认的 11 磅等线。证据：内存里段落标记是 16 磅仿宋，网页端序列化也写进了二进制，保存出的 docx 里所有段落的 `pPr/rPr` 都是空的；用编辑器接口设的字号（写修改记录）保存后还在。适配器 `pasteHtml` 里加了 `keepMarks`：粘贴前记下已有段落，粘贴后给每个新段落补一条“段落标记 = 现值”的修改记录（`AscDFH.changesFactory[historyitem_TextPr_Value]`，旧值也是现值，撤销看不出变化），记在这次粘贴自己的撤销步里；只有那一步已经交给保存（`SavedIndex >= Index`）时才另开一步。用户原有的段落不碰，没改上游。中间试过在 `<li>` 里再包一层带字体字号的 `<span>`（以为编号取第一个子元素的格式），查明不对后撤回了。
      - 标题“与下段同页”：没改。编辑器的标题样式本来就带“与下段同页”，HTML 的 `page-break-after` 粘贴时也不起作用；报告这条前提不成立。
      - 暖色：活力橙一类（色相 15–45、彩度 ≥0.6）的主色改为从 50% 亮度压到 5:1（`#AA581D`，白字仍过 AA），不再按 7:1 压成棕色（`#874617`）；其他色相仍是 7:1（`document_style.cpp`）。
    - **电子表格（A2）：**
      - `cells.format` 新参数：`rowHeight`（磅，自定义行高）、`verticalAlign`（top/center/bottom）、`font`（字体）、单边框 `borderTop/borderBottom/borderLeft/borderRight/borderInsideH/borderInsideV`、`merge`（合并；除左上角外还有内容时拒绝，回 `merge_would_lose` 并说出哪几格有内容；同一区域再合并不多一步撤销）。`borders:false` 原来清不掉边框（`SetBorders` 的 None 不清除，已有的 bug），改用 `setBorder(null)`。
      - 新命令 `sheet.printFit`（`pagesWide`，默认 1；0 回到 100%），像“页面设置 > 缩放”一样设 fitToWidth、fitToHeight=0，回 `print_fit`。页面方向的接口不能撤销，所以没做横向。
      - `cells.fit` 每列多留的字宽从 1 个改成 1.5 个；被限在 50 字宽而换行的长文字所在行，如果设过固定行高就改回自动行高（不然第二行被切掉）。
      - “美化表格”默认方案（`assistant_tasks.cpp` 的 `defaultSheetStyle`）按报告重写：总标题行 30、表头 26、数据 22、合计 24 磅，全部垂直居中；三线表真的只有三条线；浅色表头的包只画横线；深色表头一种颜色；字体跟风格包；总标题跨表格宽度合并；最后打印缩放到 1 页宽。步骤依次是总标题、表格、表头、[隔行底色]、[浅色包没有合计行时的底线]、各列格式、合计行、`cells.fit`、`sheet.printFit`。
      - 新提示语：`print_fit`（“打印时所有列会缩到 1 页宽……”/“已取消打印缩放……”）、`merge_would_lose`（“没有合并：A2:C2 里除了左上角一格，B2、C2 也有内容……”）。
    - **上游的导出问题（没修，等用户决定）：** 同一次打开里改完马上“导出 PDF”，行设过固定行高时，转换器不认 1 页宽的缩放，按 100% 出 2 页；编辑器里直接打印是对的（1 页、95%），保存后重新打开再导出也对（94%、1 页）。改成固定缩放比例会多出一张空白的第 2 页，而且失去“1 页宽”的意思，所以保留 fitToWidth。可能和上面列表编号是同一类原因（导出时重放修改记录），没核实。渲染脚本 `build/wasm-source/tmp/stage3/render_samples.py` 渲染样表时改成先保存、重新打开再导出（加 `--same-session` 回到旧做法）。
    - **验证：** 全量编译 stage3-5、stage3-6、stage3-7 都是 0 警告、CTest 3 组全过（复制为 run-dev 的 `OpenOffice.stage3-5.exe`、`stage3-6`、`stage3-7`，SHA256 前 16 位 `1c1bb59a797a58fb`、`bb00a81ddfcd172e`、`ce234958fe8cfaf3`）。真实编辑器里逐项试过合并和拒绝、行高、垂直居中、字体、单边框、清边框、打印缩放，每条命令一步撤销（`build/assistant-live/stage3/a2probe2/`、`msgprobe/`）；14 套风格的样表（`s3r6/`）都是 1 页、没有 `####`、合并的总标题看得见；文档表格（`s3r5/crop-tables.png`）放大核对过表头竖线和白缝；14 套风格的样稿（`s3r7/`，检查脚本 `stage3/check_list_marks.py`）导出 PDF 里编号和圆点都和正文同字号（公文 16、简历 10.5 等），保存的 docx 里列表段落 5/5 带字号（改之前 `s3r5` 是 0/5、编号 11 磅）；插入一次样稿撤销一次回到空白、重做恢复（`undo7b/`）。界面测试“美化表格”的步骤数改成 6（浅色包多一步底线）。
    - **没动的：** 没提交推送；run-dev 的 `OpenOffice.exe` 没换（B 档没批）；C 档（演示接入审美）没做；`aesthetic-benchmarks/` 和报告没提交。

95. **查看用户让助手写论文的日志：6 个问题和原因、修复方案（2026-12-07，Claude Code）：**
    - **用户要求：** “ai助手在使用时仍有很大的问题，使用体验很不好，你看看日志，我让他写一篇论文有很多问题”。
    - **看的日志：** 用户这次用的是 r23 的资料目录（`build/full-source-run-builtin-ai-r23/openoffice-profile/`）：两段对话的 JSON、`assistant-commands.jsonl`、`native-events.log`，复制到 `build/assistant-live/paper-log/`（`build/` 不进 git）。模型是用户自己设的云端模型。写出的文档（桌面上的 `文档1.docx`）现在已经不在了，看不到实际写了什么。
    - **经过：** 用户粘进作业要求（三选一的题目；“必须包含标题、班级、姓名、学号，宋体小四，首行缩进2字符，字数600-800字”）→ 约 2 分 46 秒后模型调 `text.insert`，插入 490 个字符，回“已经写进文档了”→ 用户选中文字说“帮我首行缩进2字符”→“按要求改写”→“这次的结果和原文几乎一样，换个说法再改一次…”→“模型两次都没有真正改动这段文字（小模型有时会照抄原文）。可以换个说法再试，比如“扩写成两倍长”……”→ 用户在新对话里又说一次，中途点了停止。
    - **问题和原因：**
      1. **没走起草：** `classifyRequest`（`assistant_tasks.cpp`）只把以“写/起草/草拟/拟/撰写/编写/生成/写作”开头（前面可有“请/帮我”）的话当成起草；这次以“一、题目角度”开头，没选中文字，落到普通对话（`routeTypedRequest` 的 Chat），由模型按系统提示调 `text_insert`（markdown、after）。所以没有起草预览卡、没套风格包、没有任何字数核对。
      2. **字数不够：** 要求 600–800 字，插入 490 个字符（含标点和 Markdown 符号）。普通对话和起草都不读要求里的字数，写完也不数、不补。
      3. **格式要求做不到：** `format.paragraphs`、`format.selection` 只有加粗、斜体、字号、颜色、对齐、标题/正文样式，没有字体、首行缩进、行距、段前段后，模型想做也没有命令；程序读格式（`documentClauseFormats`）只认“字号小四”“改成/用小四号”，“宋体小四”“首行缩进2字符”都不认。
      4. **“首行缩进”被当成改文字：** 选中文字时，程序读不懂（`understood=false`）就进 `routeTypedRequest`，“有选中且不超过 60 字”一律是 `ReworkSelection`（按要求改写），模型只能改文字，原样返回 → `main_window.cpp` 的自动重试 → 失败提示。提示里的“小模型有时会照抄原文”对云端模型不对，建议的“扩写成两倍长”“加上具体的例子”和用户的要求无关。
      5. **长时间没反馈：** 从发出到写入约 2 分 46 秒。模型的正文在工具调用的参数里，`engine_client.cpp` 把参数攒齐才交出，界面不逐字显示，用户只能干等。
      6. **记录不全：** 对话里只存了“已插入 490 个字符”，没存写进去的正文；两段对话保存的 `modelHistory` 都是空的（原因没查）。以后既不能接着说“再写长一点”，也查不到写了什么（标题、班级、姓名、学号有没有写，这次无从得知）。
      - 小事：每次请求连读 `selection.getText` 2–4 次和 `document.getText`、`document.outline`，每次几十毫秒，不是体验差的主因。
    - **修复方案（都没做，等用户决定先修哪些）：**
      - A. 格式能力：`format.paragraphs`、`format.selection` 加首行缩进（字符）、字体（中文、西文）、行距、段前段后；程序读格式认“首行缩进2字符”“宋体”“小四”“1.5 倍行距”和“全文/正文”。要用会写修改记录的编辑器接口（否则保存后丢，见第 94 条）。
      - B. 路由和提示：选中文字时，只说格式的话不交给“按要求改写”；程序和命令都做不到的格式，直接说“还不会设……，可以在‘段落’里设”，不调模型；失败提示按云端/本机分开说，不再写“小模型”，建议和请求相关。
      - C. 识别写作：不以“写”开头、但带“作文/文章/论文/题目/字数/不少于 N 字/一篇”的长要求也走起草。
      - D. 起草落实要求：读出字数范围写进提示，写完程序数字数，不够自动补写一次或问用户；要求里点名的格式（宋体小四、首行缩进）插入后由程序套在正文上，压过风格包；“必须包含班级、姓名、学号”写进提示，没给的用【】留空。
      - E. 体验：写长文时显示“正在写，已写 N 字”；对话记录保存写进去的正文（或前若干字），查明 `modelHistory` 为空的原因。
      - F. 修完用本机模型和开发设置（不碰用户的云端设置）照这份作业要求回归一遍。
    - **没动的：** 代码没改；第 94 条（A 档）仍没提交推送；`OpenOffice.exe` 没换。

96. **分三批完成写论文体验 A–F、Logo 方案 A（琉璃折角）全端换标与 C 档 PPT 演示审美（2026-12-07～12，Antigravity 监督员 ＋ `codex-cli`）：**
    - **用户要求与分工：** 用户否决 V1 浏览器圆环风 Logo 后，监督员重绘 V2 三套纯办公架构方案（A 琉璃折角 `Fluent Sheet` / B 三层玻璃 `Glass Stack` / C 建筑折页 `Origami Folio`），用户定案选 **A**；随后指示“按照我之前的规则让 codex 进行修复，先做 2 和 3”（即第 95 条写论文 A–F＋Logo 方案 A 换标＋C 档 PPT 演示审美），审阅方案后答“可以”。全程由 Antigravity 监督验收，代码由 `codex-cli` 编写（第 1–2 批用 `gpt-6.2-astra` / `high`；第 3 批途中旧通道 403 且账号切换不兼容，监督员按规暂停汇报未代工，12-12 用户切用中转站并指定 `gpt-6.3-astra` / `high` 后续跑完成）。均在第 94 条 A 档工作区基础上增量完成。
    - **第一批（第 95 条写论文与长文体验 A–F 全套修复）：**
      - **A 格式能力**：`app/assistant/assistant_commands.{h,cpp}` 与 `app/engine/onlyoffice_engine_adapter_native.cpp` 给 `format.paragraphs` / `format.selection` 新增 `font`、`firstLineIndentChars`、`lineHeight`、`spaceBefore`、`spaceAfter`（全部走写入修改记录的 Builder API，保存 DOCX/导出 PDF 不丢失且一步撤销）；`assistant_tasks.cpp` 的 `documentClauseFormats` 确定性识别宋体/黑体/仿宋/楷体/雅黑/等线、复合写法（如“宋体小四”）、首行缩进字符、倍数行距、段前段后及全文/正文范围。
      - **B 选区路由与提示**：有选区时，若用户提的是格式要求不再落入 `ReworkSelection`；支持项直达格式修改计划，未支持项（分栏、页边距等）直接给出顶部菜单指引不调模型；改写无变化失败提示区分云端与本机，删除对云端模型误导的“小模型有时会照抄原文”。
      - **C/D 起草识别与落实**：扩展 `classifyRequest` 识别作业/论文长写作要求；解析目标字数区间与正文格式要求，低于目标下限 90% 时自动补写一次、仍偏短在预览卡给“再扩写”按钮；要求包含班级/姓名/学号等未提供字段时强制 `【】` 留空；显式点名的正文格式（宋体小四、首行缩进 2 字符）覆写风格包默认。
      - **E/F 进度、历史与实测**：`engine_client`、`local_assistant`、`assistant_ball`、`main_window` 补齐起草与流式工具插入的实时字数进度，修复写作任务未写入 `modelHistory` 及被空历史覆盖的问题，并在对话中保留完整正文。`batch1-paper-5` 编译 0 警告、CTest 145 项全绿（`OpenOffice.batch1-paper.exe`）；用原日志“三选一”作业要求在本机 1.7B 真实编辑器中跑通起草→预览→插入→保存→导出 PDF：1 页、正文 665 字、SimSun 12pt + `firstLine="480"` + `【】` 留空；选区“帮我首行缩进2字符”1 秒直达格式计划、1 步撤销与基线一致（证据 `build/assistant-live/batch1-paper/final/`）。
    - **第二批（Logo 方案 A · 琉璃折角 `Fluent Sheet` 全端换标）：**
      - 新增 `app/resources/`（`openoffice.ico`、32/64/128/256 四档透明 PNG、`openoffice.rc`）与 `app/ui/brand_icon.{h,cpp}`，保留 `assistant_art.cpp` 三瓣 AI 玻璃球不动。
      - 接入 `CMakeLists.txt`（Qt `/brand` 资源包＋Win32 EXE 图标）、`app/main.cpp`、`app/ui/main_window.cpp`（统一应用、主窗口与 `20×20` 顶栏图标）与 `installer/OpenOffice.iss`（`SetupIconFile=..\app\resources\openoffice.ico`）。
      - `batch2-logo-1` 编译 0 警告、CTest 146 项全绿（`OpenOffice.batch2-logo.exe`）；校验 EXE 内嵌 16–256px 全部 7 档图层与定案 ICO 逐字节一致，浅深色真机首页与顶栏放大图复检锐利无白边（证据 `build/assistant-live/batch2-logo/`）。
    - **第三批（C 档 — PPT 演示审美与 6 类大厂版式体系）：**
      - `app/assistant/document_style.{h,cpp}` 新增 `SlideVisualStyle` / `slideStyleFor`，覆盖全部 14 套风格包并强制投影字号下限（封面 40pt、页标 26pt、正文 18pt、大数字 38–40pt、脚注 13pt）。
      - `assistant_commands.{h,cpp}` 与 `onlyoffice_engine_adapter_native.cpp` 升级 `slide.add`（保持旧参数完全向后兼容），支持 `cover`、`section`、`bullets`、`compare`、`metrics`、`ending` 6 类版式及 `style`、`eyebrow`、`footer`、`leftTitle`/`leftPoints`、`rightTitle`/`rightPoints`、`cards`、`note`；使用空白版式与按画布比例坐标排布，并给语义元素命名使 `slides.read` 保存重开后可逐字段读回，`edit.undo` 一步移除新增页。
      - `assistant_tasks.{h,cpp}`、`local_assistant.{h,cpp}`、`main_window.cpp`、`assistant_ball.{h,cpp}` 接入演示智能起草与顺序执行计划卡（确定性校验首尾闭环、防连续 3 页同版式、限制要点、过滤材料中未出现的指标值），同步更新单页加页提示词。
      - `batch3-ppt-6` 编译 **0 警告**、CTest **3/3 套件共 147 项全绿**（engine_contract 24、native_ui 63、assistant 60），开发产物 `build/full-source-run-dev/OpenOffice.batch3-ppt.exe`；真实 ONLYOFFICE 引擎导出稳重蓝 6 页（覆盖全部 6 版式）与学院酒红 3 页（字体与色板同步切换），保存重开读回与 1 步撤销全部通过，监督员逐页肉眼复检总览图通过（证据 `build/assistant-live/batch3-ppt/`）。
    - **留待确认与已知边界：** ① 演示形状仍继承约 1px 主题底边/微阴影（`SetShadow(null)` 未清主题 `effectRef`）；② 演示智能起草已通过模拟模型界面单测，尚未跑真实本地模型端到端实测；③ 第 94 条与第 96 条改动均停在工作区**未提交推送**、`build/full-source-run-dev/OpenOffice.exe` 未替换、未出新安装包，等用户验收拍板。

97. **阶段 1 A1 打包预检（2026-12-12，Codex）**。用户要求先 review 方案再写代码。在 `272d00c` 下检查帮助动态加载和开发脚本对构建清单的引用，用 dumpbin 检查 b12202 两份发行目录。Vulkan 运行时需要将 CPU 目录同时用作子进程 PATH 搜索项和工作目录。中文空格路径实跑 Qwen3-1.7B-Q8_0，Vulkan 29/29 层上卡，模拟无 Vulkan 的 CPU、单独 x64 与 SSE4.2 后端均通过健康检查并生成文本，记录在 `build/assistant-live/phase1-pack/`。未在无 AVX2 硬件实测。方案待 review，尚未构建与试装。

98. **阶段 1 A1 实施与验收（2026-12-12，Codex）**。用户批准第 97 条方案，要求直接编译、试装、验证双后端、更新两份文档，不提交。基线 `272d00c`，未修改 upstream 和三个受保护的运行目录。
    - **实现**。装配与打包统一排除根构建清单和两种帮助路径下的 de、es、fr、it、pt、ru、sr-Latn、tr，保留原有 en 和公共资源。源中无独立 zh 帮助。GUI 会话脚本优先核对宿主标记。b12202 共享布局 CPU 目录 23 文件，含 14 个 CPU 后端；Vulkan 目录 2 文件。探测和启动仅对子进程指定 PATH 和工作目录，GPU 启动失败自动重试 CPU，旧双目录和发行版布局均已实跑。宿主接受 `--disable-gpu`。新增共享布局单测。
    - **构建**。`scripts/build_full_source_host.cmd phase1-a1-1` 零警告，CTest 三套件 24、63、61 项均通过，0 跳过。使用 `python -I scripts/stage_host_candidate_runtime.py --target build/full-source-run-phase1-a1 --build-label phase1-a1-1 --ai-engine dependencies/llama.cpp-b12202` 装配，`python -I scripts/complete_runtime_extras.py build/full-source-run-phase1-a1` 新增 562 份主题相关文件、用英文原文补齐 442 个中文语言包缺失键，5 个编辑器复查均无缺键。单独调用 x2t 未传字体参数时首次转换失败，改用生成的 AllFonts.js 和字体目录后 DOCX、XLSX、PPTX 均转出可读 PDF，同时补齐表格缓存。候选目录由 r23 的 21,642 文件、1,821,029,456 字节降至 6,529 文件、1,401,590,569 字节，不计用户资料。
    - **打包**。`python -I scripts/build_installer.py --source build/full-source-run-phase1-a1 --test`。ISCC 与五个 CRT 文件签名有效，宿主和 AI 文件哈希通过。按 SHA-256 分组后逐字节比对，`build/installer-manifests/OpenOffice-Setup-0.1.0-dev-20261212-win64.iss` 中 6,540 个目标使用 5,956 份压缩源，减少 584 次重复，原始重复内容 79,901,463 字节。编译进程 67.33 秒，ISCC 内部 57.141 秒。新包 363,658,505 字节，SHA-256 `3410f0285af5d74cb91521159a7ff154f5d60c7b0aaa4b216ecfeadcfa884273`，未给安装包本身签名。r23 原包 664,223,422 字节。直接用 r23 运行无清单的 Inno 通配分支，实装 6,620 个载荷与 Python 过滤结果全部一致，旧 AI 结构保留。
    - **验收**。默认静默安装、`--retest dist/OpenOffice-Setup-0.1.0-dev-20261212-win64.exe --check-cn-space-path` 均通过。6,542 个安装文件含两份卸载文件，全部 6,540 个载荷哈希一致，链接数 0，Clean PATH 从本地加载 CRT，卸载目录及 HKCU 登记已清除。额外在中文空格目录打开真实 DOCX，软件渲染子进程带 `--use-angle=swiftshader-webgl` 和 `--disable-gpu-compositing`。Qwen3-1.7B-Q8_0 真实推理通过，Vulkan 29/29 层上卡，模拟无 ICD 的 CPU 未加载 Vulkan。强制终止正在加载的本次 Vulkan 子进程，LocalEngine 自动改用 CPU 完成校对。复制真实模型，用项目迁移脚本执行同盘迁移、复核模型哈希和卸载登记、从新位置卸载，旧新目录均消失。常规记录在 `evidence/installer/` 和 `evidence/host-candidate/`，额外记录在 `build/assistant-live/phase1-pack/`。未做实体老 CPU、故障驱动或 exFAT 跨机验证。

99. **阶段 2 A2 真懒加载与 Windows 实测（2026-12-12，Codex）**。用户和监理已经 review 批准，代码基于 `afbf1ea`。未改 upstream、r22、r23、wasm-candidate 和 phase1-a1，未提交、未发布。
    - **源码和生命周期**。核对实际构建输入 `build/full-source/DesktopEditors/desktop-sdk/ChromiumBasedEditors/lib/`。在 `src/cefapplication.cpp:624–664`，RunMessageLoop 才把运行标志置真，Windows 的 Close 在真时只退出循环。主程序现在只进入 Qt 的 exec，插件没有嵌套运行 RunMessageLoop。`src/applicationmanager.cpp:1292` 在最后一个视图销毁时要求退出，默认 `qt_wrapper/src/qexternalmessageloop.cpp` 会退出整个 Qt 程序。插件只接管 Exit，保留 Qt 定时器与队列，等待 DESTROYWINDOW 再释放容器。真正关窗后先 CloseApplication 再释放 application 和 manager。首页看不到原生四个 DLL 和 helper，PrintSupport 只有宿主打印界面的延迟导入。
    - **字体和资源**。`applicationmanager.cpp:321–360` 的异步分支不轮询阻塞，`cefview.cpp:5353` 对 AllFonts.js 的等待受编译条件限制。插件 CheckFonts(true) 后按请求号用 Qt 定时器等 IsInitFonts 再调用打开或新建，实测首份扫描约 905 ms。总物理内存或 Job 上限不超过 8 GiB 时不预热 AI，Qt 图像缓存上限 4 MiB，使用上游支持的 disable-gpu-canvas2d。Windows CEF 还直接读 GetCommandLineW。软件模式实见 swiftshader-webgl、vk_swiftshader.dll 和 disable-gpu-compositing，没有黑屏。
    - **IPC**。规范化安装目录和用户 SID 做 SHA-256，QLocalServer 限当前用户，QLockFile 选主，转发用绝对路径并等接收确认。自动化参数独立。测得二次启动 43.00 ms，带文件转发 38.26 ms，主窗恢复前台，2,639.20 ms 加载完指定文档。中文路径安装副本与主目录同时运行，另一次转发 36.51 ms，主目录未加载编辑器。不能把转发时间当作文档就绪时间。
    - **构建与装配**。`scripts/build_full_source_host.cmd phase2-a2-5` 干净构建 71 步，0 编译警告，CTest 3/3，24+67+61=152，0 跳过。首轮资源与首页兼容问题、转发窗口标题、Windows 宏冲突均已修正。CMake 提示缺少可选 WrapVulkanHeaders。`python -I scripts/stage_host_candidate_runtime.py --target build/full-source-run-phase2-a2 --build-label phase2-a2-5 --ai-engine dependencies/llama.cpp-b12202` 后执行 `python -I scripts/complete_runtime_extras.py build/full-source-run-phase2-a2`。562 个主题资源，442 个缺键以英文补齐，五套语言包零缺键。实际打开表格生成 sdk-all.cache，候选目录不计用户资料共 6,540 文件、1,404,276,639 字节。A1 的 98 个 DLL 全部逐一 SHA-256 相同，包括全部 14 个 CPU 后端。根目录和 converter 各有五个 app-local CRT。
    - **启动测量**。同一台 Windows 11 26300，DWM 首帧从创建进程前计到窗口首次绘制及 DwmFlush。旧基准冷 1,302–1,338 ms、热 456 ms。用 A1 副本同口径复跑两组为 4,621.07/480.32 和 1,578.35/503.45 ms。A2 后台窗口三组为 10,504.04/404.32、416.23/408.12、384.72/409.18 ms，第一组进程创建本身占 10,089.93 ms，原因未查明。冷指新 profile，未清 OS 文件缓存。可见窗口 416.71/423.04 ms，工作集 108.43/108.78 MiB、Private 45.24/45.09 MiB。工作集未达 45–60 MiB 目标。首页一个进程、PDH 无该 PID 的专用 GPU 分配，文件检查 111–283 μs。
    - **真实编辑与退出**。首页直接退出 34.26 ms。空白 DOCX 新建 2,122.40 ms，写入撤销重做、另存、关窗 184.07 ms。首次打开 paper.docx 2,367.75 ms，读回 781 字，与 A1 可见窗口截图逐像素一致。写入撤销重做、保存和压缩包 XML 复核通过。回首页 750 ms 采样已无 renderer，2.9 秒进程树 WS 784.84→314.91 MiB、Private 732.48→307.45 MiB，保留 GPU 和两个 utility。重开 XLSX 1,777.38 ms，H1 写入读回保存，再直接换回 DOCX 复核，关窗 219.44 ms。命令行直开至就绪 2,863.91 ms，读写保存后关窗 200.14 ms。四条路径退出码全为 0，Job 内残留均为 0。仅 System32、软件渲染、中文空格文件及目录、2 个逻辑核加 3 GiB Job 均完成真文档读回。模拟限制不能代替跨设备测试。
    - **安装**。`python -I scripts/build_installer.py --source build/full-source-run-phase2-a2 --same-day 2 --test`。编译 63.69 秒，364,255,565 字节，SHA-256 `ce81e5a0432aa74d42ce9182434c47d2db7a16de3b4f2dc60708147227684b3e`。插件与安装包均为未签名本机构建，插件按构建哈希校验，编译器和 CRT 签名有效。载荷 6,541、独立压缩源 5,957，减少重复 584 个、79,901,463 字节。默认试装 6,543 文件，载荷全部哈希一致，0 链接。另用中文空格安装路径完成并行及文档实测。两次卸载目录和 HKCU 卸载项均已清除。
    - **证据**。`build/assistant-live/phase2-lazy/` 内的 `matrix.py`、`installed.py`、`audit.py`、`summary.py` 和 `summary.json`。看 `final/`、`installed/`、`visible/`、各 `*-background/`、`baseline-render2/layout/` 下的 report.json、截图和事件日志。早期 probe 目录用于定位问题，未计入终版结论。

## 附录 A：requirements.md 完整原文

以下代码块内容按原始字节嵌入，不加行号，不修改标点、编码或换行。

- 原文字节：14275
- 行数：212
- SHA256：`1e7d43e339deb30766561fb315e87585ea3bb06c32cb11678f84059d379c19ff`

<!-- BEGIN REQUIREMENTS ORIGINAL BYTES -->
````markdown
# AI 办公软件项目：需求总结

整理自与 Claude 的对话 · 2026 年 11 月 1 日

> **阅读说明**
> - 标注【要求】的是用户明确提出的要求和决定。
> - 标注【建议】的是 Claude 在对话中提出、尚未经用户确认、需要实测验证的内容。
> - 给 Claude Code 的用户：当前阶段只做 `TASK.md` 里的可行性实验。本文是背景资料，第二阶段（AI）的内容不要在本阶段实现。

---

## 一、项目定位与目标

- 【要求】做一个模仿 Microsoft Office 的办公软件。**第一版是不含 AI 的完整 Office 程序，“完整”的标准是接近微软 Office。** 之后再加入 AI 助手，并设置 MCP 来提升办公效率。
- 【要求】目标：
  - 打破办公软件的订阅和会员模式；
  - 所有功能免费（包括 Word、图片、PDF 转换等原本收费的功能）；
  - 文件兼容性高；
  - AI 在本地部署（第二阶段）。
- 【要求】项目完全开源。
- 【要求】对市面现状的判断：很多 Agent 做出的 Word、表格、PPT 都是同一个模板，不接入办公软件很难做得美观；希望发挥 AI 自身的审美（第二阶段）。
- 背景参考：对话开头研究了 GitHub 高星项目的爆火特征，用于参考产品和传播思路，不是需求。

## 二、产品与界面要求

- 【要求】目标平台：Windows。采用桌面版，不做网页版。
- 【要求】非常喜欢微软 Office 的操作手感，希望保留。这份手感包括四类：
  1. 打字时的光标和文字响应；
  2. 快捷键、鼠标选择、拖拽等操作习惯；
  3. 功能区和菜单的布局；
  4. 撤销、格式刷、自动填充等细节。
- 【要求】界面追求下面 10 条视觉打磨规范所描述的效果。**这 10 条只是参考，效果相同即可，实现方式不限。**
  1. 用 1% 到 3% 的明度阶梯区分层级，做无边框分层，不使用纯黑；
  2. 输入框聚焦时使用双层环形阴影，不用 outline；
  3. 深色模式下字重降低 40；
  4. 流式文字采用模糊渐入，每字 90ms，错开 30ms；
  5. 图标垂直对齐 -0.125em；
  6. 数字使用等宽（tabular-nums）；
  7. 折叠动画使用 grid 的 0fr 到 1fr；
  8. 使用 text-wrap: pretty；
  9. 弹簧动效：拖拽 1200/80（过阻尼），点赞和勾选 380/18（欠阻尼）；
  10. 复制成功的勾选图标 2.5 秒后自动淡出。
- 【建议，用户交给 Claude 决定】视觉方向：**手感遵循经典 Office，外观采用现代无边框风格。** 功能区、菜单、快捷键、编辑行为保持 Office 习惯；颜色、层次、动效和字体渲染按上面的规范处理。用户可随时推翻。
- “接近微软 Office”以可核对的差距清单来衡量（见 7.1）。

## 三、开发条件

- 【要求】主要用 vibecoding 开发，用户不能手动修改代码，依赖 AI 写代码。
- 【要求】使用 Claude Code 来编写项目代码。
- 用户之前用过 ONLYOFFICE。

## 四、技术路线与决定

- 【要求】**不基于微软 Office 做插件**，而是接入自己的编辑器；AI 层（审美和设计引擎、MCP）在第二阶段插在自己的编辑器上。
- 【要求】**底座必须开源，并在保证文件兼容性的前提下修改**，所有功能免费。
- 【要求】**底座已定：ONLYOFFICE，并保留其标识和署名**（用户已接受）。
  - 原因：ONLYOFFICE 在 AGPL 之外附加了“保留原标识、不授予商标权”的条款，并已因此与 Euro-Office 分叉发生法律争议。保留标识是规避风险的做法。
  - 以后是否改名或去标识，待争议明朗后再议。
  - 保留标识的具体位置和方式（比如关于页面、启动页），需要核对其许可证原文。
  - 本文不构成法律意见。
- 备选（仅在可行性实验失败时启用）：
  - Univer：核心为 Apache-2.0；但导入导出等在其 README 中列为 Pro 付费，幻灯片仍在开发。
  - LibreOffice：C++ 代码库巨大，修改难度高。
- 【建议】修改原则：由外到内。先改界面和外围（品牌、视觉、插件），最后才碰文档解析和渲染的核心；建立 docx、xlsx、pptx 的往返回归测试集，每次改动都要通过。

### 4.1 第一版不含 AI，但架构要预留的接口

【要求】预留 AI 的接口，为 AI 做准备。【建议】具体清单如下，后补成本很高，所以第一版就要做进架构：

1. 所有编辑操作走统一的命令通道，记录来源（人工或 AI）、修改前后的值，并支持撤销。
2. 元素有稳定的 ID 和语义角色（标题、正文、强调、图表等）。
3. 样式引用主题令牌，不写死数值。
4. 能读取排版度量（溢出、重叠、行数），能无界面渲染成 PDF 或图片。
5. 本地事件日志，只存样式值，不存文字内容。
6. 这些能力底座能否提供，要放进可行性实验里验证。

## 五、AI 设计要求（第二阶段）

以下为第二阶段（第一版完成之后）的要求。

### 5.1 AI 的工作方式

- 【要求】不是让 AI 直接生成文件，而是通过**专用的 MCP**，让 AI 输出特定指令来修改文档。
- 【建议】指令分层：原子操作、关系约束、设计意图、参数化生成；一次提交一批指令，带事务和撤销。
- 【建议，待决定】MCP 的定位：对外供其他 AI 驱动编辑器；内置助手是否直接走同一套命令层，待定。

### 5.2 对小模型的要求

- 【要求】尽可能降低对模型能力的要求，让本地小模型也能有很强的能力。
- 【要求】降低本地模型的部署成本和资源占用。

### 5.3 风格与审美

- 【要求】不希望所有文件都套同一个模板。
- 【要求】希望先了解用户常用的风格，再按文档主题偏向这种风格来制作，包括用户平时喜欢的颜色、喜欢的图表和形状。
- 【要求】想法：为小模型预先规定常用的格式、颜色、形状、图表等，并附上权重，让不常见的选项也能在需要时被选中。

### 5.4 记忆与多智能体

- 【要求】加入记忆功能。
- 【要求】多个智能体协同，分工合作。

### 5.5 后台静默学习

- 【要求】用户让 AI 助手修改之后，在后台静默分析：用户对同一处的修改次数、用户手动修改的位置；如果某处长时间未被修改，就记住用户修改后的风格。

## 六、学习信号表（【建议】，待用户确认）

这是对 5.5 的细化。原则：采集可以静默，但学到的内容必须在“我的风格档案”中可见、可编辑、可删除、可暂停；全部在本地用代码统计，不占用模型资源。

### 6.1 信号强弱与方向

| 用户行为 | 方向 | 强度 | 记录内容 | 排除条件和注意事项 |
|---|---|---|---|---|
| 用户从零新建元素并设置样式 | 正向 | 强 | 元素角色、属性、值、场景 | 排除从外部粘贴来的格式 |
| 手动修改 AI 输出的风格属性（颜色、字体、形状、图表类型），并且稳定 | 对用户终值为正，对 AI 原值为负 | 强 | AI 原值到用户终值 | 稳定的判定见 6.2 |
| 撤销 AI 的修改 | 负向 | 很强 | AI 的值 | 如果 AI 的输出违反规则（溢出、对比度不足），记为 AI 错误，不计入偏好 |
| 同一处反复修改多次 | 对 AI 的选择为负 | 中 | 修改次数、最终状态 | 中间状态忽略，终态稳定之前不写入偏好 |
| 保留 AI 输出未改动 | 正向 | 弱 | 该元素的风格 | 没改不等于喜欢，需要和导出、重复出现结合 |
| 文档被导出、分享或打印 | 确认 | 强 | 该文档当时的整体风格 | 作为“已接受”的确认信号 |
| 使用“应用到全部” | 正向 | 强 | 属性、范围 | 表示用户希望统一 |
| 手动切换整套风格 | 正向 | 强 | 所选风格、场景 | 无 |
| 修改文字或数据内容 | 无 | 不计 | 不记录 | 属于内容，不是风格 |
| 为塞下内容而缩字号、改间距 | 无 | 不计 | 不记录 | 属于一次性适配 |
| 修正 AI 的排版错误 | 记为 AI 错误 | 不计入偏好 | 错误类型 | 只用来改进规则检查 |
| 用户在档案中编辑、锁定、删除条目 | 直接生效 | 最高 | 用户设置 | 优先于一切自动学习 |

### 6.2 “稳定”的判定

不用单纯的时间长短，改用事件判定，满足任一条即可：

- 修改后又经过多次保存，或跨越多个会话，该处仍未再被改动；
- 文档被导出、分享或打印。

具体阈值（几次保存、几个会话）没有现成答案，需要用评测集或真实使用数据来调。

### 6.3 升级为长期偏好的规则

1. 先写入临时记录；同一模式在至少 3 处、至少 2 份文档或会话中重复出现，才升级为长期偏好（阈值待调）。
2. 按角色聚合，比如标题、正文、强调、图表，而不是按页面位置。
3. 偏好按主题场景条件化，例如财务汇报、活动方案；某场景样本少时，向全局偏好靠拢。
4. 加入时间衰减，偏好会随时间变化。
5. 偏好是软约束，可读性和排版质量规则是硬约束，偏好不能覆盖硬约束。
6. 品牌或团队规范的优先级高于个人偏好，档案支持按项目或品牌切换。

### 6.4 观察记录的数据结构

每条记录包含：元素角色、被修改的属性、AI 原值、用户值、动作（修改、撤销、保留）、所属场景、会话编号、是否已稳定。

### 6.5 冷启动与数据最小化

- 冷启动：从用户已有的 docx、xlsx、pptx 中用代码提取颜色、字体、图表类型、形状和间距习惯；没有历史文档时，让用户从几组样例里挑选。
- 数据最小化：观察记录只存样式值，不存文字内容；全部本地存储，可查看、编辑、删除、暂停。

## 七、已讨论的建议与风险（【建议】，待验证）

### 7.1 范围与衡量

- “接近微软 Office”仍然是开放的标准，需要做成可核对的差距清单（常用功能、快捷键、交互细节）并排优先级，否则永远做不完。
- 验收标准：用户选择暂缓；可行性实验的清单可以先当作最低门槛。

### 7.2 打分与候选

- 打分思路：得分 = 通用先验 + 用户在该主题下的偏好 + 场景匹配 + 少量探索（加权求和并设下限；连乘会让任何一项为 0 的候选永远选不中，冷门选项就没有机会）。
- 候选太多时分两步：先由代码或向量检索筛出 5 到 8 个，再由模型挑选。
- 权重挂在“整套搭配”上，避免孤立挑选导致搭配出问题；颜色用色彩算法生成并保证对比度，不枚举；图表类型主要由数据形态用规则决定。
- 目录用 JSON 等数据文件管理，加格式校验，可做成“风格包”开放给社区。

### 7.3 AI 与小模型分工

- 模型只做“小而明确的决策”：判断主题场景、在候选中选择；提取、统计、打分、补色、检查由代码完成。
- 用受约束解码保证输出格式合法，并用规则校验兜底。
- 视觉评审模型较重，建议做成可选的高配模式，默认用规则检查。
- 一次提交一批指令，带事务和撤销。

### 7.4 多智能体

- 对本地小模型，多智能体有额外开销，建议先做“单智能体加固定流水线”的基线，用评测集验证后再拆分。
- 角色可以是同一个模型配不同的系统提示和工具，分时复用，协调由代码编排而不是智能体自由对话。
- 真正需要模型的角色大致是：规划、内容、设计选择；执行、检查、记忆读写交给代码。

### 7.5 记忆

- 存结构化数据，不存聊天记录；由代码写入和召回；全部本地存储；用户可查看、编辑、删除、关闭。
- 稳定层（品牌色、常用字体、明确禁忌）可固化，可变层（版式、图形风格）保留探索空间。

### 7.6 主要风险

- 范围：见 7.1。
- 底座：ONLYOFFICE 已选定，需保留其标识；其构建说明被 Euro-Office 团队评价为过时甚至失效，Windows 下从源码构建桌面版可能很复杂，需实测；社区版和付费版的功能差别需核对，以确认“全部免费”可行。
- 兼容性和修改深度冲突：改得越深越难保证兼容，必须靠回归测试集守住。
- 本地小模型在原创深度内容和长文写作上仍然偏弱，系统设计无法完全补偿。
- 只能观察用户在自己编辑器内的行为；底座是否能提供带来源标记的变更事件需要验证。
- vibecoding 下复杂度累积很快，每一步都需要可运行、可演示、有测试。

## 八、建议的推进顺序

1. **可行性实验**（时间盒 1 到 2 周，见 `TASK.md`）：在 Windows 上从源码构建并运行底座的桌面版；确认需要的功能都在开源版里；核对许可证的附加条款；docx、xlsx、pptx 打开与保存的保真度；能否拿到元素 ID、位置、尺寸；能否无界面渲染；能否从外部用命令修改指定元素；能否区分人工和 AI 修改并拿到前后值。
2. 建立兼容性回归测试集（docx、xlsx、pptx 样本）。
3. 打通 Windows 桌面打包。
4. 由外到内定制：品牌和视觉规范，其次交互手感，最后才动核心。
5. 把 4.1 的接口预留做进架构。
6. 对照微软 Office 做差距清单，按优先级补齐功能和手感，通过回归测试，作为第一版发布。
7. 第二阶段（AI）：指令接口和 MCP，评测集，风格目录和权重，风格档案和后台学习，渲染评审闭环，最后才考虑多角色拆分。

## 九、待用户决定的问题

- 第一版“接近微软 Office”的具体衡量：建议做差距清单，由用户确认优先级。
- 第二阶段的学习信号阈值和排除规则是否采纳。
- MCP 的定位：只对外，还是内置助手也走同一套命令层。
- 视觉方向：已按“经典 Office 手感加现代无边框外观”决定，可随时推翻。
- 保留 ONLYOFFICE 标识的具体位置和方式，需要核对其许可证原文。
````
<!-- END REQUIREMENTS ORIGINAL BYTES -->
