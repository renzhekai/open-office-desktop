#include "local_assistant.h"
#include "hardware_limits.h"

#include "markdown_html.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>

#include <algorithm>

namespace openoffice {
namespace {

constexpr int kMaxToolRounds = 4;
constexpr int kDashboardToolRounds = 32;

bool dashboardRequest(const QString& request, const QString& kind)
{
    static const QRegularExpression dashboard("追踪表|跟踪表|多表|跨表|三表|多工作表|看板|仪表盘");
    static const QRegularExpression build("做|建|制作|生成|创建|设计|联动|汇总");
    return kind == "spreadsheet" && !isQuestion(request) && dashboard.match(request).hasMatch() && build.match(request).hasMatch();
}
constexpr int kHistoryLimit = 16;

QString latestUserRequest(const QJsonArray& history)
{
    for (qsizetype i = history.size(); i > 0; ) {
        const auto message = history.at(--i).toObject();
        if (message["role"] == "user") return message["content"].toString();
    }
    return {};
}

bool readOnlyQuestion(QString request, const QString& kind)
{
    static const QRegularExpression writeIntent(QStringLiteral("改|修改|写|加|添|插|删|清|替换|美化|排版|排序|筛选|合计|汇总|求和|公式|图表|新建|创建|生成|起草|做一份|画个|设置|调成|调整|冻结|标红|标绿|高亮|撤销|重做|重命名|去重|套用|换|把|将|帮我做|帮我改|请把"));
    if (kind.isEmpty() || kind == "text") {
        static const QRegularExpression explain("只(?:需|要)?(?:回答|解释|分析)|不要(?:修改|写入|插入)|^(?:请问|请告诉我)?(?:如何|怎么|怎样)");
        if (explain.match(request).hasMatch()) return true;
        // “这张图表说明什么”中的名词不构成写入授权。
        request.remove("图表");
    }
    return isQuestion(request) && !writeIntent.match(request).hasMatch();
}

QString gigabytes(qint64 bytes)
{
    return QString::number(bytes / double(1LL << 30), 'f', 1) + QStringLiteral(" GB");
}

// The Ollama model the person chose; it lives with the person's account.
QString savedModel()
{
    return aiSettings().value(QStringLiteral("ai/model")).toString();
}

void saveModel(const QString& name)
{
    aiSettings().setValue(QStringLiteral("ai/model"), name);
}

QString systemPrompt(const QString& context, bool cloud, const QString& kind)
{
    const QString intro = QStringLiteral("你通过云端服务运行，用户已同意把提问和文档内容发给这个服务。") + cloudEditorInstructions();
    if (kind == QStringLiteral("spreadsheet") || kind == QStringLiteral("presentation")) {
        const bool sheet = kind == QStringLiteral("spreadsheet");
        QString prompt = QStringLiteral("你是 Open Office 里的办公助手，现在打开的是%1。").arg(sheet ? QStringLiteral("表格") : QStringLiteral("演示文稿"))
            + (cloud ? intro : QStringLiteral("你运行在用户自己的电脑上，不联网。")) + QStringLiteral(
            "用简体中文回答，简洁、友好。下面附有%1的内容，回答时以它为准，不要编造。\n"
            "只是回答问题时直接回答，不要调用工具。用户要你修改时才调用工具，不要假装已经改了：\n").arg(sheet ? QStringLiteral("工作表") : QStringLiteral("各页幻灯片"));
        prompt += sheet ? QStringLiteral(
            "- 先看附带的工作表内容（不够时用 sheet_read 读），单元格地址用 A1 这种写法；\n"
            "- 写内容或公式：cells_set，start 是起始格，rows 是一行一个数组；公式以 = 开头，引用别的格，例如 \"=B2*C2\"、\"=SUM(D2:D9)\"，不要自己算出数字填进去；\n"
            "  单列必须从表头第 1 行开始，rows 每行只能有一个元素。例如 B、C 两列第 2 到 4 行有数值时，"
            "在 D 列写乘积：start 是 D1，rows 是 [[\"乘积\"],[\"=B2*C2\"],[\"=B3*C3\"],[\"=B4*C4\"]]。不要把表头和公式横向错放成两列。"
            "公式里的列字母必须严格对照当前工作表实际表头（如单价在 B 列、数量在 C 列就写 =B2*C2），切勿照抄示例列号。\n"
            "- 设格式（加粗、字体、底色、文字颜色、对齐、数字格式、边框、行高）：cells_format，range 写成 A1:D1；"
            "合并单元格：cells_format 的 merge 用 true；只要横线不要竖线：borders 用 false，再给 borderTop、borderBottom、borderInsideH；\n"
            "- 追踪表或多表看板按「总览仪表盘 + 明细台账」分表。先用 sheet_add 建好各表，每次操作指定 sheet。先写明细，再写总览跨表公式，最后配原生图表。没有数据留空，不能编造。\n"
            "- 明细用 cells_filter 只给 range（包含表头，不含合计）启用筛选，sheet_freeze 的 rows 冻结到表头、cols 冻结左列，默认均为 0。"
            "用 cells_validate 给状态等输入列设置下拉，range 仅含数据行，list 是可选文本数组。不要覆盖公式列。\n"
            "- 跨表防归零：SUMIF、COUNTIFS、SUMPRODUCT 优先直接引用明细的原始数值或文本列。例如库存列是 J 时用 =COUNTIF(明细!J4:J15,\"<=10\")，年化用本表 =J11*12。"
            "禁止用 COUNTIF/SUMIF 再统计跨表二级 =IF(...) 生成的文本列，ONLYOFFICE 单遍计算可能因未缓存而归零。按实际列号和范围写公式。\n"
            "- cells_format 用 gridlines=false、borders=false、borderInsideH=thin，财务合计用 borderBottom=double。金额和大数 KPI 用 cells_fit 留足列宽，避免 ######。"
            "图表在排好表格后插入，chart_add 可用 style 指定风格包、placement 指定 below 或 right，避免遮挡和重叠。sheet_printFit 用 landscape=true、pagesWide=1。\n"
            "- 排序：cells_sort，by 写表头上的名字（例如 \"销售额\"）或列字母，从大到小时 order 用 desc；\n"
            "- 只看某些行：cells_filter，column 写表头上的名字或列字母，values 是要看的值，或 condition 写成 >1000 这样；取消筛选：cells_clearFilter；\n"
            "  排序、筛选、删除重复时不用给 range，程序会用整张表；\n"
            "- 插图表：chart_add，range 包括表头和类别那一列，例如 A1:C9，不相邻的列用逗号分开，例如 A1:A9,C1:C9；"
            "type 用 column（柱形）、bar（条形）、line（折线）、pie（饼图）；title 写图表标题；\n"
            "- 删除重复的行：cells_removeDuplicates；新建工作表：sheet_add；工作表改名：sheet_rename；改别的工作表时给 sheet（工作表名称）；\n"
            "- 文字被挡住、列太窄：cells_fit 调整列宽；加边框：cells_format 的 borders 用 true；打印时缩到一页宽：sheet_printFit；\n"
            "- 撤销刚才的修改：edit_undo。\n")
            : QStringLiteral(
            "- 先看附带的幻灯片内容（不够时用 slides_read 读）；\n"
            "- 加一页用 slide_add，给 title、layout 和 style（用户指定的风格包 ID，可选 keynote-swiss、linear-stripe、exec-consulting、oriental-paper，兼容 fluent-light、mckinsey-exec、dark-keynote）。"
            "封面 cover、章节 section、正文和结尾 ending 均可写 subtitle。bullets 用 points，最多5条，每条44字以内，使用四字导语：一句精炼阐述。"
            "bento 2×2 胶囊网格用2至4张 cards（title 最多16字、tag 最多8字、detail 最多48字）。"
            "diagram 机理流程框图用 points 和3至4个 steps，summary 用三条 points 作序号结论收尾。相邻页不重复版式。\n"
            "- 两栏对比用 layout=compare，leftTitle、rightTitle 为栏标题，leftPoints、rightPoints 各最多4条。\n"
            "- agenda 用 points 列目录，timeline 用 steps 阶段数组（label、title、detail），table 用 headers 和二维 rows，"
            "chart 用 chartType、categories、series（name、values）。没有真实数值改用 bullets，缺项留空。\n"
            "- 核心数据用 layout=metrics，cards 为最多4个有真实数值的对象，每个含 value、label、detail 字符串。"
            "可用 eyebrow、footer、note 标注。只用用户提供的事实与指标，缺失留空，禁止编造财务或个人数据。\n"
            "- 改某一页的标题或正文：slide_setText，slide 是第几页，part 是 title、subtitle 或 body；\n"
            "- 撤销刚才的修改：edit_undo。\n");
        prompt += QStringLiteral("工具执行后，用一句话告诉用户结果。");
        if (!context.isEmpty()) prompt += QStringLiteral("\n\n") + context;
        return prompt;
    }
    QString prompt = QStringLiteral("你是 Open Office 文字处理软件里的办公助手。") + (cloud
        ? intro
        : QStringLiteral("你运行在用户自己的电脑上，不联网。")) + QStringLiteral(
        "用简体中文回答，简洁、友好，面向不熟悉电脑的人；可以用 Markdown 列表和表格。\n"
        "审阅和评价必须逐项引用具体段落号或原文短句，说明问题和可直接采用的改法。禁止只说整体不错、丰富论据、增强逻辑性。\n"
        "下面附有当前文档的内容和用户选中的文字。回答关于文档的问题时以它为准，不要编造文档里没有的内容。\n"
        "只是回答问题时直接回答，不要调用工具。用户要你修改文档时才调用工具，不要假装已经改了：\n"
        "- 往文档里写新内容：text_insert，format 用 markdown，position 用 after；用户说放在文末、最后时 position 用 end；只写正文，不要加解释；\n"
        "- 报告、方案、白皮书用 # 标题和简短导语，重点用 > **小标题** 和连续引用行，比较用 Markdown 三线表。公文和用户指定格式优先。\n"
        "- 确需作图且用户给齐真实数值时，调用 document_addChart 插入可编辑图表。给出 type、title、categories 和 series（name、values），文末用 position=end。不得编造或补零，个人信息缺项写【】。\n"
        "- 修改用户选中的文字：selection_replace，text 是改好的文字，expected 填原来选中的文字；\n"
        "- 把文档里某个词或句子改掉：document_replaceText；\n"
        "- 改几个字的格式（加粗、颜色、字号、突出显示）：format_text，find 填要改的那几个字；\n"
        "- 改整段的格式或改成标题：先用 document_outline 看段落编号（P1、P2…），再用 format_paragraphs；选区用 format_selection。两者支持 font、fontSize（磅）、firstLineIndentChars（字符）、lineHeight（倍数）、spaceBefore/spaceAfter（磅）；\n"
        "- 分栏、纸张、方向、页边距和水印用 page_setup。页眉页脚用 document_headerFooter，自动页码用 pageNumbers，不要写死数字。\n"
        "- 分页、分栏或分节符用 document_insertBreak，自动目录用 document_insertToc，分割线用 document_insertRule。\n"
        "- 用 document_outline 确认段落或表格编号。段落底纹、边框、左右及悬挂缩进、字间距、项目符号和编号用 format_paragraphs。"
        "三线表、斑马纹和列宽用 table_style。未说明的参数不要猜，缺少必要信息时先询问。\n"
        "- 改表格：先用 document_outline 找表格编号，table_read 看每个单元格，再用 table_setCell 改一格的文字、"
        "format_cells 改格式，一处一处改，不要整张表重写；\n"
        "- 撤销刚才的修改：edit_undo。\n"
        "工具执行后，用一句话告诉用户结果。");
    if (!context.isEmpty()) prompt += QStringLiteral("\n\n") + context;
    return prompt;
}

} // namespace

LocalAssistant::LocalAssistant(QObject* parent)
    : QObject(parent), m_memory(totalPhysicalMemory()), m_video(totalVideoMemory())
{
    m_client = new OllamaClient(this);
    m_engineClient = new EngineClient(this);
    m_cloudClient = new EngineClient(this);
    m_engine = new LocalEngine(this);
    m_downloader = new ModelDownloader(this);

    // Ollama (optional): detection, its models for the list, and its own downloads.
    connect(m_client, &OllamaClient::probed, this, [this](bool running, const QString&) {
        m_ollamaRunning = running;
        if (running) {
            m_client->listModels();
            return;
        }
        m_ollamaModels.clear();
        emit modelsChanged();
        if (m_backend != AiBackend::Ollama) return;
        setState(ollamaAppPath().isEmpty() ? LocalAiState::NotInstalled : LocalAiState::NotRunning);
    });
    connect(m_client, &OllamaClient::modelsListed, this, [this](const QList<LocalModel>& models, const QString& error) {
        m_ollamaModels = error.isEmpty() ? models : QList<LocalModel>();
        if (m_backend != AiBackend::Ollama) {
            emit modelsChanged();
            return;
        }
        if (!error.isEmpty()) {
            setState(LocalAiState::NotRunning);
            return;
        }
        m_models = models;
        const auto installed = [&models](const QString& name) {
            return !name.isEmpty() && std::any_of(models.begin(), models.end(),
                                                  [&name](const LocalModel& model) { return model.name == name; });
        };
        if (installed(m_selectAfterRefresh)) {
            saveModel(m_selectAfterRefresh);
            setActiveModelKey(QStringLiteral("ollama:") + m_selectAfterRefresh);
        }
        m_selectAfterRefresh.clear();
        const QString key = activeModelKey();
        const QString saved = key.startsWith(QStringLiteral("ollama:")) ? key.mid(7) : savedModel();
        m_model = installed(saved) ? saved : pickInstalledModel(models, m_memory, m_video);
        setState(m_model.isEmpty() ? LocalAiState::NoModel : LocalAiState::Ready);
        emit modelsChanged();
    });
    connect(m_client, &OllamaClient::pullProgress, this, [this](const QString& status, qint64 completed, qint64 total) {
        const ModelRecommendation model = recommendation();
        m_downloadStatus = total > 0
            ? QStringLiteral("正在下载 %1：%2%（%3 / %4）").arg(model.name).arg(qRound(100.0 * completed / total))
                  .arg(gigabytes(completed), gigabytes(total))
            : QStringLiteral("正在准备下载 %1（%2）").arg(model.name, status);
        emit downloadProgress(m_downloadStatus);
    });
    connect(m_client, &OllamaClient::pullFinished, this, [this](bool ok, const QString& error) {
        m_downloadStatus = ok ? QStringLiteral("下载完成，已改用 %1。").arg(recommendation().name)
                              : QStringLiteral("下载没有完成：") + explainPullError(error);
        if (ok) m_selectAfterRefresh = recommendation().name;
        emit downloadProgress(m_downloadStatus);
        refresh();
    });

    for (ChatClient* client : {static_cast<ChatClient*>(m_engineClient), static_cast<ChatClient*>(m_cloudClient)})
        connect(client, &ChatClient::writingFragment, this, [this, client](quint64 id, const QString& fragment) {
            if (activeClient() == client) noteWritingFragment(id, fragment);
        });
    // Answers from whichever engine is active.
    connect(m_client, &ChatClient::chatDelta, this, [this](quint64 id, const QString& text) {
        if (activeClient() == m_client) handleDelta(id, text);
    });
    connect(m_engineClient, &ChatClient::chatDelta, this, [this](quint64 id, const QString& text) {
        if (activeClient() == m_engineClient) handleDelta(id, text);
    });
    connect(m_cloudClient, &ChatClient::chatDelta, this, [this](quint64 id, const QString& text) {
        if (activeClient() == m_cloudClient) handleDelta(id, text);
    });
    connect(m_cloudClient, &ChatClient::reasoningReceived, this, [this](quint64 id, const QString& reasoning) {
        if (cloud() && id == m_chatId) {
            m_reasoning = reasoning;
            m_thinkingTurn = true;
        }
    });
    connect(m_cloudClient, &ChatClient::chatFinished, this,
            [this](quint64 id, bool ok, const QString& content, const QJsonArray& toolCalls, const QString& error) {
        if (activeClient() == m_cloudClient) handleFinished(id, ok, content, toolCalls, error);
    });
    connect(m_client, &ChatClient::chatFinished, this,
            [this](quint64 id, bool ok, const QString& content, const QJsonArray& toolCalls, const QString& error) {
        if (activeClient() == m_client) handleFinished(id, ok, content, toolCalls, error);
    });
    connect(m_engineClient, &ChatClient::chatFinished, this,
            [this](quint64 id, bool ok, const QString& content, const QJsonArray& toolCalls, const QString& error) {
        if (activeClient() == m_engineClient) handleFinished(id, ok, content, toolCalls, error);
    });

    // The built-in engine: started on first use, the waiting request goes on when it is ready.
    connect(m_engine, &LocalEngine::ready, this, [this] {
        m_engineClient->setEndpoint(m_engine->url(), m_engine->apiKey());
        emit modelsChanged();
        if (!m_waitingForEngine) return;
        m_waitingForEngine = false;
        m_chatId = m_engineClient->chat(m_model, m_pendingMessages, m_pendingOptions);
        emit stateChanged(); // "正在启动…" becomes "正在思考…"
    });
    connect(m_engine, &LocalEngine::failed, this, [this](const QString& message) {
        emit modelsChanged();
        if (!m_waitingForEngine && m_state != LocalAiState::Thinking) return;
        m_waitingForEngine = false;
        finishWithError(message);
    });

    // Built-in model downloads (from the AI settings or the ball's card).
    connect(m_downloader, &ModelDownloader::progress, this, [this] {
        m_downloadStatus = m_downloader->progressText();
        emit downloadProgress(m_downloadStatus);
    });
    connect(m_downloader, &ModelDownloader::finished, this, [this](const QString& id, bool ok, const QString& message) {
        m_downloadStatus = message;
        if (ok) m_selectAfterRefresh = id; // what the person just downloaded is what they want to use
        emit downloadProgress(message);
        if (m_state == LocalAiState::Downloading) setState(LocalAiState::Unknown);
        if (m_state != LocalAiState::Thinking) refresh();
        emit modelsChanged();
    });
}

ChatClient* LocalAssistant::activeClient() const
{
    switch (m_backend) {
    case AiBackend::Builtin: return m_engineClient;
    case AiBackend::Cloud: return m_cloudClient;
    case AiBackend::Ollama: break;
    }
    return m_client;
}

QString LocalAssistant::statusText() const
{
    if (m_backend == AiBackend::Cloud) {
        switch (m_state) {
        case LocalAiState::NoModel: return QStringLiteral("云端模型的设置不完整（接口地址或模型名称）");
        case LocalAiState::Ready:
            return QStringLiteral("云端模型 %1 · %2 · 提问和文档内容会发给它").arg(m_model, m_cloudName);
        case LocalAiState::Thinking: return QStringLiteral("%1 正在思考…").arg(m_model);
        default: return QStringLiteral("云端模型 %1").arg(m_model);
        }
    }
    if (builtin()) {
        switch (m_state) {
        case LocalAiState::Checking: return QStringLiteral("正在检查本地 AI…");
        case LocalAiState::NotInstalled: return QStringLiteral("这个版本没有带内置 AI 引擎");
        case LocalAiState::NoModel: return QStringLiteral("还没有下载本地模型");
        case LocalAiState::Downloading: return m_downloadStatus.isEmpty() ? QStringLiteral("正在下载模型…") : m_downloadStatus;
        case LocalAiState::Ready:
            return QStringLiteral("本地模型 %1 · 只在本机运行").arg(m_model) + (slowModel() ? QStringLiteral(" · 较慢") : QString());
        case LocalAiState::Thinking:
            return m_waitingForEngine ? QStringLiteral("正在启动内置引擎，把 %1 读进内存…").arg(m_model)
                                      : QStringLiteral("%1 正在思考…").arg(m_model);
        default: return QStringLiteral("本地 AI 尚未检查");
        }
    }
    switch (m_state) {
    case LocalAiState::Checking: return QStringLiteral("正在检测本机的 Ollama…");
    case LocalAiState::NotInstalled: return QStringLiteral("这台电脑还没有安装 Ollama");
    case LocalAiState::NotRunning: return QStringLiteral("Ollama 已安装，但现在没有运行");
    case LocalAiState::NoModel: return QStringLiteral("Ollama 已运行，还没有可用的本地模型");
    case LocalAiState::Downloading: return m_downloadStatus.isEmpty() ? QStringLiteral("正在下载模型…") : m_downloadStatus;
    case LocalAiState::Ready:
        return QStringLiteral("Ollama 模型 %1 · 只在本机运行").arg(m_model) + (slowModel() ? QStringLiteral(" · 较慢") : QString());
    case LocalAiState::Thinking: return QStringLiteral("%1 正在思考…").arg(m_model);
    default: return QStringLiteral("本地 AI 尚未检测");
    }
}

void LocalAssistant::setState(LocalAiState state)
{
    m_state = state;
    emit stateChanged();
}

void LocalAssistant::refresh()
{
    if (m_state == LocalAiState::Thinking || m_client->pulling()) return;
    const QString key = activeModelKey();
    AiBackend backend = AiBackend::Builtin;
    if (key.startsWith(QStringLiteral("cloud:"))) backend = AiBackend::Cloud;
    else if (key.startsWith(QStringLiteral("ollama:")) && useOllama()) backend = AiBackend::Ollama;
    if (backend != m_backend) {
        m_backend = backend;
        // Keep conversational text when changing engines. Tool messages are provider-specific.
        QJsonArray portable;
        for (const auto& entry : m_history) {
            const auto message = entry.toObject();
            const auto role = message.value(QStringLiteral("role")).toString();
            const auto content = message.value(QStringLiteral("content")).toString();
            if ((role == QStringLiteral("user") || role == QStringLiteral("assistant")) && !content.isEmpty())
                portable.append(QJsonObject{{QStringLiteral("role"), role}, {QStringLiteral("content"), content}});
        }
        m_history = portable;
        m_engine->stop(); // frees the memory the built-in model took
    }
    switch (m_backend) {
    case AiBackend::Builtin:
        refreshBuiltin();
        if (useOllama()) m_client->probe(); // Ollama's models, for the list
        return;
    case AiBackend::Cloud:
        refreshCloud(key.mid(6));
        if (useOllama()) m_client->probe();
        return;
    case AiBackend::Ollama:
        setState(LocalAiState::Checking);
        m_client->probe();
        return;
    }
}

void LocalAssistant::refreshCloud(const QString& providerAndModel)
{
    const int slash = providerAndModel.indexOf(QLatin1Char('/'));
    const QString id = providerAndModel.left(slash);
    const QString model = slash < 0 ? QString() : providerAndModel.mid(slash + 1);
    const std::optional<CloudProvider> provider = findCloudProvider(id);
    m_models.clear();
    if (!provider || model.isEmpty()) {
        m_model.clear();
        m_cloudId.clear();
        m_cloudName.clear();
        setState(LocalAiState::NoModel);
        emit modelsChanged();
        return;
    }
    QStringList names = provider->models;
    if (!names.contains(model)) names.append(model);
    for (const QString& name : names) {
        LocalModel entry;
        entry.name = name;
        entry.family = QStringLiteral("cloud");
        entry.tools = true;
        m_models.append(entry);
    }
    m_model = model;
    m_cloudId = provider->id;
    m_cloudName = provider->name;
    m_cloudClient->setEndpoint(QUrl(provider->baseUrl), cloudApiKey(provider->id));
    m_cloudClient->setCloud(replyName());
    setState(LocalAiState::Ready);
    emit modelsChanged();
}

QString LocalAssistant::currentModelKey() const
{
    switch (m_backend) {
    case AiBackend::Builtin: return QStringLiteral("builtin:") + m_model;
    case AiBackend::Ollama: return QStringLiteral("ollama:") + m_model;
    case AiBackend::Cloud: return QStringLiteral("cloud:") + m_cloudId + QLatin1Char('/') + m_model;
    }
    return {};
}

QList<ModelChoice> LocalAssistant::modelChoices() const
{
    QList<ModelChoice> choices;
    const QString active = currentModelKey();
    const QString recommended = recommendedCatalogModel(m_memory, m_video).id;
    const QString builtinGroup = QStringLiteral("本机模型");
    if (!m_engine->available()) {
        choices.append({QString(), builtinGroup, QStringLiteral("这个版本没有带内置引擎"), QString(), false, false});
    } else {
        const QList<CatalogModel> installed = installedModels();
        for (const CatalogModel& model : installed) {
            const QString key = QStringLiteral("builtin:") + model.id;
            QString note = QString::number(model.gigabytes, 'f', 1) + QStringLiteral(" GB");
            if (model.id == recommended) note += QStringLiteral(" · 推荐");
            choices.append({key, builtinGroup, model.title, note, key == active, true});
        }
        if (installed.isEmpty()) {
            const CatalogModel& recommendedModel = recommendedCatalogModel(m_memory, m_video);
            const QString action = recommendedModel.repo.isEmpty() ? QStringLiteral("导入本机模型…")
                                                                     : QStringLiteral("下载本机模型…");
            choices.append({QStringLiteral("setup"), builtinGroup, action,
                            QStringLiteral("推荐 ") + recommendedModel.title, false, true});
        }
    }
    for (const CloudProvider& provider : cloudProviders())
        for (const QString& name : provider.models) {
            const QString key = QStringLiteral("cloud:") + provider.id + QLatin1Char('/') + name;
            choices.append({key, QStringLiteral("云端模型"), name, provider.name, key == active, true});
        }
    if (useOllama()) {
        const QString group = QStringLiteral("Ollama 模型");
        if (!m_ollamaRunning)
            choices.append({QString(), group, QStringLiteral("Ollama 没有运行"), QString(), false, false});
        for (const LocalModel& model : m_ollamaModels) {
            const QString key = QStringLiteral("ollama:") + model.name;
            choices.append({key, group, model.name, model.parameterSize, key == active, true});
        }
    }
    return choices;
}

bool LocalAssistant::chooseModel(const QString& key)
{
    if (m_state == LocalAiState::Thinking || m_waitingForEngine) return false;
    if (key.startsWith(QStringLiteral("builtin:"))) {
        const QString canonical = canonicalBuiltinModelId(key);
        setChosenBuiltinModel(canonical.mid(8));
        setActiveModelKey(canonical);
    }
    else if (key.startsWith(QStringLiteral("ollama:"))) saveModel(key.mid(7));
    else if (!key.startsWith(QStringLiteral("cloud:"))) return false;
    if (!key.startsWith(QStringLiteral("builtin:"))) setActiveModelKey(key);
    m_warmed.invalidate();
    refresh();
    return true;
}

void LocalAssistant::setOllamaEnabled(bool enabled)
{
    setUseOllama(enabled);
    if (!enabled) {
        m_ollamaModels.clear();
        m_ollamaRunning = false;
        if (activeModelKey().startsWith(QStringLiteral("ollama:")))
            setActiveModelKey(QStringLiteral("builtin:") + chosenBuiltinModel());
    }
    refresh();
}

void LocalAssistant::refreshBuiltin()
{
    m_models.clear();
    if (!m_engine->available()) {
        m_model.clear();
        setState(LocalAiState::NotInstalled);
        emit modelsChanged();
        return;
    }
    QList<LocalModel> specialized;
    for (const CatalogModel& model : installedModels()) {
        m_models.append(asLocalModel(model));
        if (model.repo.isEmpty()) specialized.append(m_models.last());
    }
    const auto installed = [this](const QString& id) {
        return !id.isEmpty() && std::any_of(m_models.begin(), m_models.end(), [&id](const LocalModel& model) { return model.name == id; });
    };
    if (installed(m_selectAfterRefresh)) {
        setChosenBuiltinModel(m_selectAfterRefresh);
        setActiveModelKey(QStringLiteral("builtin:") + m_selectAfterRefresh);
    }
    m_selectAfterRefresh.clear();
    const QString key = activeModelKey();
    const QString chosen = key.startsWith(QStringLiteral("builtin:")) ? key.mid(8) : chosenBuiltinModel();
    QString model;
    if (installed(chosen)) model = chosen;
    else if (chosen.isEmpty() || (qEnvironmentVariableIsEmpty("OPEN_OFFICE_AI_ACTIVE")
                                  && qEnvironmentVariableIsEmpty("OPEN_OFFICE_AI_MODEL"))) {
        model = pickInstalledModel(specialized, m_memory, m_video);
        if (model.isEmpty()) model = pickInstalledModel(m_models, m_memory, m_video);
    }
    if (model != m_model) {
        m_engine->stop(); // the next request starts it with the new model
        m_warmed.invalidate();
    }
    m_model = model;
    if (m_downloader->active() && m_model.isEmpty()) setState(LocalAiState::Downloading);
    else setState(m_model.isEmpty() ? LocalAiState::NoModel : LocalAiState::Ready);
    emit modelsChanged();
}

void LocalAssistant::setModel(const QString& name)
{
    if (!std::any_of(m_models.begin(), m_models.end(), [&name](const LocalModel& model) { return model.name == name; }))
        return;
    if (builtin()) {
        setChosenBuiltinModel(name);
        setActiveModelKey(QStringLiteral("builtin:") + name);
        if (name != m_model) m_engine->stop(); // frees the memory; the next request loads the new one
    } else if (m_backend == AiBackend::Ollama) {
        saveModel(name);
        setActiveModelKey(QStringLiteral("ollama:") + name);
    } else {
        return; // a cloud model is chosen from the list
    }
    m_model = name;
    m_warmed.invalidate();
    if (m_state == LocalAiState::NoModel) setState(LocalAiState::Ready);
    else emit stateChanged();
    emit modelsChanged();
}

LocalModel LocalAssistant::currentModel() const
{
    for (const LocalModel& model : m_models)
        if (model.name == m_model) return model;
    return {};
}

void LocalAssistant::rememberConstraints(const QString& request)
{
    // 只保留用户明确表达的偏好，不从模型回复、原文或工具结果推断。
    static const QRegularExpression preference(QStringLiteral(
        "^(?:我是|我的身份是|我是一名|我在读|受众|读者|面向|写给|给.{1,16}看|文风|语气|写作风格|语言风格|不要口语|不用口语|"
        "请?以后|今后|始终|每次|一直|默认|字数控制|全文.{0,12}(?:字体|宋体|黑体|楷体|仿宋|[小五四三]号?|行距|缩进|字以内)|"
        "首行缩进|行距|正文字体|正文用|字体用|字号|格式要求|请?记住)"));
    static const QRegularExpression split("[，,。；;！!？?\\n]+");
    for (const auto& part : request.split(split, Qt::SkipEmptyParts)) {
        const auto value = part.trimmed();
        if (value.size() > 96 || !preference.match(value).hasMatch() || value.endsWith("吗")) continue;
        m_constraints.removeAll(value);
        m_constraints.append(value);
        while (m_constraints.size() > 16) m_constraints.removeFirst();
    }
}

QString LocalAssistant::taskContext() const
{
    QStringList lines;
    int turns = 0;
    for (qsizetype i = m_history.size(); i > 0 && turns < 6; ) {
        const auto item = m_history.at(--i).toObject();
        const auto role = item["role"].toString();
        const auto text = item["content"].toString().simplified();
        if (role == "user") ++turns;
        if (text.isEmpty()) continue;
        const QString label = role == "user" ? "用户：" : role == "tool" ? "工具回报：" : "助手：";
        lines.prepend(label + (text.size() > 240 ? text.left(160) + "…" + text.right(70) : text));
    }
    if (!m_constraints.isEmpty()) lines.append("用户会话硬约束（冲突时以后述为准）：" + m_constraints.join("；"));
    return lines.join('\n');
}

void LocalAssistant::recordExchange(const QString& request, const QString& reply)
{
    if (reply.trimmed().isEmpty() || !m_pendingTool.isEmpty()) return;
    m_history.append(QJsonObject{{"role", "user"}, {"content", request.left(600)}});
    const QString fact = reply.size() > 600 ? reply.left(440) + "…" + reply.right(140) : reply;
    m_history.append(QJsonObject{{"role", "assistant"}, {"content", fact}});
    trimHistory();
}

void LocalAssistant::recordAction(const QString& action, const QString& fact)
{
    recordExchange(action, "[已执行] " + fact);
}

bool LocalAssistant::ask(const QString& text, const QString& documentContext)
{
    if (m_state != LocalAiState::Ready || text.trimmed().isEmpty()) return false;
    m_history = conversation();
    m_thinkingTurn = false;
    rememberConstraints(text);
    m_context = documentContext;
    if (!m_constraints.isEmpty()) m_context += "\n会话硬约束（当前明确要求优先）：" + m_constraints.join("；");
    m_reviewRetried = false;
    m_reviewSource.clear();
    if (reviewRequest(text)) {
        const auto begin = documentContext.indexOf("<<<\n");
        const auto end = documentContext.indexOf("\n>>>", begin + 4);
        if (begin >= 0 && end > begin + 4) m_reviewSource = documentContext.mid(begin + 4, end - begin - 4);
    }
    // The person wrote again instead of answering 执行/不要: the call still gets its answer.
    if (!m_pendingTool.isEmpty())
        m_history.append(QJsonObject{{QStringLiteral("role"), QStringLiteral("tool")}, {QStringLiteral("tool_name"), m_pendingTool},
                                     {QStringLiteral("content"), QStringLiteral(R"({"ok":false,"code":"not_run","message":"用户没有执行这个操作，接着说了新的话。"})")}});
    m_history.append(QJsonObject{{QStringLiteral("role"), QStringLiteral("user")}, {QStringLiteral("content"), text}});
    m_rounds = 0;
    m_apiCorrections = 0;
    m_pendingTool.clear();
    m_writtenThisTurn.clear();
    m_changedThisTurn = false;
    emit replyStarted();
    send();
    return true;
}

void LocalAssistant::trimHistory()
{
    // 保留当前多表任务的用户指令和成对的工具调用及回执，下一轮恢复常规窗口。
    const int limit = dashboardRequest(lastRequest(), m_documentKind) ? 1 + 2 * kDashboardToolRounds : kHistoryLimit;
    while (m_history.size() > limit) {
        m_history.removeFirst();
        // Never start the window with an orphaned tool result.
        while (!m_history.isEmpty() && m_history.first().toObject().value(QStringLiteral("role")).toString() != QStringLiteral("user"))
            m_history.removeFirst();
    }
}

void LocalAssistant::send()
{
    trimHistory();
    QJsonArray messages{QJsonObject{{QStringLiteral("role"), QStringLiteral("system")},
                                    {QStringLiteral("content"), systemPrompt(m_context, cloud(), m_documentKind)}}};
    for (const QJsonValue& message : m_history) messages.append(message);
    const LocalModel model = currentModel();
    ChatOptions options;
    options.tools = model.tools ? tools() : QJsonArray();
    const QString lastUser = latestUserRequest(m_history);
    const bool readonlyQuestion = readOnlyQuestion(lastUser, m_documentKind);
    const QSet<QString> readonlyTools{QStringLiteral("document.status"), QStringLiteral("document.outline"), QStringLiteral("table.read"), QStringLiteral("selection.getText"), QStringLiteral("sheet.read"), QStringLiteral("slides.read")};
    QJsonArray filtered;
    for (const auto& tool : options.tools) {
        const auto function = tool.toObject().value(QStringLiteral("function")).toObject();
        const QString name = function.value(QStringLiteral("name")).toString();
        const QString cmd = commandName(name);
        if (readonlyQuestion && !readonlyTools.contains(cmd)) continue;
        if (!m_documentKind.isEmpty() && !QRegularExpression(QStringLiteral("新建|新开|另建|再建|重新建|开一个新|新文档|新表格|新演示")).match(lastUser).hasMatch()
            && cmd == QStringLiteral("document.create")) continue;
        filtered.append(tool);
    }
    options.tools = filtered;
    options.think = thinkSetting();
    options.contextLength = contextLengthFor(messages, !options.tools.isEmpty());
    dispatch(messages, options);
}

void LocalAssistant::dispatch(const QJsonArray& messages, const ChatOptions& options)
{
    m_reasoning.clear();
    m_writtenChars = m_reportedChars = 0;
    m_progressTime.start();
    setState(LocalAiState::Thinking);
    if (m_backend == AiBackend::Ollama) {
        m_chatId = m_client->chat(m_model, messages, options);
        return;
    }
    if (m_backend == AiBackend::Cloud) {
        m_chatId = m_cloudClient->chat(m_model, messages, options);
        return;
    }
    const CatalogModel* model = findCatalogModel(m_model);
    const QString path = model ? modelFilePath(*model) : QString();
    if (m_engine->isReady() && m_engine->modelPath() == path) {
        m_chatId = m_engineClient->chat(m_model, messages, options);
        return;
    }
    // First use (or another model): the engine loads the model, then the request goes on.
    m_pendingMessages = messages;
    m_pendingOptions = options;
    m_waitingForEngine = true;
    m_engine->start(path);
    emit stateChanged();
}

void LocalAssistant::finishWithError(const QString& message)
{
    setState(LocalAiState::Ready);
    if (!m_task.isEmpty()) {
        const QString task = m_task;
        m_task.clear();
        emit taskFinished(task, QString(), false, message);
    } else {
        emit replyFinished(message, false);
    }
}

void LocalAssistant::noteWritingFragment(quint64 id, const QString& fragment)
{
    if (id != m_chatId || m_cancelled) return;
    for (const auto point : fragment.toUcs4()) if (QChar::isLetterOrNumber(point)) ++m_writtenChars;
    if (m_writtenChars > m_reportedChars && (m_writtenChars - m_reportedChars >= 25 || m_progressTime.elapsed() >= 250)) {
        m_reportedChars = m_writtenChars;
        m_progressTime.restart();
        emit writingProgress(m_writtenChars);
    }
}

void LocalAssistant::handleDelta(quint64 id, const QString& text)
{
    if (id != m_chatId) return;
    if (m_task.isEmpty()) {
        if (m_reviewSource.isEmpty() || m_rounds > 0) emit replyDelta(text);
    }
    else {
        if (!m_taskRequest.isEmpty()) noteWritingFragment(id, text);
        emit taskDelta(text);
    }
}

void LocalAssistant::handleFinished(quint64 id, bool ok, const QString& content, const QJsonArray& toolCalls,
                                    const QString& error)
{
    if (id != m_chatId) return;
    const bool stopped = m_cancelled;
    m_cancelled = false;
    const QString failure = stopped ? QStringLiteral("已停止。")
        : error.isEmpty() ? (cloud() ? QStringLiteral("云端模型没有完成。") : QStringLiteral("本地模型没有完成。")) : error;
    const bool lostEngine = error.startsWith(QStringLiteral("连接不到")) || error.contains(QStringLiteral("没有在运行"));
    if (!m_task.isEmpty()) {
        const QString task = m_task;
        m_task.clear();
        // 界面在清洗、校验、补写完成后统一记录最终结果，避免记录被丢弃的初稿和原始 JSON。
        m_taskRequest.clear();
        setState(LocalAiState::Ready);
        emit taskFinished(task, content, ok && !stopped, ok && !stopped ? QString() : failure);
        if (!ok && lostEngine) refresh();
        return;
    }
    if (!ok || stopped) {
        setState(LocalAiState::Ready);
        emit replyFinished(failure, false);
        if (lostEngine) refresh(); // the engine stopped meanwhile
        return;
    }
    if (!m_reviewSource.isEmpty() && !m_rounds && toolCalls.isEmpty()
        && reviewAssistantReply(content, m_reviewSource)) {
        if (!m_reviewRetried) {
            m_reviewRetried = true;
            m_context += "\n上次回答只有泛泛评价，缺少依据。请重新审阅：逐字引用原文短句，指出问题并给出具体替换句，不调用工具。";
            send();
            return;
        }
        setState(LocalAiState::Ready);
        emit replyFinished("审阅结果缺少可核对的原文依据，未采纳。请指定要审阅的段落。", false);
        return;
    }
    // The last answer of a turn that wrote into the document: no second copy of what was written;
    // after a change to a sheet or slides, a sentence or two, not the table again.
    QString answer = toolCalls.isEmpty() && !m_writtenThisTurn.isEmpty()
        ? withoutEchoedText(content, m_writtenThisTurn) : content;
    if (toolCalls.isEmpty() && m_changedThisTurn && (m_documentKind == QStringLiteral("spreadsheet") || m_documentKind == QStringLiteral("presentation")))
        answer = briefRemark(answer);
    QJsonObject message{{QStringLiteral("role"), QStringLiteral("assistant")}, {QStringLiteral("content"), answer}};
    // One call runs at a time, so the history keeps that one (a service wants an answer to
    // every call it sees); past the round limit none runs, so none is kept.
    const int roundLimit = dashboardRequest(lastRequest(), m_documentKind) ? kDashboardToolRounds : kMaxToolRounds;
    const bool runsTool = !toolCalls.isEmpty() && m_rounds < roundLimit;
    if (runsTool) {
        message.insert(QStringLiteral("tool_calls"), QJsonArray{toolCalls.first()});
        if (cloud() && m_thinkingTurn) message.insert("reasoning_content", m_reasoning);
    }
    m_history.append(message);
    if (runsTool) {
        // One tool at a time: the window validates, may ask, then reports back.
        const QJsonObject function = toolCalls.first().toObject().value(QStringLiteral("function")).toObject();
        QJsonValue arguments = function.value(QStringLiteral("arguments"));
        if (arguments.isString()) arguments = QJsonDocument::fromJson(arguments.toString().toUtf8()).object();
        m_pendingTool = function.value(QStringLiteral("name")).toString();
        ++m_rounds;
        emit replyFinished(content, true);
        const AssistantCommand proposal{commandName(m_pendingTool), arguments.toObject(), CommandSource::Assistant};
        if (m_documentKind == "spreadsheet" && readOnlyQuestion(lastRequest(), m_documentKind)) {
            const auto* spec = findCommand(proposal.name);
            if (!spec || spec->changesDocument) {
                commandFinished(proposal, {false, "read_only", "当前只回答问题，不能修改表格。", {}});
                return;
            }
        }
        if (proposal.name == "document.addChart" && readOnlyQuestion(latestUserRequest(m_history), m_documentKind)) {
            commandFinished(proposal, {false, "read_only", "当前只回答问题，不能插入图表。", {}});
            return;
        }
        if (!cloud() && proposal.name == "editor.runApi") {
            commandFinished(proposal, {false, "unsupported_command", "请使用本地模型可用的标准命令。", {}});
            return;
        }
        if (proposal.name == "editor.runApi" && m_apiCorrections >= 2 && m_rounds > 3) {
            commandFinished(proposal,{false,"retry_limit","API 自动修正已达两轮上限，请检查代码。",{}});return;
        }
        emit commandProposed(proposal);
        return;
    }
    setState(LocalAiState::Ready);
    emit replyFinished(answer.trimmed().isEmpty() ? QStringLiteral("（模型没有给出文字回答。）") : answer, true);
}

QString LocalAssistant::thinkSetting() const
{
    // Qwen3 (the built-in models) reasons first unless told not to. Measured on this
    // project: without it the 1.7B model just repeats the text it should polish and
    // misses typos; with a short reasoning phase it does both well. So small models
    // reason where the engine is fast (a graphics card, or 40+ tokens/s measured);
    // on a slow processor, and for the larger model, answers come directly.
    if (cloud()) return {}; // the service decides; the request does not name reasoning
    if (builtin()) {
        const LocalModel model = currentModel();
        if (model.name.startsWith(QStringLiteral("openoffice-qwen3-"))
            || m_model.startsWith(QStringLiteral("openoffice-qwen3-")))
            return QStringLiteral("false");
        const bool small = model.bytes > 0 && model.bytes < static_cast<qint64>(3.5 * (1LL << 30));
        const double speed = lastSpeed();
        const bool fast = speed > 0 ? speed >= 40 : m_video > 0;
        return small && fast ? QString() : QStringLiteral("false");
    }
    // Reasoning models answer much sooner with a short (or no) reasoning phase.
    const LocalModel model = currentModel();
    if (!model.thinking) return {};
    return model.family.contains(QStringLiteral("gptoss")) || model.name.startsWith(QStringLiteral("gpt-oss"))
        ? QStringLiteral("low") : QStringLiteral("false");
}

void tuneTask(ChatOptions& options, TaskOutput output, AiBackend backend, const QString& model)
{
    options.repeatPenalty = 0;
    options.temperature = output == TaskOutput::Corrections ? 0.0 : output == TaskOutput::Choice ? 0.3 : 0.4;
    if (backend == AiBackend::Cloud) {
        options.think.clear();
        return;
    }
    if (output == TaskOutput::Choice) options.think = "false";
    if (backend != AiBackend::Builtin) return;
    const bool small = (model == QStringLiteral("qwen3-1.7b")
                        || model == QStringLiteral("openoffice-qwen3-1.7b"));
    const bool finetuned = model.startsWith(QStringLiteral("openoffice-qwen3-"));
    if (output == TaskOutput::Corrections && (!small || finetuned)) options.think = QStringLiteral("false");
    if (output == TaskOutput::Rewrite || output == TaskOutput::Markdown) {
        options.temperature = small ? 0.20 : 0.25;
        options.repeatPenalty = 1.06;
    }
}

bool LocalAssistant::runTask(const TaskSpec& spec, const TaskInput& input)
{
    if (m_state != LocalAiState::Ready) return false;
    m_history = conversation();
    m_thinkingTurn = false;
    if (spec.output != TaskOutput::Choice && spec.output != TaskOutput::Corrections)
        rememberConstraints(input.detail);
    const QJsonArray messages = taskMessages(spec, input, taskContext());
    ChatOptions options;
    options.think = thinkSetting();
    // A reasoning model that cannot stop reasoning (gpt-oss) stalls on a
    // schema-constrained answer; it gets the plain instruction instead.
    if (options.think != QStringLiteral("low")) options.format = taskFormat(spec, input);
    tuneTask(options, spec.output, cloud() ? AiBackend::Cloud : builtin() ? AiBackend::Builtin : AiBackend::Ollama, m_model);
    options.contextLength = contextLengthFor(messages, false);
    if (spec.scope == TaskScope::Writing && draftLength(input.detail).minimum >= 1500)
        options.maxTokens = 8192;
    m_taskRequest = spec.scope == TaskScope::Writing ? input.detail : QString();
    m_task = spec.id;
    emit taskStarted(spec.id);
    dispatch(messages, options);
    return true;
}

void LocalAssistant::warmUp()
{
    // Leave RAM for the document. Explicit requests still load the chosen model.
    if (constrainedMemory()) return;
    if (m_state != LocalAiState::Ready || m_model.isEmpty() || cloud()) return;
    if (builtin()) {
        const CatalogModel* model = findCatalogModel(m_model);
        if (model && !m_engine->isReady() && !m_engine->isStarting()) m_engine->start(modelFilePath(*model));
        return;
    }
    if (m_warmed.isValid() && m_warmed.elapsed() < 10 * 60 * 1000) return; // Ollama keeps it for 30 minutes
    m_warmed.start();
    m_client->warmUp(m_model);
}

void LocalAssistant::commandFinished(const AssistantCommand& command, const CommandOutcome& outcome)
{
    if (command.source != CommandSource::Assistant || m_pendingTool.isEmpty()) return;
    if (outcome.ok && (command.name == QStringLiteral("text.insert") || command.name == QStringLiteral("selection.replace")))
        m_writtenThisTurn << command.arguments.value(QStringLiteral("text")).toString();
    if (const CommandSpec* spec = findCommand(command.name); outcome.ok && spec && spec->changesDocument) m_changedThisTurn = true;
    const QJsonObject result{{QStringLiteral("ok"), outcome.ok}, {QStringLiteral("code"), outcome.code},
                             {QStringLiteral("message"), outcome.message}, {QStringLiteral("value"), outcome.value}};
    m_history.append(QJsonObject{{QStringLiteral("role"), QStringLiteral("tool")},
                                 {QStringLiteral("tool_name"), m_pendingTool},
                                 {QStringLiteral("content"), QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact))}});
    if (cloud() && command.name == "editor.runApi" && !outcome.ok && outcome.code == "edit_failed"
        && m_apiCorrections < 2 && !outcome.message.contains("安全") && !outcome.message.contains("超时")
        && !outcome.message.contains("上限") && !outcome.message.contains("黑名单")
        && (outcome.message.contains("is not a function") || outcome.value.contains("missingMethod") || outcome.value["error"].toString().contains("TypeError"))) {
        ++m_apiCorrections;
        emit replyDelta(QString("脚本调用了引擎不存在的方法，正在按引擎真实 API 自动修正（第 %1/2 次）…").arg(m_apiCorrections));
        m_history.append(QJsonObject{{"role","user"},{"content", QString("请修正 editor.runApi。原始需求 %1\n失败代码 %2\n引擎真实报错与候选 %3\n只使用真实候选方法重新输出 editor.runApi，仍需用户确认，禁止绕过安全预检。")
            .arg(lastRequest(),command.arguments["code"].toString(),QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact)))}});
    }
    m_pendingTool.clear();
    emit replyStarted();
    send(); // let the model tell the person what happened
}

