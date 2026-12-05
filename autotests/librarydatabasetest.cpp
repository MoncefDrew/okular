/*
    SPDX-FileCopyrightText: 2026 Okular Developers

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "../shell/librarydatabase.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QTemporaryDir>
#include <QTest>

class LibraryDatabaseTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void addAndRetrieve();
    void duplicateAndMovedFiles();
    void updateMetadataAndRemove();
    void persistsAcrossRestart();
    void sectionsAndActivity();
    void dashboardStatistics();

private:
    QString writeFile(const QString &directory, const QString &name, const QByteArray &bytes) const;
};

void LibraryDatabaseTest::initTestCase()
{
    if (!QSqlDatabase::isDriverAvailable(QStringLiteral("QSQLITE"))) {
        QSKIP("Qt SQLite driver is not available");
    }
}

QString LibraryDatabaseTest::writeFile(const QString &directory, const QString &name, const QByteArray &bytes) const
{
    const QString path = directory + QLatin1Char('/') + name;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) {
        return QString();
    }
    return path;
}

void LibraryDatabaseTest::addAndRetrieve()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = writeFile(dir.path(), QStringLiteral("guide.pdf"), QByteArrayLiteral("guide-bytes"));
    QVERIFY(!path.isEmpty());

    LibraryDatabase database;
    QVERIFY(database.open(dir.filePath(QStringLiteral("library.sqlite"))));

    LibraryDatabase::AddBookRequest request;
    request.path = path;
    request.title = QStringLiteral("Guide");
    request.author = QStringLiteral("Ada");
    request.mimeType = QStringLiteral("application/pdf");
    request.pageCount = 12;
    request.coverPath = dir.filePath(QStringLiteral("guide.png"));

    const LibraryDatabase::AddBookResult added = database.addBook(request);
    QVERIFY2(added.error.isEmpty(), qPrintable(added.error));
    QVERIFY(added.bookId > 0);
    QVERIFY(!added.duplicate);

    const auto stored = database.book(added.bookId);
    QVERIFY(stored.has_value());
    QCOMPARE(stored->title, QStringLiteral("Guide"));
    QCOMPARE(stored->author, QStringLiteral("Ada"));
    QCOMPARE(stored->pageCount, 12);
    QCOMPARE(stored->coverPath, request.coverPath);
    QCOMPARE(stored->readingStatus, LibraryDatabase::ReadingStatus::Unread);
    QVERIFY(!stored->fileMissing);
    QCOMPARE(stored->contentId, LibraryDatabase::contentIdForFile(path));

    const QList<LibraryDatabase::Book> all = database.books();
    QCOMPARE(all.size(), 1);
    QCOMPARE(all.first().id, added.bookId);

    LibraryDatabase::AddBookRequest missing;
    missing.path = dir.filePath(QStringLiteral("absent.pdf"));
    const LibraryDatabase::AddBookResult rejected = database.addBook(missing);
    QCOMPARE(rejected.bookId, qint64(-1));
    QVERIFY(!rejected.error.isEmpty());
}

void LibraryDatabaseTest::duplicateAndMovedFiles()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QByteArray bytes = QByteArrayLiteral("same-document");
    const QString original = writeFile(dir.path(), QStringLiteral("original.epub"), bytes);
    const QString copy = writeFile(dir.path(), QStringLiteral("copy.epub"), bytes);
    QVERIFY(!original.isEmpty());
    QVERIFY(!copy.isEmpty());

    LibraryDatabase database;
    QVERIFY(database.open(dir.filePath(QStringLiteral("library.sqlite"))));

    LibraryDatabase::AddBookRequest request;
    request.path = original;
    request.title = QStringLiteral("Novel");
    const LibraryDatabase::AddBookResult first = database.addBook(request);
    QVERIFY(first.bookId > 0);

    request.path = copy;
    const LibraryDatabase::AddBookResult duplicate = database.addBook(request);
    QCOMPARE(duplicate.bookId, first.bookId);
    QVERIFY(duplicate.duplicate);
    QVERIFY(!duplicate.moved);
    QCOMPARE(database.books().size(), 1);
    QCOMPARE(database.book(first.bookId)->path, QFileInfo(original).canonicalFilePath());

    const QString originalContentId = database.book(first.bookId)->contentId;
    QVERIFY(QFile::remove(original));
    const QString moved = dir.filePath(QStringLiteral("moved.epub"));
    QVERIFY(QFile::rename(copy, moved));

    request.path = moved;
    const LibraryDatabase::AddBookResult relocated = database.addBook(request);
    QCOMPARE(relocated.bookId, first.bookId);
    QVERIFY(relocated.duplicate);
    QVERIFY(relocated.moved);
    QCOMPARE(QFileInfo(database.book(first.bookId)->path).canonicalFilePath(), QFileInfo(moved).canonicalFilePath());

    QVERIFY(database.updateReadingPosition(first.bookId, 4, QStringLiteral("4;C2:0:0.2:1")));
    const QString edited = writeFile(dir.path(), QStringLiteral("moved.epub"), QByteArrayLiteral("edited-document"));
    Q_UNUSED(edited);
    request.path = moved;
    request.title = QStringLiteral("Novel revised");
    const LibraryDatabase::AddBookResult revised = database.addBook(request);
    QCOMPARE(revised.bookId, first.bookId);
    QVERIFY(!revised.duplicate);
    QCOMPARE(database.book(first.bookId)->title, QStringLiteral("Novel revised"));
    QCOMPARE(database.book(first.bookId)->pageNumber, 4);
    QCOMPARE(database.book(first.bookId)->contentId, LibraryDatabase::contentIdForFile(moved));
    QVERIFY(database.book(first.bookId)->contentId != originalContentId);
}

void LibraryDatabaseTest::updateMetadataAndRemove()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = writeFile(dir.path(), QStringLiteral("notes.pdf"), QByteArrayLiteral("notes"));
    QVERIFY(!path.isEmpty());

    LibraryDatabase database;
    QVERIFY(database.open(dir.filePath(QStringLiteral("library.sqlite"))));

    LibraryDatabase::AddBookRequest request;
    request.path = path;
    request.title = QStringLiteral("Notes");
    const qint64 bookId = database.addBook(request).bookId;
    QVERIFY(bookId > 0);

    LibraryDatabase::SectionDraft chapter;
    chapter.sectionKey = QStringLiteral("0:Chapter");
    chapter.title = QStringLiteral("Chapter");
    chapter.sortOrder = 0;
    chapter.pageNumber = 1;
    LibraryDatabase::SectionDraft section;
    section.sectionKey = QStringLiteral("0:Chapter/0:Section");
    section.parentKey = chapter.sectionKey;
    section.title = QStringLiteral("Section");
    section.sortOrder = 1;
    section.pageNumber = 2;
    QVERIFY(database.replaceSections(bookId, {chapter, section}));
    const qint64 sectionId = database.sections(bookId).at(1).id;
    QVERIFY(database.setSectionStatus(sectionId, LibraryDatabase::SectionStatus::Read));
    QVERIFY(database.recordActivity(bookId, QStringLiteral("session"), 2, QStringLiteral("2"), LibraryDatabase::ActivityKind::Open) > 0);

    LibraryDatabase::BookMetadata metadata;
    metadata.title = QStringLiteral("Field notes");
    metadata.author = QStringLiteral("Grace");
    metadata.coverPath = dir.filePath(QStringLiteral("cover.png"));
    metadata.mimeType = QStringLiteral("application/pdf");
    metadata.pageCount = 3;
    QVERIFY(database.updateMetadata(bookId, metadata));
    QVERIFY(database.setReadingStatus(bookId, LibraryDatabase::ReadingStatus::Reading));

    const auto stored = database.book(bookId);
    QCOMPARE(stored->title, QStringLiteral("Field notes"));
    QCOMPARE(stored->author, QStringLiteral("Grace"));
    QCOMPARE(stored->coverPath, metadata.coverPath);
    QCOMPARE(stored->pageCount, 3);
    QCOMPARE(stored->readingStatus, LibraryDatabase::ReadingStatus::Reading);

    QVERIFY(QFile::exists(path));
    QVERIFY(database.removeBook(bookId));
    QVERIFY(QFile::exists(path));
    QCOMPARE(QFile(path).size(), qint64(QByteArrayLiteral("notes").size()));
    QVERIFY(!database.book(bookId).has_value());
    QCOMPARE(database.books().size(), 0);
    QCOMPARE(database.sections(bookId).size(), 0);
    QCOMPARE(database.activityForBook(bookId).size(), 0);
    QVERIFY(!database.removeBook(bookId));
}

void LibraryDatabaseTest::persistsAcrossRestart()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = writeFile(dir.path(), QStringLiteral("persist.pdf"), QByteArrayLiteral("persist"));
    QVERIFY(!path.isEmpty());
    const QString databasePath = dir.filePath(QStringLiteral("library.sqlite"));
    qint64 bookId = -1;

    {
        LibraryDatabase database;
        QVERIFY(database.open(databasePath));
        LibraryDatabase::AddBookRequest request;
        request.path = path;
        request.title = QStringLiteral("Persistent");
        request.author = QStringLiteral("Lin");
        bookId = database.addBook(request).bookId;
        QVERIFY(database.updateReadingPosition(bookId, 8, QStringLiteral("8")));
        QVERIFY(database.recordActivity(bookId, QStringLiteral("persistent-session"), 8, QStringLiteral("8"), LibraryDatabase::ActivityKind::PageRead) > 0);
        database.close();
    }

    QVERIFY(QFile::remove(path));

    LibraryDatabase reopened;
    QVERIFY(reopened.open(databasePath));
    const QList<LibraryDatabase::Book> books = reopened.books();
    QCOMPARE(books.size(), 1);
    QCOMPARE(books.first().id, bookId);
    QCOMPARE(books.first().title, QStringLiteral("Persistent"));
    QCOMPARE(books.first().author, QStringLiteral("Lin"));
    QCOMPARE(books.first().pageNumber, 8);
    QCOMPARE(books.first().viewport, QStringLiteral("8"));
    QCOMPARE(books.first().readingStatus, LibraryDatabase::ReadingStatus::Reading);
    QVERIFY(books.first().dateAdded.isValid());
    QVERIFY(books.first().dateStarted.isValid());
    QVERIFY(books.first().fileMissing);
    QCOMPARE(reopened.statistics(LibraryDatabase::StatisticsPeriod::Daily).pagesToday, 1);
    QCOMPARE(reopened.activityForBook(bookId).size(), 1);
    QCOMPARE(reopened.activityForBook(bookId).first().kind, LibraryDatabase::ActivityKind::PageRead);
}

void LibraryDatabaseTest::sectionsAndActivity()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = writeFile(dir.path(), QStringLiteral("outline.pdf"), QByteArrayLiteral("outline"));
    QVERIFY(!path.isEmpty());

    LibraryDatabase database;
    QVERIFY(database.open(dir.filePath(QStringLiteral("library.sqlite"))));
    LibraryDatabase::AddBookRequest request;
    request.path = path;
    request.title = QStringLiteral("Outline");
    request.pageCount = 5;
    const qint64 bookId = database.addBook(request).bookId;

    LibraryDatabase::SectionDraft chapter;
    chapter.sectionKey = QStringLiteral("chapter");
    chapter.title = QStringLiteral("Chapter");
    chapter.sortOrder = 0;
    LibraryDatabase::SectionDraft section;
    section.sectionKey = QStringLiteral("section");
    section.parentKey = chapter.sectionKey;
    section.title = QStringLiteral("Section");
    section.sortOrder = 1;
    QVERIFY(database.replaceSections(bookId, {chapter, section}));

    const QList<LibraryDatabase::Section> first = database.sections(bookId);
    QCOMPARE(first.size(), 2);
    QCOMPARE(first.at(0).parentId, qint64(-1));
    QCOMPARE(first.at(1).parentId, first.at(0).id);
    QVERIFY(database.setSectionStatus(first.at(1).id, LibraryDatabase::SectionStatus::Read));

    section.title = QStringLiteral("Section renamed");
    LibraryDatabase::SectionDraft extra;
    extra.sectionKey = QStringLiteral("extra");
    extra.parentKey = chapter.sectionKey;
    extra.title = QStringLiteral("Extra");
    extra.sortOrder = 2;
    extra.pageNumber = 4;
    QVERIFY(database.replaceSections(bookId, {chapter, section, extra}));

    const QList<LibraryDatabase::Section> replaced = database.sections(bookId);
    QCOMPARE(replaced.size(), 3);
    QCOMPARE(replaced.at(1).title, QStringLiteral("Section renamed"));
    QCOMPARE(replaced.at(1).readStatus, LibraryDatabase::SectionStatus::Read);
    QCOMPARE(replaced.at(2).readStatus, LibraryDatabase::SectionStatus::Unread);
    QCOMPARE(replaced.at(1).parentId, replaced.at(0).id);

    const QString session = QStringLiteral("session-1");
    QVERIFY(database.recordActivity(bookId, session, 1, QStringLiteral("1"), LibraryDatabase::ActivityKind::Open) > 0);
    QVERIFY(database.recordActivity(bookId, session, 2, QStringLiteral("2"), LibraryDatabase::ActivityKind::Progress) > 0);
    QVERIFY(database.recordActivity(bookId, session, 5, QStringLiteral("5"), LibraryDatabase::ActivityKind::Close) > 0);
    QVERIFY(database.updateReadingPosition(bookId, 5, QStringLiteral("5")));

    const QList<LibraryDatabase::Activity> activity = database.activityForBook(bookId);
    QCOMPARE(activity.size(), 3);
    QCOMPARE(activity.at(0).kind, LibraryDatabase::ActivityKind::Open);
    QCOMPARE(activity.at(1).pageNumber, 2);
    QCOMPARE(activity.at(2).kind, LibraryDatabase::ActivityKind::Close);
    QVERIFY(activity.at(0).occurredAt.isValid());
    QCOMPARE(database.book(bookId)->readingStatus, LibraryDatabase::ReadingStatus::Finished);

    const QString secondPath = writeFile(dir.path(), QStringLiteral("second.pdf"), QByteArrayLiteral("second-doc"));
    QVERIFY(!secondPath.isEmpty());
    LibraryDatabase::AddBookRequest secondReq;
    secondReq.path = secondPath;
    secondReq.title = QStringLiteral("Second");
    const qint64 secondId = database.addBook(secondReq).bookId;
    QVERIFY(secondId > 0);
    // Only bookId has reading_activity so far; secondId has not been opened yet.
    QCOMPARE(database.recentBooks(6).size(), 1);
    QCOMPARE(database.recentBooks(6).first().id, bookId);

    QVERIFY(database.recordActivity(secondId, QStringLiteral("session-2"), 1, QStringLiteral("0"), LibraryDatabase::ActivityKind::Open) > 0);
    const QList<LibraryDatabase::Book> recents = database.recentBooks(6);
    QCOMPARE(recents.size(), 2);
    QCOMPARE(recents.at(0).id, secondId);
    QCOMPARE(recents.at(1).id, bookId);

    database.close();
    LibraryDatabase reopened;
    QVERIFY(reopened.open(dir.filePath(QStringLiteral("library.sqlite"))));
    QCOMPARE(reopened.sections(bookId).size(), 3);
    QCOMPARE(reopened.sections(bookId).at(1).readStatus, LibraryDatabase::SectionStatus::Read);
    QCOMPARE(reopened.activityForBook(bookId).size(), 3);

    // Leaf-level progress: chapter has 2 children (section, extra), so only the 2 leaves count.
    const LibraryDatabase::SectionProgress leafProg = reopened.leafSectionProgress(bookId);
    QCOMPARE(leafProg.totalLeaves, 2);
    QCOMPARE(leafProg.readLeaves, 1);

    const auto bookWithLeaves = reopened.book(bookId);
    QVERIFY(bookWithLeaves.has_value());
    QCOMPARE(bookWithLeaves->totalLeafSections, 2);
    QCOMPARE(bookWithLeaves->readLeafSections, 1);

    // Mark remaining leaf read -> status advances to Finished.
    QHash<QString, LibraryDatabase::SectionStatus> updates;
    updates.insert(QStringLiteral("extra"), LibraryDatabase::SectionStatus::Read);
    updates.insert(QStringLiteral("chapter"), LibraryDatabase::SectionStatus::Read);
    QVERIFY(reopened.setSectionsReadStatus(bookId, updates, QStringLiteral("section-session")));
    QCOMPARE(reopened.leafSectionProgress(bookId).readLeaves, 2);
    QCOMPARE(reopened.book(bookId)->readingStatus, LibraryDatabase::ReadingStatus::Finished);
    QCOMPARE(reopened.statistics(LibraryDatabase::StatisticsPeriod::Daily).pagesToday, 2);
    QCOMPARE(reopened.activityForBook(bookId).size(), 5);

    // Mark one leaf unread -> status returns to Reading (partially completed).
    QHash<QString, LibraryDatabase::SectionStatus> partialUpdates;
    partialUpdates.insert(QStringLiteral("extra"), LibraryDatabase::SectionStatus::Unread);
    partialUpdates.insert(QStringLiteral("chapter"), LibraryDatabase::SectionStatus::Unread);
    QVERIFY(reopened.setSectionsReadStatus(bookId, partialUpdates));
    QCOMPARE(reopened.leafSectionProgress(bookId).readLeaves, 1);
    QCOMPARE(reopened.book(bookId)->readingStatus, LibraryDatabase::ReadingStatus::Reading);
    QCOMPARE(reopened.statistics(LibraryDatabase::StatisticsPeriod::Daily).pagesToday, 2);
}

void LibraryDatabaseTest::dashboardStatistics()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    LibraryDatabase database;
    QVERIFY(database.open(dir.filePath(QStringLiteral("library.sqlite"))));

    QList<qint64> bookIds;
    for (int i = 0; i < 4; ++i) {
        const QString path = writeFile(dir.path(), QStringLiteral("book-%1.pdf").arg(i), QByteArray("book-") + QByteArray::number(i));
        QVERIFY(!path.isEmpty());
        LibraryDatabase::AddBookRequest request;
        request.path = path;
        request.title = QStringLiteral("Book %1").arg(i);
        request.pageCount = 20;
        const auto added = database.addBook(request);
        QVERIFY2(added.bookId > 0, qPrintable(added.error));
        bookIds.append(added.bookId);
    }
    QVERIFY(database.setReadingStatus(bookIds.at(1), LibraryDatabase::ReadingStatus::Finished));
    QVERIFY(database.updateReadingPosition(bookIds.at(0), 1, QStringLiteral("1")));

    const QDateTime now = QDateTime::currentDateTime();
    auto recordPage = [&database, &bookIds](int bookIndex, int page, const QDate &date) {
        const QDateTime timestamp(date, QTime(12, 0), Qt::LocalTime);
        return database.recordActivity(bookIds.at(bookIndex), QStringLiteral("stats-session"), page, QString::number(page), LibraryDatabase::ActivityKind::PageRead, timestamp);
    };

    // The same book/page visited twice on one day contributes once; a page in another book is distinct.
    QVERIFY(recordPage(0, 1, now.date()) > 0);
    QVERIFY(recordPage(0, 1, now.date()) > 0);
    QVERIFY(recordPage(0, 2, now.date()) > 0);
    QVERIFY(recordPage(1, 1, now.date()) > 0);

    const QDate weekStart = now.date().addDays(1 - now.date().dayOfWeek());
    const QDate otherWeekDay = now.date().dayOfWeek() == 1 ? weekStart.addDays(6) : weekStart;
    QVERIFY(recordPage(0, 3, otherWeekDay) > 0);

    const QDate monthStart(now.date().year(), now.date().month(), 1);
    const QDate monthEnd = monthStart.addMonths(1).addDays(-1);
    const QDate monthOnlyDay = monthStart < weekStart ? monthStart : monthEnd;
    QVERIFY(recordPage(2, 4, monthOnlyDay) > 0);

    const QDate yearStart(now.date().year(), 1, 1);
    const QDate yearEnd(now.date().year(), 12, 31);
    const QDate yearOnlyDay = yearStart < monthStart ? yearStart : yearEnd;
    QVERIFY(recordPage(3, 5, yearOnlyDay) > 0);

    const auto daily = database.statistics(LibraryDatabase::StatisticsPeriod::Daily, now);
    QCOMPARE(daily.pagesToday, 3);
    QCOMPARE(daily.pagesInSelectedPeriod, 3);
    QCOMPARE(daily.activity.size(), 24);
    QCOMPARE(daily.totalBooks, 4);
    QCOMPARE(daily.completedBooks, 1);
    QCOMPARE(daily.inProgressBooks, 1);
    QCOMPARE(daily.notStartedBooks, 2);
    QCOMPARE(daily.booksAddedInSelectedPeriod, 4);
    QCOMPARE(daily.booksStartedInSelectedPeriod, 1);

    const auto weekly = database.statistics(LibraryDatabase::StatisticsPeriod::Weekly, now);
    QCOMPARE(weekly.pagesThisWeek, 4);
    QCOMPARE(weekly.pagesInSelectedPeriod, 4);
    QCOMPARE(weekly.activity.size(), 7);

    const auto monthly = database.statistics(LibraryDatabase::StatisticsPeriod::Monthly, now);
    QVERIFY(monthly.pagesThisMonth >= 4);
    QCOMPARE(monthly.activity.size(), now.date().daysInMonth());

    const auto yearly = database.statistics(LibraryDatabase::StatisticsPeriod::Yearly, now);
    QVERIFY(yearly.pagesThisYear >= monthly.pagesThisMonth);
    QCOMPARE(yearly.pagesInSelectedPeriod, yearly.pagesThisYear);
    QCOMPARE(yearly.activity.size(), 12);
}

QTEST_GUILESS_MAIN(LibraryDatabaseTest)
#include "librarydatabasetest.moc"
