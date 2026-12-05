/*
    SPDX-FileCopyrightText: 2007 Pino Toscano <pino@kde.org>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "tocmodel.h"

#include <QApplication>
#include <QList>
#include <QTreeView>
#include <qdom.h>

#include <QFont>

#include "core/document.h"
#include "core/page.h"

Q_DECLARE_METATYPE(QModelIndex)

struct TOCItem {
    TOCItem();
    TOCItem(TOCItem *parent, const Okular::DocumentSynopsis::Element &e, int siblingIndex);
    ~TOCItem();

    TOCItem(const TOCItem &) = delete;
    TOCItem &operator=(const TOCItem &) = delete;

    QString text;
    QString sectionKey;
    Okular::DocumentViewport viewport;
    QString extFileName;
    QString url;
    bool highlight : 1;
    TOCModel::SectionReadState readState = TOCModel::Unread;
    TOCItem *parent;
    QList<TOCItem *> children;
    TOCModelPrivate *model;
};

class TOCModelPrivate
{
public:
    explicit TOCModelPrivate(TOCModel *qq);
    ~TOCModelPrivate();

    void addChildren(const QVector<Okular::DocumentSynopsis::Element> &nodes, TOCItem *parentItem);
    QModelIndex indexForItem(TOCItem *item) const;
    void findViewport(const Okular::DocumentViewport &viewport, TOCItem *item, QList<TOCItem *> &list) const;
    void setSubtreeState(TOCItem *item, TOCModel::SectionReadState state, QVariantMap &changed);
    void recomputeAncestors(TOCItem *item, QVariantMap &changed);
    void recomputeSubtreeParents(TOCItem *item);
    void applyStatusesRecursive(TOCItem *item, const QVariantMap &statusesByKey);
    void collectStatusesRecursive(const TOCItem *item, QVariantMap &out) const;
    void countLeavesRecursive(const TOCItem *item, int &readLeaves, int &totalLeaves) const;
    void copyStatesRecursive(TOCItem *dest, const TOCItem *src);
    void emitDataChangedRecursive(TOCItem *item);

    TOCModel *q;
    TOCItem *root;
    bool dirty : 1;
    bool readingTrackingEnabled : 1;
    Okular::Document *document;
    QList<TOCItem *> itemsToOpen;
    QList<TOCItem *> currentPage;
    TOCModel *m_oldModel;
    QList<QModelIndex> m_oldTocExpandedIndexes;
    Q_DISABLE_COPY(TOCModelPrivate)
};

TOCItem::TOCItem()
    : highlight(false)
    , parent(nullptr)
    , model(nullptr)
{
}

TOCItem::TOCItem(TOCItem *_parent, const Okular::DocumentSynopsis::Element &e, int siblingIndex)
    : highlight(false)
    , parent(_parent)
{
    parent->children.append(this);
    model = parent->model;
    text = e.title();

    QString identity = e.title();
    if (!e.url().isEmpty()) {
        identity += QLatin1Char('|') + e.url();
    } else if (const auto namedDestination = e.viewPortName()) {
        identity += QLatin1Char('|') + *namedDestination;
    }
    sectionKey = parent->sectionKey + QLatin1Char('/') + QString::number(siblingIndex) + QLatin1Char(':') + identity;

    // viewport loading
    if (auto vp = e.viewPort()) {
        // if the node has a viewport, set it
        viewport = vp.value();
    } else {
        // if the node references a viewport, get the reference and set it
        if (const auto page = e.viewPortName()) {
            Okular::DocumentViewport namedviewport = model->document->metaData(QStringLiteral("NamedViewport"), page.value()).value<Okular::DocumentViewport>();
            if (namedviewport.isValid()) {
                viewport = namedviewport;
            }
        }
    }

    extFileName = e.externalFileName();
    url = e.url();
}

TOCItem::~TOCItem()
{
    qDeleteAll(children);
}

TOCModelPrivate::TOCModelPrivate(TOCModel *qq)
    : q(qq)
    , root(new TOCItem)
    , dirty(false)
    , readingTrackingEnabled(true)
    , document(nullptr)
    , m_oldModel(nullptr)
{
    root->model = this;
}

TOCModelPrivate::~TOCModelPrivate()
{
    delete root;
    delete m_oldModel;
}

void TOCModelPrivate::addChildren(const QVector<Okular::DocumentSynopsis::Element> &nodes, TOCItem *parentItem)
{
    TOCItem *currentItem = nullptr;
    for (int index = 0; index < nodes.size(); ++index) {
        const auto &child = nodes.at(index);
        // insert the entry as top level (listview parented) or 2nd+ level
        currentItem = new TOCItem(parentItem, child, index);

        // descend recursively and advance to the next node
        addChildren(child.children(), currentItem);

        // open/keep close the item
        bool isOpen = child.isOpen();
        if (isOpen) {
            itemsToOpen.append(currentItem);
        }

        Q_EMIT q->countChanged();
    }
}

QModelIndex TOCModelPrivate::indexForItem(TOCItem *item) const
{
    if (item && item->parent) {
        int id = item->parent->children.indexOf(item);
        if (id >= 0 && id < item->parent->children.count()) {
            return q->createIndex(id, 0, item);
        }
    }
    return QModelIndex();
}

void TOCModelPrivate::findViewport(const Okular::DocumentViewport &viewport, TOCItem *item, QList<TOCItem *> &list) const
{
    TOCItem *todo = item;

    while (todo) {
        const TOCItem *current = todo;
        todo = nullptr;
        TOCItem *pos = nullptr;

        for (TOCItem *child : current->children) {
            if (child->viewport.isValid()) {
                if (child->viewport.pageNumber <= viewport.pageNumber) {
                    pos = child;
                    if (child->viewport.pageNumber == viewport.pageNumber) {
                        break;
                    }
                } else {
                    break;
                }
            }
        }
        if (pos) {
            list.append(pos);
            todo = pos;
        }
    }
}

void TOCModelPrivate::setSubtreeState(TOCItem *item, TOCModel::SectionReadState state, QVariantMap &changed)
{
    if (!item || item == root) {
        return;
    }
    if (item->readState != state) {
        item->readState = state;
        if (!item->sectionKey.isEmpty()) {
            changed.insert(item->sectionKey, state == TOCModel::Read);
        }
        const QModelIndex idx = indexForItem(item);
        if (idx.isValid()) {
            Q_EMIT q->dataChanged(idx, idx, {TOCModel::ReadStatusRole});
        }
    }
    for (TOCItem *child : std::as_const(item->children)) {
        setSubtreeState(child, state, changed);
    }
}

void TOCModelPrivate::recomputeAncestors(TOCItem *item, QVariantMap &changed)
{
    TOCItem *cursor = item ? item->parent : nullptr;
    while (cursor && cursor != root) {
        bool allRead = true;
        bool allUnread = true;
        for (const TOCItem *child : std::as_const(cursor->children)) {
            if (child->readState != TOCModel::Read) {
                allRead = false;
            }
            if (child->readState != TOCModel::Unread) {
                allUnread = false;
            }
        }
        const TOCModel::SectionReadState derived = allRead ? TOCModel::Read : (allUnread ? TOCModel::Unread : TOCModel::Partial);
        if (cursor->readState != derived) {
            cursor->readState = derived;
            if (!cursor->sectionKey.isEmpty()) {
                changed.insert(cursor->sectionKey, derived == TOCModel::Read);
            }
            const QModelIndex idx = indexForItem(cursor);
            if (idx.isValid()) {
                Q_EMIT q->dataChanged(idx, idx, {TOCModel::ReadStatusRole});
            }
        }
        cursor = cursor->parent;
    }
}

void TOCModelPrivate::recomputeSubtreeParents(TOCItem *item)
{
    if (!item) {
        return;
    }
    for (TOCItem *child : std::as_const(item->children)) {
        recomputeSubtreeParents(child);
    }
    if (item != root && !item->children.isEmpty()) {
        bool allRead = true;
        bool allUnread = true;
        for (const TOCItem *child : std::as_const(item->children)) {
            if (child->readState != TOCModel::Read) {
                allRead = false;
            }
            if (child->readState != TOCModel::Unread) {
                allUnread = false;
            }
        }
        item->readState = allRead ? TOCModel::Read : (allUnread ? TOCModel::Unread : TOCModel::Partial);
    }
}

void TOCModelPrivate::applyStatusesRecursive(TOCItem *item, const QVariantMap &statusesByKey)
{
    if (!item) {
        return;
    }
    if (item != root && item->children.isEmpty() && !item->sectionKey.isEmpty()) {
        const auto it = statusesByKey.constFind(item->sectionKey);
        if (it != statusesByKey.cend()) {
            item->readState = it->toBool() ? TOCModel::Read : TOCModel::Unread;
        } else {
            item->readState = TOCModel::Unread;
        }
    }
    for (TOCItem *child : std::as_const(item->children)) {
        applyStatusesRecursive(child, statusesByKey);
    }
}

void TOCModelPrivate::collectStatusesRecursive(const TOCItem *item, QVariantMap &out) const
{
    if (!item) {
        return;
    }
    if (item != root && !item->sectionKey.isEmpty()) {
        out.insert(item->sectionKey, item->readState == TOCModel::Read);
    }
    for (const TOCItem *child : std::as_const(item->children)) {
        collectStatusesRecursive(child, out);
    }
}

void TOCModelPrivate::countLeavesRecursive(const TOCItem *item, int &readLeaves, int &totalLeaves) const
{
    if (!item) {
        return;
    }
    if (item != root && item->children.isEmpty()) {
        ++totalLeaves;
        if (item->readState == TOCModel::Read) {
            ++readLeaves;
        }
        return;
    }
    for (const TOCItem *child : std::as_const(item->children)) {
        countLeavesRecursive(child, readLeaves, totalLeaves);
    }
}

void TOCModelPrivate::copyStatesRecursive(TOCItem *dest, const TOCItem *src)
{
    if (!dest || !src || dest->children.size() != src->children.size()) {
        return;
    }
    dest->readState = src->readState;
    for (int i = 0; i < dest->children.size(); ++i) {
        copyStatesRecursive(dest->children.at(i), src->children.at(i));
    }
}

void TOCModelPrivate::emitDataChangedRecursive(TOCItem *item)
{
    if (!item) {
        return;
    }
    if (!item->children.isEmpty()) {
        const QModelIndex parentIdx = item == root ? QModelIndex() : indexForItem(item);
        const QModelIndex first = q->index(0, 0, parentIdx);
        const QModelIndex last = q->index(item->children.size() - 1, 0, parentIdx);
        if (first.isValid() && last.isValid()) {
            Q_EMIT q->dataChanged(first, last, {TOCModel::ReadStatusRole});
        }
        for (TOCItem *child : std::as_const(item->children)) {
            emitDataChangedRecursive(child);
        }
    }
}

TOCModel::TOCModel(Okular::Document *document, QObject *parent)
    : QAbstractItemModel(parent)
    , d(new TOCModelPrivate(this))
{
    d->document = document;

    qRegisterMetaType<QModelIndex>();
}

TOCModel::~TOCModel()
{
    delete d;
}

QHash<int, QByteArray> TOCModel::roleNames() const
{
    QHash<int, QByteArray> roles = QAbstractItemModel::roleNames();
    roles[PageRole] = "page";
    roles[PageLabelRole] = "pageLabel";
    roles[HighlightRole] = "highlight";
    roles[HighlightedParentRole] = "highlightedParent";
    roles[ReadStatusRole] = "readStatus";
    roles[SectionKeyRole] = "sectionKey";
    roles[ReadingTrackingEnabledRole] = "readingTrackingEnabled";
    return roles;
}

int TOCModel::columnCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent)
    return 1;
}

QVariant TOCModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid()) {
        return QVariant();
    }

    TOCItem *item = static_cast<TOCItem *>(index.internalPointer());
    switch (role) {
    case Qt::DisplayRole:
    case Qt::ToolTipRole:
        return item->text;
        break;
    case Qt::FontRole:
        if (item->highlight) {
            QFont font;
            font.setBold(true);

            const TOCItem *lastHighlighted = d->currentPage.last();

            // in the mobile version our parent is not a QTreeView; embolden the last highlighted item
            // TODO misusing parent() here, fix
            QTreeView *view = dynamic_cast<QTreeView *>(QObject::parent());
            if (!view) {
                if (item == lastHighlighted) {
                    return font;
                }
                return QVariant();
            }

            if (view->isExpanded(index)) {
                // if this is the last highlighted node, its child is on a page below, thus it gets emboldened
                if (item == lastHighlighted) {
                    return font;
                }
            } else {
                return font;
            }
        }
        break;
    case HighlightRole:
        return item->highlight;
    case PageRole:
        if (item->viewport.isValid()) {
            return item->viewport.pageNumber + 1;
        }
        break;
    case PageLabelRole:
        if (item->viewport.isValid() && item->viewport.pageNumber < int(d->document->pages())) {
            return d->document->page(item->viewport.pageNumber)->label();
        }
        break;
    case ReadStatusRole:
        return static_cast<int>(item->readState);
    case SectionKeyRole:
        return item->sectionKey;
    case ReadingTrackingEnabledRole:
        return d->readingTrackingEnabled;
    }
    return QVariant();
}

bool TOCModel::hasChildren(const QModelIndex &parent) const
{
    if (!parent.isValid()) {
        return true;
    }

    TOCItem *item = static_cast<TOCItem *>(parent.internalPointer());
    return !item->children.isEmpty();
}

QVariant TOCModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal) {
        return QVariant();
    }

    if (section == 0 && role == Qt::DisplayRole) {
        return QStringLiteral("Topics");
    }

    return QVariant();
}

QModelIndex TOCModel::index(int row, int column, const QModelIndex &parent) const
{
    if (row < 0 || column != 0) {
        return QModelIndex();
    }

    TOCItem *item = parent.isValid() ? static_cast<TOCItem *>(parent.internalPointer()) : d->root;
    if (row < item->children.count()) {
        return createIndex(row, column, item->children.at(row));
    }

    return QModelIndex();
}

QModelIndex TOCModel::parent(const QModelIndex &index) const
{
    if (!index.isValid()) {
        return QModelIndex();
    }

    TOCItem *item = static_cast<TOCItem *>(index.internalPointer());
    return d->indexForItem(item->parent);
}

int TOCModel::rowCount(const QModelIndex &parent) const
{
    TOCItem *item = parent.isValid() ? static_cast<TOCItem *>(parent.internalPointer()) : d->root;
    return item->children.count();
}

static QModelIndex indexForIndex(const QModelIndex &oldModelIndex, QAbstractItemModel *newModel)
{
    QModelIndex newModelIndex;
    if (oldModelIndex.parent().isValid()) {
        newModelIndex = newModel->index(oldModelIndex.row(), oldModelIndex.column(), indexForIndex(oldModelIndex.parent(), newModel));
    } else {
        newModelIndex = newModel->index(oldModelIndex.row(), oldModelIndex.column());
    }
    return newModelIndex;
}

void TOCModel::fill(const Okular::DocumentSynopsis *toc)
{
    if (!toc) {
        return;
    }

    clear();
    Q_EMIT layoutAboutToBeChanged();
    d->addChildren(toc->children(), d->root);
    d->dirty = true;
    Q_EMIT layoutChanged();
    if (equals(d->m_oldModel)) {
        d->copyStatesRecursive(d->root, d->m_oldModel->d->root);
        for (const QModelIndex &oldIndex : std::as_const(d->m_oldTocExpandedIndexes)) {
            const QModelIndex idx = indexForIndex(oldIndex, this);
            if (!idx.isValid()) {
                continue;
            }

            // TODO misusing parent() here, fix
            QMetaObject::invokeMethod(QObject::parent(), "expand", Qt::QueuedConnection, Q_ARG(QModelIndex, idx));
        }
    } else {
        for (TOCItem *item : std::as_const(d->itemsToOpen)) {
            const QModelIndex idx = d->indexForItem(item);
            if (!idx.isValid()) {
                continue;
            }

            // TODO misusing parent() here, fix
            QMetaObject::invokeMethod(QObject::parent(), "expand", Qt::QueuedConnection, Q_ARG(QModelIndex, idx));
        }
    }
    d->itemsToOpen.clear();
    delete d->m_oldModel;
    d->m_oldModel = nullptr;
    d->m_oldTocExpandedIndexes.clear();

    int readLeaves = 0;
    int totalLeaves = 0;
    leafProgress(&readLeaves, &totalLeaves);
    Q_EMIT leafProgressChanged(readLeaves, totalLeaves);
}

void TOCModel::clear()
{
    if (!d->dirty) {
        return;
    }

    beginResetModel();
    qDeleteAll(d->root->children);
    d->root->children.clear();
    d->currentPage.clear();
    endResetModel();
    d->dirty = false;
    Q_EMIT leafProgressChanged(0, 0);
}

void TOCModel::setCurrentViewport(const Okular::DocumentViewport &viewport)
{
    for (TOCItem *item : std::as_const(d->currentPage)) {
        QModelIndex idx = d->indexForItem(item);
        if (!idx.isValid()) {
            continue;
        }

        item->highlight = false;
        Q_EMIT dataChanged(idx, idx);
    }
    d->currentPage.clear();

    QList<TOCItem *> newCurrentPage;
    d->findViewport(viewport, d->root, newCurrentPage);

    d->currentPage = newCurrentPage;

    for (TOCItem *item : std::as_const(d->currentPage)) {
        QModelIndex idx = d->indexForItem(item);
        if (!idx.isValid()) {
            continue;
        }

        item->highlight = true;
        Q_EMIT dataChanged(idx, idx);
    }
}

bool TOCModel::isEmpty() const
{
    return d->root->children.isEmpty();
}

bool TOCModel::equals(const TOCModel *model) const
{
    if (model) {
        return checkequality(model);
    } else {
        return false;
    }
}

void TOCModel::setOldModelData(TOCModel *model, const QList<QModelIndex> &list)
{
    delete d->m_oldModel;
    d->m_oldModel = model;
    d->m_oldTocExpandedIndexes = list;
}

bool TOCModel::hasOldModelData() const
{
    return (d->m_oldModel != nullptr);
}

TOCModel *TOCModel::clearOldModelData() const
{
    TOCModel *oldModel = d->m_oldModel;
    d->m_oldModel = nullptr;
    d->m_oldTocExpandedIndexes.clear();
    return oldModel;
}

QString TOCModel::externalFileNameForIndex(const QModelIndex &index) const
{
    if (!index.isValid()) {
        return QString();
    }

    const TOCItem *item = static_cast<TOCItem *>(index.internalPointer());
    return item->extFileName;
}

Okular::DocumentViewport TOCModel::viewportForIndex(const QModelIndex &index) const
{
    if (!index.isValid()) {
        return Okular::DocumentViewport();
    }

    const TOCItem *item = static_cast<TOCItem *>(index.internalPointer());
    return item->viewport;
}

QString TOCModel::urlForIndex(const QModelIndex &index) const
{
    if (!index.isValid()) {
        return QString();
    }

    const TOCItem *item = static_cast<TOCItem *>(index.internalPointer());
    return item->url;
}

void TOCModel::setReadingTrackingEnabled(bool enabled)
{
    if (d->readingTrackingEnabled == enabled) {
        return;
    }
    d->readingTrackingEnabled = enabled;
    d->emitDataChangedRecursive(d->root);
}

bool TOCModel::isReadingTrackingEnabled() const
{
    return d->readingTrackingEnabled;
}

TOCModel::SectionReadState TOCModel::readStatusForIndex(const QModelIndex &index) const
{
    if (!index.isValid()) {
        return Unread;
    }
    const TOCItem *item = static_cast<TOCItem *>(index.internalPointer());
    return item->readState;
}

QString TOCModel::sectionKeyForIndex(const QModelIndex &index) const
{
    if (!index.isValid()) {
        return QString();
    }
    const TOCItem *item = static_cast<TOCItem *>(index.internalPointer());
    return item->sectionKey;
}

QVariantMap TOCModel::toggleReadStatus(const QModelIndex &index)
{
    if (!index.isValid()) {
        return {};
    }
    const TOCItem *item = static_cast<TOCItem *>(index.internalPointer());
    const bool markRead = (item->readState != Read);
    return setReadStatus(index, markRead);
}

QVariantMap TOCModel::setReadStatus(const QModelIndex &index, bool read)
{
    if (!index.isValid()) {
        return {};
    }
    TOCItem *item = static_cast<TOCItem *>(index.internalPointer());
    const SectionReadState target = read ? Read : Unread;

    QVariantMap changed;
    d->setSubtreeState(item, target, changed);
    d->recomputeAncestors(item, changed);

    if (!changed.isEmpty()) {
        Q_EMIT sectionStatusesChanged(changed);
    }
    int readLeaves = 0;
    int totalLeaves = 0;
    leafProgress(&readLeaves, &totalLeaves);
    Q_EMIT leafProgressChanged(readLeaves, totalLeaves);
    return changed;
}

void TOCModel::applySectionStatuses(const QVariantMap &statusesByKey)
{
    d->applyStatusesRecursive(d->root, statusesByKey);
    d->recomputeSubtreeParents(d->root);
    d->emitDataChangedRecursive(d->root);

    int readLeaves = 0;
    int totalLeaves = 0;
    leafProgress(&readLeaves, &totalLeaves);
    Q_EMIT leafProgressChanged(readLeaves, totalLeaves);
}

QVariantMap TOCModel::allSectionStatuses() const
{
    QVariantMap out;
    d->collectStatusesRecursive(d->root, out);
    return out;
}

void TOCModel::leafProgress(int *readLeaves, int *totalLeaves) const
{
    int read = 0;
    int total = 0;
    d->countLeavesRecursive(d->root, read, total);
    if (readLeaves) {
        *readLeaves = read;
    }
    if (totalLeaves) {
        *totalLeaves = total;
    }
}

bool TOCModel::checkequality(const TOCModel *model, const QModelIndex &parentA, const QModelIndex &parentB) const
{
    if (rowCount(parentA) != model->rowCount(parentB)) {
        return false;
    }
    for (int i = 0; i < rowCount(parentA); i++) {
        QModelIndex indxA = index(i, 0, parentA);
        QModelIndex indxB = model->index(i, 0, parentB);
        if (indxA.data() != indxB.data()) {
            return false;
        }
        if (hasChildren(indxA) != model->hasChildren(indxB)) {
            return false;
        }
        if (!checkequality(model, indxA, indxB)) {
            return false;
        }
    }
    return true;
}
#include "moc_tocmodel.cpp"
