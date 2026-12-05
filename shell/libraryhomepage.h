/*
    SPDX-FileCopyrightText: 2026 Okular Developers

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef OKULAR_LIBRARYHOMEPAGE_H
#define OKULAR_LIBRARYHOMEPAGE_H

#include "librarydatabase.h"

#include <QList>
#include <QWidget>

class BookCardWidget;
class QFrame;
class QGridLayout;
class QHBoxLayout;
class QLabel;
class QComboBox;
class QPushButton;
class QScrollArea;
class ActivityChartWidget;

class LibraryHomePage : public QWidget
{
    Q_OBJECT

public:
    explicit LibraryHomePage(QWidget *parent = nullptr);
    ~LibraryHomePage() override = default;

    void setBooks(const QList<LibraryDatabase::Book> &allBooks, const QList<LibraryDatabase::Book> &recentBooks);
    void setStatistics(const LibraryDatabase::Statistics &statistics);
    LibraryDatabase::StatisticsPeriod selectedStatisticsPeriod() const;
    void updateBook(const LibraryDatabase::Book &book);
    void setHasOpenDocument(bool hasOpen);

    QList<BookCardWidget *> collectionCards() const;
    QList<BookCardWidget *> recentCards() const;
    BookCardWidget *findCollectionCard(qint64 bookId) const;
    bool isRecentSectionVisible() const;
    bool isEmptyStateVisible() const;
    bool isBackToReaderVisible() const;

    QPushButton *addBookButton() const;
    QPushButton *openFileButton() const;
    QPushButton *backToReaderButton() const;
    QLabel *libraryTitleLabel() const;

Q_SIGNALS:
    void addBookClicked();
    void openFileClicked();
    void returnToReaderClicked();
    void bookClicked(qint64 bookId);
    void removeBookRequested(qint64 bookId);
    void statisticsPeriodChanged();

protected:
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void rebuildCollectionGrid();
    void relayoutCollectionGrid();
    int computeColumnCount() const;
    void updateHeaderStyle();
    BookCardWidget *createCard(const LibraryDatabase::Book &book, QWidget *parent);

    QList<LibraryDatabase::Book> m_allBooks;
    bool m_hasOpenDocument = false;
    int m_lastColumnCount = 0;
    bool m_updatingStyle = false;
    LibraryDatabase::StatisticsPeriod m_selectedPeriod = LibraryDatabase::StatisticsPeriod::Weekly;

    QFrame *m_headerBar = nullptr;
    QLabel *m_appIconLabel = nullptr;
    QLabel *m_appTitleLabel = nullptr;
    QLabel *m_appSubtitleLabel = nullptr;
    QPushButton *m_backToReaderButton = nullptr;
    QPushButton *m_openFileButton = nullptr;
    QPushButton *m_addBookButton = nullptr;

    QScrollArea *m_scrollArea = nullptr;
    QWidget *m_scrollContent = nullptr;

    QWidget *m_dashboardSection = nullptr;
    QComboBox *m_periodSelector = nullptr;
    QLabel *m_selectedPeriodPagesLabel = nullptr;
    ActivityChartWidget *m_activityChart = nullptr;
    QList<QLabel *> m_readingActivityValues;
    QList<QLabel *> m_libraryStatisticValues;

    QLabel *m_libraryTitleLabel = nullptr;
    QLabel *m_bookCountLabel = nullptr;
    QWidget *m_collectionContainer = nullptr;
    QGridLayout *m_collectionGrid = nullptr;
    QList<BookCardWidget *> m_collectionCards;

    QWidget *m_emptyState = nullptr;
};

#endif // OKULAR_LIBRARYHOMEPAGE_H