QString LocalAssistant::lastRequest() const
{
    for (qsizetype i = m_history.size() - 1; i >= 0; --i) {
        const QJsonObject message = m_history.at(i).toObject();
        if (message.value(QStringLiteral("role")).toString() == QStringLiteral("user"))
            return message.value(QStringLiteral("content")).toString();
    }
    return {};
}

void LocalAssistant::commandDeclined(const AssistantCommand& command)
{
    commandFinished(command, {false, QStringLiteral("declined"), QStringLiteral("用户没有同意执行这个操作。"), {}});
}

QString LocalAssistant::recommendedName() const
{
    return m_backend != AiBackend::Ollama ? recommendedCatalogModel(m_memory, m_video).id : recommendation().name;
}

double LocalAssistant::recommendedGigabytes() const
{
    return m_backend != AiBackend::Ollama ? recommendedCatalogModel(m_memory, m_video).gigabytes : recommendation().approximateGigabytes;
}

bool LocalAssistant::recommendationInstalled() const
{
    const QString name = recommendedName();
    if (m_backend != AiBackend::Ollama) {
        const CatalogModel* model = findCatalogModel(name);
        return model && modelInstalled(*model);
    }
    return std::any_of(m_models.begin(), m_models.end(), [&name](const LocalModel& model) { return model.name == name; });
}

