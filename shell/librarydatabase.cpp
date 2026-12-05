/*
    SPDX-FileCopyrightText: 2026 Okular Developers

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "librarydatabase.h"

#include <QCryptographicHash>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QVariant>

#include <algorithm>
#include <utility>

namespace
{
QDateTime localMidnight(const QDate &date)
{
    return QDateTime(date, QTime(0, 0), Qt::LocalTime);
}

QPair<QDateTime, QDateTime> dateRange(LibraryDatabase::StatisticsPeriod period, const QDate &today)
{
    QDate startDate;
    QDate endDate;
    switch (period) {
    case LibraryDatabase::StatisticsPeriod::Daily:
        startDate = today;
        endDate = today.addDays(1);
        break;
    case LibraryDatabase::StatisticsPeriod::Weekly:
        startDate = today.addDays(1 - today.dayOfWeek());
        endDate = startDate.addDays(7);
        break;
    case LibraryDatabase::StatisticsPeriod::Monthly:
        startDate = QDate(today.year(), today.month(), 1);
        endDate = startDate.addMonths(1);
        break;
    case LibraryDatabase::StatisticsPeriod::Yearly:
        startDate = QDate(today.year(), 1, 1);
        endDate = startDate.addYears(1);
        break;
    }
    return {localMidnight(startDate), localMidnight(endDate)};
}
} // namespace

LibraryDatabase::LibraryDatabase() = default;

LibraryDatabase::~LibraryDatabase()
{
    close();
}

QString LibraryDatabase::defaultDatabasePath()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/okular");
    QDir().mkpath(dir);
    return dir + QStringLiteral("/library.sqlite");
}

QString LibraryDatabase::contentIdForFile(const QString &path, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) {
            *error = file.errorString();
        }
        return QString();
    }

    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file)) {
        if (error) {
            *error = QStringLiteral("Could not read the document to identify it");
        }
        return QString();
    }
    return QString::fromLatin1(hash.result().toHex());
}

QString LibraryDatabase::canonicalPath(const QString &path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    if (!canonical.isEmpty()) {
        return canonical;
    }
    return info.absoluteFilePath();
}

bool LibraryDatabase::samePath(const QString &a, const QString &b)
{
#ifdef Q_OS_WIN
    return QString::compare(QDir::cleanPath(a), QDir::cleanPath(b), Qt::CaseInsensitive) == 0;
#else
    return QDir::cleanPath(a) == QDir::cleanPath(b);
#endif
}

bool LibraryDatabase::open(const QString &filePath)
{
    if (m_open) {
        close();
    }

    if (!QSqlDatabase::isDriverAvailable(QStringLiteral("QSQLITE"))) {
        m_lastError = QStringLiteral("The Qt SQLite driver is not available");
        return false;
    }

    const QFileInfo info(filePath);
    if (!info.dir().exists() && !QDir().mkpath(info.absolutePath())) {
        m_lastError = QStringLiteral("Could not create the library directory");
        return false;
    }

    m_connectionName = QStringLiteral("okular-library-%1").arg(quintptr(this), 0, 16);
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    db.setDatabaseName(filePath);
    if (!db.open()) {
        m_lastError = db.lastError().text();
        db = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_connectionName);
        return false;
    }

    QSqlQuery pragma(db);
    if (!pragma.exec(QStringLiteral("PRAGMA foreign_keys = ON")) || !pragma.exec(QStringLiteral("PRAGMA journal_mode = WAL"))) {
        m_lastError = pragma.lastError().text();
        db.close();
        db = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_connectionName);
        return false;
    }

    m_filePath = filePath;
    m_open = true;
    if (!ensureSchema()) {
        const QString schemaError = m_lastError;
        close();
        m_lastError = schemaError;
        return false;
    }
    return true;
}

void LibraryDatabase::close()
{
    if (m_connectionName.isEmpty()) {
        m_open = false;
        return;
    }

    {
        QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
        if (db.isValid() && db.isOpen()) {
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(m_connectionName);
    m_connectionName.clear();
    m_open = false;
}

bool LibraryDatabase::isOpen() const
{
    return m_open;
}

QString LibraryDatabase::lastError() const
{
    return m_lastError;
}

QSqlDatabase LibraryDatabase::database() const
{
    return QSqlDatabase::database(m_connectionName);
}

bool LibraryDatabase::exec(QSqlQuery &query) const
{
    if (query.exec()) {
        return true;
    }
    m_lastError = query.lastError().text();
    return false;
}

bool LibraryDatabase::ensureSchema()
{
    QSqlQuery query(database());
    const QStringList statements = {
        QStringLiteral("CREATE TABLE IF NOT EXISTS schema_info (version INTEGER NOT NULL)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS books ("
                       "id INTEGER PRIMARY KEY AUTOINCREMENT,"
                       "content_id TEXT NOT NULL UNIQUE,"
                       "path TEXT NOT NULL,"
                       "title TEXT NOT NULL,"
                       "author TEXT,"
                       "cover_path TEXT,"
                       "date_added TEXT NOT NULL,"
                       "date_started TEXT,"
                       "reading_status TEXT NOT NULL,"
                       "page_number INTEGER,"
                       "viewport TEXT,"
                       "page_count INTEGER NOT NULL DEFAULT 0,"
                       "mime_type TEXT,"
                       "file_missing INTEGER NOT NULL DEFAULT 0)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS sections ("
                       "id INTEGER PRIMARY KEY AUTOINCREMENT,"
                       "book_id INTEGER NOT NULL REFERENCES books(id) ON DELETE CASCADE,"
                       "parent_id INTEGER REFERENCES sections(id) ON DELETE CASCADE,"
                       "section_key TEXT NOT NULL,"
                       "title TEXT NOT NULL,"
                       "sort_order INTEGER NOT NULL,"
                       "page_number INTEGER,"
                       "read_status TEXT NOT NULL,"
                       "UNIQUE(book_id, section_key))"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS reading_activity ("
                       "id INTEGER PRIMARY KEY AUTOINCREMENT,"
                       "book_id INTEGER NOT NULL REFERENCES books(id) ON DELETE CASCADE,"
                       "session_id TEXT NOT NULL,"
                       "page_number INTEGER,"
                       "viewport TEXT,"
                       "occurred_at TEXT NOT NULL,"
                       "kind TEXT NOT NULL)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_books_path ON books(path)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_sections_book ON sections(book_id)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_activity_book ON reading_activity(book_id)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_activity_kind_time ON reading_activity(kind, occurred_at, book_id, page_number)"),
    };

    for (const QString &statement : statements) {
        if (!query.exec(statement)) {
            m_lastError = query.lastError().text();
            return false;
        }
    }

    bool hasSectionPageNumber = false;
    if (!query.exec(QStringLiteral("PRAGMA table_info(sections)"))) {
        m_lastError = query.lastError().text();
        return false;
    }
    while (query.next()) {
        if (query.value(1).toString() == QLatin1String("page_number")) {
            hasSectionPageNumber = true;
            break;
        }
    }
    query.finish();
    if (!hasSectionPageNumber && !query.exec(QStringLiteral("ALTER TABLE sections ADD COLUMN page_number INTEGER"))) {
        m_lastError = query.lastError().text();
        return false;
    }

    if (!query.exec(QStringLiteral("SELECT COUNT(*) FROM schema_info")) || !query.next()) {
        m_lastError = query.lastError().text();
        return false;
    }
    if (query.value(0).toInt() == 0) {
        if (!query.exec(QStringLiteral("INSERT INTO schema_info (version) VALUES (1)"))) {
            m_lastError = query.lastError().text();
            return false;
        }
    }
    return true;
}

QString LibraryDatabase::statusToString(ReadingStatus status)
{
    switch (status) {
    case ReadingStatus::Reading:
        return QStringLiteral("reading");
    case ReadingStatus::Finished:
        return QStringLiteral("finished");
    case ReadingStatus::Unread:
        return QStringLiteral("unread");
    }
    return QStringLiteral("unread");
}

LibraryDatabase::ReadingStatus LibraryDatabase::statusFromString(const QString &status)
{
    if (status == QLatin1String("reading")) {
        return ReadingStatus::Reading;
    }
    if (status == QLatin1String("finished")) {
        return ReadingStatus::Finished;
    }
    return ReadingStatus::Unread;
}

QString LibraryDatabase::sectionStatusToString(SectionStatus status)
{
    return status == SectionStatus::Read ? QStringLiteral("read") : QStringLiteral("unread");
}

LibraryDatabase::SectionStatus LibraryDatabase::sectionStatusFromString(const QString &status)
{
    return status == QLatin1String("read") ? SectionStatus::Read : SectionStatus::Unread;
}

QString LibraryDatabase::activityKindToString(ActivityKind kind)
{
    switch (kind) {
    case ActivityKind::Open:
        return QStringLiteral("open");
    case ActivityKind::Close:
        return QStringLiteral("close");
    case ActivityKind::Progress:
        return QStringLiteral("progress");
    case ActivityKind::PageRead:
        return QStringLiteral("section_page_read");
    }
    return QStringLiteral("progress");
}

LibraryDatabase::ActivityKind LibraryDatabase::activityKindFromString(const QString &kind)
{
    if (kind == QLatin1String("open")) {
        return ActivityKind::Open;
    }
    if (kind == QLatin1String("close")) {
        return ActivityKind::Close;
    }
    if (kind == QLatin1String("page_read") || kind == QLatin1String("section_page_read")) {
        return ActivityKind::PageRead;
    }
    return ActivityKind::Progress;
}

QString LibraryDatabase::iso(const QDateTime &dateTime)
{
    return dateTime.toUTC().toString(Qt::ISODateWithMs);
}

QDateTime LibraryDatabase::fromIso(const QVariant &value)
{
    if (value.isNull() || value.toString().isEmpty()) {
        return QDateTime();
    }
    QDateTime dateTime = QDateTime::fromString(value.toString(), Qt::ISODateWithMs);
    dateTime.setTimeSpec(Qt::UTC);
    return dateTime;
}

std::optional<LibraryDatabase::Book> LibraryDatabase::bookFromQuery(QSqlQuery &query) const
{
    if (!query.next()) {
        return std::nullopt;
    }

    Book book;
    book.id = query.value(QStringLiteral("id")).toLongLong();
    book.contentId = query.value(QStringLiteral("content_id")).toString();
    book.path = query.value(QStringLiteral("path")).toString();
    book.title = query.value(QStringLiteral("title")).toString();
    book.author = query.value(QStringLiteral("author")).toString();
    book.coverPath = query.value(QStringLiteral("cover_path")).toString();
    book.dateAdded = fromIso(query.value(QStringLiteral("date_added")));
    book.dateStarted = fromIso(query.value(QStringLiteral("date_started")));
    book.readingStatus = statusFromString(query.value(QStringLiteral("reading_status")).toString());
    book.pageNumber = query.value(QStringLiteral("page_number")).isNull() ? -1 : query.value(QStringLiteral("page_number")).toInt();
    book.viewport = query.value(QStringLiteral("viewport")).toString();
    book.pageCount = query.value(QStringLiteral("page_count")).toInt();
    book.mimeType = query.value(QStringLiteral("mime_type")).toString();
    book.fileMissing = query.value(QStringLiteral("file_missing")).toInt() != 0;
    return book;
}

std::optional<LibraryDatabase::Book> LibraryDatabase::selectBook(const QString &where, const QVariant &value)
{
    QSqlQuery query(database());
    query.prepare(QStringLiteral("SELECT * FROM books WHERE ") + where);
    query.addBindValue(value);
    if (!exec(query)) {
        return std::nullopt;
    }
    auto loaded = bookFromQuery(query);
    query.finish();
    if (loaded) {
        refreshAvailability(*loaded);
        populateLeafCounts(*loaded);
    }
    return loaded;
}

void LibraryDatabase::populateLeafCounts(Book &book) const
{
    const SectionProgress progress = leafSectionProgress(book.id);
    book.totalLeafSections = progress.totalLeaves;
    book.readLeafSections = progress.readLeaves;
}

void LibraryDatabase::refreshAvailability(Book &book)
{
    const bool missing = book.path.isEmpty() || !QFileInfo::exists(book.path);
    if (missing == book.fileMissing) {
        return;
    }
    book.fileMissing = missing;
    QSqlQuery query(database());
    query.prepare(QStringLiteral("UPDATE books SET file_missing = ? WHERE id = ?"));
    query.addBindValue(missing ? 1 : 0);
    query.addBindValue(book.id);
    exec(query);
}

bool LibraryDatabase::writeMetadata(qint64 bookId, const BookMetadata &metadata)
{
    QStringList assignments;
    QVariantList values;
    if (metadata.title) {
        assignments << QStringLiteral("title = ?");
        values << (metadata.title->isEmpty() ? QStringLiteral("Untitled") : *metadata.title);
    }
    if (metadata.author) {
        assignments << QStringLiteral("author = ?");
        values << (metadata.author->isEmpty() ? QVariant() : QVariant(*metadata.author));
    }
    if (metadata.coverPath) {
        assignments << QStringLiteral("cover_path = ?");
        values << (metadata.coverPath->isEmpty() ? QVariant() : QVariant(*metadata.coverPath));
    }
    if (metadata.mimeType) {
        assignments << QStringLiteral("mime_type = ?");
        values << (metadata.mimeType->isEmpty() ? QVariant() : QVariant(*metadata.mimeType));
    }
    if (metadata.pageCount) {
        assignments << QStringLiteral("page_count = ?");
        values << *metadata.pageCount;
    }
    if (assignments.isEmpty()) {
        return book(bookId).has_value();
    }

    QSqlQuery query(database());
    query.prepare(QStringLiteral("UPDATE books SET ") + assignments.join(QStringLiteral(", ")) + QStringLiteral(" WHERE id = ?"));
    for (const QVariant &value : values) {
        query.addBindValue(value);
    }
    query.addBindValue(bookId);
    if (!exec(query)) {
        return false;
    }
    // SQLite reports zero changed rows when the stored values are already current.
    if (query.numRowsAffected() > 0) {
        return true;
    }
    QSqlQuery exists(database());
    exists.prepare(QStringLiteral("SELECT id FROM books WHERE id = ?"));
    exists.addBindValue(bookId);
    return exec(exists) && exists.next();
}

bool LibraryDatabase::writePath(qint64 bookId, const QString &path)
{
    QSqlQuery query(database());
    query.prepare(QStringLiteral("UPDATE books SET path = ?, file_missing = 0 WHERE id = ?"));
    query.addBindValue(path);
    query.addBindValue(bookId);
    return exec(query) && query.numRowsAffected() > 0;
}

bool LibraryDatabase::writeContentId(qint64 bookId, const QString &contentId)
{
    QSqlQuery query(database());
    query.prepare(QStringLiteral("UPDATE books SET content_id = ? WHERE id = ?"));
    query.addBindValue(contentId);
    query.addBindValue(bookId);
    return exec(query) && query.numRowsAffected() > 0;
}

LibraryDatabase::AddBookResult LibraryDatabase::addBook(const AddBookRequest &request)
{
    AddBookResult result;
    if (!m_open) {
        result.error = QStringLiteral("The library database is not open");
        return result;
    }

    const QFileInfo info(request.path);
    if (!info.exists() || !info.isFile()) {
        result.error = QStringLiteral("Document file not found");
        return result;
    }

    QString hashError;
    const QString contentId = contentIdForFile(info.absoluteFilePath(), &hashError);
    if (contentId.isEmpty()) {
        result.error = hashError;
        return result;
    }

    const QString path = canonicalPath(info.absoluteFilePath());
    BookMetadata metadata;
    metadata.title = request.title.isEmpty() ? info.completeBaseName() : request.title;
    if (!request.author.isEmpty()) {
        metadata.author = request.author;
    }
    if (!request.coverPath.isEmpty()) {
        metadata.coverPath = request.coverPath;
    }
    if (!request.mimeType.isEmpty()) {
        metadata.mimeType = request.mimeType;
    }
    if (request.pageCount > 0) {
        metadata.pageCount = request.pageCount;
    }

    QSqlDatabase db = database();
    if (!db.transaction()) {
        result.error = db.lastError().text();
        return result;
    }

    auto fail = [&](const QString &error) {
        db.rollback();
        result.bookId = -1;
        result.error = error.isEmpty() ? m_lastError : error;
        return result;
    };

    QSqlQuery byContent(db);
    byContent.prepare(QStringLiteral("SELECT id, path FROM books WHERE content_id = ?"));
    byContent.addBindValue(contentId);
    if (!exec(byContent)) {
        return fail(QString());
    }

    QSqlQuery byPath(db);
    byPath.prepare(QStringLiteral("SELECT id, content_id, path FROM books WHERE path = ?"));
    byPath.addBindValue(path);
    if (!exec(byPath)) {
        return fail(QString());
    }

    const bool foundContent = byContent.next();
    const bool foundPath = byPath.next();
    const qint64 contentBookId = foundContent ? byContent.value(0).toLongLong() : -1;
    const QString contentPath = foundContent ? byContent.value(1).toString() : QString();
    const qint64 pathBookId = foundPath ? byPath.value(0).toLongLong() : -1;
    byContent.finish();
    byPath.finish();

    if (foundContent && foundPath && contentBookId != pathBookId) {
        QSqlQuery detach(db);
        detach.prepare(QStringLiteral("UPDATE books SET path = '', file_missing = 1 WHERE id = ?"));
        detach.addBindValue(pathBookId);
        if (!exec(detach)) {
            return fail(QString());
        }
    }

    if (foundContent) {
        const bool oldMissing = contentPath.isEmpty() || !QFileInfo::exists(contentPath);
        const bool sameLocation = samePath(contentPath, path);
        if (!sameLocation && oldMissing) {
            if (!writePath(contentBookId, path)) {
                return fail(QString());
            }
            result.moved = true;
        }
        if (!writeMetadata(contentBookId, metadata)) {
            return fail(QString());
        }
        if (!db.commit()) {
            return fail(db.lastError().text());
        }
        result.bookId = contentBookId;
        result.duplicate = true;
        return result;
    }

    if (foundPath) {
        if (!writeContentId(pathBookId, contentId) || !writeMetadata(pathBookId, metadata)) {
            return fail(QString());
        }
        if (!db.commit()) {
            return fail(db.lastError().text());
        }
        result.bookId = pathBookId;
        return result;
    }

    QSqlQuery insert(db);
    insert.prepare(QStringLiteral("INSERT INTO books "
                                  "(content_id, path, title, author, cover_path, date_added, reading_status, page_count, mime_type, file_missing) "
                                  "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, 0)"));
    insert.addBindValue(contentId);
    insert.addBindValue(path);
    insert.addBindValue(*metadata.title);
    insert.addBindValue(request.author.isEmpty() ? QVariant() : QVariant(request.author));
    insert.addBindValue(request.coverPath.isEmpty() ? QVariant() : QVariant(request.coverPath));
    insert.addBindValue(iso(QDateTime::currentDateTimeUtc()));
    insert.addBindValue(statusToString(ReadingStatus::Unread));
    insert.addBindValue(request.pageCount);
    insert.addBindValue(request.mimeType.isEmpty() ? QVariant() : QVariant(request.mimeType));
    if (!exec(insert)) {
        return fail(QString());
    }
    if (!db.commit()) {
        return fail(db.lastError().text());
    }
    result.bookId = insert.lastInsertId().toLongLong();
    return result;
}

QList<LibraryDatabase::Book> LibraryDatabase::books()
{
    QList<Book> books;
    if (!m_open) {
        return books;
    }

    QSqlQuery query(database());
    if (!query.exec(QStringLiteral("SELECT * FROM books ORDER BY id ASC"))) {
        m_lastError = query.lastError().text();
        return books;
    }
    while (auto next = bookFromQuery(query)) {
        books.append(*next);
    }
    query.finish();
    for (Book &book : books) {
        refreshAvailability(book);
        populateLeafCounts(book);
    }
    return books;
}

QList<LibraryDatabase::Book> LibraryDatabase::recentBooks(int limit)
{
    QList<Book> recent;
    if (!m_open || limit <= 0) {
        return recent;
    }

    QSqlQuery query(database());
    query.prepare(QStringLiteral("SELECT b.* FROM books b "
                                 "INNER JOIN reading_activity a ON a.book_id = b.id "
                                 "GROUP BY b.id "
                                 "ORDER BY MAX(a.occurred_at) DESC, MAX(a.id) DESC "
                                 "LIMIT ?"));
    query.addBindValue(limit);
    if (!exec(query)) {
        return recent;
    }
    while (auto next = bookFromQuery(query)) {
        recent.append(*next);
    }
    query.finish();
    for (Book &book : recent) {
        refreshAvailability(book);
        populateLeafCounts(book);
    }
    return recent;
}

std::optional<LibraryDatabase::Book> LibraryDatabase::book(qint64 bookId)
{
    if (!m_open) {
        return std::nullopt;
    }
    return selectBook(QStringLiteral("id = ?"), bookId);
}

std::optional<LibraryDatabase::Book> LibraryDatabase::bookByPath(const QString &path)
{
    if (!m_open) {
        return std::nullopt;
    }
    return selectBook(QStringLiteral("path = ?"), canonicalPath(path));
}

std::optional<LibraryDatabase::Book> LibraryDatabase::bookByContentId(const QString &contentId)
{
    if (!m_open) {
        return std::nullopt;
    }
    return selectBook(QStringLiteral("content_id = ?"), contentId);
}

bool LibraryDatabase::updateMetadata(qint64 bookId, const BookMetadata &metadata)
{
    if (!m_open) {
        m_lastError = QStringLiteral("The library database is not open");
        return false;
    }
    return writeMetadata(bookId, metadata);
}

bool LibraryDatabase::updateReadingPosition(qint64 bookId, int pageNumber, const QString &viewport)
{
    if (!m_open) {
        return false;
    }

    auto current = book(bookId);
    if (!current) {
        return false;
    }

    ReadingStatus status = ReadingStatus::Reading;
    if (current->pageCount > 0 && pageNumber >= current->pageCount) {
        status = ReadingStatus::Finished;
    }

    const QDateTime started = current->dateStarted.isValid() ? current->dateStarted : QDateTime::currentDateTimeUtc();
    QSqlQuery query(database());
    query.prepare(QStringLiteral("UPDATE books SET page_number = ?, viewport = ?, reading_status = ?, date_started = ? WHERE id = ?"));
    query.addBindValue(pageNumber);
    query.addBindValue(viewport);
    query.addBindValue(statusToString(status));
    query.addBindValue(iso(started));
    query.addBindValue(bookId);
    return exec(query) && query.numRowsAffected() > 0;
}

bool LibraryDatabase::setReadingStatus(qint64 bookId, ReadingStatus status)
{
    if (!m_open) {
        return false;
    }
    QSqlQuery query(database());
    query.prepare(QStringLiteral("UPDATE books SET reading_status = ? WHERE id = ?"));
    query.addBindValue(statusToString(status));
    query.addBindValue(bookId);
    return exec(query) && query.numRowsAffected() > 0;
}

bool LibraryDatabase::removeBook(qint64 bookId)
{
    if (!m_open) {
        return false;
    }
    QSqlQuery query(database());
    query.prepare(QStringLiteral("DELETE FROM books WHERE id = ?"));
    query.addBindValue(bookId);
    return exec(query) && query.numRowsAffected() > 0;
}

QList<LibraryDatabase::Section> LibraryDatabase::sections(qint64 bookId) const
{
    QList<Section> sections;
    if (!m_open) {
        return sections;
    }

    QSqlQuery query(database());
    query.prepare(QStringLiteral("SELECT id, book_id, parent_id, section_key, title, sort_order, page_number, read_status "
                                 "FROM sections WHERE book_id = ? ORDER BY sort_order ASC, id ASC"));
    query.addBindValue(bookId);
    if (!exec(query)) {
        return sections;
    }
    while (query.next()) {
        Section section;
        section.id = query.value(0).toLongLong();
        section.bookId = query.value(1).toLongLong();
        section.parentId = query.value(2).isNull() ? -1 : query.value(2).toLongLong();
        section.sectionKey = query.value(3).toString();
        section.title = query.value(4).toString();
        section.sortOrder = query.value(5).toInt();
        section.pageNumber = query.value(6).isNull() ? -1 : query.value(6).toInt();
        section.readStatus = sectionStatusFromString(query.value(7).toString());
        sections.append(section);
    }
    return sections;
}

bool LibraryDatabase::replaceSections(qint64 bookId, const QList<SectionDraft> &drafts)
{
    if (!m_open || !book(bookId)) {
        return false;
    }

    QSet<QString> keys;
    for (const SectionDraft &draft : drafts) {
        if (draft.sectionKey.isEmpty() || keys.contains(draft.sectionKey)) {
            m_lastError = QStringLiteral("Section identifiers must be unique");
            return false;
        }
        keys.insert(draft.sectionKey);
    }
    for (const SectionDraft &draft : drafts) {
        if (!draft.parentKey.isEmpty() && !keys.contains(draft.parentKey)) {
            m_lastError = QStringLiteral("A section refers to a missing parent");
            return false;
        }
    }

    QSqlDatabase db = database();
    if (!db.transaction()) {
        m_lastError = db.lastError().text();
        return false;
    }

    QHash<QString, SectionStatus> previousStatus;
    QSqlQuery existing(db);
    existing.prepare(QStringLiteral("SELECT section_key, read_status FROM sections WHERE book_id = ?"));
    existing.addBindValue(bookId);
    if (!exec(existing)) {
        db.rollback();
        return false;
    }
    while (existing.next()) {
        previousStatus.insert(existing.value(0).toString(), sectionStatusFromString(existing.value(1).toString()));
    }

    QSqlQuery remove(db);
    remove.prepare(QStringLiteral("DELETE FROM sections WHERE book_id = ?"));
    remove.addBindValue(bookId);
    if (!exec(remove)) {
        db.rollback();
        return false;
    }

    QHash<QString, qint64> insertedIds;
    QList<SectionDraft> pending = drafts;
    while (!pending.isEmpty()) {
        bool progressed = false;
        for (int i = 0; i < pending.size();) {
            const SectionDraft &draft = pending.at(i);
            if (!draft.parentKey.isEmpty() && !insertedIds.contains(draft.parentKey)) {
                ++i;
                continue;
            }

            const SectionStatus status = previousStatus.value(draft.sectionKey, SectionStatus::Unread);
            QSqlQuery insert(db);
            insert.prepare(QStringLiteral("INSERT INTO sections (book_id, parent_id, section_key, title, sort_order, page_number, read_status) "
                                          "VALUES (?, ?, ?, ?, ?, ?, ?)"));
            insert.addBindValue(bookId);
            if (draft.parentKey.isEmpty()) {
                insert.addBindValue(QVariant());
            } else {
                insert.addBindValue(insertedIds.value(draft.parentKey));
            }
            insert.addBindValue(draft.sectionKey);
            insert.addBindValue(draft.title);
            insert.addBindValue(draft.sortOrder);
            insert.addBindValue(draft.pageNumber > 0 ? QVariant(draft.pageNumber) : QVariant());
            insert.addBindValue(sectionStatusToString(status));
            if (!exec(insert)) {
                db.rollback();
                return false;
            }
            insertedIds.insert(draft.sectionKey, insert.lastInsertId().toLongLong());
            pending.removeAt(i);
            progressed = true;
        }
        if (!progressed) {
            m_lastError = QStringLiteral("Section parents form a cycle");
            db.rollback();
            return false;
        }
    }

    if (!db.commit()) {
        m_lastError = db.lastError().text();
        return false;
    }
    return true;
}

bool LibraryDatabase::setSectionStatus(qint64 sectionId, SectionStatus status)
{
    if (!m_open) {
        return false;
    }
    QSqlQuery query(database());
    query.prepare(QStringLiteral("UPDATE sections SET read_status = ? WHERE id = ?"));
    query.addBindValue(sectionStatusToString(status));
    query.addBindValue(sectionId);
    return exec(query) && query.numRowsAffected() > 0;
}

LibraryDatabase::SectionProgress LibraryDatabase::leafSectionProgress(qint64 bookId) const
{
    SectionProgress progress;
    if (!m_open || bookId < 0) {
        return progress;
    }
    QSqlQuery query(database());
    query.prepare(QStringLiteral("SELECT COUNT(*), COALESCE(SUM(CASE WHEN s.read_status = 'read' THEN 1 ELSE 0 END), 0) "
                                 "FROM sections s "
                                 "WHERE s.book_id = ? "
                                 "AND NOT EXISTS (SELECT 1 FROM sections c WHERE c.book_id = s.book_id AND c.parent_id = s.id)"));
    query.addBindValue(bookId);
    if (exec(query) && query.next()) {
        progress.totalLeaves = query.value(0).toInt();
        progress.readLeaves = query.value(1).toInt();
    }
    return progress;
}

bool LibraryDatabase::setSectionsReadStatus(qint64 bookId,
                                            const QHash<QString, SectionStatus> &statusesByKey,
                                            const QString &sessionId,
                                            const QDateTime &occurredAt)
{
    if (!m_open || bookId < 0) {
        return false;
    }
    if (statusesByKey.isEmpty()) {
        return book(bookId).has_value();
    }

    QSet<int> activityPages;
    if (!sessionId.isEmpty()) {
        const QList<Section> previousSections = sections(bookId);
        const auto storedBook = book(bookId);
        const int pageCount = storedBook ? storedBook->pageCount : 0;
        for (const Section &section : previousSections) {
            const auto requestedStatus = statusesByKey.constFind(section.sectionKey);
            if (section.readStatus == SectionStatus::Read || requestedStatus == statusesByKey.cend() || requestedStatus.value() != SectionStatus::Read
                || section.pageNumber < 1) {
                continue;
            }

            const bool hasChildren = std::any_of(previousSections.cbegin(), previousSections.cend(), [&section](const Section &candidate) {
                return candidate.parentId == section.id;
            });
            if (hasChildren) {
                continue;
            }

            int lastPage = pageCount > 0 ? pageCount : section.pageNumber;
            int nextSectionPage = -1;
            for (const Section &candidate : previousSections) {
                if (candidate.sortOrder > section.sortOrder && candidate.pageNumber > section.pageNumber
                    && (nextSectionPage < 0 || candidate.pageNumber < nextSectionPage)) {
                    nextSectionPage = candidate.pageNumber;
                }
            }
            if (nextSectionPage > 0) {
                lastPage = pageCount > 0 ? qMin(lastPage, nextSectionPage - 1) : nextSectionPage - 1;
            }
            for (int page = section.pageNumber; page <= lastPage; ++page) {
                activityPages.insert(page);
            }
        }
    }

    QSqlDatabase db = database();
    if (!db.transaction()) {
        m_lastError = db.lastError().text();
        return false;
    }

    QSqlQuery update(db);
    update.prepare(QStringLiteral("UPDATE sections SET read_status = ? WHERE book_id = ? AND section_key = ?"));
    for (auto it = statusesByKey.cbegin(); it != statusesByKey.cend(); ++it) {
        update.addBindValue(sectionStatusToString(it.value()));
        update.addBindValue(bookId);
        update.addBindValue(it.key());
        if (!exec(update)) {
            db.rollback();
            return false;
        }
    }

    const SectionProgress progress = leafSectionProgress(bookId);
    if (progress.totalLeaves > 0) {
        QSqlQuery bookQuery(db);
        bookQuery.prepare(QStringLiteral("SELECT reading_status, page_number, date_started FROM books WHERE id = ?"));
        bookQuery.addBindValue(bookId);
        if (!exec(bookQuery) || !bookQuery.next()) {
            db.rollback();
            return false;
        }
        const ReadingStatus currentStatus = statusFromString(bookQuery.value(0).toString());
        const int pageNumber = bookQuery.value(1).isNull() ? -1 : bookQuery.value(1).toInt();
        const QDateTime existingStarted = fromIso(bookQuery.value(2));
        bookQuery.finish();

        ReadingStatus nextStatus = currentStatus;
        if (progress.readLeaves >= progress.totalLeaves) {
            nextStatus = ReadingStatus::Finished;
        } else if (progress.readLeaves > 0) {
            nextStatus = ReadingStatus::Reading;
        } else {
            if (currentStatus == ReadingStatus::Finished || (currentStatus == ReadingStatus::Reading && pageNumber <= 1)) {
                nextStatus = ReadingStatus::Unread;
            }
        }

        const QDateTime started = (nextStatus != ReadingStatus::Unread && !existingStarted.isValid())
            ? QDateTime::currentDateTimeUtc()
            : existingStarted;

        QSqlQuery updateBook(db);
        updateBook.prepare(QStringLiteral("UPDATE books SET reading_status = ?, date_started = ? WHERE id = ?"));
        updateBook.addBindValue(statusToString(nextStatus));
        updateBook.addBindValue(started.isValid() ? QVariant(iso(started)) : QVariant());
        updateBook.addBindValue(bookId);
        if (!exec(updateBook)) {
            db.rollback();
            return false;
        }
    }

    if (!activityPages.isEmpty()) {
        QSqlQuery activity(db);
        activity.prepare(QStringLiteral("INSERT INTO reading_activity (book_id, session_id, page_number, viewport, occurred_at, kind) "
                                        "VALUES (?, ?, ?, ?, ?, 'section_page_read')"));
        for (int page : std::as_const(activityPages)) {
            activity.bindValue(0, bookId);
            activity.bindValue(1, sessionId);
            activity.bindValue(2, page);
            activity.bindValue(3, QString());
            activity.bindValue(4, iso(occurredAt.isValid() ? occurredAt : QDateTime::currentDateTimeUtc()));
            if (!exec(activity)) {
                db.rollback();
                return false;
            }
        }
    }

    if (!db.commit()) {
        m_lastError = db.lastError().text();
        return false;
    }
    return true;
}

qint64 LibraryDatabase::recordActivity(qint64 bookId, const QString &sessionId, int pageNumber, const QString &viewport, ActivityKind kind)
{
    return recordActivity(bookId, sessionId, pageNumber, viewport, kind, QDateTime::currentDateTimeUtc());
}

qint64 LibraryDatabase::recordActivity(qint64 bookId,
                                       const QString &sessionId,
                                       int pageNumber,
                                       const QString &viewport,
                                       ActivityKind kind,
                                       const QDateTime &occurredAt)
{
    if (!m_open || sessionId.isEmpty() || (kind == ActivityKind::PageRead && pageNumber < 1) || !book(bookId)) {
        return -1;
    }

    QSqlQuery query(database());
    query.prepare(QStringLiteral("INSERT INTO reading_activity (book_id, session_id, page_number, viewport, occurred_at, kind) "
                                 "VALUES (?, ?, ?, ?, ?, ?)"));
    query.addBindValue(bookId);
    query.addBindValue(sessionId);
    query.addBindValue(pageNumber);
    query.addBindValue(viewport);
    query.addBindValue(iso(occurredAt.isValid() ? occurredAt : QDateTime::currentDateTimeUtc()));
    query.addBindValue(activityKindToString(kind));
    if (!exec(query)) {
        return -1;
    }
    return query.lastInsertId().toLongLong();
}

QList<LibraryDatabase::Activity> LibraryDatabase::activityForBook(qint64 bookId) const
{
    QList<Activity> activity;
    if (!m_open) {
        return activity;
    }

    QSqlQuery query(database());
    query.prepare(QStringLiteral("SELECT id, book_id, session_id, page_number, viewport, occurred_at, kind "
                                 "FROM reading_activity WHERE book_id = ? ORDER BY occurred_at ASC, id ASC"));
    query.addBindValue(bookId);
    if (!exec(query)) {
        return activity;
    }
    while (query.next()) {
        Activity entry;
        entry.id = query.value(0).toLongLong();
        entry.bookId = query.value(1).toLongLong();
        entry.sessionId = query.value(2).toString();
        entry.pageNumber = query.value(3).isNull() ? -1 : query.value(3).toInt();
        entry.viewport = query.value(4).toString();
        entry.occurredAt = fromIso(query.value(5));
        entry.kind = activityKindFromString(query.value(6).toString());
        activity.append(entry);
    }
    return activity;
}

int LibraryDatabase::distinctPagesRead(const QDateTime &start, const QDateTime &end) const
{
    if (!m_open || !start.isValid() || !end.isValid()) {
        return 0;
    }
    QSqlQuery query(database());
    query.prepare(QStringLiteral("SELECT COUNT(*) FROM (SELECT DISTINCT book_id, page_number FROM reading_activity "
                                 "WHERE kind = 'section_page_read' AND page_number > 0 AND occurred_at >= ? AND occurred_at < ?)"));
    query.addBindValue(iso(start));
    query.addBindValue(iso(end));
    if (!exec(query) || !query.next()) {
        return 0;
    }
    return query.value(0).toInt();
}

LibraryDatabase::Statistics LibraryDatabase::statistics(StatisticsPeriod period, const QDateTime &now) const
{
    Statistics result;
    result.selectedPeriod = period;
    if (!m_open) {
        return result;
    }

    const QDate today = (now.isValid() ? now : QDateTime::currentDateTime()).toLocalTime().date();
    const auto todayRange = dateRange(StatisticsPeriod::Daily, today);
    const auto weekRange = dateRange(StatisticsPeriod::Weekly, today);
    const auto monthRange = dateRange(StatisticsPeriod::Monthly, today);
    const auto yearRange = dateRange(StatisticsPeriod::Yearly, today);
    const auto selectedRange = dateRange(period, today);

    result.pagesToday = distinctPagesRead(todayRange.first, todayRange.second);
    result.pagesThisWeek = distinctPagesRead(weekRange.first, weekRange.second);
    result.pagesThisMonth = distinctPagesRead(monthRange.first, monthRange.second);
    result.pagesThisYear = distinctPagesRead(yearRange.first, yearRange.second);
    result.pagesInSelectedPeriod = distinctPagesRead(selectedRange.first, selectedRange.second);

    QSqlQuery booksQuery(database());
    booksQuery.prepare(QStringLiteral("SELECT COUNT(*), "
                                      "COALESCE(SUM(CASE WHEN reading_status = 'finished' THEN 1 ELSE 0 END), 0), "
                                      "COALESCE(SUM(CASE WHEN reading_status = 'reading' THEN 1 ELSE 0 END), 0), "
                                      "COALESCE(SUM(CASE WHEN reading_status = 'unread' THEN 1 ELSE 0 END), 0), "
                                      "COALESCE(SUM(CASE WHEN date_added >= ? AND date_added < ? THEN 1 ELSE 0 END), 0), "
                                      "COALESCE(SUM(CASE WHEN date_started >= ? AND date_started < ? THEN 1 ELSE 0 END), 0) "
                                      "FROM books"));
    booksQuery.addBindValue(iso(selectedRange.first));
    booksQuery.addBindValue(iso(selectedRange.second));
    booksQuery.addBindValue(iso(selectedRange.first));
    booksQuery.addBindValue(iso(selectedRange.second));
    if (exec(booksQuery) && booksQuery.next()) {
        result.totalBooks = booksQuery.value(0).toInt();
        result.completedBooks = booksQuery.value(1).toInt();
        result.inProgressBooks = booksQuery.value(2).toInt();
        result.notStartedBooks = booksQuery.value(3).toInt();
        result.booksAddedInSelectedPeriod = booksQuery.value(4).toInt();
        result.booksStartedInSelectedPeriod = booksQuery.value(5).toInt();
    }

    int bucketCount = 0;
    switch (period) {
    case StatisticsPeriod::Daily:
        bucketCount = 24;
        break;
    case StatisticsPeriod::Weekly:
        bucketCount = 7;
        break;
    case StatisticsPeriod::Monthly:
        bucketCount = today.daysInMonth();
        break;
    case StatisticsPeriod::Yearly:
        bucketCount = 12;
        break;
    }
    result.activity.reserve(bucketCount);
    for (int i = 0; i < bucketCount; ++i) {
        QDateTime bucketStart;
        QDateTime bucketEnd;
        QString label;
        switch (period) {
        case StatisticsPeriod::Daily:
            bucketStart = todayRange.first.addSecs(i * 60 * 60);
            bucketEnd = bucketStart.addSecs(60 * 60);
            label = bucketStart.toLocalTime().toString(QStringLiteral("h AP"));
            break;
        case StatisticsPeriod::Weekly:
            bucketStart = weekRange.first.addDays(i);
            bucketEnd = bucketStart.addDays(1);
            label = bucketStart.toLocalTime().toString(QStringLiteral("ddd"));
            break;
        case StatisticsPeriod::Monthly:
            bucketStart = monthRange.first.addDays(i);
            bucketEnd = bucketStart.addDays(1);
            label = QString::number(i + 1);
            break;
        case StatisticsPeriod::Yearly:
            bucketStart = QDateTime(QDate(today.year(), i + 1, 1), QTime(0, 0), Qt::LocalTime);
            bucketEnd = bucketStart.addMonths(1);
            label = bucketStart.toLocalTime().toString(QStringLiteral("MMM"));
            break;
        }
        result.activity.append({label, distinctPagesRead(bucketStart, bucketEnd)});
    }
    return result;
}
