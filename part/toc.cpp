/*
    SPDX-FileCopyrightText: 2004-2006 Albert Astals Cid <aacid@kde.org>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "toc.h"

// qt/kde includes
#include <QContextMenuEvent>
#include <QEvent>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QMouseEvent>
#include <QProgressBar>
#include <QTreeView>
#include <qdom.h>

#include <KLineEdit>
#include <KLocalizedString>
#include <KTitleWidget>

// local includes
#include "core/action.h"
#include "gui/tocmodel.h"
#include "ktreeviewsearchline.h"
#include "pageitemdelegate.h"
#include "settings.h"

TOC::TOC(QWidget *parent, Okular::Document *document)
    : QWidget(parent)
    , m_document(document)
{
    QVBoxLayout *mainlay = new QVBoxLayout(this);
    mainlay->setSpacing(6);

    KTitleWidget *titleWidget = new KTitleWidget(this);
    titleWidget->setLevel(4);
    titleWidget->setText(i18n("Contents"));
    mainlay->addWidget(titleWidget);
    mainlay->setAlignment(titleWidget, Qt::AlignHCenter);
    m_searchLine = new KTreeViewSearchLine(this);
    mainlay->addWidget(m_searchLine);
    m_searchLine->setPlaceholderText(i18n("Search…"));
    m_searchLine->setCaseSensitivity(Okular::Settings::self()->contentsSearchCaseSensitive() ? Qt::CaseSensitive : Qt::CaseInsensitive);
    m_searchLine->setRegularExpression(Okular::Settings::self()->contentsSearchRegularExpression());
    connect(m_searchLine, &KTreeViewSearchLine::searchOptionsChanged, this, &TOC::saveSearchOptions);

    m_progressWidget = new QWidget(this);
    m_progressWidget->setObjectName(QStringLiteral("tocProgressSummary"));
    QVBoxLayout *progressLay = new QVBoxLayout(m_progressWidget);
    progressLay->setContentsMargins(2, 0, 2, 2);
    progressLay->setSpacing(4);
    m_progressLabel = new QLabel(m_progressWidget);
    QFont summaryFont = m_progressLabel->font();
    summaryFont.setPointSize(qMax(8, summaryFont.pointSize() - 1));
    m_progressLabel->setFont(summaryFont);
    m_progressBar = new QProgressBar(m_progressWidget);
    m_progressBar->setTextVisible(false);
    m_progressBar->setFixedHeight(4);
    progressLay->addWidget(m_progressLabel);
    progressLay->addWidget(m_progressBar);
    mainlay->addWidget(m_progressWidget);

    m_treeView = new QTreeView(this);
    mainlay->addWidget(m_treeView);
    m_model = new TOCModel(document, m_treeView);
    m_treeView->setModel(m_model);
    m_treeView->setSortingEnabled(false);
    m_treeView->setRootIsDecorated(true);
    m_treeView->setIndentation(16);
    m_treeView->setAlternatingRowColors(false);
    m_treeView->setMouseTracking(true);
    m_treeView->setUniformRowHeights(false);
    m_treeView->setItemDelegate(new PageItemDelegate(m_treeView));
    m_treeView->header()->hide();
    m_treeView->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_treeView->installEventFilter(this);
    m_treeView->viewport()->installEventFilter(this);
    connect(m_treeView, &QTreeView::clicked, this, &TOC::slotExecuted);
    connect(m_treeView, &QTreeView::activated, this, &TOC::slotExecuted);
    m_searchLine->setTreeView(m_treeView);

    m_emptyLabel = new QLabel(i18n("No table of contents available.\nChapter tracking is unavailable for this document."), this);
    m_emptyLabel->setObjectName(QStringLiteral("tocUnavailableLabel"));
    m_emptyLabel->setWordWrap(true);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    mainlay->addWidget(m_emptyLabel);

    connectModel(m_model);
    updateProgressBarStyle();
    updateEmptyAndProgressVisibility();
}

void TOC::connectModel(TOCModel *model)
{
    if (!model) {
        return;
    }
    model->setReadingTrackingEnabled(m_readingStatusEnabled);
    disconnect(model, nullptr, this, nullptr);
    connect(model, &TOCModel::sectionStatusesChanged, this, &TOC::sectionStatusesChanged);
    connect(model, &TOCModel::leafProgressChanged, this, &TOC::updateProgressSummary);
}

TOC::~TOC()
{
    m_document->removeObserver(this);
}

void TOC::notifySetup(const QList<Okular::Page *> & /*pages*/, int setupFlags)
{
    if (!(setupFlags & Okular::DocumentObserver::DocumentChanged)) {
        return;
    }

    // clear contents
    m_model->clear();

    // request synopsis description (is a dom tree)
    const Okular::DocumentSynopsis *syn = m_document->documentSynopsis();
    if (!syn) {
        if (m_document->isOpened()) {
            // Make sure we clear the reload old model data
            m_model->setOldModelData(nullptr, QList<QModelIndex>());
        }
        updateEmptyAndProgressVisibility();
        Q_EMIT hasTOC(false);
        return;
    }

    m_model->fill(syn);
    updateEmptyAndProgressVisibility();
    Q_EMIT hasTOC(!m_model->isEmpty());
}

