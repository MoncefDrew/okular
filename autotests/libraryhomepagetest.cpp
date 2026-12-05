/*
    SPDX-FileCopyrightText: 2026 Okular Developers

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QComboBox>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QImage>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalSpy>
#include <QScrollArea>
#include <QSqlDatabase>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include <KActionCollection>
#include <KZip>

#include "../core/document.h"
#include "../core/document_p.h"
#include "../part/part.h"
#include "../settings.h"
#include "../shell/bookcardwidget.h"
#include "../shell/covermanager.h"
#include "../shell/librarydatabase.h"
#include "../shell/libraryhomepage.h"
#include "../shell/shell.h"

namespace Okular
{
class PartTest
{
public:
    Okular::Document *partDocument(Okular::Part *part) const
    {
        return part->m_document;
    }
};
} // namespace Okular

class LibraryHomePageTest : public QObject, public Okular::PartTest
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    void testDisplayBooksProgressAndStatus();
    void testFoliateStyleCardsAndStatisticsDashboard();
    void testCoversAndFallbackCovers();
    void testExtractEpubAndFb2MetadataCover();
    void testOpenBookReturnHomeAndRestart();

private:
    QString writeFile(const QString &dir, const QString &name, const QByteArray &bytes) const;
};

void LibraryHomePageTest::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    Okular::Settings::instance(QStringLiteral("libraryhomepagetest"));
    if (!QSqlDatabase::isDriverAvailable(QStringLiteral("QSQLITE"))) {
        QSKIP("Qt SQLite driver is not available");
    }
}

void LibraryHomePageTest::init()
{
    Okular::Settings::self()->setDefaults();
    QFile::remove(LibraryDatabase::defaultDatabasePath());

    const QUrl epubUrl = QUrl::fromLocalFile(QStringLiteral(KDESRCDIR "data/contents.epub"));
    const QFileInfo epubInfo(epubUrl.toLocalFile());
    if (epubInfo.exists()) {
        QFile::remove(Okular::DocumentPrivate::docDataFileName(epubUrl, epubInfo.size()));
    }
}

void LibraryHomePageTest::cleanup()
{
    auto findShell = []() -> Shell * {
        const QWidgetList widgets = QApplication::topLevelWidgets();
        for (QWidget *w : widgets) {
            if (auto *shell = qobject_cast<Shell *>(w)) {
                return shell;
            }
        }
        return nullptr;
    };
    while (Shell *shell = findShell()) {
        delete shell;
    }
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

QString LibraryHomePageTest::writeFile(const QString &dir, const QString &name, const QByteArray &bytes) const
{
    const QString path = dir + QLatin1Char('/') + name;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size()) {
        return QString();
    }
    return path;
}

void LibraryHomePageTest::testDisplayBooksProgressAndStatus()
{
    LibraryDatabase::Book unread;
    unread.id = 1;
    unread.title = QStringLiteral("Unread Treatise");
    unread.author = QStringLiteral("Ada Lovelace");
    unread.pageCount = 200;
    unread.readingStatus = LibraryDatabase::ReadingStatus::Unread;

    LibraryDatabase::Book inProgress;
    inProgress.id = 2;
    inProgress.title = QStringLiteral("Deep Work Notes");
    inProgress.pageCount = 100;
    inProgress.pageNumber = 42;
    inProgress.readingStatus = LibraryDatabase::ReadingStatus::Reading;

    LibraryDatabase::Book unknownPagesInProgress;
    unknownPagesInProgress.id = 3;
    unknownPagesInProgress.title = QStringLiteral("Unknown Page Count");
    unknownPagesInProgress.pageCount = 0;
    unknownPagesInProgress.pageNumber = 5;
    unknownPagesInProgress.readingStatus = LibraryDatabase::ReadingStatus::Reading;

    LibraryDatabase::Book completed;
    completed.id = 4;
    completed.title = QStringLiteral("Finished Anthology");
    completed.pageCount = 50;
    completed.pageNumber = 50;
    completed.readingStatus = LibraryDatabase::ReadingStatus::Finished;

    QCOMPARE(BookCardWidget::completionPercentage(unread), 0);
    QCOMPARE(BookCardWidget::completionPercentage(inProgress), 42);
    // Must not invent fake percentage when pageCount is unknown.
    QCOMPARE(BookCardWidget::completionPercentage(unknownPagesInProgress), 0);
    QCOMPARE(BookCardWidget::completionPercentage(completed), 100);

    LibraryHomePage home;
    home.resize(900, 700);
    home.setBooks({}, {});
    QVERIFY(home.isEmptyStateVisible());
    QVERIFY(!home.isRecentSectionVisible());
    QCOMPARE(home.collectionCards().size(), 0);

    home.setBooks({unread, inProgress, unknownPagesInProgress, completed}, {inProgress});
    QVERIFY(!home.isEmptyStateVisible());
    QVERIFY(!home.isRecentSectionVisible());
    QCOMPARE(home.collectionCards().size(), 4);
    QCOMPARE(home.recentCards().size(), 0);
    QCOMPARE(home.collectionCards().first()->bookId(), qint64(2));
    QVERIFY(home.libraryTitleLabel()->text().contains(QStringLiteral("Library")));

    BookCardWidget *unreadCard = home.findCollectionCard(1);
    QVERIFY(unreadCard);
    QVERIFY(unreadCard->titleLabel()->isHidden());
    QCOMPARE(unreadCard->percentageLabel()->text(), QStringLiteral("0%"));
    QCOMPARE(unreadCard->progressBar()->value(), 0);
    QCOMPARE(unreadCard->statusLabel()->text(), QStringLiteral("Not Started"));
    QCOMPARE(unreadCard->frameShape(), QFrame::NoFrame);
    QVERIFY(unreadCard->findChild<QLabel *>(QStringLiteral("bookAuthorLabel"))->isHidden());
    QVERIFY(unreadCard->statusLabel()->isHidden());
    QVERIFY(unreadCard->progressBar()->isHidden());
    QVERIFY(!unreadCard->percentageLabel()->font().bold());
    QVERIFY(unreadCard->percentageLabel()->styleSheet().contains(QStringLiteral("color:")));

    BookCardWidget *readingCard = home.findCollectionCard(2);
    QVERIFY(readingCard);
    QCOMPARE(readingCard->percentageLabel()->text(), QStringLiteral("42%"));
    QCOMPARE(readingCard->progressBar()->value(), 42);
    QCOMPARE(readingCard->statusLabel()->text(), QStringLiteral("In Progress"));

    BookCardWidget *completedCard = home.findCollectionCard(4);
    QVERIFY(completedCard);
    QCOMPARE(completedCard->percentageLabel()->text(), QStringLiteral("100%"));
    QCOMPARE(completedCard->progressBar()->value(), 100);
    QCOMPARE(completedCard->statusLabel()->text(), QStringLiteral("Completed"));

    // Live update test
    inProgress.pageNumber = 75;
    home.updateBook(inProgress);
    QCOMPARE(readingCard->percentageLabel()->text(), QStringLiteral("75%"));
    QCOMPARE(readingCard->progressBar()->value(), 75);

    QSignalSpy clickSpy(&home, &LibraryHomePage::bookClicked);
    QTest::mouseClick(readingCard, Qt::LeftButton);
    QCOMPARE(clickSpy.count(), 1);
    QCOMPARE(clickSpy.takeFirst().at(0).toLongLong(), qint64(2));
}

void LibraryHomePageTest::testFoliateStyleCardsAndStatisticsDashboard()
{
    LibraryDatabase::Book longTitleBook;
    longTitleBook.id = 77;
    longTitleBook.title = QStringLiteral("A very long book title that should remain on a single line and end with an ellipsis");
    BookCardWidget card(longTitleBook);
    QVERIFY(card.titleLabel()->isHidden());

    LibraryHomePage home;
    QVERIFY(home.findChild<QWidget *>(QStringLiteral("readingStatisticsDashboard")));
    QVERIFY(home.findChild<QWidget *>(QStringLiteral("readingActivityChart")));
    QCOMPARE(home.selectedStatisticsPeriod(), LibraryDatabase::StatisticsPeriod::Weekly);

    LibraryDatabase::Statistics statistics;
    statistics.pagesToday = 2;
    statistics.pagesThisWeek = 8;
    statistics.pagesThisMonth = 21;
    statistics.pagesThisYear = 84;
    statistics.pagesInSelectedPeriod = 8;
    statistics.totalBooks = 12;
    statistics.completedBooks = 3;
    statistics.inProgressBooks = 4;
    statistics.notStartedBooks = 5;
    statistics.booksAddedInSelectedPeriod = 2;
    statistics.booksStartedInSelectedPeriod = 1;
    statistics.activity = {{QStringLiteral("Mon"), 1}, {QStringLiteral("Tue"), 3}};
    home.setStatistics(statistics);

    QCOMPARE(home.findChild<QLabel *>(QStringLiteral("dashboardPagesTodayValue"))->text(), QStringLiteral("2"));
    QCOMPARE(home.findChild<QLabel *>(QStringLiteral("dashboardPagesThisWeekValue"))->text(), QStringLiteral("8"));
    QCOMPARE(home.findChild<QLabel *>(QStringLiteral("dashboardTotalBooksValue"))->text(), QStringLiteral("12"));
    QCOMPARE(home.findChild<QLabel *>(QStringLiteral("dashboardCompletedBooksValue"))->text(), QStringLiteral("3"));
    QCOMPARE(home.findChild<QLabel *>(QStringLiteral("dashboardBooksAddedValue"))->text(), QStringLiteral("2"));
    QCOMPARE(home.findChild<QLabel *>(QStringLiteral("dashboardBooksStartedValue"))->text(), QStringLiteral("1"));
    QVERIFY(home.findChild<QLabel *>(QStringLiteral("selectedPeriodPagesValue"))->text().contains(QStringLiteral("8")));

    auto *selector = home.findChild<QComboBox *>(QStringLiteral("statisticsPeriodSelector"));
    QVERIFY(selector);
    QSignalSpy periodSpy(&home, &LibraryHomePage::statisticsPeriodChanged);
    selector->setCurrentIndex(2);
    QCOMPARE(home.selectedStatisticsPeriod(), LibraryDatabase::StatisticsPeriod::Monthly);
    QCOMPARE(periodSpy.count(), 1);
}

void LibraryHomePageTest::testCoversAndFallbackCovers()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    QImage img(120, 180, QImage::Format_ARGB32);
    img.fill(Qt::darkCyan);
    const QString savedCover = CoverManager::saveCoverImage(QStringLiteral("test-content-id"), img);
    QVERIFY(!savedCover.isEmpty());
    QVERIFY(QFile::exists(savedCover));

    LibraryDatabase::Book withCover;
    withCover.id = 10;
    withCover.title = QStringLiteral("Illustrated Atlas");
    withCover.coverPath = savedCover;
    withCover.mimeType = QStringLiteral("application/pdf");

    LibraryDatabase::Book withoutCover;
    withoutCover.id = 11;
    withoutCover.title = QStringLiteral("Title Only Book");
    withoutCover.author = QStringLiteral("Grace Hopper");
    withoutCover.mimeType = QStringLiteral("text/plain");

    BookCardWidget coverCard(withCover);
    BookCardWidget fallbackCard(withoutCover);

    QVERIFY(!coverCard.coverLabel()->pixmap(Qt::ReturnByValue).isNull());
    QVERIFY(!fallbackCard.coverLabel()->pixmap(Qt::ReturnByValue).isNull());

    const QPixmap fbA = CoverManager::generateFallbackCover(QStringLiteral("Alpha"), QString(), QStringLiteral("application/pdf"), QSize(172, 236));
    const QPixmap fbB = CoverManager::generateFallbackCover(QStringLiteral("Beta"), QString(), QStringLiteral("application/pdf"), QSize(172, 236));
    QVERIFY(!fbA.isNull());
    QVERIFY(!fbB.isNull());
    QVERIFY(fbA.toImage() != fbB.toImage());
}

void LibraryHomePageTest::testExtractEpubAndFb2MetadataCover()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    QImage coverImg(64, 96, QImage::Format_RGB32);
    coverImg.fill(QColor(0x2a, 0x6f, 0x97));
    QByteArray pngBytes;
    {
        QBuffer buf(&pngBytes);
        buf.open(QIODevice::WriteOnly);
        QVERIFY(coverImg.save(&buf, "PNG"));
    }

    const QString epubPath = dir.filePath(QStringLiteral("sample.epub"));
    {
        KZip zip(epubPath);
        QVERIFY(zip.open(QIODevice::WriteOnly));
        zip.writeFile(QStringLiteral("META-INF/container.xml"),
                      QByteArrayLiteral("<?xml version=\"1.0\"?>"
                                        "<container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
                                        "<rootfiles><rootfile full-path=\"OEBPS/content.opf\" media-type=\"application/oebps-package+xml\"/></rootfiles>"
                                        "</container>"));
        zip.writeFile(QStringLiteral("OEBPS/content.opf"),
                      QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"utf-8\"?>"
                                        "<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"2.0\">"
                                        "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\">"
                                        "<dc:title>Extracted EPUB Title</dc:title>"
                                        "<dc:creator>Jane Doe</dc:creator>"
                                        "<meta name=\"cover\" content=\"cover-img\"/>"
                                        "</metadata>"
                                        "<manifest>"
                                        "<item id=\"cover-img\" href=\"images/cover.png\" media-type=\"image/png\"/>"
                                        "</manifest>"
                                        "</package>"));
        zip.writeFile(QStringLiteral("OEBPS/images/cover.png"), pngBytes);
        QVERIFY(zip.close());
    }

    const QString epubCid = LibraryDatabase::contentIdForFile(epubPath);
    const CoverManager::ExtractedMetadata epubMeta = CoverManager::extractFromFile(epubPath, epubCid);
    QCOMPARE(epubMeta.title, QStringLiteral("Extracted EPUB Title"));
    QCOMPARE(epubMeta.author, QStringLiteral("Jane Doe"));
    QVERIFY(!epubMeta.coverPath.isEmpty());
    QVERIFY(QFile::exists(epubMeta.coverPath));

    const QByteArray fb2Xml = QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"utf-8\"?>"
                                                "<FictionBook xmlns=\"http://www.gribuser.ru/xml/fictionbook/2.0\" xmlns:l=\"http://www.w3.org/1999/xlink\">"
                                                "<description><title-info>"
                                                "<book-title>FB2 Sample</book-title>"
                                                "<author><first-name>Alan</first-name><last-name>Turing</last-name></author>"
                                                "<coverpage><image l:href=\"#c0\"/></coverpage>"
                                                "</title-info></description>"
                                                "<binary id=\"c0\" content-type=\"image/png\">")
        + pngBytes.toBase64() + QByteArrayLiteral("</binary></FictionBook>");
    const QString fb2Path = writeFile(dir.path(), QStringLiteral("sample.fb2"), fb2Xml);
    QVERIFY(!fb2Path.isEmpty());
    const QString fb2Cid = LibraryDatabase::contentIdForFile(fb2Path);
    const CoverManager::ExtractedMetadata fb2Meta = CoverManager::extractFromFile(fb2Path, fb2Cid);
    QCOMPARE(fb2Meta.title, QStringLiteral("FB2 Sample"));
    QCOMPARE(fb2Meta.author, QStringLiteral("Alan Turing"));
    QVERIFY(!fb2Meta.coverPath.isEmpty());
    QVERIFY(QFile::exists(fb2Meta.coverPath));
}

void LibraryHomePageTest::testOpenBookReturnHomeAndRestart()
{
    const QString epubPath = QStringLiteral(KDESRCDIR "data/contents.epub");
    QVERIFY(QFile::exists(epubPath));

    // Seed the library database with a saved reading position (page 3, 1-indexed) before launch
    qint64 seededId = -1;
    {
        LibraryDatabase db;
        QVERIFY(db.open(LibraryDatabase::defaultDatabasePath()));
        LibraryDatabase::AddBookRequest req;
        req.path = epubPath;
        req.title = QStringLiteral("Contents EPUB");
        req.pageCount = 10;
        seededId = db.addBook(req).bookId;
        QVERIFY(seededId > 0);
        QVERIFY(db.updateReadingPosition(seededId, 3, QStringLiteral("2")));
        db.close();
    }

    // Launch Shell -> starts on LibraryHomePage displaying the seeded book
    Shell *shell = new Shell;
    shell->show();
    QVERIFY(QTest::qWaitForWindowExposed(shell));

    auto *homePage = shell->findChild<LibraryHomePage *>();
    QVERIFY(homePage);
    QVERIFY(homePage->isVisible());
    QVERIFY(!homePage->isBackToReaderVisible());

    BookCardWidget *card = homePage->findCollectionCard(seededId);
    QVERIFY(card);
    QVERIFY(card->titleLabel()->isHidden());
    QCOMPARE(card->statusLabel()->text(), QStringLiteral("In Progress"));

    // The dashboard may place the collection below the initial viewport.
    auto *homeScrollArea = homePage->findChild<QScrollArea *>();
    QVERIFY(homeScrollArea);
    homeScrollArea->ensureWidgetVisible(card);
    // Click the book card -> opens document in reading interface and restores saved position (page index 2 => 1-based 3)
    QTest::mouseClick(card, Qt::LeftButton);
    Okular::Part *part = shell->findChild<Okular::Part *>();
    QVERIFY(part);
    QTRY_COMPARE(partDocument(part)->isOpened(), true);
    QCOMPARE(partDocument(part)->currentPage(), 2u);
    QVERIFY(!homePage->isVisible());

    // Advance reading position in viewer
    partDocument(part)->setViewportPage(3);
    QCOMPARE(partDocument(part)->currentPage(), 3u);

    // Return to Home Page without closing document or losing state
    QAction *homeAction = shell->actionCollection()->action(QStringLiteral("go_home_library"));
    QVERIFY(homeAction);
    homeAction->trigger();
    QVERIFY(homePage->isVisible());
    QVERIFY(homePage->isBackToReaderVisible());
    QCOMPARE(QFileInfo(part->url().toLocalFile()).canonicalFilePath(), QFileInfo(epubPath).canonicalFilePath());
    QCOMPARE(partDocument(part)->currentPage(), 3u);

    // Return back to reader via Back to Reader button -> document state preserved
    QTest::mouseClick(homePage->backToReaderButton(), Qt::LeftButton);
    QVERIFY(!homePage->isVisible());
    QCOMPARE(partDocument(part)->currentPage(), 3u);

    // Close shell cleanly (simulating application restart)
    delete shell;
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

    // Restart Shell -> library persists across restart and opens at saved page
    Shell *restarted = new Shell;
    restarted->show();
    QVERIFY(QTest::qWaitForWindowExposed(restarted));

    auto *restartedHome = restarted->findChild<LibraryHomePage *>();
    QVERIFY(restartedHome);
    QVERIFY(restartedHome->isVisible());
    BookCardWidget *restartedCard = restartedHome->findCollectionCard(seededId);
    QVERIFY(restartedCard);
    QVERIFY(restartedHome->isRecentSectionVisible());

    auto *restartedScrollArea = restartedHome->findChild<QScrollArea *>();
    QVERIFY(restartedScrollArea);
    restartedScrollArea->ensureWidgetVisible(restartedCard);
    QTest::mouseClick(restartedCard, Qt::LeftButton);
    Okular::Part *restartedPart = restarted->findChild<Okular::Part *>();
    QVERIFY(restartedPart);
    QTRY_COMPARE(partDocument(restartedPart)->isOpened(), true);
    QCOMPARE(partDocument(restartedPart)->currentPage(), 3u);
}

QTEST_MAIN(LibraryHomePageTest)
#include "libraryhomepagetest.moc"
