#include "mcp_server.h"

#include "assistant/assistant_commands.h"
#include "assistant/conversation_store.h"
#include "assistant/local_assistant.h"
#include "assistant/model_catalog.h"
#include "engine/office_engine.h"
#include "ui/assistant_ball.h"
#include "ui/main_window.h"

#include <QAction>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonDocument>
#include <QPageRanges>
#include <QPrinter>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QLockFile>
#include <QNetworkProxy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

#include <memory>

namespace openoffice {
namespace {

constexpr const char* kProtocolVersion = "2025-06-18";
constexpr int kMaxRequestBytes = 2 * 1024 * 1024;
constexpr int kCommandTimeoutMs = 120000; // an editor command takes well under a second; saving, a few

const char* const kInstructions =
    "Open Office 文字文档的编辑命令。先用 document.outline 看文档结构（段落 P1、P2…，表格 T1、T2…），"
    "用 table.read 读表格的每个单元格；再按编号和行列，用 table.setCell、format.cells、format.paragraphs、"
    "format.text 等一处一处地改，不要整段重写。每次修改都能用 edit.undo 撤销；是否保存由用户决定。";

QJsonObject rpcResult(const QJsonValue& id, const QJsonObject& result)
{
    return {{QStringLiteral("jsonrpc"), QStringLiteral("2.0")}, {QStringLiteral("id"), id}, {QStringLiteral("result"), result}};
}

QJsonObject rpcError(const QJsonValue& id, int code, const QString& message)
{
    return {{QStringLiteral("jsonrpc"), QStringLiteral("2.0")}, {QStringLiteral("id"), id},
            {QStringLiteral("error"), QJsonObject{{QStringLiteral("code"), code}, {QStringLiteral("message"), message}}}};
}

// Tool results carry the same JSON twice: as text for any client, and structured.
QJsonObject toolResult(const QJsonObject& structured, bool isError)
{
    const QString text = QString::fromUtf8(QJsonDocument(structured).toJson(QJsonDocument::Compact));
    return {{QStringLiteral("content"), QJsonArray{QJsonObject{{QStringLiteral("type"), QStringLiteral("text")},
                                                               {QStringLiteral("text"), text}}}},
            {QStringLiteral("structuredContent"), structured},
            {QStringLiteral("isError"), isError}};
}

QJsonObject failureJson(const QString& code, const QString& message)
{
    return {{QStringLiteral("ok"), false}, {QStringLiteral("code"), code}, {QStringLiteral("message"), message}};
}

QJsonObject outcomeJson(const CommandOutcome& outcome)
{
    return {{QStringLiteral("ok"), outcome.ok}, {QStringLiteral("code"), outcome.code},
            {QStringLiteral("message"), outcome.message}, {QStringLiteral("value"), outcome.value}};
}

bool sameSecret(const QByteArray& a, const QByteArray& b)
{
    if (a.size() != b.size()) return false;
    unsigned char difference = 0;
    for (int i = 0; i < a.size(); ++i) difference |= static_cast<unsigned char>(a[i] ^ b[i]);
    return difference == 0;
}

bool localName(const QByteArray& value, quint16 port, bool withScheme)
{
    const QByteArray prefix = withScheme ? QByteArrayLiteral("http://") : QByteArray();
    for (const QByteArray& host : {QByteArrayLiteral("127.0.0.1"), QByteArrayLiteral("localhost")}) {
        const QByteArray bare = prefix + host;
        if (value == bare || value == bare + ':' + QByteArray::number(port)) return true;
    }
    return false;
}

QString aiStateName(LocalAiState state)
{
    switch (state) {
    case LocalAiState::Unknown: return QStringLiteral("unknown");
    case LocalAiState::Checking: return QStringLiteral("checking");
    case LocalAiState::NotInstalled: return QStringLiteral("not_installed");
    case LocalAiState::NotRunning: return QStringLiteral("not_running");
    case LocalAiState::NoModel: return QStringLiteral("no_model");
    case LocalAiState::Downloading: return QStringLiteral("downloading");
    case LocalAiState::Ready: return QStringLiteral("ready");
    case LocalAiState::Thinking: return QStringLiteral("thinking");
    }
    return QStringLiteral("unknown");
}

QJsonObject testTool(const QString& name, const QString& description, const QJsonObject& properties,
                     const QStringList& required = {})
{
    return {{QStringLiteral("name"), name},
            {QStringLiteral("description"), description},
            {QStringLiteral("inputSchema"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                        {QStringLiteral("properties"), properties},
                                                        {QStringLiteral("required"), QJsonArray::fromStringList(required)},
                                                        {QStringLiteral("additionalProperties"), false}}}};
}

QJsonObject stringProperty(const QString& description)
{
    return {{QStringLiteral("type"), QStringLiteral("string")}, {QStringLiteral("description"), description}};
}

QJsonObject timeoutProperty()
{
    return {{QStringLiteral("type"), QStringLiteral("integer")}, {QStringLiteral("minimum"), 1},
            {QStringLiteral("maximum"), 900}, {QStringLiteral("description"), QStringLiteral("最多等多少秒（默认 240）。")}};
}

} // namespace

McpServer::McpServer(MainWindow* window, bool testTools, QObject* parent)
    : QObject(parent), m_window(window), m_testTools(testTools)
{
    QByteArray random(32, Qt::Uninitialized);
    for (char& byte : random) byte = static_cast<char>(QRandomGenerator::system()->bounded(256));
    m_token = QString::fromLatin1(random.toHex());
    m_server = new QTcpServer(this);
    m_server->setProxy(QNetworkProxy::NoProxy);
    connect(m_server, &QTcpServer::newConnection, this, &McpServer::accept);
    if (testTools && window && window->assistantBall()) {
        connect(window->assistantBall(), &AssistantBall::messageRecorded, this, [this](const ConversationMessage& message) {
            m_said.append({{QStringLiteral("role"), message.role}, {QStringLiteral("title"), message.title},
                           {QStringLiteral("text"), message.text}, {QStringLiteral("ok"), message.ok}});
        });
        connect(window->assistantBall(), &AssistantBall::cardShown, this, [this](const QString& title, const QString& text, bool ok) {
            m_said.append({{QStringLiteral("role"), QStringLiteral("assistant")}, {QStringLiteral("title"), title},
                           {QStringLiteral("text"), text}, {QStringLiteral("ok"), ok}, {QStringLiteral("card"), true}});
        });
    }
}

bool McpServer::listen(quint16 port, QString* error)
{
    if (m_server->listen(QHostAddress::LocalHost, port)) return true;
    if (error) *error = m_server->errorString();
    return false;
}

quint16 McpServer::port() const
{
    return m_server->serverPort();
}

McpServer::~McpServer()
{
    m_server->close();
    if (m_endpoint.isEmpty()) return;
    QLockFile lock(m_endpoint+".lock");
    if (!lock.tryLock(1000)) return;
    QFile file(m_endpoint);
    if (!file.open(QIODevice::ReadOnly)) return;
    const auto saved = QJsonDocument::fromJson(file.read(65536)).object();
    file.close();
    if (saved["pid"].toInteger() == QCoreApplication::applicationPid() && saved["token"].toString() == m_token)
        file.remove();
}

bool McpServer::writeEndpoint(const QString& path, QString* error)
{
    QLockFile lock(path+".lock");
    if (!QDir().mkpath(QFileInfo(path).absolutePath()) || !lock.tryLock(1000)) {
        if (error) *error = "无法写入本机连接配置";
        return false;
    }
    const QJsonObject endpoint{{QStringLiteral("url"), QStringLiteral("http://127.0.0.1:%1/mcp").arg(port())},
                               {QStringLiteral("token"), m_token},
                               {QStringLiteral("testTools"), m_testTools},
                               {QStringLiteral("pid"), QCoreApplication::applicationPid()},
                               {QStringLiteral("protocolVersion"), QString::fromLatin1(kProtocolVersion)}};
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error) *error = file.errorString();
        return false;
    }
    file.write(QJsonDocument(endpoint).toJson(QJsonDocument::Indented));
    if (file.commit()) { m_endpoint = path; return true; }
    if (error) *error = file.errorString();
    return false;
}