void LocalAssistant::downloadRecommended()
{
    if (m_state != LocalAiState::NoModel && m_state != LocalAiState::Ready) return;
    if (m_backend != AiBackend::Ollama) {
        downloadModel(recommendedName());
        return;
    }
    m_downloadStatus.clear();
    setState(LocalAiState::Downloading);
    m_client->pull(recommendation().name);
}

void LocalAssistant::downloadModel(const QString& id)
{
    const CatalogModel* model = findCatalogModel(id);
    if (!model || m_downloader->active()) return;
    if (model->repo.isEmpty()) {
        m_downloadStatus = QStringLiteral("专精微调版仅支持离线安装。请将 %1 放入 models 文件夹。").arg(model->file);
        emit downloadProgress(m_downloadStatus);
        return;
    }
    m_downloadStatus = QStringLiteral("正在准备下载 %1…").arg(model->title);
    // Without any model yet, the assistant waits for this one; otherwise it stays usable.
    if (m_state == LocalAiState::NoModel || m_state == LocalAiState::NotInstalled) setState(LocalAiState::Downloading);
    emit downloadProgress(m_downloadStatus);
    m_downloader->start(*model, modelFolder());
}

void LocalAssistant::cancelDownload()
{
    m_downloader->cancel();
}

bool LocalAssistant::deleteModel(const QString& id, QString* error)
{
    const CatalogModel* model = findCatalogModel(id);
    if (!model) return false;
    if (m_state == LocalAiState::Thinking && id == m_model) {
        if (error) *error = QStringLiteral("这个模型正在回答，等它结束或点停止后再删除。");
        return false;
    }
    if (m_downloader->currentId() == id) m_downloader->cancel();
    if (QDir::cleanPath(m_engine->modelPath()) == QDir::cleanPath(modelFilePath(*model))) m_engine->stop();
    const QString path = modelFilePath(*model);
    if (QFileInfo(path).isFile() && !QFile::remove(path)) {
        if (error) *error = QStringLiteral("删不掉文件：") + QDir::toNativeSeparators(path);
        return false;
    }
    QFile::remove(path + QStringLiteral(".part"));
    if (chosenBuiltinModel() == id) setChosenBuiltinModel(QString());
    refresh();
    return true;
}

