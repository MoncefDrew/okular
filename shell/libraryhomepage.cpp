/*
    SPDX-FileCopyrightText: 2026 Okular Developers

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "libraryhomepage.h"

#include "bookcardwidget.h"

#include <KIconLoader>
#include <KLocalizedString>

#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QComboBox>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QResizeEvent>
#include <QScopedValueRollback>
#include <QSet>
#include <QScrollArea>
#include <QVBoxLayout>

#include <algorithm>

namespace
{
constexpr int kPageHorizontalMargin = 28;
constexpr int kCardSpacing = 16;
} // namespace

class ActivityChartWidget final : public QWidget
{
public:
    explicit ActivityChartWidget(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setObjectName(QStringLiteral("readingActivityChart"));
        setAccessibleName(i18n("Pages read over time"));
        setMinimumHeight(190);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    void setPoints(const QList<LibraryDatabase::ActivityPoint> &points)
    {
        m_points = points;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF plot = QRectF(rect()).adjusted(42, 12, -8, -30);
        if (plot.width() <= 0 || plot.height() <= 0 || m_points.isEmpty()) {
            return;
        }

        const QPalette pal = palette();
        const QColor textColor = pal.color(QPalette::PlaceholderText);
        const QColor gridColor = pal.color(QPalette::Mid);
        const QColor barColor = pal.color(QPalette::Highlight);
        const int maximum = qMax(1, std::max_element(m_points.cbegin(), m_points.cend(), [](const auto &a, const auto &b) {
                                        return a.pagesRead < b.pagesRead;
                                    })->pagesRead);
        painter.setFont(font());
        painter.setPen(textColor);

        for (int line = 0; line <= 3; ++line) {
            const qreal y = plot.bottom() - plot.height() * line / 3.0;
            painter.setPen(QPen(gridColor, 1, Qt::DotLine));
            painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
            painter.setPen(textColor);
            painter.drawText(QRectF(0, y - 8, 34, 16), Qt::AlignRight | Qt::AlignVCenter, QString::number(qRound(maximum * line / 3.0)));
        }

        const qreal slotWidth = plot.width() / m_points.size();
        const qreal barWidth = qMax(3.0, qMin(24.0, slotWidth * 0.56));
        for (int i = 0; i < m_points.size(); ++i) {
            const auto &point = m_points.at(i);
            const qreal barHeight = plot.height() * point.pagesRead / maximum;
            const QRectF bar(plot.left() + i * slotWidth + (slotWidth - barWidth) / 2.0,
                             plot.bottom() - barHeight,
                             barWidth,
                             qMax(2.0, barHeight));
            QColor fill = barColor;
            fill.setAlpha(210);
            painter.setPen(Qt::NoPen);
            painter.setBrush(fill);
            painter.drawRoundedRect(bar, 3, 3);

            const bool showLabel = m_points.size() <= 12 || (i % (m_points.size() <= 24 ? 3 : 5) == 0) || i == m_points.size() - 1;
            if (showLabel) {
                painter.setPen(textColor);
                painter.drawText(QRectF(plot.left() + i * slotWidth - slotWidth / 2.0,
                                        plot.bottom() + 6,
                                        slotWidth * 2,
                                        20),
                                 Qt::AlignHCenter | Qt::AlignTop,
                                 point.label);
            }
        }
    }

private:
    QList<LibraryDatabase::ActivityPoint> m_points;
};

LibraryHomePage::LibraryHomePage(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("LibraryHomePage"));
    setAcceptDrops(true);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    // Application header
    m_headerBar = new QFrame(this);
    m_headerBar->setObjectName(QStringLiteral("homeHeaderBar"));
    m_headerBar->setFrameShape(QFrame::NoFrame);
    auto *headerLayout = new QHBoxLayout(m_headerBar);
    headerLayout->setContentsMargins(kPageHorizontalMargin, 16, kPageHorizontalMargin, 16);
    headerLayout->setSpacing(14);

    m_appIconLabel = new QLabel(m_headerBar);
    m_appIconLabel->setFixedSize(40, 40);
    m_appIconLabel->setPixmap(QIcon::fromTheme(QStringLiteral("okular")).pixmap(40, 40));
    headerLayout->addWidget(m_appIconLabel);

    auto *brandLayout = new QVBoxLayout();
    brandLayout->setContentsMargins(0, 0, 0, 0);
    brandLayout->setSpacing(1);

    m_appTitleLabel = new QLabel(i18n("Okular"), m_headerBar);
    m_appTitleLabel->setObjectName(QStringLiteral("appTitleLabel"));
    QFont brandFont = m_appTitleLabel->font();
    brandFont.setPointSize(qMax(13, brandFont.pointSize() + 4));
    brandFont.setBold(true);
    m_appTitleLabel->setFont(brandFont);

    m_appSubtitleLabel = new QLabel(i18n("Personal Book Library"), m_headerBar);
    m_appSubtitleLabel->setObjectName(QStringLiteral("appSubtitleLabel"));
    QFont subFont = m_appSubtitleLabel->font();
    subFont.setPointSize(qMax(8, subFont.pointSize() - 1));
    m_appSubtitleLabel->setFont(subFont);

    brandLayout->addWidget(m_appTitleLabel);
    brandLayout->addWidget(m_appSubtitleLabel);
    headerLayout->addLayout(brandLayout);
    headerLayout->addStretch(1);

    m_backToReaderButton = new QPushButton(QIcon::fromTheme(QStringLiteral("go-next")), i18n("Back to Reader"), m_headerBar);
    m_backToReaderButton->setObjectName(QStringLiteral("backToReaderButton"));
    m_backToReaderButton->setVisible(false);
    connect(m_backToReaderButton, &QPushButton::clicked, this, &LibraryHomePage::returnToReaderClicked);
    headerLayout->addWidget(m_backToReaderButton);

    m_openFileButton = new QPushButton(QIcon::fromTheme(QStringLiteral("document-open")), i18n("Open File…"), m_headerBar);
    m_openFileButton->setObjectName(QStringLiteral("openFileButton"));
    connect(m_openFileButton, &QPushButton::clicked, this, &LibraryHomePage::openFileClicked);
    headerLayout->addWidget(m_openFileButton);

    m_addBookButton = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), i18n("Add Book…"), m_headerBar);
    m_addBookButton->setObjectName(QStringLiteral("addBookButton"));
    connect(m_addBookButton, &QPushButton::clicked, this, &LibraryHomePage::addBookClicked);
    headerLayout->addWidget(m_addBookButton);

    mainLayout->addWidget(m_headerBar);

    // Scrollable main content
    m_scrollArea = new QScrollArea(this);
    m_scrollArea->setWidgetResizable(true);
    m_scrollArea->setFrameShape(QFrame::NoFrame);
    m_scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    m_scrollContent = new QWidget(m_scrollArea);
    auto *bodyLayout = new QVBoxLayout(m_scrollContent);
    bodyLayout->setContentsMargins(kPageHorizontalMargin, 22, kPageHorizontalMargin, 28);
    bodyLayout->setSpacing(24);

    // Reading activity and library statistics
    m_dashboardSection = new QWidget(m_scrollContent);
    m_dashboardSection->setObjectName(QStringLiteral("readingStatisticsDashboard"));
    auto *dashboardLayout = new QVBoxLayout(m_dashboardSection);
    dashboardLayout->setContentsMargins(0, 0, 0, 0);
    dashboardLayout->setSpacing(14);

    auto *dashboardTitle = new QLabel(i18n("Reading Statistics"), m_dashboardSection);
    dashboardTitle->setObjectName(QStringLiteral("readingStatisticsTitle"));
    QFont dashboardTitleFont = dashboardTitle->font();
    dashboardTitleFont.setPointSize(qMax(13, dashboardTitleFont.pointSize() + 3));
    dashboardTitleFont.setBold(true);
    dashboardTitle->setFont(dashboardTitleFont);
    dashboardLayout->addWidget(dashboardTitle);

    auto createMetricCard = [this](const QString &title, const QString &valueName, QList<QLabel *> &valueLabels) {
        auto *card = new QFrame(m_dashboardSection);
        card->setObjectName(QStringLiteral("dashboardMetricCard"));
        auto *layout = new QVBoxLayout(card);
        layout->setContentsMargins(14, 12, 14, 12);
        layout->setSpacing(5);
        auto *titleLabel = new QLabel(title, card);
        titleLabel->setObjectName(valueName + QStringLiteral("Title"));
        auto *valueLabel = new QLabel(QStringLiteral("0"), card);
        valueLabel->setObjectName(valueName);
        QFont valueFont = valueLabel->font();
        valueFont.setPointSize(qMax(15, valueFont.pointSize() + 5));
        valueFont.setBold(true);
        valueLabel->setFont(valueFont);
        layout->addWidget(titleLabel);
        layout->addWidget(valueLabel);
        valueLabels.append(valueLabel);
        return card;
    };

    auto *activityValuesRow = new QHBoxLayout();
    activityValuesRow->setSpacing(10);
    activityValuesRow->addWidget(createMetricCard(i18n("Pages today"), QStringLiteral("dashboardPagesTodayValue"), m_readingActivityValues));
    activityValuesRow->addWidget(createMetricCard(i18n("This week"), QStringLiteral("dashboardPagesThisWeekValue"), m_readingActivityValues));
    activityValuesRow->addWidget(createMetricCard(i18n("This month"), QStringLiteral("dashboardPagesThisMonthValue"), m_readingActivityValues));
    activityValuesRow->addWidget(createMetricCard(i18n("This year"), QStringLiteral("dashboardPagesThisYearValue"), m_readingActivityValues));
    dashboardLayout->addLayout(activityValuesRow);

    auto *activityPanel = new QFrame(m_dashboardSection);
    activityPanel->setObjectName(QStringLiteral("activityGraphPanel"));
    auto *activityPanelLayout = new QVBoxLayout(activityPanel);
    activityPanelLayout->setContentsMargins(16, 12, 16, 12);
    activityPanelLayout->setSpacing(6);
    auto *activityHeader = new QHBoxLayout();
    auto *activityTitle = new QLabel(i18n("Pages Read"), activityPanel);
    activityTitle->setToolTip(i18n("Pages are counted when you mark a chapter or section as read."));
    QFont activityTitleFont = activityTitle->font();
    activityTitleFont.setBold(true);
    activityTitle->setFont(activityTitleFont);
    activityHeader->addWidget(activityTitle);
    activityHeader->addWidget(m_selectedPeriodPagesLabel = new QLabel(i18n("0 pages"), activityPanel));
    m_selectedPeriodPagesLabel->setObjectName(QStringLiteral("selectedPeriodPagesValue"));
    activityHeader->addStretch(1);
    m_periodSelector = new QComboBox(activityPanel);
    m_periodSelector->setObjectName(QStringLiteral("statisticsPeriodSelector"));
    m_periodSelector->addItems({i18n("Daily"), i18n("Weekly"), i18n("Monthly"), i18n("Yearly")});
    m_periodSelector->setCurrentIndex(1);
    activityHeader->addWidget(m_periodSelector);
    activityPanelLayout->addLayout(activityHeader);

    m_activityChart = new ActivityChartWidget(activityPanel);
    activityPanelLayout->addWidget(m_activityChart);
    dashboardLayout->addWidget(activityPanel);

    connect(m_periodSelector, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
        switch (index) {
        case 0:
            m_selectedPeriod = LibraryDatabase::StatisticsPeriod::Daily;
            break;
        case 2:
            m_selectedPeriod = LibraryDatabase::StatisticsPeriod::Monthly;
            break;
        case 3:
            m_selectedPeriod = LibraryDatabase::StatisticsPeriod::Yearly;
            break;
        default:
            m_selectedPeriod = LibraryDatabase::StatisticsPeriod::Weekly;
            break;
        }
        Q_EMIT statisticsPeriodChanged();
    });

    auto *libraryStatisticsTitle = new QLabel(i18n("Library Statistics"), m_dashboardSection);
    QFont libraryStatsFont = libraryStatisticsTitle->font();
    libraryStatsFont.setPointSize(qMax(11, libraryStatsFont.pointSize() + 1));
    libraryStatsFont.setBold(true);
    libraryStatisticsTitle->setFont(libraryStatsFont);
    dashboardLayout->addWidget(libraryStatisticsTitle);

    auto *libraryStatsGrid = new QGridLayout();
    libraryStatsGrid->setContentsMargins(0, 0, 0, 0);
    libraryStatsGrid->setHorizontalSpacing(10);
    libraryStatsGrid->setVerticalSpacing(10);
    const QList<QPair<QString, QString>> libraryMetrics = {
        {i18n("Total books"), QStringLiteral("dashboardTotalBooksValue")},
        {i18n("Completed"), QStringLiteral("dashboardCompletedBooksValue")},
        {i18n("In progress"), QStringLiteral("dashboardInProgressBooksValue")},
        {i18n("Not started"), QStringLiteral("dashboardNotStartedBooksValue")},
        {i18n("Added in period"), QStringLiteral("dashboardBooksAddedValue")},
        {i18n("Started in period"), QStringLiteral("dashboardBooksStartedValue")},
    };
    for (int i = 0; i < libraryMetrics.size(); ++i) {
        libraryStatsGrid->addWidget(createMetricCard(libraryMetrics.at(i).first, libraryMetrics.at(i).second, m_libraryStatisticValues), i / 3, i % 3);
    }
    dashboardLayout->addLayout(libraryStatsGrid);
    bodyLayout->addWidget(m_dashboardSection);

    // Library title row
    auto *libraryHeaderRow = new QHBoxLayout();
    libraryHeaderRow->setContentsMargins(0, 0, 0, 0);
    libraryHeaderRow->setSpacing(10);

    m_libraryTitleLabel = new QLabel(i18n("My Library"), m_scrollContent);
    m_libraryTitleLabel->setObjectName(QStringLiteral("libraryTitleLabel"));
    QFont libFont = m_libraryTitleLabel->font();
    libFont.setPointSize(qMax(13, libFont.pointSize() + 3));
    libFont.setBold(true);
    m_libraryTitleLabel->setFont(libFont);

    m_bookCountLabel = new QLabel(m_scrollContent);
    m_bookCountLabel->setObjectName(QStringLiteral("bookCountLabel"));

    libraryHeaderRow->addWidget(m_libraryTitleLabel);
    libraryHeaderRow->addWidget(m_bookCountLabel, 0, Qt::AlignVCenter);
    libraryHeaderRow->addStretch(1);
    bodyLayout->addLayout(libraryHeaderRow);

    // Collection grid
    m_collectionContainer = new QWidget(m_scrollContent);
    m_collectionContainer->setObjectName(QStringLiteral("libraryCollectionGrid"));
    m_collectionGrid = new QGridLayout(m_collectionContainer);
    m_collectionGrid->setContentsMargins(0, 0, 0, 0);
    m_collectionGrid->setHorizontalSpacing(kCardSpacing);
    m_collectionGrid->setVerticalSpacing(kCardSpacing);
    bodyLayout->addWidget(m_collectionContainer);

    // Empty state
    m_emptyState = new QWidget(m_scrollContent);
    m_emptyState->setObjectName(QStringLiteral("libraryEmptyState"));
    auto *emptyLayout = new QVBoxLayout(m_emptyState);
    emptyLayout->setContentsMargins(24, 48, 24, 48);
    emptyLayout->setSpacing(12);
    emptyLayout->setAlignment(Qt::AlignCenter);

    auto *emptyIcon = new QLabel(m_emptyState);
    emptyIcon->setPixmap(QIcon::fromTheme(QStringLiteral("okular")).pixmap(KIconLoader::SizeHuge));
    emptyIcon->setAlignment(Qt::AlignCenter);

    auto *emptyHeading = new QLabel(i18n("Your library is empty"), m_emptyState);
    QFont emptyFont = emptyHeading->font();
    emptyFont.setPointSize(qMax(12, emptyFont.pointSize() + 2));
    emptyFont.setBold(true);
    emptyHeading->setFont(emptyFont);
    emptyHeading->setAlignment(Qt::AlignCenter);

    auto *emptyBody = new QLabel(i18n("Add books to build your personal collection, or open any document to start reading."), m_emptyState);
    emptyBody->setWordWrap(true);
    emptyBody->setAlignment(Qt::AlignCenter);

    auto *emptyAddButton = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), i18n("Add Your First Book…"), m_emptyState);
    connect(emptyAddButton, &QPushButton::clicked, this, &LibraryHomePage::addBookClicked);

    emptyLayout->addWidget(emptyIcon);
    emptyLayout->addWidget(emptyHeading);
    emptyLayout->addWidget(emptyBody);
    emptyLayout->addWidget(emptyAddButton, 0, Qt::AlignHCenter);

    bodyLayout->addWidget(m_emptyState);
    bodyLayout->addStretch(1);

    m_scrollArea->setWidget(m_scrollContent);
    mainLayout->addWidget(m_scrollArea, 1);

    updateHeaderStyle();
    rebuildCollectionGrid();
}

void LibraryHomePage::setBooks(const QList<LibraryDatabase::Book> &allBooks, const QList<LibraryDatabase::Book> &recentBooks)
{
    m_allBooks.clear();
    QSet<qint64> addedBookIds;
    for (const LibraryDatabase::Book &recentBook : recentBooks) {
        const auto currentBook = std::find_if(allBooks.cbegin(), allBooks.cend(), [&recentBook](const LibraryDatabase::Book &book) {
            return book.id == recentBook.id;
        });
        if (currentBook != allBooks.cend() && !addedBookIds.contains(currentBook->id)) {
            m_allBooks.append(*currentBook);
            addedBookIds.insert(currentBook->id);
        }
    }
    for (const LibraryDatabase::Book &book : allBooks) {
        if (!addedBookIds.contains(book.id)) {
            m_allBooks.append(book);
            addedBookIds.insert(book.id);
        }
    }
    rebuildCollectionGrid();
}

void LibraryHomePage::setStatistics(const LibraryDatabase::Statistics &statistics)
{
    const QList<int> activityValues = {statistics.pagesToday, statistics.pagesThisWeek, statistics.pagesThisMonth, statistics.pagesThisYear};
    for (int i = 0; i < qMin(activityValues.size(), m_readingActivityValues.size()); ++i) {
        m_readingActivityValues.at(i)->setText(QString::number(activityValues.at(i)));
    }
    const QList<int> libraryValues = {statistics.totalBooks,
                                      statistics.completedBooks,
                                      statistics.inProgressBooks,
                                      statistics.notStartedBooks,
                                      statistics.booksAddedInSelectedPeriod,
                                      statistics.booksStartedInSelectedPeriod};
    for (int i = 0; i < qMin(libraryValues.size(), m_libraryStatisticValues.size()); ++i) {
        m_libraryStatisticValues.at(i)->setText(QString::number(libraryValues.at(i)));
    }
    m_selectedPeriodPagesLabel->setText(i18np("%1 page", "%1 pages", statistics.pagesInSelectedPeriod));
    m_activityChart->setPoints(statistics.activity);
}

LibraryDatabase::StatisticsPeriod LibraryHomePage::selectedStatisticsPeriod() const
{
    return m_selectedPeriod;
}

void LibraryHomePage::updateBook(const LibraryDatabase::Book &book)
{
    bool updated = false;
    for (int i = 0; i < m_allBooks.size(); ++i) {
        if (m_allBooks.at(i).id == book.id) {
            m_allBooks[i] = book;
            updated = true;
            break;
        }
    }
    for (BookCardWidget *card : std::as_const(m_collectionCards)) {
        if (card->bookId() == book.id) {
            card->setBook(book);
        }
    }
    if (!updated) {
        m_allBooks.prepend(book);
        rebuildCollectionGrid();
    }
}

void LibraryHomePage::setHasOpenDocument(bool hasOpen)
{
    m_hasOpenDocument = hasOpen;
    m_backToReaderButton->setVisible(hasOpen);
}

QList<BookCardWidget *> LibraryHomePage::collectionCards() const
{
    return m_collectionCards;
}

QList<BookCardWidget *> LibraryHomePage::recentCards() const
{
    return {};
}

BookCardWidget *LibraryHomePage::findCollectionCard(qint64 bookId) const
{
    for (BookCardWidget *card : m_collectionCards) {
        if (card->bookId() == bookId) {
            return card;
        }
    }
    return nullptr;
}

bool LibraryHomePage::isRecentSectionVisible() const
{
    return false;
}

bool LibraryHomePage::isEmptyStateVisible() const
{
    return !m_emptyState->isHidden();
}

bool LibraryHomePage::isBackToReaderVisible() const
{
    return !m_backToReaderButton->isHidden();
}

QPushButton *LibraryHomePage::addBookButton() const
{
    return m_addBookButton;
}

QPushButton *LibraryHomePage::openFileButton() const
{
    return m_openFileButton;
}

QPushButton *LibraryHomePage::backToReaderButton() const
{
    return m_backToReaderButton;
}

QLabel *LibraryHomePage::libraryTitleLabel() const
{
    return m_libraryTitleLabel;
}

void LibraryHomePage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    const int cols = computeColumnCount();
    if (cols != m_lastColumnCount && !m_collectionCards.isEmpty()) {
        relayoutCollectionGrid();
    }
}

void LibraryHomePage::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::PaletteChange && !m_updatingStyle) {
        updateHeaderStyle();
    }
    QWidget::changeEvent(event);
}

BookCardWidget *LibraryHomePage::createCard(const LibraryDatabase::Book &book, QWidget *parent)
{
    auto *card = new BookCardWidget(book, parent);
    connect(card, &BookCardWidget::clicked, this, &LibraryHomePage::bookClicked);
    connect(card, &BookCardWidget::removeRequested, this, &LibraryHomePage::removeBookRequested);
    return card;
}

void LibraryHomePage::rebuildCollectionGrid()
{
    for (BookCardWidget *card : std::as_const(m_collectionCards)) {
        m_collectionGrid->removeWidget(card);
        card->hide();
        card->deleteLater();
    }
    m_collectionCards.clear();

    while (m_collectionGrid->count() > 0) {
        QLayoutItem *item = m_collectionGrid->takeAt(0);
        delete item;
    }

    const int count = m_allBooks.size();
    m_bookCountLabel->setText(i18np("%1 book", "%1 books", count));

    if (count == 0) {
        m_collectionContainer->setVisible(false);
        m_emptyState->setVisible(true);
        m_lastColumnCount = 0;
        return;
    }

    m_emptyState->setVisible(false);
    m_collectionContainer->setVisible(true);

    for (const LibraryDatabase::Book &book : std::as_const(m_allBooks)) {
        m_collectionCards.append(createCard(book, m_collectionContainer));
    }

    relayoutCollectionGrid();
}

int LibraryHomePage::computeColumnCount() const
{
    const int viewportWidth = m_scrollArea && m_scrollArea->viewport() ? m_scrollArea->viewport()->width() : width();
    const int usable = qMax(BookCardWidget::cardWidth(), viewportWidth - 2 * kPageHorizontalMargin);
    const int step = BookCardWidget::cardWidth() + kCardSpacing;
    return qMax(1, (usable + kCardSpacing) / step);
}

void LibraryHomePage::relayoutCollectionGrid()
{
    while (m_collectionGrid->count() > 0) {
        m_collectionGrid->takeAt(0);
    }

    const int prevCols = m_collectionGrid->columnCount();
    for (int c = 0; c < prevCols; ++c) {
        m_collectionGrid->setColumnStretch(c, 0);
    }

    const int cols = computeColumnCount();
    m_lastColumnCount = cols;

    for (int i = 0; i < m_collectionCards.size(); ++i) {
        const int row = i / cols;
        const int col = i % cols;
        m_collectionGrid->addWidget(m_collectionCards.at(i), row, col, Qt::AlignTop | Qt::AlignLeft);
    }
    m_collectionGrid->setColumnStretch(cols, 1);
}

void LibraryHomePage::updateHeaderStyle()
{
    if (m_updatingStyle) {
        return;
    }
    QScopedValueRollback<bool> guard(m_updatingStyle, true);

    const QPalette pal = palette();
    const QColor headerBg = pal.color(QPalette::Base);
    const QColor border = pal.color(QPalette::Mid);
    const QColor muted = pal.color(QPalette::PlaceholderText);
    const QColor highlight = pal.color(QPalette::Highlight);
    const QColor highlightedText = pal.color(QPalette::HighlightedText);
    const QColor cardBackground = pal.color(QPalette::Base);
    const QColor cardBorder = pal.color(QPalette::Mid);

    m_headerBar->setStyleSheet(QStringLiteral("#homeHeaderBar { background-color: %1; border-bottom: 1px solid %2; }").arg(headerBg.name(), border.name()));
    m_appSubtitleLabel->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(muted.name()));
    m_bookCountLabel->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(muted.name()));
    m_dashboardSection->setStyleSheet(QStringLiteral("QFrame#dashboardMetricCard, QFrame#activityGraphPanel { background-color: %1; border: 1px solid %2; border-radius: 8px; }"
                                                     "QFrame#dashboardMetricCard QLabel { background: transparent; border: none; }")
                                          .arg(cardBackground.name(), cardBorder.name()));
    m_addBookButton->setStyleSheet(
        QStringLiteral("QPushButton { background-color: %1; color: %2; border: none; border-radius: 6px; padding: 7px 14px; font-weight: bold; }"
                       "QPushButton:hover { background-color: %3; }")
            .arg(highlight.name(), highlightedText.name(), highlight.lighter(112).name()));
}

#include "moc_libraryhomepage.cpp"
