/*
    SPDX-FileCopyrightText: 2007 Pino Toscano <pino@kde.org>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef TOCMODEL_H
#define TOCMODEL_H

#include <QAbstractItemModel>
#include <QList>
#include <QVariantMap>

namespace Okular
{
class Document;
class DocumentSynopsis;
class DocumentViewport;
}

class TOCModelPrivate;

class TOCModel : public QAbstractItemModel
{
    Q_OBJECT
    /**
     * How many items are in this model, useful for QML
     */
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Roles {
        PageRole = 0x000f0001,
        PageLabelRole,
        HighlightRole,
        HighlightedParentRole,
        ReadStatusRole,
        SectionKeyRole,
        ReadingTrackingEnabledRole
    };

    enum SectionReadState {
        Unread = 0,
        Partial = 1,
        Read = 2,
    };
    Q_ENUM(SectionReadState)

    explicit TOCModel(Okular::Document *document, QObject *parent = nullptr);
    ~TOCModel() override;

    // reimplementations from QAbstractItemModel
    QHash<int, QByteArray> roleNames() const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    bool hasChildren(const QModelIndex &parent = QModelIndex()) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
    QModelIndex index(int row, int column, const QModelIndex &parent = QModelIndex()) const override;
    QModelIndex parent(const QModelIndex &index) const override;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;

    void fill(const Okular::DocumentSynopsis *toc);
    void clear();
    void setCurrentViewport(const Okular::DocumentViewport &viewport);

    bool isEmpty() const;
    bool equals(const TOCModel *model) const;
    void setOldModelData(TOCModel *model, const QList<QModelIndex> &list);
    bool hasOldModelData() const;
    TOCModel *clearOldModelData() const;

    QString externalFileNameForIndex(const QModelIndex &index) const;
    Okular::DocumentViewport viewportForIndex(const QModelIndex &index) const;
    QString urlForIndex(const QModelIndex &index) const;

    void setReadingTrackingEnabled(bool enabled);
    bool isReadingTrackingEnabled() const;
    SectionReadState readStatusForIndex(const QModelIndex &index) const;
    QString sectionKeyForIndex(const QModelIndex &index) const;
    QVariantMap toggleReadStatus(const QModelIndex &index);
    QVariantMap setReadStatus(const QModelIndex &index, bool read);
    void applySectionStatuses(const QVariantMap &statusesByKey);
    QVariantMap allSectionStatuses() const;
    void leafProgress(int *readLeaves, int *totalLeaves) const;

    int count() const
    {
        return rowCount();
    }

Q_SIGNALS:
    void countChanged();
    void sectionStatusesChanged(const QVariantMap &changedStatuses);
    void leafProgressChanged(int readLeaves, int totalLeaves);

private:
    // storage
    friend class TOCModelPrivate;
    TOCModelPrivate *const d;
    bool checkequality(const TOCModel *model, const QModelIndex &parentA = QModelIndex(), const QModelIndex &parentB = QModelIndex()) const;
};

#endif
