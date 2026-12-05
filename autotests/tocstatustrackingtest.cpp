/*
    SPDX-FileCopyrightText: 2026 Okular Developers

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <QAbstractItemModel>
#include <QApplication>
#include <QFile>
#include <QImage>
#include <QLabel>
#include <QPainter>
#include <QPalette>
#include <QProgressBar>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QStandardPaths>
#include <QStyleOptionViewItem>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeView>
#include <QUrl>

#include <KZip>

#include "../core/document.h"
#include "../gui/tocmodel.h"
#include "../part/pageitemdelegate.h"
#include "../part/part.h"
#include "../part/toc.h"
#include "../settings.h"
#include "../shell/bookcardwidget.h"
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
    TOC *partToc(Okular::Part *part) const
    {
        return part->m_toc;
    }
};
} // namespace Okular

class TocStatusTrackingTest : public QObject, public Okular::PartTest
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    void testHierarchicalTrackingAndLeafCounting();
    void testDuplicateChapterTitlesHaveDistinctKeys();
    void testIndependentStatusClickAndNavigation();
    void testDelegateVisualIndicatorsLightAndDarkThemes();
    void testUnsupportedDocumentWithoutToc();
    void testEpubPersistenceAcrossRestart();

private:
    QImage renderRow(const PageItemDelegate &delegate, const QModelIndex &idx, bool darkTheme, bool selected) const;
    QString createHierarchicalEpub(const QString &dir) const;
};

void TocStatusTrackingTest::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    Okular::Settings::instance(QStringLiteral("tocstatustrackingtest"));
    if (!QSqlDatabase::isDriverAvailable(QStringLiteral("QSQLITE"))) {
        QSKIP("Qt SQLite driver is not available");
    }
}

void TocStatusTrackingTest::init()
{
    Okular::Settings::self()->setDefaults();
    QFile::remove(LibraryDatabase::defaultDatabasePath());
}

void TocStatusTrackingTest::cleanup()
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

QString TocStatusTrackingTest::createHierarchicalEpub(const QString &dir) const
{
    const QString path = dir + QStringLiteral("/hierarchical.epub");
    KZip zip(path);
    if (!zip.open(QIODevice::WriteOnly)) {
        return QString();
    }

    zip.writeFile(QStringLiteral("mimetype"), QByteArrayLiteral("application/epub+zip"));
    zip.writeFile(QStringLiteral("META-INF/container.xml"),
                  QByteArrayLiteral("<?xml version=\"1.0\"?>"
                                    "<container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
                                    "<rootfiles><rootfile full-path=\"OEBPS/content.opf\" media-type=\"application/oebps-package+xml\"/></rootfiles>"
                                    "</container>"));
    zip.writeFile(QStringLiteral("OEBPS/content.opf"),
                  QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"utf-8\"?>"
                                    "<package xmlns=\"http://www.idpf.org/2007/opf\" unique-identifier=\"bookid\" version=\"2.0\">"
                                    "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\">"
                                    "<dc:title>Hierarchical Book</dc:title>"
                                    "<dc:creator>Test Author</dc:creator>"
                                    "<dc:identifier id=\"bookid\">urn:uuid:12345</dc:identifier>"
                                    "</metadata>"
                                    "<manifest>"
                                    "<item id=\"ncx\" href=\"toc.ncx\" media-type=\"application/x-dtbncx+xml\"/>"
                                    "<item id=\"ch1\" href=\"ch1.xhtml\" media-type=\"application/xhtml+xml\"/>"
                                    "<item id=\"ch2\" href=\"ch2.xhtml\" media-type=\"application/xhtml+xml\"/>"
                                    "</manifest>"
                                    "<spine toc=\"ncx\">"
                                    "<itemref idref=\"ch1\"/>"
                                    "<itemref idref=\"ch2\"/>"
                                    "</spine>"
                                    "</package>"));
    zip.writeFile(QStringLiteral("OEBPS/toc.ncx"),
                  QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"utf-8\"?>"
                                    "<ncx xmlns=\"http://www.daisy.org/z3986/2005/ncx/\" version=\"2005-1\">"
                                    "<head><meta name=\"dtb:uid\" content=\"urn:uuid:12345\"/></head>"
                                    "<docTitle><text>Hierarchical Book</text></docTitle>"
                                    "<navMap>"
                                    "<navPoint id=\"np-1\" playOrder=\"1\">"
                                    "  <navLabel><text>Chapter 1</text></navLabel>"
                                    "  <content src=\"ch1.xhtml\"/>"
                                    "  <navPoint id=\"np-1-1\" playOrder=\"2\">"
                                    "    <navLabel><text>Section 1.1</text></navLabel>"
                                    "    <content src=\"ch1.xhtml#s1\"/>"
                                    "  </navPoint>"
                                    "  <navPoint id=\"np-1-2\" playOrder=\"3\">"
                                    "    <navLabel><text>Summary</text></navLabel>"
                                    "    <content src=\"ch1.xhtml#s2\"/>"
                                    "  </navPoint>"
                                    "</navPoint>"
                                    "<navPoint id=\"np-2\" playOrder=\"4\">"
                                    "  <navLabel><text>Chapter 2</text></navLabel>"
                                    "  <content src=\"ch2.xhtml\"/>"
                                    "  <navPoint id=\"np-2-1\" playOrder=\"5\">"
                                    "    <navLabel><text>Section 2.1</text></navLabel>"
                                    "    <content src=\"ch2.xhtml#s1\"/>"
                                    "  </navPoint>"
                                    "  <navPoint id=\"np-2-2\" playOrder=\"6\">"
                                    "    <navLabel><text>Summary</text></navLabel>"
                                    "    <content src=\"ch2.xhtml#s2\"/>"
                                    "  </navPoint>"
                                    "</navPoint>"
                                    "</navMap>"
                                    "</ncx>"));
    zip.writeFile(QStringLiteral("OEBPS/ch1.xhtml"),
                  QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"utf-8\"?>"
                                    "<html xmlns=\"http://www.w3.org/1999/xhtml\"><body>"
                                    "<h1>Chapter 1</h1><p id=\"s1\">Section 1.1 text.</p><p id=\"s2\">Summary 1.</p>"
                                    "</body></html>"));
    zip.writeFile(QStringLiteral("OEBPS/ch2.xhtml"),
                  QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"utf-8\"?>"
                                    "<html xmlns=\"http://www.w3.org/1999/xhtml\"><body>"
                                    "<h1>Chapter 2</h1><p id=\"s1\">Section 2.1 text.</p><p id=\"s2\">Summary 2.</p>"
                                    "</body></html>"));
    if (!zip.close()) {
        return QString();
    }
    return path;
}

QImage TocStatusTrackingTest::renderRow(const PageItemDelegate &delegate, const QModelIndex &idx, bool darkTheme, bool selected) const
{
    QImage img(260, 32, QImage::Format_ARGB32_Premultiplied);
    img.fill(darkTheme ? QColor(0x1e, 0x1e, 0x1e) : QColor(0xff, 0xff, 0xff));

    QPalette pal;
    if (darkTheme) {
        pal.setColor(QPalette::Base, QColor(0x1e, 0x1e, 0x1e));
        pal.setColor(QPalette::Window, QColor(0x25, 0x25, 0x26));
        pal.setColor(QPalette::Text, QColor(0xee, 0xee, 0xee));
        pal.setColor(QPalette::PlaceholderText, QColor(0x9a, 0x9a, 0x9a));
        pal.setColor(QPalette::Highlight, QColor(0x26, 0x4f, 0x78));
        pal.setColor(QPalette::HighlightedText, Qt::white);
    } else {
        pal.setColor(QPalette::Base, Qt::white);
        pal.setColor(QPalette::Window, QColor(0xf6, 0xf8, 0xfa));
        pal.setColor(QPalette::Text, QColor(0x1f, 0x23, 0x28));
        pal.setColor(QPalette::PlaceholderText, QColor(0x65, 0x6d, 0x76));
        pal.setColor(QPalette::Highlight, QColor(0x09, 0x69, 0xda));
        pal.setColor(QPalette::HighlightedText, Qt::white);
    }

    QStyleOptionViewItem opt;
    opt.rect = QRect(0, 0, img.width(), img.height());
    opt.palette = pal;
    opt.direction = Qt::LeftToRight;
    opt.state = QStyle::State_Enabled | (selected ? QStyle::State_Selected : QStyle::State_None);

    QPainter p(&img);
    delegate.paint(&p, opt, idx);
    p.end();
    return img;
}

void TocStatusTrackingTest::testHierarchicalTrackingAndLeafCounting()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString epubPath = createHierarchicalEpub(dir.path());
    QVERIFY(!epubPath.isEmpty());

    Okular::Part part(nullptr, {});
    QVERIFY(part.openDocument(QUrl::fromLocalFile(epubPath), 0));

    TOC *toc = partToc(&part);
    QVERIFY(toc);
    QVERIFY(toc->isReadingStatusEnabled());
    QAbstractItemModel *model = toc->treeView()->model();
    QVERIFY(model);
    QCOMPARE(model->rowCount(), 2);

    const QModelIndex ch1 = model->index(0, 0);
    const QModelIndex ch2 = model->index(1, 0);
    QCOMPARE(model->rowCount(ch1), 2);
    QCOMPARE(model->rowCount(ch2), 2);

    // Initially all unread
    QCOMPARE(toc->sectionReadState(ch1), static_cast<int>(TOCModel::Unread));
    QCOMPARE(toc->sectionReadState(model->index(0, 0, ch1)), static_cast<int>(TOCModel::Unread));

    // Mark only first child read -> parent becomes Partial (orange)
    toc->setSectionReadStatus(model->index(0, 0, ch1), true);
    QCOMPARE(toc->sectionReadState(model->index(0, 0, ch1)), static_cast<int>(TOCModel::Read));
    QCOMPARE(toc->sectionReadState(ch1), static_cast<int>(TOCModel::Partial));

    // Verify leaf-level count does not double-count parent chapters (4 leaf sections total, 1 read)
    int readLeaves = 0;
    int totalLeaves = 0;
    toc->leafProgress(&readLeaves, &totalLeaves);
    QCOMPARE(readLeaves, 1);
    QCOMPARE(totalLeaves, 4);

    // Mark parent read -> all descendants become Read (green), 2 leaves read
    toc->setSectionReadStatus(ch1, true);
    QCOMPARE(toc->sectionReadState(ch1), static_cast<int>(TOCModel::Read));
    QCOMPARE(toc->sectionReadState(model->index(0, 0, ch1)), static_cast<int>(TOCModel::Read));
    QCOMPARE(toc->sectionReadState(model->index(1, 0, ch1)), static_cast<int>(TOCModel::Read));
    toc->leafProgress(&readLeaves, &totalLeaves);
    QCOMPARE(readLeaves, 2);

    // Mark parent unread -> all descendants become Unread (red)
    toc->setSectionReadStatus(ch1, false);
    QCOMPARE(toc->sectionReadState(ch1), static_cast<int>(TOCModel::Unread));
    QCOMPARE(toc->sectionReadState(model->index(0, 0, ch1)), static_cast<int>(TOCModel::Unread));
    QCOMPARE(toc->sectionReadState(model->index(1, 0, ch1)), static_cast<int>(TOCModel::Unread));
    toc->leafProgress(&readLeaves, &totalLeaves);
    QCOMPARE(readLeaves, 0);

    // Also verify PDF TOC if Poppler generator plugin is built
    if (QFile::exists(QCoreApplication::applicationDirPath() + QStringLiteral("/okular_generators/okularGenerator_poppler.so"))) {
        Okular::Part pdfPart(nullptr, {});
        QVERIFY(pdfPart.openDocument(QUrl::fromLocalFile(QStringLiteral(KDESRCDIR "data/tocreload.pdf")), 0));
        TOC *pdfToc = partToc(&pdfPart);
        QVERIFY(pdfToc);
        QVERIFY(pdfToc->treeView()->model()->rowCount() > 0);
    }
}

void TocStatusTrackingTest::testDuplicateChapterTitlesHaveDistinctKeys()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString epubPath = createHierarchicalEpub(dir.path());
    QVERIFY(!epubPath.isEmpty());

    Okular::Part part(nullptr, {});
    QVERIFY(part.openDocument(QUrl::fromLocalFile(epubPath), 0));

    TOC *toc = partToc(&part);
    QAbstractItemModel *model = toc->treeView()->model();
    const QModelIndex summary1 = model->index(1, 0, model->index(0, 0));
    const QModelIndex summary2 = model->index(1, 0, model->index(1, 0));
    QCOMPARE(summary1.data().toString(), QStringLiteral("Summary"));
    QCOMPARE(summary2.data().toString(), QStringLiteral("Summary"));
    QVERIFY(toc->sectionKey(summary1) != toc->sectionKey(summary2));

    // Marking one "Summary" Read leaves the other "Summary" Unread
    toc->setSectionReadStatus(summary1, true);
    QCOMPARE(toc->sectionReadState(summary1), static_cast<int>(TOCModel::Read));
    QCOMPARE(toc->sectionReadState(summary2), static_cast<int>(TOCModel::Unread));
}

void TocStatusTrackingTest::testIndependentStatusClickAndNavigation()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString epubPath = createHierarchicalEpub(dir.path());
    QVERIFY(!epubPath.isEmpty());

    Okular::Part part(nullptr, {});
    QVERIFY(part.openDocument(QUrl::fromLocalFile(epubPath), 0));

    part.widget()->resize(760, 540);
    part.widget()->show();
    QVERIFY(QTest::qWaitForWindowExposed(part.widget()));

    TOC *toc = partToc(&part);
    QVERIFY(toc);

    QTreeView *view = toc->treeView();
    QAbstractItemModel *model = view->model();
    QVERIFY(model->rowCount() >= 2);
    view->expandAll();
    QCoreApplication::processEvents();

    // Pick a chapter item targeting a page other than page 0
    QModelIndex targetIdx;
    for (int r = 0; r < model->rowCount(); ++r) {
        const QModelIndex idx = model->index(r, 0);
        if (idx.data(TOCModel::PageRole).toInt() > 1) {
            targetIdx = idx;
            break;
        }
    }
    if (!targetIdx.isValid()) {
        targetIdx = model->index(model->rowCount() - 1, 0);
    }
    QVERIFY(targetIdx.isValid());
    QVERIFY(targetIdx.data(TOCModel::PageRole).toInt() > 1);

    const uint pageBefore = partDocument(&part)->currentPage();
    view->scrollTo(targetIdx);
    const QRect rowRect = view->visualRect(targetIdx);
    QVERIFY(!rowRect.isEmpty());
    const QRect controlRect = PageItemDelegate::statusControlRect(rowRect, view->layoutDirection());

    // Clicking the status control toggles status WITHOUT navigating
    QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, controlRect.center());
    QCOMPARE(partDocument(&part)->currentPage(), pageBefore);
    QVERIFY(toc->sectionReadState(targetIdx) != static_cast<int>(TOCModel::Unread));

    // Clicking the chapter title navigates to the target page
    const int expectedPage = targetIdx.data(TOCModel::PageRole).toInt() - 1;
    const QPoint titlePoint(controlRect.right() + 20, rowRect.center().y());
    QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, titlePoint);
    QCOMPARE(int(partDocument(&part)->currentPage()), expectedPage);
}

void TocStatusTrackingTest::testDelegateVisualIndicatorsLightAndDarkThemes()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString epubPath = createHierarchicalEpub(dir.path());
    QVERIFY(!epubPath.isEmpty());

    Okular::Part part(nullptr, {});
    QVERIFY(part.openDocument(QUrl::fromLocalFile(epubPath), 0));

    TOC *toc = partToc(&part);
    QAbstractItemModel *model = toc->treeView()->model();
    const QModelIndex parentIdx = model->index(0, 0);
    QVERIFY(parentIdx.isValid());
    QVERIFY(model->rowCount(parentIdx) >= 2);

    PageItemDelegate delegate;
    const QModelIndex child0 = model->index(0, 0, parentIdx);
    const QModelIndex child1 = model->index(1, 0, parentIdx);
    toc->setSectionReadStatus(child0, true);

    // Distinct visual rendering for Read, Unread, Partial, Selected, and Light/Dark themes
    for (bool dark : {false, true}) {
        const QImage readImg = renderRow(delegate, child0, dark, false);
        const QImage unreadImg = renderRow(delegate, child1, dark, false);
        const QImage partialImg = renderRow(delegate, parentIdx, dark, false);
        const QImage selectedReadImg = renderRow(delegate, child0, dark, true);

        QVERIFY(!readImg.isNull());
        QVERIFY(!unreadImg.isNull());
        QVERIFY(!partialImg.isNull());
        QVERIFY(readImg != unreadImg);
        QVERIFY(readImg != partialImg);
        QVERIFY(unreadImg != partialImg);
        QVERIFY(readImg != selectedReadImg);

        // Verify left vertical accent bar region contains distinct green / red / orange pixels
        const QRgb readBarPixel = readImg.pixel(3, 16);
        const QRgb unreadBarPixel = unreadImg.pixel(3, 16);
        const QRgb partialBarPixel = partialImg.pixel(3, 16);
        QVERIFY(qGreen(readBarPixel) > qRed(readBarPixel));
        QVERIFY(qRed(unreadBarPixel) > qGreen(unreadBarPixel));
        QVERIFY(qRed(partialBarPixel) > qBlue(partialBarPixel));
    }
}

void TocStatusTrackingTest::testUnsupportedDocumentWithoutToc()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString txtPath = dir.filePath(QStringLiteral("plain.txt"));
    {
        QFile f(txtPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("Plain text document without any chapters or table of contents.\n");
    }

    Okular::Part part(nullptr, {});
    QVERIFY(part.openDocument(QUrl::fromLocalFile(txtPath), 0));

    TOC *toc = partToc(&part);
    QVERIFY(toc);
    QCOMPARE(toc->treeView()->model()->rowCount(), 0);
    int readLeaves = -1;
    int totalLeaves = -1;
    toc->leafProgress(&readLeaves, &totalLeaves);
    QCOMPARE(readLeaves, 0);
    QCOMPARE(totalLeaves, 0);

    auto *unavailableLabel = toc->findChild<QLabel *>(QStringLiteral("tocUnavailableLabel"));
    QVERIFY(unavailableLabel);
    QVERIFY(!unavailableLabel->isHidden());
}

void TocStatusTrackingTest::testEpubPersistenceAcrossRestart()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString epubPath = createHierarchicalEpub(dir.path());
    QVERIFY(!epubPath.isEmpty());

    QString markedKey;
    qint64 bookId = -1;

    {
        Shell *shell = new Shell;
        shell->show();
        QVERIFY(QTest::qWaitForWindowExposed(shell));
        QVERIFY(shell->openDocument(QUrl::fromLocalFile(epubPath), QString()));

        Okular::Part *part = shell->findChild<Okular::Part *>();
        QVERIFY(part);
        QTRY_COMPARE(partDocument(part)->isOpened(), true);

        TOC *toc = partToc(part);
        QAbstractItemModel *model = toc->treeView()->model();
        QVERIFY(model->rowCount() > 0);
        const QModelIndex ch1Idx = model->index(0, 0);
        const QModelIndex sec1Idx = model->index(0, 0, ch1Idx);
        markedKey = toc->sectionKey(sec1Idx);
        QVERIFY(!markedKey.isEmpty());

        toc->setSectionReadStatus(sec1Idx, true);
        QCOMPARE(toc->sectionReadState(sec1Idx), static_cast<int>(TOCModel::Read));
        QCOMPARE(toc->sectionReadState(ch1Idx), static_cast<int>(TOCModel::Partial));

        LibraryDatabase db;
        QVERIFY(db.open(LibraryDatabase::defaultDatabasePath()));
        const auto storedBook = db.bookByPath(epubPath);
        QVERIFY(storedBook.has_value());
        bookId = storedBook->id;
        QCOMPARE(storedBook->readLeafSections, 1);
        QCOMPARE(storedBook->totalLeafSections, 4);

        auto *homePage = shell->findChild<LibraryHomePage *>();
        QVERIFY(homePage);
        BookCardWidget *card = homePage->findCollectionCard(bookId);
        QVERIFY(card);
        QCOMPARE(BookCardWidget::completionPercentage(*storedBook), 25);
        QCOMPARE(card->progressBar()->value(), 25);

        delete shell;
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }

    // Restart Shell and reopen the EPUB -> chapter read and parent partial statuses must be restored from SQLite
    Shell *restarted = new Shell;
    restarted->show();
    QVERIFY(QTest::qWaitForWindowExposed(restarted));
    QVERIFY(restarted->openDocument(QUrl::fromLocalFile(epubPath), QString()));

    Okular::Part *restartedPart = restarted->findChild<Okular::Part *>();
    QVERIFY(restartedPart);
    QTRY_COMPARE(partDocument(restartedPart)->isOpened(), true);

    TOC *restartedToc = partToc(restartedPart);
    QAbstractItemModel *restartedModel = restartedToc->treeView()->model();
    const QModelIndex restoredCh1 = restartedModel->index(0, 0);
    const QModelIndex restoredSec1 = restartedModel->index(0, 0, restoredCh1);
    QCOMPARE(restartedToc->sectionKey(restoredSec1), markedKey);
    QCOMPARE(restartedToc->sectionReadState(restoredSec1), static_cast<int>(TOCModel::Read));
    QCOMPARE(restartedToc->sectionReadState(restoredCh1), static_cast<int>(TOCModel::Partial));
}

QTEST_MAIN(TocStatusTrackingTest)
#include "tocstatustrackingtest.moc"