void McpServer::accept()
{
    while (QTcpSocket* socket = m_server->nextPendingConnection()) {
        m_clients.insert(socket, {});
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] { readClient(socket); });
        connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
            m_clients.remove(socket);
            socket->deleteLater();
        });
    }
}

void McpServer::respond(QTcpSocket* socket, int status, const QByteArray& body, const QByteArray& type)
{
    static const QHash<int, QByteArray> reasons{{200, "OK"}, {202, "Accepted"}, {400, "Bad Request"}, {401, "Unauthorized"},
                                                {403, "Forbidden"}, {404, "Not Found"}, {405, "Method Not Allowed"},
                                                {413, "Payload Too Large"}, {415, "Unsupported Media Type"}};
    QByteArray head = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reasons.value(status, "Error") + "\r\n";
    if (!body.isEmpty()) head += "Content-Type: " + type + "; charset=utf-8\r\n";
    if (status == 405) head += "Allow: POST\r\n";
    head += "Content-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n";
    socket->write(head + body);
    socket->disconnectFromHost();
}

void McpServer::readClient(QTcpSocket* socket)
{
    auto found = m_clients.find(socket);
    if (found == m_clients.end()) return;
    found->buffer += socket->readAll();
    QByteArray& buffer = found->buffer;
    if (buffer.size() > kMaxRequestBytes) {
        m_clients.remove(socket);
        respond(socket, 413, {});
        return;
    }
    const int headerEnd = buffer.indexOf("\r\n\r\n");
    if (headerEnd < 0) return;
    const QList<QByteArray> lines = buffer.left(headerEnd).split('\n');
    const QList<QByteArray> request = lines.value(0).trimmed().split(' ');
    QHash<QByteArray, QByteArray> headers;
    for (int i = 1; i < lines.size(); ++i) {
        const int colon = lines[i].indexOf(':');
        if (colon > 0) headers.insert(lines[i].left(colon).trimmed().toLower(), lines[i].mid(colon + 1).trimmed());
    }
    const int length = headers.value("content-length", "0").toInt();
    if (length < 0 || length > kMaxRequestBytes) {
        m_clients.remove(socket);
        respond(socket, 413, {});
        return;
    }
    if (buffer.size() < headerEnd + 4 + length) return; // the body is still coming
    const QByteArray body = buffer.mid(headerEnd + 4, length);
    m_clients.remove(socket); // one request per connection

    const QByteArray method = request.value(0);
    const QByteArray path = request.value(1).split('?').value(0);
    // Only this computer: a page in a browser cannot pass these checks (DNS rebinding, CSRF).
    if (!localName(headers.value("host"), port(), false)
        || (headers.contains("origin") && !localName(headers.value("origin"), port(), true))) {
        respond(socket, 403, {});
        return;
    }
    if (path != "/mcp" && path != "/mcp/") {
        respond(socket, 404, {});
        return;
    }
    if (method != "POST") {
        respond(socket, 405, {});
        return;
    }
    const QByteArray authorization = headers.value("authorization");
    if (!authorization.toLower().startsWith("bearer ") || !sameSecret(authorization.mid(7).trimmed(), m_token.toLatin1())) {
        respond(socket, 401, {});
        return;
    }
    if (!headers.value("content-type").toLower().startsWith("application/json")) {
        respond(socket, 415, {});
        return;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        respond(socket, 400, QJsonDocument(rpcError(QJsonValue::Null, -32700, QStringLiteral("Parse error"))).toJson(QJsonDocument::Compact));
        return;
    }
    const QJsonObject message = document.object();
    if (!message.contains(QStringLiteral("id"))) { // a notification or a response: accepted, nothing to answer
        handleMessage(message, [](const QJsonObject&) {});
        respond(socket, 202, {});
        return;
    }
    const QPointer<QTcpSocket> client(socket);
    handleMessage(message, [self = QPointer<McpServer>(this), client](const QJsonObject& reply) {
        if (self && client) self->respond(client, 200, QJsonDocument(reply).toJson(QJsonDocument::Compact));
    });
}

