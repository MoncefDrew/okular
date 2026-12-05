/*
    SPDX-FileCopyrightText: 2026 Okular Developers

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef OKULAR_BOOKCARDWIDGET_H
#define OKULAR_BOOKCARDWIDGET_H

#include "librarydatabase.h"

#include <QFrame>

class QLabel;
class QProgressBar;

class BookCardWidget : public QFrame
{
    Q_OBJECT

public:
    explicit BookCardWidget(const LibraryDatabase::Book &book, QWidget *parent = nullptr);

    qint64 bookId() const;
    const LibraryDatabase::Book &book() const;
    void setBook(const LibraryDatabase::Book &book);

    static int completionPercentage(const LibraryDatabase::Book &book);
    static QString readingStatusText(LibraryDatabase::ReadingStatus status);

    QLabel *coverLabel() const;
    QLabel *titleLabel() const;
    QLabel *percentageLabel() const;
    QProgressBar *progressBar() const;
    QLabel *statusLabel() const;

    static constexpr int cardWidth()
    {
        return 196;
    }

Q_SIGNALS:
    void clicked(qint64 bookId);
    void removeRequested(qint64 bookId);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void refreshDisplay();
    void refreshCover();
    void updateCardStyle();

    LibraryDatabase::Book m_book;
    QLabel *m_coverLabel = nullptr;
    QLabel *m_titleLabel = nullptr;
    QLabel *m_authorLabel = nullptr;
    QLabel *m_statusLabel = nullptr;
    QLabel *m_percentLabel = nullptr;
    QProgressBar *m_progressBar = nullptr;

    QString m_cachedCoverKey;
    bool m_hovered = false;
    bool m_pressed = false;
    bool m_updatingStyle = false;
};

#endif // OKULAR_BOOKCARDWIDGET_H