// 推理片段只供当前工具链回传，不写入会话文件，也不带到新问题。
QJsonArray LocalAssistant::conversation() const
{
    QJsonArray result = m_history;
    for (qsizetype i = 0; i < result.size(); ++i) {
        auto message = result.at(i).toObject();
        if (!message.contains("reasoning_content")) continue;
        message.remove("reasoning_content");
        result[i] = message;
    }
    return result;
}

void LocalAssistant::setConversation(const QJsonArray& history, const QStringList& constraints, const SessionFocus& focus)
{
    m_focus = focus;
    m_constraints = constraints;
    if (constraints.isEmpty()) {
        for (const auto& value : history)
            if (value.toObject()["role"] == "user") rememberConstraints(value.toObject()["content"].toString());
    }
    m_history = history;
    trimHistory();
    m_history = conversation(); // the window switches only while no answer is running
    m_pendingTool.clear();
    m_rounds = 0;
    m_apiCorrections = 0;
}

void LocalAssistant::cancel()
{
    if (m_waitingForEngine) {
        m_waitingForEngine = false; // the engine keeps loading, so the next try is quicker
        finishWithError(QStringLiteral("已停止。"));
        return;
    }
    if (m_state == LocalAiState::Thinking) m_cancelled = true;
    activeClient()->cancelChat();
    m_client->cancelPull();
}