void McpServer::handleMessage(const QJsonObject& message, const std::function<void(const QJsonObject&)>& reply)
{
    const QJsonValue id = message.value(QStringLiteral("id"));
    const QString method = message.value(QStringLiteral("method")).toString();
    const QJsonObject params = message.value(QStringLiteral("params")).toObject();
    if (message.value(QStringLiteral("jsonrpc")).toString() != QStringLiteral("2.0") || method.isEmpty()) {
        reply(rpcError(id, -32600, QStringLiteral("Invalid Request")));
        return;
    }
    if (method.startsWith(QStringLiteral("notifications/"))) return;
    if (method == QStringLiteral("initialize")) {
        static const QStringList known{QString::fromLatin1(kProtocolVersion), QStringLiteral("2025-03-26"), QStringLiteral("2024-11-05")};
        const QString asked = params.value(QStringLiteral("protocolVersion")).toString();
        reply(rpcResult(id, {{QStringLiteral("protocolVersion"), known.contains(asked) ? asked : QString::fromLatin1(kProtocolVersion)},
                             {QStringLiteral("capabilities"), QJsonObject{{QStringLiteral("tools"),
                                                                           QJsonObject{{QStringLiteral("listChanged"), false}}}}},
                             {QStringLiteral("serverInfo"), QJsonObject{{QStringLiteral("name"), QStringLiteral("open-office")},
                                                                        {QStringLiteral("title"), QStringLiteral("Open Office")},
                                                                        {QStringLiteral("version"), QCoreApplication::applicationVersion()}}},
                             {QStringLiteral("instructions"), QString::fromUtf8(kInstructions)}}));
        return;
    }
    if (method == QStringLiteral("ping")) {
        reply(rpcResult(id, {}));
        return;
    }
    if (method == QStringLiteral("tools/list")) {
        reply(rpcResult(id, {{QStringLiteral("tools"), tools()}}));
        return;
    }
    if (method == QStringLiteral("tools/call")) {
        const QString name = params.value(QStringLiteral("name")).toString();
        callTool(name, params.value(QStringLiteral("arguments")).toObject(),
                 [reply, id](const QJsonObject& result) { reply(rpcResult(id, result)); });
        return;
    }
    reply(rpcError(id, -32601, QStringLiteral("Method not found: ") + method));
}

