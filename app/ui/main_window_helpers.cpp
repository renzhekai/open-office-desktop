#include "main_window_helpers.h"

#include "assistant/assistant_tasks.h"
#include "assistant/markdown_html.h"
#include "assistant/chinese_guard.h"

#include <QFileInfo>
#include <QRegularExpression>

namespace openoffice {

extern const QString draftWarningPrefix = QStringLiteral("\n\n> 提示：以上草稿包含原文未提供的新数字（");

QString kindName(DocumentKind kind)
{
    switch (kind) {
    case DocumentKind::Text: return QStringLiteral("DOCX 文档");
    case DocumentKind::Spreadsheet: return QStringLiteral("XLSX 表格");
    case DocumentKind::Presentation: return QStringLiteral("PPTX 演示");
    case DocumentKind::Pdf: return QStringLiteral("PDF 文档");
    default: return QStringLiteral("未知格式");
    }
}

QString extensionFor(DocumentKind kind)
{
    switch (kind) {
    case DocumentKind::Spreadsheet: return QStringLiteral("xlsx");
    case DocumentKind::Presentation: return QStringLiteral("pptx");
    case DocumentKind::Pdf: return QStringLiteral("pdf");
    default: return QStringLiteral("docx");
    }
}

bool sameFile(const QString& first, const QString& second)
{
    if (first.isEmpty() || second.isEmpty()) return false;
    const QString a = QFileInfo(first).canonicalFilePath();
    return !a.isEmpty() && a.compare(QFileInfo(second).canonicalFilePath(), Qt::CaseInsensitive) == 0;
}

QString draftWarning(const QString& draft, const QString& material)
{
    const auto numbers = unverifiedDraftNumbers(draft, material);
    return numbers.isEmpty() ? QString() : draftWarningPrefix + numbers.join("、") + "），插入前请核对。";
}

QString usableDraft(const QString& text)
{
    const auto draft = sanitizeInsertedText(text.section(draftWarningPrefix, 0, 0));
    static const QRegularExpression notice(
        "^(?:实际未修改|已取消|没有改动|请先|本轮尝试执行操作未成功|好的，已取消|操作失败|无法执行|"
        "已按|已将|已为|已完成|已把|已替|已帮|已给|已设|已改|已调|已更|已插|已删|已清|已排|已应用|已执行|已统一|已添加|已生成|已美化)");
    static const QRegularExpression heading(R"((?:^|\n)#{1,6}\s+\S)");
    if (draft.isEmpty() || draft.size() > 20000 || isClarifyingReply(text) || isClarifyingReply(draft)
        || notice.match(draft).hasMatch() || draft.contains("【执行核对】")) return {};
    if (heading.match(draft).hasMatch()) return draft;
    if (draft.endsWith("？") || draft.endsWith("?")) return {};
    return draft.size() >= 80 || (draft.size() >= 40 && draft.contains('\n')) ? draft : QString();
}

} // namespace openoffice
