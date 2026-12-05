/*
    SPDX-FileCopyrightText: 2026 Okular Developers

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef OKULAR_LIBRARYDATABASE_H
#define OKULAR_LIBRARYDATABASE_H

#include <QDateTime>
#include <QList>
#include <QString>
#include <optional>

/**
 * Local library of books, reading position, chapter status, and reading activity.
 *
 * Identity is the SHA-256 of the file contents. The path is stored separately so a
 * moved or duplicated file can be recognized without treating the path as the only key.
 * Removing a library entry never deletes the document on disk.
 *
 * The connection is used from the thread that called open().
 */
class LibraryDatabase
{
public:
    enum class ReadingStatus { Unread, Reading, Finished };
    enum class SectionStatus { Unread, Read };
    enum class ActivityKind { Open, Progress, Close, PageRead };
    enum class StatisticsPeriod { Daily, Weekly, Monthly, Yearly };

    struct Book {
        qint64 id = -1;
        QString contentId;
        QString path;
        QString title;
        QString author;
        QString coverPath;
        QDateTime dateAdded;
        QDateTime dateStarted;
        ReadingStatus readingStatus = ReadingStatus::Unread;
        int pageNumber = -1;
        QString viewport;
        int pageCount = 0;
        QString mimeType;
        bool fileMissing = false;
        int totalLeafSections = 0;
        int readLeafSections = 0;
    };

    struct Section {
        qint64 id = -1;
        qint64 bookId = -1;
        qint64 parentId = -1;
        QString sectionKey;
        QString title;
        int sortOrder = 0;
        int pageNumber = -1;
        SectionStatus readStatus = SectionStatus::Unread;
    };

    struct SectionDraft {
        QString sectionKey;
        QString parentKey;
        QString title;
        int sortOrder = 0;
        int pageNumber = -1;
    };

    struct SectionProgress {
        int readLeaves = 0;
        int totalLeaves = 0;
    };

    struct Activity {
        qint64 id = -1;
        qint64 bookId = -1;
        QString sessionId;
        int pageNumber = -1;
        QString viewport;
        QDateTime occurredAt;
        ActivityKind kind = ActivityKind::Progress;
    };

    struct ActivityPoint {
        QString label;
        int pagesRead = 0;
    };

    struct Statistics {
        int pagesToday = 0;
        int pagesThisWeek = 0;
        int pagesThisMonth = 0;
        int pagesThisYear = 0;
        int pagesInSelectedPeriod = 0;
        int totalBooks = 0;
        int completedBooks = 0;
        int inProgressBooks = 0;
        int notStartedBooks = 0;
        int booksAddedInSelectedPeriod = 0;
        int booksStartedInSelectedPeriod = 0;
        StatisticsPeriod selectedPeriod = StatisticsPeriod::Weekly;
        QList<ActivityPoint> activity;
    };

    /**
     * Fields left disengaged are not written.
     * An engaged empty string clears that text column.
     */
    struct BookMetadata {
        std::optional<QString> title;
        std::optional<QString> author;
        std::optional<QString> coverPath;
        std::optional<QString> mimeType;
        std::optional<int> pageCount;
    };

    struct AddBookRequest {
        QString path;
        QString title;
        QString author;
        QString coverPath;
        QString mimeType;
        int pageCount = 0;
    };

    struct AddBookResult {
        qint64 bookId = -1;
        bool duplicate = false;
        bool moved = false;
        QString error;
    };

    LibraryDatabase();
    ~LibraryDatabase();

    LibraryDatabase(const LibraryDatabase &) = delete;
    LibraryDatabase &operator=(const LibraryDatabase &) = delete;

    static QString defaultDatabasePath();
    static QString contentIdForFile(const QString &path, QString *error = nullptr);

    bool open(const QString &filePath);
    void close();
    bool isOpen() const;
    QString lastError() const;

    AddBookResult addBook(const AddBookRequest &request);
    QList<Book> books();
    QList<Book> recentBooks(int limit = 6);
    std::optional<Book> book(qint64 bookId);
    std::optional<Book> bookByPath(const QString &path);
    std::optional<Book> bookByContentId(const QString &contentId);

    bool updateMetadata(qint64 bookId, const BookMetadata &metadata);
    bool updateReadingPosition(qint64 bookId, int pageNumber, const QString &viewport);
    bool setReadingStatus(qint64 bookId, ReadingStatus status);

    /**
     * Drops the library row, its chapters, and its activity.
     * The document file is left in place.
     */
    bool removeBook(qint64 bookId);

    QList<Section> sections(qint64 bookId) const;
    bool replaceSections(qint64 bookId, const QList<SectionDraft> &drafts);
    bool setSectionStatus(qint64 sectionId, SectionStatus status);
    bool setSectionsReadStatus(qint64 bookId,
                               const QHash<QString, SectionStatus> &statusesByKey,
                               const QString &sessionId = QString(),
                               const QDateTime &occurredAt = QDateTime::currentDateTimeUtc());
    SectionProgress leafSectionProgress(qint64 bookId) const;

    qint64 recordActivity(qint64 bookId, const QString &sessionId, int pageNumber, const QString &viewport, ActivityKind kind);
    qint64 recordActivity(qint64 bookId,
                          const QString &sessionId,
                          int pageNumber,
                          const QString &viewport,
                          ActivityKind kind,
                          const QDateTime &occurredAt);
    QList<Activity> activityForBook(qint64 bookId) const;
    Statistics statistics(StatisticsPeriod period, const QDateTime &now = QDateTime::currentDateTime()) const;

private:
    QString m_connectionName;
    QString m_filePath;
    mutable QString m_lastError;
    bool m_open = false;

    bool ensureSchema();
    int distinctPagesRead(const QDateTime &start, const QDateTime &end) const;
    bool exec(class QSqlQuery &query) const;
    class QSqlDatabase database() const;

    std::optional<Book> bookFromQuery(class QSqlQuery &query) const;
    std::optional<Book> selectBook(const QString &where, const QVariant &value);
    void refreshAvailability(Book &book);
    void populateLeafCounts(Book &book) const;
    bool writeMetadata(qint64 bookId, const BookMetadata &metadata);
    bool writePath(qint64 bookId, const QString &path);
    bool writeContentId(qint64 bookId, const QString &contentId);
    static QString canonicalPath(const QString &path);
    static bool samePath(const QString &a, const QString &b);
    static QString statusToString(ReadingStatus status);
    static ReadingStatus statusFromString(const QString &status);
    static QString sectionStatusToString(SectionStatus status);
    static SectionStatus sectionStatusFromString(const QString &status);
    static QString activityKindToString(ActivityKind kind);
    static ActivityKind activityKindFromString(const QString &kind);
    static QString iso(const QDateTime &dateTime);
    static QDateTime fromIso(const QVariant &value);
};

#endif