QJsonArray McpServer::tools() const
{
    QJsonArray list = commandCatalogJson(true);
    if (!m_testTools) return list;
    const QJsonObject timeout = timeoutProperty();
    list.append(testTool(QStringLiteral("test.state"), QStringLiteral("测试用：当前文档、助手是否在忙、本地 AI 状态、快捷操作、最后一条消息。"), {}));
    list.append(testTool(QStringLiteral("test.open"), QStringLiteral("测试用：在窗口里打开这份文档，等它就绪。"),
                         {{QStringLiteral("path"), stringProperty(QStringLiteral("文档的完整路径。"))}}, {QStringLiteral("path")}));
    list.append(testTool(QStringLiteral("test.saveAs"),
                         QStringLiteral("测试用：把当前文档另存到这个路径（代替保存对话框里选的位置），等它保存完。"),
                         {{QStringLiteral("path"), stringProperty(QStringLiteral("保存到的完整路径，扩展名和文档类型一致。"))}},
                         {QStringLiteral("path")}));
    const QJsonObject flag{{QStringLiteral("type"), QStringLiteral("boolean")}};
    list.append(testTool(QStringLiteral("test.editor"),
                         QStringLiteral("测试用：代替编辑器要问的对话框（插入的文件、导出位置、打印设置、打开链接），"
                                        "可再按 打印… 或 导出为 PDF…、结束放映；返回编辑器的请求记录。设置一直有效，直到 reset。"),
                         {{QStringLiteral("insertFiles"), QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                                                      {QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
                                                                      {QStringLiteral("description"), QStringLiteral("插入时选中的文件（空数组：取消）。")}}},
                          {QStringLiteral("exportTo"), stringProperty(QStringLiteral("导出到的完整路径（空字符串：取消）。"))},
                          {QStringLiteral("printTo"), stringProperty(QStringLiteral("打印到这个 PDF 文件（空字符串：取消打印）。"))},
                          {QStringLiteral("printPages"), stringProperty(QStringLiteral("可选：只打印这些页，例如 1,3-4。"))},
                          {QStringLiteral("captureLinks"), flag},
                          {QStringLiteral("endSlideshow"), flag},
                          {QStringLiteral("action"), stringProperty(QStringLiteral("可选：home、print 或 exportPdf，设置好以后按这个菜单项。"))},
                          {QStringLiteral("writingFeel"), QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                                                      {QStringLiteral("description"),
                                                                       QStringLiteral("可选：像在设置里一样打开或关闭写作手感，"
                                                                                      "{typing, toolbar, markdown, focus, typewriter, motion} 取 true/false。")}}},
                          {QStringLiteral("reset"), flag}}));
    list.append(testTool(QStringLiteral("test.ask"), QStringLiteral("测试用：像用户一样在助手输入框里输入并发送，等助手做完，返回它说的话和可以按的按钮。"),
                         {{QStringLiteral("text"), stringProperty(QStringLiteral("要发送的文字（也可以是 / 指令）。"))},
                          {QStringLiteral("timeoutSeconds"), timeout}}, {QStringLiteral("text")}));
    list.append(testTool(QStringLiteral("test.press"), QStringLiteral("测试用：按助手消息里最新的、文字是 button 的按钮（如 替换原文、全部改正、执行），等助手做完。"),
                         {{QStringLiteral("button"), stringProperty(QStringLiteral("按钮上的文字。"))},
                          {QStringLiteral("timeoutSeconds"), timeout}}, {QStringLiteral("button")}));
    list.append(testTool(QStringLiteral("test.quick"), QStringLiteral("测试用：按一个快捷操作（如 polish、proofread、summary），等助手做完。"),
                         {{QStringLiteral("id"), stringProperty(QStringLiteral("快捷操作的编号。"))},
                          {QStringLiteral("timeoutSeconds"), timeout}}, {QStringLiteral("id")}));
    list.append(testTool(QStringLiteral("test.wait"), QStringLiteral("测试用：等助手做完手上的事。"),
                         {{QStringLiteral("timeoutSeconds"), timeout}}));
    list.append(testTool(QStringLiteral("test.model"), QStringLiteral("测试用：换成模型列表里的这个模型（不弹出云端确认），等它就绪。"),
                         {{QStringLiteral("key"), stringProperty(QStringLiteral("builtin:<id>、ollama:<名称> 或 cloud:<服务>/<模型>。"))}},
                         {QStringLiteral("key")}));
    list.append(testTool(QStringLiteral("test.dock"), QStringLiteral("测试用：把助手停靠到右侧（docked 为 true）或改回悬浮球。"),
                         {{QStringLiteral("docked"), QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")}}}},
                         {QStringLiteral("docked")}));
    list.append(testTool(QStringLiteral("test.screenshot"),
                         QStringLiteral("测试用：把程序窗口（和打开着的助手）存成 PNG 图片；嵌入的编辑器区域可能是空白。"),
                         {{QStringLiteral("path"), stringProperty(QStringLiteral("图片的完整路径，.png 结尾。"))},
                          {QStringLiteral("theme"), stringProperty(QStringLiteral("可选：light 或 dark，先换成这个外观再截。"))},
                          {QStringLiteral("page"), stringProperty(QStringLiteral("可选：home 或 editor，先切到这一页再截。"))},
                          {QStringLiteral("trigger"), stringProperty(QStringLiteral("可选：先触发这个 QAction（objectName），例如 settingsAction。"))}},
                         {QStringLiteral("path")}));
    list.append(testTool(QStringLiteral("test.style"),
                         QStringLiteral("测试用：给当前文档定风格包，像用户选过一样；之后 format 为 markdown 的 text.insert 和美化表格都按它。"),
                         {{QStringLiteral("id"), stringProperty(QStringLiteral("风格包的 id，例如 steady-blue。"))}},
                         {QStringLiteral("id")}));
    return list;
}

void McpServer::callTool(const QString& name, const QJsonObject& arguments, const std::function<void(const QJsonObject&)>& done)
{
    if (!m_window) {
        done(toolResult(failureJson(QStringLiteral("no_window"), QStringLiteral("窗口已关闭。")), true));
        return;
    }
    if (name.startsWith(QStringLiteral("test."))) {
        if (m_testTools) callTestTool(name, arguments, done);
        else done(toolResult(failureJson(QStringLiteral("unknown_tool"), QStringLiteral("没有这个工具。")), true));
        return;
    }
    if (!externalCommand(name)) {
        done(toolResult(failureJson(QStringLiteral("unknown_tool"), QStringLiteral("没有这个工具：") + name), true));
        return;
    }
    // Every call gets one answer: a command that never reports back is answered as timed out
    // (and its late report, if any, is dropped), so a client is never left waiting.
    auto answered = std::make_shared<bool>(false);
    const auto finish = [done, answered](const QJsonObject& result) {
        if (*answered) return;
        *answered = true;
        done(result);
    };
    QTimer::singleShot(kCommandTimeoutMs, this, [finish] {
        finish(toolResult(failureJson(QStringLiteral("timeout"), QStringLiteral("命令在 %1 秒内没有完成。").arg(kCommandTimeoutMs / 1000)), true));
    });
    m_window->runExternalCommand({name, arguments, CommandSource::External},
                                 [finish](const CommandOutcome& outcome) { finish(toolResult(outcomeJson(outcome), !outcome.ok)); });
}

void McpServer::callTestTool(const QString& name, const QJsonObject& arguments, const std::function<void(const QJsonObject&)>& done)
{
    AssistantBall* ball = m_window->assistantBall();
    const int timeoutMs = qBound(1, arguments.value(QStringLiteral("timeoutSeconds")).toInt(240), 900) * 1000;
    const auto fail = [done](const QString& code, const QString& message) { done(toolResult(failureJson(code, message), true)); };
    if (name == QStringLiteral("test.state")) {
        done(toolResult(stateReport(), false));
        return;
    }
    if (name == QStringLiteral("test.style")) {
        if (!m_window->documentOpened()) return fail(QStringLiteral("no_document"), QStringLiteral("没有打开的文档。"));
        if (!m_window->setDocumentStyleId(arguments.value(QStringLiteral("id")).toString()))
            return fail(QStringLiteral("unknown_style"), QStringLiteral("没有这个风格包。"));
        done(toolResult(stateReport(), false));
        return;
    }
    if (name == QStringLiteral("test.saveAs")) {
        const QString path = QDir::cleanPath(QFileInfo(arguments.value(QStringLiteral("path")).toString()).absoluteFilePath());
        if (!QFileInfo(QFileInfo(path).absolutePath()).isDir())
            return fail(QStringLiteral("invalid_path"), QStringLiteral("保存的文件夹不存在。"));
        auto* saveAs = m_window->findChild<QAction*>(QStringLiteral("saveAsDocumentAction"));
        if (!saveAs || !saveAs->isEnabled()) return fail(QStringLiteral("cannot_save"), QStringLiteral("现在不能另存为。"));
        // The place the person would pick in the dialog, given; taken back once saved.
        m_window->setSaveDestinationChooser([path](const QString&, DocumentKind) { return path; });
        saveAs->trigger();
        auto* timer = new QTimer(this);
        auto elapsed = std::make_shared<int>(0);
        connect(timer, &QTimer::timeout, this, [this, timer, elapsed, path, done] {
            *elapsed += 250;
            const bool saved = m_window && !m_window->documentBusy() && QFileInfo(path).isFile()
                && QFileInfo(m_window->openedDocumentPath()).canonicalFilePath().compare(
                       QFileInfo(path).canonicalFilePath(), Qt::CaseInsensitive) == 0;
            if (!saved && *elapsed < 120000) return;
            timer->deleteLater();
            if (m_window) m_window->setSaveDestinationChooser({});
            QJsonObject report = stateReport();
            report.insert(QStringLiteral("ok"), saved);
            done(toolResult(report, !saved));
        });
        timer->start(250);
        return;
    }
    if (name == QStringLiteral("test.editor")) {
        // In place of the dialogs the editor's requests open; the requests and how they
        // ended are in editorRequests. Nothing here opens a link or prints on paper.
        if (arguments.value(QStringLiteral("reset")).toBool()) {
            m_window->setOpenFilesChooser({});
            m_window->setExportDestinationChooser({});
            m_window->setPrintSetup({});
            m_window->setLinkOpener({});
        }
        if (arguments.contains(QStringLiteral("writingFeel"))) {
            const QJsonObject feel = arguments.value(QStringLiteral("writingFeel")).toObject();
            QSettings settings = aiSettings();
            for (const QString& key : {QStringLiteral("typing"), QStringLiteral("toolbar"), QStringLiteral("markdown"),
                                       QStringLiteral("focus"), QStringLiteral("typewriter"), QStringLiteral("motion")})
                if (feel.contains(key)) settings.setValue(QStringLiteral("ui/writingFeel/") + key, feel.value(key).toBool());
            settings.sync();
            m_window->applyWritingFeel();
        }
        if (arguments.contains(QStringLiteral("insertFiles"))) {
            QStringList files;
            for (const QJsonValue& file : arguments.value(QStringLiteral("insertFiles")).toArray())
                files << QFileInfo(file.toString()).absoluteFilePath();
            m_window->setOpenFilesChooser([files](const QString&, bool) { return files; });
        }
        if (arguments.contains(QStringLiteral("exportTo"))) {
            const QString target = arguments.value(QStringLiteral("exportTo")).toString();
            const QString path = target.isEmpty() ? QString() : QFileInfo(target).absoluteFilePath();
            m_window->setExportDestinationChooser([path](const QString&, const QString&) { return path; });
        }
        if (arguments.contains(QStringLiteral("printTo"))) {
            const QString target = arguments.value(QStringLiteral("printTo")).toString();
            const QString path = target.isEmpty() ? QString() : QFileInfo(target).absoluteFilePath();
            const QString pages = arguments.value(QStringLiteral("printPages")).toString();
            if (!path.isEmpty() && !path.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive))
                return fail(QStringLiteral("invalid_path"), QStringLiteral("printTo 要一个 .pdf 路径。"));
            m_window->setPrintSetup([path, pages](QPrinter* printer, int pageCount, int) {
                if (path.isEmpty()) return false;
                printer->setOutputFormat(QPrinter::PdfFormat);
                printer->setOutputFileName(path);
                if (const auto ranges = parsePageRanges(pages, pageCount); !ranges.isEmpty()) {
                    QPageRanges chosen;
                    for (const auto& range : ranges) chosen.addRange(range.first, range.second);
                    printer->setPageRanges(chosen);
                    printer->setPrintRange(QPrinter::PageRange);
                }
                return true;
            });
        }
        if (arguments.value(QStringLiteral("captureLinks")).toBool())
            m_window->setLinkOpener([](const QUrl&, bool) {}); // the request log shows each link and its decision
        if (arguments.value(QStringLiteral("endSlideshow")).toBool()) m_window->endSlideshow();
        const QString action = arguments.value(QStringLiteral("action")).toString();
        if (!action.isEmpty()) {
            const QString objectName = action == QStringLiteral("home") ? QStringLiteral("homeAction")
                : action == QStringLiteral("print") ? QStringLiteral("printAction")
                : action == QStringLiteral("exportPdf") ? QStringLiteral("exportPdfAction") : QString();
            auto* menuAction = objectName.isEmpty() ? nullptr : m_window->findChild<QAction*>(objectName);
            if (!menuAction) return fail(QStringLiteral("invalid_action"), QStringLiteral("action 只能是 home、print 或 exportPdf。"));
            if (!menuAction->isEnabled()) return fail(QStringLiteral("action_disabled"), QStringLiteral("现在不能用这个菜单项。"));
            menuAction->trigger();
        }
        QTimer::singleShot(action.isEmpty() ? 0 : 300, this, [this, done] { done(toolResult(stateReport(), false)); });
        return;
    }
    if (name == QStringLiteral("test.dock")) {
        if (!ball) return fail(QStringLiteral("no_assistant"), QStringLiteral("没有助手。"));
        emit ball->dockRequested(arguments.value(QStringLiteral("docked")).toBool());
        QTimer::singleShot(400, this, [this, done] {
            QJsonObject report = stateReport();
            report.insert(QStringLiteral("docked"), m_window && m_window->assistantBall() && m_window->assistantBall()->docked());
            done(toolResult(report, false));
        });
        return;
    }
    if (name == QStringLiteral("test.screenshot")) {
        const QString path = QFileInfo(arguments.value(QStringLiteral("path")).toString()).absoluteFilePath();
        if (!path.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive) || !QFileInfo(QFileInfo(path).absolutePath()).isDir())
            return fail(QStringLiteral("invalid_path"), QStringLiteral("要一个已有文件夹里的 .png 路径。"));
        const QString theme = arguments.value(QStringLiteral("theme")).toString();
        if (!theme.isEmpty())
            if (auto* action = m_window->findChild<QAction*>(QStringLiteral("themeAction")); action && action->isChecked() != (theme == QStringLiteral("dark")))
                action->trigger();
        const QString trigger = arguments.value(QStringLiteral("trigger")).toString();
        if (!trigger.isEmpty())
            if (auto* action = m_window->findChild<QAction*>(trigger)) action->trigger();
        const QString page = arguments.value(QStringLiteral("page")).toString();
        if (!page.isEmpty())
            if (auto* action = m_window->findChild<QAction*>(page == QStringLiteral("editor") ? QStringLiteral("editorPageAction") : QStringLiteral("homeAction")))
                action->trigger();
        // Let layouts and short animations settle first.
        QTimer::singleShot(450, this, [this, path, done] {
            if (!m_window) return;
            const bool saved = m_window->grab().save(path, "PNG");
            QJsonObject report{{QStringLiteral("ok"), saved}, {QStringLiteral("path"), path}};
            if (QWidget* ball = m_window->findChild<QWidget*>(QStringLiteral("assistantBall")); ball && ball->isVisible()) {
                const QString ballPath = QString(path).replace(QRegularExpression(QStringLiteral("\\.png$"), QRegularExpression::CaseInsensitiveOption), QStringLiteral("-assistant.png"));
                if (ball->grab().save(ballPath, "PNG")) report.insert(QStringLiteral("assistant"), ballPath);
            }
            for (QDialog* dialog : m_window->findChildren<QDialog*>())
                if (dialog->isVisible()) {
                    const QString dialogPath = QString(path).replace(QRegularExpression(QStringLiteral("\\.png$"), QRegularExpression::CaseInsensitiveOption),
                                                                     QStringLiteral("-") + dialog->objectName() + QStringLiteral(".png"));
                    if (dialog->grab().save(dialogPath, "PNG")) report.insert(dialog->objectName(), dialogPath);
                }
            done(toolResult(report, !saved));
        });
        return;
    }
    if (name == QStringLiteral("test.open")) {
        const QString path = QFileInfo(arguments.value(QStringLiteral("path")).toString()).absoluteFilePath();
        if (!QFileInfo(path).isFile()) return fail(QStringLiteral("not_found"), QStringLiteral("没有这个文件。"));
        m_window->selectDocument(path);
        auto* open = m_window->findChild<QAction*>(QStringLiteral("openDocumentAction"));
        if (!open || !open->isEnabled()) return fail(QStringLiteral("cannot_open"), QStringLiteral("现在不能打开文档。"));
        open->trigger();
        auto* timer = new QTimer(this);
        auto elapsed = std::make_shared<int>(0);
        connect(timer, &QTimer::timeout, this, [this, timer, elapsed, path, done] {
            *elapsed += 250;
            const bool ready = m_window && m_window->documentOpened() && !m_window->documentBusy()
                && QFileInfo(m_window->openedDocumentPath()).canonicalFilePath().compare(
                       QFileInfo(path).canonicalFilePath(), Qt::CaseInsensitive) == 0;
            if (!ready && *elapsed < 120000) return;
            timer->deleteLater();
            QJsonObject report = stateReport();
            report.insert(QStringLiteral("ok"), ready);
            done(toolResult(report, !ready));
        });
        timer->start(250);
        return;
    }
    if (name == QStringLiteral("test.model")) {
        LocalAssistant* ai = m_window->localAssistant();
        if (!ai || !ai->chooseModel(arguments.value(QStringLiteral("key")).toString()))
            return fail(QStringLiteral("cannot_switch"), QStringLiteral("现在不能换这个模型。"));
        waitForAssistant(m_said.size(), timeoutMs, done);
        return;
    }
    if (name == QStringLiteral("test.wait")) {
        waitForAssistant(m_said.size(), timeoutMs, done);
        return;
    }
    if (!ball) return fail(QStringLiteral("no_assistant"), QStringLiteral("没有助手。"));
    if (name == QStringLiteral("test.ask")) {
        const QString text = arguments.value(QStringLiteral("text")).toString();
        // Like a person: open the ball, then type once it takes input (opening it, and
        // moving the cursor, make it read the selection for the quick actions for a moment).
        if (!ball->expanded()) ball->expand();
        whenIdle(15000, [this, text, timeoutMs, done, fail] {
            AssistantBall* ball = m_window ? m_window->assistantBall() : nullptr;
            if (!ball) return fail(QStringLiteral("no_assistant"), QStringLiteral("没有助手。"));
            const int since = m_said.size();
            ball->submitText(text);
            // Everything typed shows as the person's message, except /新对话 and /历史.
            const bool panelCommand = text.trimmed().startsWith(QLatin1Char('/')) || text.trimmed().startsWith(QChar(0xFF0F));
            if (m_said.size() == since && !panelCommand)
                return fail(QStringLiteral("not_taken"), QStringLiteral("助手没有接收这条输入。"));
            waitForAssistant(since, timeoutMs, done);
        }, [fail] { fail(QStringLiteral("assistant_busy"), QStringLiteral("助手一直在忙。")); });
        return;
    }
    if (name == QStringLiteral("test.press")) {
        const QString title = arguments.value(QStringLiteral("button")).toString();
        const int since = m_said.size();
        if (!ball->clickCardAction(title)) return fail(QStringLiteral("no_button"), QStringLiteral("没有可以按的“%1”。").arg(title));
        waitForAssistant(since, timeoutMs, done);
        return;
    }
    if (name == QStringLiteral("test.quick")) {
        const QString id = arguments.value(QStringLiteral("id")).toString();
        if (!ball->quickActionIds().contains(id))
            return fail(QStringLiteral("no_quick_action"),
                        QStringLiteral("现在没有这个快捷操作，可用的有：") + ball->quickActionIds().join(QStringLiteral("、")));
        if (!ball->expanded()) ball->expand();
        whenIdle(15000, [this, id, timeoutMs, done] {
            const int since = m_said.size();
            if (AssistantBall* ball = m_window ? m_window->assistantBall() : nullptr) ball->triggerQuickAction(id);
            waitForAssistant(since, timeoutMs, done);
        }, [fail] { fail(QStringLiteral("assistant_busy"), QStringLiteral("助手一直在忙。")); });
        return;
    }
    fail(QStringLiteral("unknown_tool"), QStringLiteral("没有这个测试工具：") + name);
}

