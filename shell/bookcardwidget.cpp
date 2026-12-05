/*
    SPDX-FileCopyrightText: 2026 Okular Developers

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "bookcardwidget.h"

#include "covermanager.h"

#include <KIO/OpenFileManagerWindowJob>
#include <KLocalizedString>

#include <QContextMenuEvent>
#include <QEvent>
#include <QFileInfo>
#include <QFont>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QProgressBar>
#include <QScopedValueRollback>
#include <QUrl>
#include <QVBoxLayout>

namespace
{
constexpr QSize kCoverLogicalSize(172, 236);

QString elideForOneLine(const QString &text, const QFont &font, int width)
{
    const QFontMetrics fm(font);
    const QString cleaned = text.simplified();
    if (cleaned.isEmpty()) {
        return i18n("Untitled");
    }
    return fm.elidedText(cleaned, Qt::ElideRight, width);
}
} // namespace

BookCardWidget::BookCardWidget(const LibraryDatabase::Book &book, QWidget *parent)
    : QFrame(parent)
    , m_book(book)
{
    setObjectName(QStringLiteral("BookCardWidget_%1").arg(book.id));
    setFrameShape(QFrame::NoFrame);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    setFixedWidth(cardWidth());
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(6);

    m_coverLabel = new QLabel(this);
    m_coverLabel->setObjectName(QStringLiteral("bookCoverLabel"));
    m_coverLabel->setFixedSize(kCoverLogicalSize);
    m_coverLabel->setAlignment(Qt::AlignCenter);
    rootLayout->addWidget(m_coverLabel, 0, Qt::AlignHCenter);

    m_titleLabel = new QLabel(this);
    m_titleLabel->setObjectName(QStringLiteral("bookTitleLabel"));
    QFont titleFont = m_titleLabel->font();
    titleFont.setBold(false);
    titleFont.setPointSize(qMax(9, titleFont.pointSize()));
    m_titleLabel->setFont(titleFont);
    m_titleLabel->setFixedWidth(m_coverLabel->width());
    m_titleLabel->setWordWrap(false);
    m_titleLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_titleLabel->setFixedHeight(QFontMetrics(titleFont).lineSpacing());
    rootLayout->addWidget(m_titleLabel);
    m_titleLabel->hide();

    m_authorLabel = new QLabel(this);
    m_authorLabel->setObjectName(QStringLiteral("bookAuthorLabel"));
    QFont authorFont = m_authorLabel->font();
    authorFont.setPointSize(qMax(8, authorFont.pointSize() - 1));
    m_authorLabel->setFont(authorFont);
    m_authorLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_authorLabel->hide();
    rootLayout->addWidget(m_authorLabel);

    auto *statusRow = new QHBoxLayout();
    statusRow->setContentsMargins(0, 2, 0, 0);
    statusRow->setSpacing(6);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("bookStatusLabel"));
    QFont statusFont = m_statusLabel->font();
    statusFont.setPointSize(qMax(7, statusFont.pointSize() - 2));
    statusFont.setBold(false);
    m_statusLabel->setFont(statusFont);
    m_statusLabel->setAlignment(Qt::AlignCenter);

    m_percentLabel = new QLabel(this);
    m_percentLabel->setObjectName(QStringLiteral("bookPercentageLabel"));
    QFont pctFont = m_percentLabel->font();
    pctFont.setPointSize(qMax(8, pctFont.pointSize() - 1));
    pctFont.setBold(false);
    m_percentLabel->setFont(pctFont);
    m_percentLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    statusRow->addWidget(m_statusLabel, 0, Qt::AlignLeft);
    statusRow->addStretch(1);
    statusRow->addWidget(m_percentLabel, 0, Qt::AlignRight);
    rootLayout->addLayout(statusRow);
    m_statusLabel->hide();

    m_progressBar = new QProgressBar(this);
    m_progressBar->setObjectName(QStringLiteral("bookProgressBar"));
    m_progressBar->setRange(0, 100);
    m_progressBar->setTextVisible(false);
    m_progressBar->setFixedHeight(6);
    m_progressBar->hide();
    rootLayout->addWidget(m_progressBar);

    refreshDisplay();
}

qint64 BookCardWidget::bookId() const
{
    return m_book.id;
}

const LibraryDatabase::Book &BookCardWidget::book() const
{
    return m_book;
}

void BookCardWidget::setBook(const LibraryDatabase::Book &book)
{
    m_book = book;
    setObjectName(QStringLiteral("BookCardWidget_%1").arg(book.id));
    refreshDisplay();
}

int BookCardWidget::completionPercentage(const LibraryDatabase::Book &book)
{
    if (book.readingStatus == LibraryDatabase::ReadingStatus::Finished) {
        return 100;
    }
    if (book.totalLeafSections > 0) {
        return qBound(0, qRound((book.readLeafSections * 100.0) / book.totalLeafSections), 100);
    }
    if (book.readingStatus == LibraryDatabase::ReadingStatus::Unread) {
        return 0;
    }
    if (book.readingStatus == LibraryDatabase::ReadingStatus::Reading && book.pageCount > 0 && book.pageNumber > 0) {
        return qBound(0, qRound((book.pageNumber * 100.0) / book.pageCount), 100);
    }
    return 0;
}

QString BookCardWidget::readingStatusText(LibraryDatabase::ReadingStatus status)
{
    switch (status) {
    case LibraryDatabase::ReadingStatus::Unread:
        return i18n("Not Started");
    case LibraryDatabase::ReadingStatus::Reading:
        return i18n("In Progress");
    case LibraryDatabase::ReadingStatus::Finished:
        return i18n("Completed");
    }
    return i18n("Not Started");
}

QLabel *BookCardWidget::coverLabel() const
{
    return m_coverLabel;
}

QLabel *BookCardWidget::titleLabel() const
{
    return m_titleLabel;
}

QLabel *BookCardWidget::percentageLabel() const
{
    return m_percentLabel;
}

QProgressBar *BookCardWidget::progressBar() const
{
    return m_progressBar;
}

QLabel *BookCardWidget::statusLabel() const
{
    return m_statusLabel;
}

void BookCardWidget::refreshDisplay()
{
    const QString rawTitle = m_book.title.trimmed().isEmpty() ? QFileInfo(m_book.path).completeBaseName() : m_book.title.trimmed();
    const QString displayTitle = rawTitle.isEmpty() ? i18n("Untitled") : rawTitle;
    const int textWidth = m_coverLabel->width();
    m_titleLabel->setText(elideForOneLine(displayTitle, m_titleLabel->font(), textWidth));

    if (m_book.fileMissing) {
        m_authorLabel->setText(i18n("File missing"));
    } else if (!m_book.author.trimmed().isEmpty()) {
        m_authorLabel->setText(QFontMetrics(m_authorLabel->font()).elidedText(m_book.author.trimmed(), Qt::ElideRight, textWidth));
    } else {
        m_authorLabel->setText(CoverManager::formatBadgeForMime(m_book.mimeType));
    }

    const int pct = completionPercentage(m_book);
    m_percentLabel->setText(QStringLiteral("%1%").arg(pct));
    m_progressBar->setValue(pct);

    const QString statusText = readingStatusText(m_book.readingStatus);
    m_statusLabel->setText(statusText);

    QString badgeBg;
    QString badgeFg;
    switch (m_book.readingStatus) {
    case LibraryDatabase::ReadingStatus::Unread:
        badgeBg = QStringLiteral("rgba(128, 128, 128, 0.16)");
        badgeFg = palette().color(QPalette::WindowText).name();
        break;
    case LibraryDatabase::ReadingStatus::Reading:
        badgeBg = QStringLiteral("rgba(41, 128, 185, 0.18)");
        badgeFg = QStringLiteral("#2980b9");
        break;
    case LibraryDatabase::ReadingStatus::Finished:
        badgeBg = QStringLiteral("rgba(39, 174, 96, 0.18)");
        badgeFg = QStringLiteral("#27ae60");
        break;
    }
    m_statusLabel->setStyleSheet(
        QStringLiteral("QLabel { background-color: %1; color: %2; border-radius: 4px; padding: 2px 6px; }").arg(badgeBg, badgeFg));

    QStringList tipLines;
    tipLines << displayTitle;
    if (!m_book.author.trimmed().isEmpty()) {
        tipLines << m_book.author.trimmed();
    }
    if (m_book.totalLeafSections > 0) {
        tipLines << i18n("%1 of %2 sections read (%3%)", m_book.readLeafSections, m_book.totalLeafSections, pct);
    } else if (m_book.pageCount > 0 && m_book.pageNumber > 0) {
        tipLines << i18n("Page %1 of %2 (%3%)", m_book.pageNumber, m_book.pageCount, pct);
    } else {
        tipLines << QStringLiteral("%1 — %2%").arg(statusText).arg(pct);
    }
    if (m_book.fileMissing) {
        tipLines << i18n("Warning: Document file not found at %1", m_book.path);
    } else if (!m_book.path.isEmpty()) {
        tipLines << m_book.path;
    }
    setToolTip(tipLines.join(QLatin1Char('\n')));

    refreshCover();
    updateCardStyle();
}

void BookCardWidget::refreshCover()
{
    const QString coverKey = QStringLiteral("%1|%2|%3|%4").arg(m_book.coverPath, m_book.title, m_book.author, m_book.mimeType);
    if (coverKey == m_cachedCoverKey && !m_coverLabel->pixmap(Qt::ReturnByValue).isNull()) {
        return;
    }
    m_cachedCoverKey = coverKey;
    const QString title = m_book.title.trimmed().isEmpty() ? QFileInfo(m_book.path).completeBaseName() : m_book.title.trimmed();
    const QPixmap pix = CoverManager::loadOrFallbackCover(m_book.coverPath, title, m_book.author, m_book.mimeType, kCoverLogicalSize, devicePixelRatioF());
    m_coverLabel->setPixmap(pix);
}

void BookCardWidget::updateCardStyle()
{
    if (m_updatingStyle) {
        return;
    }
    QScopedValueRollback<bool> guard(m_updatingStyle, true);

    const QPalette pal = palette();
    const QColor accentColor = pal.color(QPalette::Highlight);
    const QColor trackColor = pal.color(QPalette::Window);
    const QColor authorColor = pal.color(QPalette::PlaceholderText);

    setStyleSheet(QStringLiteral("BookCardWidget { background: transparent; border: none; }"));

    m_authorLabel->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(m_book.fileMissing ? QStringLiteral("#c0392b") : authorColor.name()));
    m_percentLabel->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(authorColor.name()));

    m_progressBar->setStyleSheet(
        QStringLiteral("QProgressBar { background-color: %1; border: none; border-radius: 3px; }"
                       "QProgressBar::chunk { background-color: %2; border-radius: 3px; }")
            .arg(trackColor.name(), m_book.readingStatus == LibraryDatabase::ReadingStatus::Finished ? QStringLiteral("#27ae60") : accentColor.name()));
}

void BookCardWidget::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_pressed = true;
        event->accept();
        return;
    }
    QFrame::mousePressEvent(event);
}

void BookCardWidget::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && m_pressed) {
        m_pressed = false;
        if (rect().contains(event->position().toPoint())) {
            Q_EMIT clicked(m_book.id);
        }
        event->accept();
        return;
    }
    QFrame::mouseReleaseEvent(event);
}

void BookCardWidget::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space) {
        Q_EMIT clicked(m_book.id);
        event->accept();
        return;
    }
    QFrame::keyPressEvent(event);
}

void BookCardWidget::enterEvent(QEnterEvent *event)
{
    m_hovered = true;
    updateCardStyle();
    QFrame::enterEvent(event);
}

void BookCardWidget::leaveEvent(QEvent *event)
{
    m_hovered = false;
    m_pressed = false;
    updateCardStyle();
    QFrame::leaveEvent(event);
}

void BookCardWidget::contextMenuEvent(QContextMenuEvent *event)
{
    QMenu menu(this);
    QAction *openAction = menu.addAction(QIcon::fromTheme(QStringLiteral("document-open")), i18n("&Open Book"));
    connect(openAction, &QAction::triggered, this, [this]() { Q_EMIT clicked(m_book.id); });

    QAction *folderAction = menu.addAction(QIcon::fromTheme(QStringLiteral("document-open-folder")), i18n("Open Containing &Folder"));
    folderAction->setEnabled(!m_book.path.isEmpty() && QFileInfo::exists(m_book.path));
    connect(folderAction, &QAction::triggered, this, [this]() { KIO::highlightInFileManager({QUrl::fromLocalFile(m_book.path)}); });

    menu.addSeparator();
    QAction *removeAction = menu.addAction(QIcon::fromTheme(QStringLiteral("edit-delete")), i18n("&Remove from Library"));
    connect(removeAction, &QAction::triggered, this, [this]() { Q_EMIT removeRequested(m_book.id); });

    menu.exec(event->globalPos());
}

void BookCardWidget::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::PaletteChange && !m_updatingStyle) {
        refreshDisplay();
    }
    QFrame::changeEvent(event);
}

#include "moc_bookcardwidget.cpp"