double LocalAssistant::lastSpeed() const
{
    return activeClient()->lastTokensPerSecond();
}

QString LocalAssistant::engineText() const
{
    if (cloud()) return QStringLiteral("云端：") + m_cloudName;
    if (m_backend == AiBackend::Ollama) return QStringLiteral("Ollama");
    if (!m_engine->deviceText().isEmpty()) return m_engine->deviceText();
    const GpuInfo card = largestGpu();
    return card.bytes > 0 ? QStringLiteral("显卡 ") + card.name : QStringLiteral("处理器");
}

bool LocalAssistant::slowModel() const
{
    const LocalModel model = currentModel();
    if (model.name.isEmpty() || cloud()) return false;
    const double speed = lastSpeed();
    return runsSlowly(model, m_video) || (speed > 0 && speed < 5);
}

QString LocalAssistant::speedAdvice() const
{
    if (!slowModel()) return {};
    const LocalModel model = currentModel();
    const double speed = lastSpeed();
    QString why;
    if (runsSlowly(model, m_video))
        why = m_video > 0 ? QStringLiteral("放不进这台电脑的显卡，大部分要靠处理器来算")
                          : QStringLiteral("对没有独立显卡的电脑来说太大了");
    else
        why = QStringLiteral("在这台电脑上每秒只能写出约 %1 个词").arg(qMax(1, qRound(speed)));
    QString advice = QStringLiteral("现在用的 %1 %2，所以回答很慢。").arg(model.name, why);
    const QString better = recommendedName();
    if (better == model.name) return advice;
    if (recommendationInstalled()) return advice + QStringLiteral("本机已有更合适的 %1，可以改用它。").arg(better);
    if (builtin()) {
        const CatalogModel* catalog = findCatalogModel(better);
        if (catalog && catalog->repo.isEmpty())
            return advice + QStringLiteral("请将 %1（%2）放入模型文件夹 %3，软件会自动识别。")
                               .arg(catalog->title, catalog->file, QDir::toNativeSeparators(modelFolder()));
    }
    return advice + QStringLiteral("推荐下载 %1（约 %2 GB，来自%3），它%4，回答会快很多；下载完会自动改用它。")
                        .arg(better, QString::number(recommendedGigabytes(), 'f', 1),
                             builtin() ? QStringLiteral("魔搭 ModelScope") : QStringLiteral(" Ollama 官方模型库"),
                             m_video > 0 ? QStringLiteral("能整个放进显卡") : QStringLiteral("大小适合这台电脑"));
}