bool McpServer::assistantIdle() const
{
    AssistantBall* ball = m_window ? m_window->assistantBall() : nullptr;
    return ball && !ball->working() && !m_window->documentBusy() && !m_window->assistantBusy();
}

void McpServer::whenIdle(int timeoutMs, const std::function<void()>& action, const std::function<void()>& timedOut)
{
    if (assistantIdle()) {
        action();
        return;
    }
    auto* timer = new QTimer(this);
    auto elapsed = std::make_shared<int>(0);
    connect(timer, &QTimer::timeout, this, [this, timer, elapsed, timeoutMs, action, timedOut] {
        *elapsed += 100;
        const bool idle = assistantIdle();
        if (!idle && *elapsed < timeoutMs) return;
        timer->deleteLater();
        if (idle) action();
        else timedOut();
    });
    timer->start(100);
}

void McpServer::waitForAssistant(int since, int timeoutMs, const std::function<void(const QJsonObject&)>& done)
{
    auto* timer = new QTimer(this);
    auto elapsed = std::make_shared<int>(0);
    auto idleTicks = std::make_shared<int>(0);
    connect(timer, &QTimer::timeout, this, [this, timer, elapsed, idleTicks, since, timeoutMs, done] {
        *elapsed += 250;
        AssistantBall* ball = m_window ? m_window->assistantBall() : nullptr;
        bool confirm = false;
        if (ball)
            for (QPushButton* button : ball->findChildren<QPushButton*>()) {
                const QString label = button->text();
                confirm = confirm || ((label == QStringLiteral("执行") || label == QStringLiteral("确认执行")
                                       || label == QStringLiteral("全部执行") || label == QStringLiteral("逐条执行")
                                       || label == QStringLiteral("新建文档并写入"))
                                      && button->isEnabled() && !button->isHidden());
            }
        const bool idle = assistantIdle();
        *idleTicks = idle ? *idleTicks + 1 : 0;
        // Idle for a second (a retry or a follow-up has had time to start), or waiting for the person.
        const bool settled = *idleTicks >= 4 || confirm;
        if (!settled && *elapsed < timeoutMs) return;
        timer->deleteLater();
        QJsonObject report = assistantReport(since);
        report.insert(QStringLiteral("ok"), settled);
        report.insert(QStringLiteral("waitingForConfirmation"), confirm);
        report.insert(QStringLiteral("timedOut"), !settled);
        report.insert(QStringLiteral("seconds"), *elapsed / 1000.0);
        done(toolResult(report, !settled));
    });
    timer->start(250);
}

