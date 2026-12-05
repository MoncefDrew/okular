/*
    SPDX-FileCopyrightText: 2026 Okular Developers

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef OKULAR_COVERMANAGER_H
#define OKULAR_COVERMANAGER_H

#include <QImage>
#include <QPixmap>
#include <QSize>
#include <QString>

class CoverManager
{
public:
    struct ExtractedMetadata {
        QString title;
        QString author;
        QString mimeType;
        QString coverPath;
    };

    static QString coverCacheDir();
    static QString coverFilePath(const QString &contentId);
    static QString saveCoverImage(const QString &contentId, const QImage &image);
    static ExtractedMetadata extractFromFile(const QString &filePath, const QString &contentId);

    static QPixmap loadOrFallbackCover(const QString &coverPath,
                                       const QString &title,
                                       const QString &author,
                                       const QString &mimeType,
                                       const QSize &logicalSize,
                                       qreal devicePixelRatio = 1.0);

    static QPixmap generateFallbackCover(const QString &title,
                                         const QString &author,
                                         const QString &mimeType,
                                         const QSize &logicalSize,
                                         qreal devicePixelRatio = 1.0);

    static QString formatBadgeForMime(const QString &mimeType);
};

#endif // OKULAR_COVERMANAGER_H
