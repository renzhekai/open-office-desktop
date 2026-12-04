#pragma once

#include "ui/theme_tokens.h"

#include <QAbstractButton>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QWidget>

class QLabel;
class QVBoxLayout;
class QVariantAnimation;

namespace openoffice {

// A "new document" card on the home page: a small preview of the kind (lines, a grid, a
// slide), its badge (DOCX / XLSX / PPTX) in the kind's colour, a title, one line about it and a
// round "+". It lifts a little under the mouse. Clicking it is the card's action.
class CreateCard final : public QAbstractButton {
    Q_OBJECT
public:
    enum class Kind { Text, Spreadsheet, Presentation };
    CreateCard(Kind kind, const QString& title, const QString& description, QWidget* parent = nullptr);
    // 0 before it has come in, 1 in place (it fades in and rises into place).
    void setEntrance(double entrance);
    double entrance() const { return m_entrance; }
    void setDark(bool dark);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    void animateHover(bool on);
    Kind m_kind;
    QString m_description;
    bool m_dark = false;
    double m_lift = 0; // 0 resting, 1 lifted
    double m_entrance = 1;
    QVariantAnimation* m_hover = nullptr;
};

// The documents opened or saved on this computer, newest first: the real ones only (none
// until a document has been opened), each a row that opens it again.
struct RecentDocument {
    QString path;
    QDateTime opened;
};
QList<RecentDocument> recentDocuments();     // the ones that still exist
void rememberDocument(const QString& path);  // put first, keep at most 12
void forgetDocument(const QString& path);

class RecentRow final : public QAbstractButton {
    Q_OBJECT
public:
    RecentRow(const RecentDocument& document, QWidget* parent = nullptr);
    // 0 before it has come in, 1 in place (it fades in and rises into place).
    void setEntrance(double entrance);
    double entrance() const { return m_entrance; }
    QString path() const { return m_document.path; }
    void setDark(bool dark);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    RecentDocument m_document;
    bool m_dark = false;
    bool m_hovered = false;
    double m_entrance = 1;
};

// The home page coming in: the cards and recent rows (CreateCard, RecentRow) fade in and rise
// into place one after another. Nothing moves with reduced motion.
void playHomeEntrance(const QList<QWidget*>& items);

} // namespace openoffice