QString LocalAssistant::ollamaAppPath()
{
    // The Windows installer's per-user location, then a system-wide one, then PATH.
    const QStringList candidates{
        QDir(qEnvironmentVariable("LOCALAPPDATA")).filePath(QStringLiteral("Programs/Ollama/ollama app.exe")),
        QDir(qEnvironmentVariable("ProgramFiles")).filePath(QStringLiteral("Ollama/ollama app.exe")),
    };
    for (const QString& path : candidates)
        if (QFileInfo(path).isFile()) return QDir::cleanPath(path);
    return QStandardPaths::findExecutable(QStringLiteral("ollama"));
}

bool LocalAssistant::launchOllama()
{
    const QString path = ollamaAppPath();
    if (path.isEmpty()) return false;
    const bool desktopApp = QFileInfo(path).fileName().compare(QStringLiteral("ollama app.exe"), Qt::CaseInsensitive) == 0;
    return QProcess::startDetached(path, desktopApp ? QStringList() : QStringList{QStringLiteral("serve")});
}

QString LocalAssistant::toolName(const QString& command)
{
    QString name = command;
    return name.replace(QLatin1Char('.'), QLatin1Char('_'));
}

QString LocalAssistant::commandName(const QString& tool)
{
    for (const CommandSpec& spec : commandCatalog())
        if (toolName(spec.name) == tool || spec.name == tool) return spec.name;
    return tool;
}

QJsonArray LocalAssistant::tools() const
{
    QJsonArray result;
    for (const QJsonValue& value : commandCatalogJson()) {
        const QJsonObject tool = value.toObject();
        const QString name = tool.value(QStringLiteral("name")).toString();
        if (!cloud() && name == "editor.runApi") continue;
        if (name == QStringLiteral("assistant.listCommands")) continue; // meaningless to a model
        // Only what works in the open document: a spreadsheet gets the sheet commands, and so on.
        const CommandSpec* spec = findCommand(name);
        if (!spec || !commandFitsDocument(*spec, m_documentKind)) continue;
        result.append(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("function")},
            {QStringLiteral("function"), QJsonObject{
                {QStringLiteral("name"), toolName(name)},
                {QStringLiteral("description"), tool.value(QStringLiteral("title")).toString() + QStringLiteral("：")
                                                    + tool.value(QStringLiteral("description")).toString()},
                {QStringLiteral("parameters"), tool.value(QStringLiteral("inputSchema"))}}}});
    }
    return result;
}

} // namespace openoffice