QJsonObject McpServer::assistantReport(int since) const
{
    QJsonArray said;
    for (int i = qMax(0, since); i < m_said.size(); ++i) said.append(m_said[i]);
    QStringList buttons;
    if (AssistantBall* ball = m_window ? m_window->assistantBall() : nullptr)
        for (QPushButton* button : ball->findChildren<QPushButton*>()) {
            const QString kind = button->objectName();
            if ((kind == QStringLiteral("assistantPrimary") || kind == QStringLiteral("assistantSecondary"))
                && button->isEnabled() && !button->isHidden() && !buttons.contains(button->text()))
                buttons << button->text();
        }
    if (AssistantBall* ball = m_window ? m_window->assistantBall() : nullptr) {
        buttons.append(ball->overflowActionLabels());
        buttons.removeDuplicates();
    }
    QJsonObject report = stateReport();
    report.insert(QStringLiteral("said"), said);
    report.insert(QStringLiteral("buttons"), QJsonArray::fromStringList(buttons));
    // What the model itself answered for the last office task, so a failed test shows
    // whether the model or the program got it wrong.
    if (m_window) report.insert(QStringLiteral("lastTaskAnswer"), m_window->lastTaskAnswer().left(8000));
    return report;
}

QJsonObject McpServer::stateReport() const
{
    if (!m_window) return failureJson(QStringLiteral("no_window"), QStringLiteral("窗口已关闭。"));
    QJsonObject state{{QStringLiteral("documentOpened"), m_window->documentOpened()},
                      {QStringLiteral("document"), m_window->openedDocumentPath()},
                      {QStringLiteral("documentBusy"), m_window->documentBusy()},
                      {QStringLiteral("conversation"), m_window->conversation().id},
                      {QStringLiteral("conversationMessages"), int(m_window->conversation().messages.size())},
                      {QStringLiteral("slideshow"), m_window->slideshowActive()},
                      {QStringLiteral("editorRequests"), m_window->editorRequestLog()}};
    const WritingFeel feel = m_window->writingFeel();
    state.insert(QStringLiteral("writingFeel"), QJsonObject{{QStringLiteral("typing"), feel.typing},
                                                            {QStringLiteral("toolbar"), feel.toolbar},
                                                            {QStringLiteral("markdown"), feel.markdown},
                                                            {QStringLiteral("focus"), feel.focus},
                                                            {QStringLiteral("typewriter"), feel.typewriter},
                                                            {QStringLiteral("motion"), feel.motion},
                                                            {QStringLiteral("reducedMotion"), feel.reducedMotion}});
    if (LocalAssistant* ai = m_window->localAssistant())
        state.insert(QStringLiteral("ai"), QJsonObject{{QStringLiteral("state"), aiStateName(ai->state())},
                                                       {QStringLiteral("model"), ai->model()},
                                                       {QStringLiteral("builtin"), ai->builtin()},
                                                       {QStringLiteral("modelKey"), ai->currentModelKey()},
                                                       {QStringLiteral("backend"), ai->cloud() ? QStringLiteral("cloud")
                                                                                    : ai->builtin() ? QStringLiteral("builtin")
                                                                                                    : QStringLiteral("ollama")},
                                                       {QStringLiteral("tokensPerSecond"), ai->lastSpeed()}});
    if (AssistantBall* ball = m_window->assistantBall()) {
        state.insert(QStringLiteral("working"), ball->working() || m_window->assistantBusy());
        state.insert(QStringLiteral("quickActions"), QJsonArray::fromStringList(ball->quickActionIds()));
        state.insert(QStringLiteral("lastMessage"), ball->lastMessageText());
    }
    // The look a draft went in with: what the document's title, headings and body should show.
    if (const StylePack* pack = findStylePack(m_window->documentStyleId())) {
        const DocumentStyle style = documentStyle(*pack);
        state.insert(QStringLiteral("documentStyle"),
                     QJsonObject{{QStringLiteral("id"), pack->id}, {QStringLiteral("name"), pack->name},
                                 {QStringLiteral("primary"), style.palette.primary}, {QStringLiteral("accent"), style.palette.accent},
                                 {QStringLiteral("titleAlign"), pack->titleAlign}, {QStringLiteral("titleSize"), pack->titleSize},
                                 {QStringLiteral("headingSize"), pack->headingSize}, {QStringLiteral("bodySize"), pack->bodySize},
                                 {QStringLiteral("headingFont"), pack->headingFont}, {QStringLiteral("bodyFont"), pack->bodyFont}});
    }
    return state;
}

} // namespace openoffice