void TOC::notifyCurrentPageChanged(int, int)
{
    m_model->setCurrentViewport(m_document->viewport());
}

void TOC::prepareForReload()
{
    if (m_model->isEmpty()) {
        return;
    }

    const QList<QModelIndex> list = expandedNodes();
    TOCModel *m = m_model;
    m_model = new TOCModel(m_document, m_treeView);
    m_model->setOldModelData(m, list);
    m->setParent(nullptr);
}

void TOC::rollbackReload()
{
    if (!m_model->hasOldModelData()) {
        return;
    }

    TOCModel *m = m_model;
    m_model = m->clearOldModelData();
    m_model->setParent(m_treeView);
    connectModel(m_model);
    delete m;
    updateEmptyAndProgressVisibility();
}

void TOC::finishReload()
{
    m_treeView->setModel(m_model);
    m_model->setParent(m_treeView);
    connectModel(m_model);
    updateEmptyAndProgressVisibility();
}

void TOC::setReadingStatusEnabled(bool enabled)
{
    m_readingStatusEnabled = enabled;
    if (m_model) {
        m_model->setReadingTrackingEnabled(enabled);
    }
    updateEmptyAndProgressVisibility();
    m_treeView->viewport()->update();
}

bool TOC::isReadingStatusEnabled() const
{
    return m_readingStatusEnabled;
}

void TOC::applySectionStatuses(const QVariantMap &statusesByKey)
{
    if (m_model) {
        m_model->applySectionStatuses(statusesByKey);
    }
}

QVariantMap TOC::sectionStatuses() const
{
    return m_model ? m_model->allSectionStatuses() : QVariantMap();
}

void TOC::toggleSectionStatus(const QModelIndex &index)
{
    if (m_model && index.isValid()) {
        m_model->toggleReadStatus(index);
    }
}

void TOC::setSectionReadStatus(const QModelIndex &index, bool read)
{
    if (m_model && index.isValid()) {
        m_model->setReadStatus(index, read);
    }
}

int TOC::sectionReadState(const QModelIndex &index) const
{
    return m_model ? static_cast<int>(m_model->readStatusForIndex(index)) : 0;
}

QString TOC::sectionKey(const QModelIndex &index) const
{
    return m_model ? m_model->sectionKeyForIndex(index) : QString();
}

void TOC::leafProgress(int *readLeaves, int *totalLeaves) const
{
    if (m_model) {
        m_model->leafProgress(readLeaves, totalLeaves);
    } else {
        if (readLeaves) {
            *readLeaves = 0;
        }
        if (totalLeaves) {
            *totalLeaves = 0;
        }
    }
}

