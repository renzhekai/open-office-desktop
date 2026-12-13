#pragma once

#include "ui/theme_tokens.h"
#include "ui/spring_physics.h"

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
public:
    enum class Kind { Text, Spreadsheet, Presentation };
    CreateCard(Kind kind, const QString& title, const QString& description, QWidget* parent = nullptr);
    void setDark(bool dark);
    void playEntrance(int delayMs);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    // Any move over the card also counts as being under the mouse: a lost enter (or a stray
    // leave) must not leave it flat while the pointer is on it.
    void mouseMoveEvent(QMouseEvent* event) override;
    bool m_hovered = false;
    Spring2DAnimator m_jelly{kSpringBounce};
    QVariantAnimation* m_enter = nullptr;
    QTimer m_delay;
    double m_entrance = 1, m_sx = 1, m_sy = 1;
    void animateHover(bool on);
    Kind m_kind;
    QString m_description;
    bool m_dark = false;
    double m_lift = 0; // 0 resting, 1 lifted
    QVariantAnimation* m_hover = nullptr;
};

// The documents opened or saved on this computer, newest first: the real ones only (none
// until a document has been opened), each a row that opens it again.
struct RecentDocument {
    QString path;
    QDateTime opened;
    bool pinned = false;
};
QList<RecentDocument> recentDocuments();
bool isPinnedDocument(const QString& path);
void togglePinnedDocument(const QString& path);
void rememberDocument(const QString& path);
void forgetDocument(const QString& path);

class RecentRow final : public QAbstractButton {
public:
    RecentRow(const RecentDocument& document, QWidget* parent = nullptr);
    QString path() const { return m_document.path; }
    QAbstractButton* pinButton() const { return m_pin; }
    void setDark(bool dark);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    RecentDocument m_document;
    QAbstractButton* m_pin = nullptr;
    bool m_dark = false;
    bool m_hovered = false;
};

} // namespace openoffice
