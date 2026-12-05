/*
    SPDX-FileCopyrightText: 2004-2006 Albert Astals Cid <aacid@kde.org>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef _OKULAR_TOC_H_
#define _OKULAR_TOC_H_

#include "core/document.h"
#include "core/observer.h"
#include <QModelIndex>
#include <QPersistentModelIndex>
#include <QVariantMap>
#include <qwidget.h>

#include "okularpart_export.h"

class QLabel;
class QModelIndex;
class QProgressBar;
class QTreeView;
class KTreeViewSearchLine;
class TOCModel;

namespace Okular
{
class Document;
class PartTest;
}

class OKULARPART_EXPORT TOC : public QWidget, public Okular::DocumentObserver
{
    Q_OBJECT
    friend class Okular::PartTest;

public:
    TOC(QWidget *parent, Okular::Document *document);
    ~TOC() override;

    // inherited from DocumentObserver
    void notifySetup(const QList<Okular::Page *> &pages, int setupFlags) override;
    void notifyCurrentPageChanged(int previous, int current) override;

    void reparseConfig();

    void prepareForReload();
    void rollbackReload();
    void finishReload();

    void setReadingStatusEnabled(bool enabled);
    bool isReadingStatusEnabled() const;
    void applySectionStatuses(const QVariantMap &statusesByKey);
    QVariantMap sectionStatuses() const;
    void toggleSectionStatus(const QModelIndex &index);
    void setSectionReadStatus(const QModelIndex &index, bool read);
    int sectionReadState(const QModelIndex &index) const;
    QString sectionKey(const QModelIndex &index) const;
    void leafProgress(int *readLeaves, int *totalLeaves) const;
    QModelIndex contextMenuIndex() const;
    QTreeView *treeView() const;
    TOCModel *model() const;

public Q_SLOTS:
    void expandRecursively();
    void collapseRecursively();
    void expandAll();
    void collapseAll();

Q_SIGNALS:
    void hasTOC(bool has);
    void rightClick(const Okular::DocumentViewport &, const QPoint, const QString &);
    void sectionStatusesChanged(const QVariantMap &changedStatuses);

private Q_SLOTS:
    void slotExecuted(const QModelIndex &);
    void saveSearchOptions();
    void updateProgressSummary(int readLeaves, int totalLeaves);

protected:
    void contextMenuEvent(QContextMenuEvent *e) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void connectModel(TOCModel *model);
    void updateEmptyAndProgressVisibility();
    void updateProgressBarStyle();
    QList<QModelIndex> expandedNodes(const QModelIndex &parent = QModelIndex()) const;

    Okular::Document *m_document;
    QTreeView *m_treeView;
    KTreeViewSearchLine *m_searchLine;
    TOCModel *m_model;
    QWidget *m_progressWidget = nullptr;
    QLabel *m_progressLabel = nullptr;
    QProgressBar *m_progressBar = nullptr;
    QLabel *m_emptyLabel = nullptr;
    QPersistentModelIndex m_pressedStatusIndex;
    QPersistentModelIndex m_contextMenuIndex;
    bool m_readingStatusEnabled = true;
};

#endif