QModelIndex TOC::contextMenuIndex() const
{
    return m_contextMenuIndex;
}

QTreeView *TOC::treeView() const
{
    return m_treeView;
}

TOCModel *TOC::model() const
{
    return m_model;
}

void TOC::updateProgressSummary(int readLeaves, int totalLeaves)
{
    if (totalLeaves <= 0) {
        m_progressBar->setRange(0, 1);
        m_progressBar->setValue(0);
        m_progressLabel->clear();
        m_progressWidget->setVisible(false);
        return;
    }
    m_progressBar->setRange(0, totalLeaves);
    m_progressBar->setValue(readLeaves);
    const int pct = qRound((readLeaves * 100.0) / totalLeaves);
    m_progressLabel->setText(i18ncp("progress summary in table of contents", "%2 / %1 section read (%3%)", "%2 / %1 sections read (%3%)", totalLeaves, readLeaves, pct));
    m_progressWidget->setVisible(m_readingStatusEnabled && !m_model->isEmpty());
}

void TOC::updateEmptyAndProgressVisibility()
{
    const bool empty = !m_model || m_model->isEmpty();
    m_treeView->setVisible(!empty);
    m_emptyLabel->setVisible(empty);
    int readLeaves = 0;
    int totalLeaves = 0;
    if (m_model) {
        m_model->leafProgress(&readLeaves, &totalLeaves);
    }
    updateProgressSummary(readLeaves, totalLeaves);
}

void TOC::updateProgressBarStyle()
{
    const QPalette pal = palette();
    const bool isDark = pal.color(QPalette::Base).lightness() < 128;
    const QColor fill = isDark ? QColor(0x3f, 0xb9, 0x50) : QColor(0x1a, 0x7f, 0x37);
    const QColor track = pal.color(QPalette::Window);
    const QColor muted = pal.color(QPalette::PlaceholderText);
    m_progressBar->setStyleSheet(
        QStringLiteral("QProgressBar { background-color: %1; border: none; border-radius: 2px; }"
                       "QProgressBar::chunk { background-color: %2; border-radius: 2px; }")
            .arg(track.name(), fill.name()));
    m_progressLabel->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(muted.name()));
    m_emptyLabel->setStyleSheet(QStringLiteral("QLabel { color: %1; padding: 16px; }").arg(muted.name()));
}

void TOC::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::PaletteChange) {
        updateProgressBarStyle();
        m_treeView->viewport()->update();
    }
    QWidget::changeEvent(event);
}

bool TOC::eventFilter(QObject *watched, QEvent *event)
{
    if (m_readingStatusEnabled && watched == m_treeView->viewport()) {
        if (event->type() == QEvent::MouseButtonPress) {
            const auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton) {
                const QModelIndex idx = m_treeView->indexAt(me->pos());
                if (idx.isValid() && PageItemDelegate::statusControlRect(m_treeView->visualRect(idx), m_treeView->layoutDirection()).contains(me->pos())) {
                    m_pressedStatusIndex = idx;
                    return true;
                }
            }
        } else if (event->type() == QEvent::MouseButtonRelease) {
            const auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton && m_pressedStatusIndex.isValid()) {
                const QPersistentModelIndex pressed = m_pressedStatusIndex;
                m_pressedStatusIndex = QPersistentModelIndex();
                const QModelIndex idx = m_treeView->indexAt(me->pos());
                if (idx == pressed && PageItemDelegate::statusControlRect(m_treeView->visualRect(idx), m_treeView->layoutDirection()).contains(me->pos())) {
                    toggleSectionStatus(idx);
                }
                return true;
            }
        } else if (event->type() == QEvent::MouseButtonDblClick) {
            const auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton) {
                const QModelIndex idx = m_treeView->indexAt(me->pos());
                if (idx.isValid() && PageItemDelegate::statusControlRect(m_treeView->visualRect(idx), m_treeView->layoutDirection()).contains(me->pos())) {
                    return true;
                }
            }
        }
    } else if (m_readingStatusEnabled && watched == m_treeView && event->type() == QEvent::KeyPress) {
        const auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Space) {
            const QModelIndex idx = m_treeView->currentIndex();
            if (idx.isValid()) {
                toggleSectionStatus(idx);
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

QList<QModelIndex> TOC::expandedNodes(const QModelIndex &parent) const
{
    QList<QModelIndex> list;
    for (int i = 0; i < m_model->rowCount(parent); i++) {
        const QModelIndex index = m_model->index(i, 0, parent);
        if (m_treeView->isExpanded(index)) {
            list << index;
        }
        if (m_model->hasChildren(index)) {
            list << expandedNodes(index);
        }
    }
    return list;
}

void TOC::reparseConfig()
{
    m_searchLine->setCaseSensitivity(Okular::Settings::contentsSearchCaseSensitive() ? Qt::CaseSensitive : Qt::CaseInsensitive);
    m_searchLine->setRegularExpression(Okular::Settings::contentsSearchRegularExpression());
    m_treeView->update();
}

void TOC::slotExecuted(const QModelIndex &index)
{
    if (!index.isValid()) {
        return;
    }

    QString url = m_model->urlForIndex(index);
    if (!url.isEmpty()) {
        Okular::BrowseAction action(QUrl::fromLocalFile(url));
        m_document->processAction(&action);
        return;
    }

    QString externalFileName = m_model->externalFileNameForIndex(index);
    Okular::DocumentViewport viewport = m_model->viewportForIndex(index);
    if (!externalFileName.isEmpty()) {
        Okular::GotoAction action(externalFileName, viewport);
        m_document->processAction(&action);
    } else if (viewport.isValid()) {
        m_document->setViewport(viewport);
    }
}

void TOC::saveSearchOptions()
{
    Okular::Settings::setContentsSearchRegularExpression(m_searchLine->regularExpression());
    Okular::Settings::setContentsSearchCaseSensitive(m_searchLine->caseSensitivity() == Qt::CaseSensitive ? true : false);
    Okular::Settings::self()->save();
}

void TOC::contextMenuEvent(QContextMenuEvent *e)
{
    QModelIndex index;
    if (e->reason() == QContextMenuEvent::Mouse) {
        index = m_treeView->indexAt(m_treeView->viewport()->mapFromGlobal(e->globalPos()));
    }
    if (!index.isValid()) {
        index = m_treeView->currentIndex();
    }
    if (!index.isValid()) {
        return;
    }

    m_contextMenuIndex = index;
    Okular::DocumentViewport viewport = m_model->viewportForIndex(index);

    Q_EMIT rightClick(viewport, e->globalPos(), m_model->data(index).toString());
}

void TOC::expandRecursively()
{
    QList<QModelIndex> worklist = {m_treeView->currentIndex()};
    if (!worklist[0].isValid()) {
        return;
    }
    while (!worklist.isEmpty()) {
        QModelIndex index = worklist.takeLast();
        m_treeView->expand(index);
        for (int i = 0; i < m_model->rowCount(index); i++) {
            worklist += m_model->index(i, 0, index);
        }
    }
}

void TOC::collapseRecursively()
{
    QList<QModelIndex> worklist = {m_treeView->currentIndex()};
    if (!worklist[0].isValid()) {
        return;
    }
    while (!worklist.isEmpty()) {
        QModelIndex index = worklist.takeLast();
        m_treeView->collapse(index);
        for (int i = 0; i < m_model->rowCount(index); i++) {
            worklist += m_model->index(i, 0, index);
        }
    }
}

void TOC::expandAll()
{
    m_treeView->expandAll();
}

void TOC::collapseAll()
{
    m_treeView->collapseAll();
}

#include "moc_toc.cpp"
