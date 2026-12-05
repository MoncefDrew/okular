/*
    SPDX-FileCopyrightText: 2026 Okular Developers

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "covermanager.h"

#include <KZip>

#include <QCollator>
#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontMetrics>
#include <QHash>
#include <QLinearGradient>
#include <QMimeDatabase>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QStandardPaths>
#include <QUrl>
#include <QXmlStreamReader>

#include <algorithm>
#include <array>

namespace
{
struct CoverPalette {
    QRgb top;
    QRgb bottom;
    QRgb accent;
};

constexpr std::array<CoverPalette, 8> kFallbackPalettes = {{
    {0x1B3A5C, 0x0F2238, 0x6FB1FC}, // Deep Navy
    {0x1A4D43, 0x0E2B25, 0x6BD5BE}, // Forest Teal
    {0x5A2334, 0x33111C, 0xE58F9E}, // Burgundy
    {0x2F2F5B, 0x1A1A36, 0x9C9CF2}, // Slate Indigo
    {0x6E3B26, 0x3D1F13, 0xF0A882}, // Terracotta
    {0x4A2959, 0x291533, 0xCA96E6}, // Plum
    {0x2E4332, 0x19261C, 0x8ECF9A}, // Charcoal Olive
    {0x1F446E, 0x102640, 0x7FC1FF}, // Cobalt
}};

const KArchiveFile *findZipFileCaseFallback(const KArchiveDirectory *root, const QString &path)
{
    if (!root || path.isEmpty()) {
        return nullptr;
    }
    const QString cleaned = QDir::cleanPath(path);
    if (const KArchiveEntry *direct = root->entry(cleaned); direct && direct->isFile()) {
        return static_cast<const KArchiveFile *>(direct);
    }

    // Fallback: case-insensitive scan through archive paths
    QStringList stack = {QString()};
    while (!stack.isEmpty()) {
        const QString prefix = stack.takeLast();
        const KArchiveEntry *dirEntry = prefix.isEmpty() ? root : root->entry(prefix);
        if (!dirEntry || !dirEntry->isDirectory()) {
            continue;
        }
        const auto *dir = static_cast<const KArchiveDirectory *>(dirEntry);
        const QStringList entries = dir->entries();
        for (const QString &name : entries) {
            const QString fullPath = prefix.isEmpty() ? name : (prefix + QLatin1Char('/') + name);
            const KArchiveEntry *child = dir->entry(name);
            if (!child) {
                continue;
            }
            if (child->isDirectory()) {
                stack.append(fullPath);
            } else if (fullPath.compare(cleaned, Qt::CaseInsensitive) == 0) {
                return static_cast<const KArchiveFile *>(child);
            }
        }
    }
    return nullptr;
}

QString resolveRelativeArchivePath(const QString &baseFilePath, const QString &relativeHref)
{
    const QString decoded = QUrl::fromPercentEncoding(relativeHref.toUtf8());
    const int slash = baseFilePath.lastIndexOf(QLatin1Char('/'));
    if (slash < 0) {
        return QDir::cleanPath(decoded);
    }
    return QDir::cleanPath(baseFilePath.left(slash + 1) + decoded);
}

void extractEpubMetadataAndCover(const QString &filePath, const QString &contentId, CoverManager::ExtractedMetadata &out)
{
    KZip zip(filePath);
    if (!zip.open(QIODevice::ReadOnly)) {
        return;
    }
    const KArchiveDirectory *root = zip.directory();
    if (!root) {
        return;
    }

    const KArchiveFile *containerFile = findZipFileCaseFallback(root, QStringLiteral("META-INF/container.xml"));
    if (!containerFile) {
        return;
    }

    QString opfPath;
    {
        QXmlStreamReader xml(containerFile->data());
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isStartElement() && xml.name().compare(QLatin1String("rootfile"), Qt::CaseInsensitive) == 0) {
                const QString fullPath = xml.attributes().value(QLatin1String("full-path")).toString();
                if (!fullPath.isEmpty()) {
                    opfPath = fullPath;
                    break;
                }
            }
        }
    }

    if (opfPath.isEmpty()) {
        return;
    }

    const KArchiveFile *opfFile = findZipFileCaseFallback(root, opfPath);
    if (!opfFile) {
        return;
    }

    QString coverMetaId;
    QString coverPropertyHref;
    QString fallbackCoverHref;
    QHash<QString, QString> manifestHrefs;
    QHash<QString, QString> manifestMediaTypes;

    QXmlStreamReader opf(opfFile->data());
    while (!opf.atEnd()) {
        opf.readNext();
        if (!opf.isStartElement()) {
            continue;
        }
        const QStringView name = opf.name();
        if (name.compare(QLatin1String("title"), Qt::CaseInsensitive) == 0 && out.title.isEmpty()) {
            out.title = opf.readElementText().trimmed();
        } else if (name.compare(QLatin1String("creator"), Qt::CaseInsensitive) == 0 && out.author.isEmpty()) {
            out.author = opf.readElementText().trimmed();
        } else if (name.compare(QLatin1String("meta"), Qt::CaseInsensitive) == 0) {
            const QXmlStreamAttributes attrs = opf.attributes();
            if (attrs.value(QLatin1String("name")).compare(QLatin1String("cover"), Qt::CaseInsensitive) == 0) {
                coverMetaId = attrs.value(QLatin1String("content")).toString();
            }
        } else if (name.compare(QLatin1String("item"), Qt::CaseInsensitive) == 0) {
            const QXmlStreamAttributes attrs = opf.attributes();
            const QString id = attrs.value(QLatin1String("id")).toString();
            const QString href = attrs.value(QLatin1String("href")).toString();
            const QString mediaType = attrs.value(QLatin1String("media-type")).toString();
            const QString props = attrs.value(QLatin1String("properties")).toString();
            if (!id.isEmpty() && !href.isEmpty()) {
                manifestHrefs.insert(id, href);
                manifestMediaTypes.insert(id, mediaType);
            }
            if (mediaType.startsWith(QLatin1String("image/"), Qt::CaseInsensitive)) {
                const QStringList propTokens = props.split(QLatin1Char(' '), Qt::SkipEmptyParts);
                if (propTokens.contains(QLatin1String("cover-image"), Qt::CaseInsensitive)) {
                    coverPropertyHref = href;
                } else if (fallbackCoverHref.isEmpty()
                           && (id.contains(QLatin1String("cover"), Qt::CaseInsensitive) || href.contains(QLatin1String("cover"), Qt::CaseInsensitive))) {
                    fallbackCoverHref = href;
                }
            }
        }
    }

    QString coverHref = coverPropertyHref;
    if (coverHref.isEmpty() && !coverMetaId.isEmpty()) {
        const QString candidate = manifestHrefs.value(coverMetaId);
        const QString media = manifestMediaTypes.value(coverMetaId);
        if (!candidate.isEmpty() && (media.isEmpty() || media.startsWith(QLatin1String("image/"), Qt::CaseInsensitive))) {
            coverHref = candidate;
        }
    }
    if (coverHref.isEmpty()) {
        coverHref = fallbackCoverHref;
    }

    if (!coverHref.isEmpty()) {
        const QString resolved = resolveRelativeArchivePath(opfPath, coverHref);
        if (const KArchiveFile *coverFile = findZipFileCaseFallback(root, resolved)) {
            const QImage image = QImage::fromData(coverFile->data());
            if (!image.isNull()) {
                out.coverPath = CoverManager::saveCoverImage(contentId, image);
            }
        }
    }
}

void extractFb2FromBytes(const QByteArray &bytes, const QString &contentId, CoverManager::ExtractedMetadata &out)
{
    if (bytes.isEmpty()) {
        return;
    }
    QXmlStreamReader xml(bytes);
    bool inTitleInfo = false;
    bool inAuthor = false;
    bool inCoverPage = false;
    QString firstName;
    QString lastName;
    QString coverRefId;
    QHash<QString, QByteArray> binaries;

    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            const QStringView name = xml.name();
            if (name == QLatin1String("title-info")) {
                inTitleInfo = true;
            } else if (inTitleInfo && name == QLatin1String("book-title") && out.title.isEmpty()) {
                out.title = xml.readElementText().trimmed();
            } else if (inTitleInfo && name == QLatin1String("author")) {
                inAuthor = true;
            } else if (inAuthor && name == QLatin1String("first-name")) {
                firstName = xml.readElementText().trimmed();
            } else if (inAuthor && name == QLatin1String("last-name")) {
                lastName = xml.readElementText().trimmed();
            } else if (inTitleInfo && name == QLatin1String("coverpage")) {
                inCoverPage = true;
            } else if (inCoverPage && name == QLatin1String("image") && coverRefId.isEmpty()) {
                for (const QXmlStreamAttribute &attr : xml.attributes()) {
                    if (attr.name() == QLatin1String("href")) {
                        QString ref = attr.value().toString();
                        if (ref.startsWith(QLatin1Char('#'))) {
                            ref.remove(0, 1);
                        }
                        coverRefId = ref;
                        break;
                    }
                }
            } else if (name == QLatin1String("binary")) {
                const QString id = xml.attributes().value(QLatin1String("id")).toString();
                if (!id.isEmpty()) {
                    const QByteArray encoded = xml.readElementText().toLatin1();
                    binaries.insert(id, QByteArray::fromBase64(encoded));
                }
            }
        } else if (xml.isEndElement()) {
            const QStringView name = xml.name();
            if (name == QLatin1String("title-info")) {
                inTitleInfo = false;
            } else if (name == QLatin1String("author")) {
                inAuthor = false;
                if (out.author.isEmpty()) {
                    out.author = QString(firstName + QLatin1Char(' ') + lastName).trimmed();
                }
                firstName.clear();
                lastName.clear();
            } else if (name == QLatin1String("coverpage")) {
                inCoverPage = false;
            }
        }
    }

    if (!coverRefId.isEmpty() && binaries.contains(coverRefId)) {
        const QImage image = QImage::fromData(binaries.value(coverRefId));
        if (!image.isNull()) {
            out.coverPath = CoverManager::saveCoverImage(contentId, image);
        }
    }
}

void extractCbzCover(const QString &filePath, const QString &contentId, CoverManager::ExtractedMetadata &out)
{
    KZip zip(filePath);
    if (!zip.open(QIODevice::ReadOnly)) {
        return;
    }
    const KArchiveDirectory *root = zip.directory();
    if (!root) {
        return;
    }

    QStringList imagePaths;
    QStringList stack = {QString()};
    while (!stack.isEmpty()) {
        const QString prefix = stack.takeLast();
        const KArchiveEntry *dirEntry = prefix.isEmpty() ? root : root->entry(prefix);
        if (!dirEntry || !dirEntry->isDirectory()) {
            continue;
        }
        const auto *dir = static_cast<const KArchiveDirectory *>(dirEntry);
        const QStringList entries = dir->entries();
        for (const QString &name : entries) {
            const QString fullPath = prefix.isEmpty() ? name : (prefix + QLatin1Char('/') + name);
            const KArchiveEntry *child = dir->entry(name);
            if (!child) {
                continue;
            }
            if (child->isDirectory()) {
                stack.append(fullPath);
            } else {
                const QString lower = name.toLower();
                if (lower.endsWith(QLatin1String(".png")) || lower.endsWith(QLatin1String(".jpg")) || lower.endsWith(QLatin1String(".jpeg"))
                    || lower.endsWith(QLatin1String(".webp")) || lower.endsWith(QLatin1String(".bmp")) || lower.endsWith(QLatin1String(".gif"))) {
                    imagePaths.append(fullPath);
                }
            }
        }
    }

    if (imagePaths.isEmpty()) {
        return;
    }

    QCollator collator;
    collator.setNumericMode(true);
    std::sort(imagePaths.begin(), imagePaths.end(), collator);

    if (const KArchiveFile *firstImage = findZipFileCaseFallback(root, imagePaths.first())) {
        const QImage image = QImage::fromData(firstImage->data());
        if (!image.isNull()) {
            out.coverPath = CoverManager::saveCoverImage(contentId, image);
        }
    }
}
} // namespace

QString CoverManager::coverCacheDir()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/covers");
    QDir().mkpath(dir);
    return dir;
}

QString CoverManager::coverFilePath(const QString &contentId)
{
    if (contentId.isEmpty()) {
        return QString();
    }
    return coverCacheDir() + QLatin1Char('/') + contentId + QStringLiteral(".png");
}

QString CoverManager::saveCoverImage(const QString &contentId, const QImage &image)
{
    if (contentId.isEmpty() || image.isNull()) {
        return QString();
    }
    const QString destPath = coverFilePath(contentId);
    const QImage scaled = image.scaled(QSize(360, 540), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (!scaled.save(destPath, "PNG")) {
        return QString();
    }
    return destPath;
}

CoverManager::ExtractedMetadata CoverManager::extractFromFile(const QString &filePath, const QString &contentId)
{
    ExtractedMetadata result;
    const QFileInfo info(filePath);
    if (!info.exists() || !info.isFile()) {
        return result;
    }

    QMimeDatabase mimeDb;
    const QMimeType mime = mimeDb.mimeTypeForFile(filePath);
    result.mimeType = mime.name();

    const QString cached = coverFilePath(contentId);
    const bool hasCachedCover = !cached.isEmpty() && QFileInfo::exists(cached);

    const QString lowerName = info.fileName().toLower();
    if (mime.inherits(QStringLiteral("application/epub+zip")) || lowerName.endsWith(QLatin1String(".epub"))) {
        extractEpubMetadataAndCover(filePath, contentId, result);
    } else if (mime.inherits(QStringLiteral("application/x-fictionbook+xml")) || lowerName.endsWith(QLatin1String(".fb2"))) {
        QFile f(filePath);
        if (f.open(QIODevice::ReadOnly)) {
            extractFb2FromBytes(f.readAll(), contentId, result);
        }
    } else if (lowerName.endsWith(QLatin1String(".fb2.zip"))) {
        KZip zip(filePath);
        if (zip.open(QIODevice::ReadOnly) && zip.directory()) {
            const QStringList entries = zip.directory()->entries();
            for (const QString &entryName : entries) {
                if (entryName.toLower().endsWith(QLatin1String(".fb2"))) {
                    if (const KArchiveEntry *e = zip.directory()->entry(entryName); e && e->isFile()) {
                        extractFb2FromBytes(static_cast<const KArchiveFile *>(e)->data(), contentId, result);
                        break;
                    }
                }
            }
        }
    } else if (mime.inherits(QStringLiteral("application/vnd.comicbook+zip")) || mime.inherits(QStringLiteral("application/x-cbz"))
               || lowerName.endsWith(QLatin1String(".cbz"))) {
        extractCbzCover(filePath, contentId, result);
    } else if (mime.name().startsWith(QLatin1String("image/"))) {
        const QImage img(filePath);
        if (!img.isNull()) {
            result.coverPath = saveCoverImage(contentId, img);
        }
    }

    if (result.coverPath.isEmpty() && hasCachedCover) {
        result.coverPath = cached;
    }
    return result;
}

QPixmap CoverManager::loadOrFallbackCover(const QString &coverPath,
                                          const QString &title,
                                          const QString &author,
                                          const QString &mimeType,
                                          const QSize &logicalSize,
                                          qreal devicePixelRatio)
{
    if (!coverPath.isEmpty() && QFileInfo::exists(coverPath)) {
        QImage image(coverPath);
        if (!image.isNull()) {
            const QSize targetPx(qMax(1, qRound(logicalSize.width() * devicePixelRatio)), qMax(1, qRound(logicalSize.height() * devicePixelRatio)));
            const QImage scaled = image.scaled(targetPx, Qt::KeepAspectRatio, Qt::SmoothTransformation);

            QPixmap canvas(targetPx);
            canvas.fill(Qt::transparent);
            QPainter painter(&canvas);
            painter.setRenderHint(QPainter::Antialiasing, true);
            painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

            const int x = (targetPx.width() - scaled.width()) / 2;
            const int y = (targetPx.height() - scaled.height()) / 2;
            const QRect imgRect(x, y, scaled.width(), scaled.height());

            const qreal radius = 6.0 * devicePixelRatio;
            QPainterPath clipPath;
            clipPath.addRoundedRect(imgRect, radius, radius);
            painter.setClipPath(clipPath);
            painter.drawImage(imgRect, scaled);
            painter.setClipping(false);

            painter.setPen(QPen(QColor(0, 0, 0, 38), qMax<qreal>(1.0, devicePixelRatio)));
            painter.drawRoundedRect(QRectF(imgRect).adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
            painter.end();

            canvas.setDevicePixelRatio(devicePixelRatio);
            return canvas;
        }
    }
    return generateFallbackCover(title, author, mimeType, logicalSize, devicePixelRatio);
}

QPixmap CoverManager::generateFallbackCover(const QString &title,
                                            const QString &author,
                                            const QString &mimeType,
                                            const QSize &logicalSize,
                                            qreal devicePixelRatio)
{
    const QSize size(qMax(40, logicalSize.width()), qMax(60, logicalSize.height()));
    const QSize pixelSize(qRound(size.width() * devicePixelRatio), qRound(size.height() * devicePixelRatio));

    QPixmap pixmap(pixelSize);
    pixmap.fill(Qt::transparent);
    pixmap.setDevicePixelRatio(devicePixelRatio);

    const QString displayTitle = title.trimmed().isEmpty() ? QStringLiteral("Untitled") : title.trimmed();
    const size_t idx = qHash(displayTitle + QLatin1Char('|') + mimeType) % kFallbackPalettes.size();
    const CoverPalette &palette = kFallbackPalettes[idx];

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    const QRectF cardRect(0.0, 0.0, size.width(), size.height());
    constexpr qreal cornerRadius = 8.0;

    QPainterPath clip;
    clip.addRoundedRect(cardRect, cornerRadius, cornerRadius);
    painter.setClipPath(clip);

    // Rich vertical cover gradient
    QLinearGradient bgGrad(cardRect.topLeft(), cardRect.bottomRight());
    bgGrad.setColorAt(0.0, QColor::fromRgb(palette.top));
    bgGrad.setColorAt(1.0, QColor::fromRgb(palette.bottom));
    painter.fillRect(cardRect, bgGrad);

    // Subtle book spine strip on the left
    const qreal spineWidth = qMax(8.0, size.width() * 0.07);
    painter.fillRect(QRectF(0.0, 0.0, spineWidth, size.height()), QColor(0, 0, 0, 55));
    painter.fillRect(QRectF(spineWidth, 0.0, 1.5, size.height()), QColor(255, 255, 255, 42));

    // Decorative diagonal accent glow
    QColor accentColor = QColor::fromRgb(palette.accent);
    accentColor.setAlpha(45);
    painter.setPen(Qt::NoPen);
    painter.setBrush(accentColor);
    painter.drawEllipse(QPointF(size.width() * 0.88, size.height() * 0.14), size.width() * 0.36, size.width() * 0.36);

    // Inner hairline frame
    const QRectF innerRect = cardRect.adjusted(spineWidth + 7.0, 9.0, -9.0, -9.0);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(255, 255, 255, 45), 1.0));
    painter.drawRoundedRect(innerRect, 4.0, 4.0);

    // Format badge at top-left inside frame
    const QString badge = formatBadgeForMime(mimeType);
    if (!badge.isEmpty()) {
        QFont badgeFont = painter.font();
        badgeFont.setPointSize(7);
        badgeFont.setBold(true);
        badgeFont.setLetterSpacing(QFont::AbsoluteSpacing, 0.8);
        painter.setFont(badgeFont);

        const QFontMetrics fmBadge(badgeFont);
        const QRectF badgeRect(innerRect.left() + 8.0, innerRect.top() + 8.0, fmBadge.horizontalAdvance(badge) + 12.0, fmBadge.height() + 4.0);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(255, 255, 255, 36));
        painter.drawRoundedRect(badgeRect, 3.0, 3.0);
        painter.setPen(QColor(255, 255, 255, 225));
        painter.drawText(badgeRect, Qt::AlignCenter, badge);
    }

    // Accent divider line above title
    const QRectF contentRect = innerRect.adjusted(10.0, 34.0, -10.0, -26.0);
    painter.setPen(QPen(QColor::fromRgb(palette.accent), 2.0));
    painter.drawLine(QPointF(contentRect.left(), contentRect.top()), QPointF(contentRect.left() + 26.0, contentRect.top()));

    // Title text: pick largest readable font size that fits cleanly
    const QRectF titleRect = contentRect.adjusted(0.0, 10.0, 0.0, author.trimmed().isEmpty() ? 0.0 : -22.0);
    QFont titleFont = painter.font();
    titleFont.setBold(true);
    titleFont.setLetterSpacing(QFont::PercentageSpacing, 100);
    for (int pt = 13; pt >= 9; --pt) {
        titleFont.setPointSize(pt);
        const QFontMetrics fm(titleFont);
        const QRect needed = fm.boundingRect(titleRect.toRect(), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, displayTitle);
        if (needed.height() <= titleRect.height() || pt == 9) {
            break;
        }
    }
    painter.setFont(titleFont);
    painter.setPen(QColor(255, 255, 255, 245));
    painter.drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap, displayTitle);

    // Optional author caption at bottom
    const QString trimmedAuthor = author.trimmed();
    if (!trimmedAuthor.isEmpty()) {
        QFont authorFont = painter.font();
        authorFont.setBold(false);
        authorFont.setPointSize(8);
        painter.setFont(authorFont);
        painter.setPen(QColor(255, 255, 255, 185));
        const QRectF authorRect(contentRect.left(), innerRect.bottom() - 24.0, contentRect.width(), 18.0);
        const QString elidedAuthor = QFontMetrics(authorFont).elidedText(trimmedAuthor, Qt::ElideRight, qRound(authorRect.width()));
        painter.drawText(authorRect, Qt::AlignLeft | Qt::AlignVCenter, elidedAuthor);
    }

    painter.setClipping(false);
    painter.setPen(QPen(QColor(0, 0, 0, 50), 1.0));
    painter.drawRoundedRect(cardRect.adjusted(0.5, 0.5, -0.5, -0.5), cornerRadius, cornerRadius);
    painter.end();

    return pixmap;
}

QString CoverManager::formatBadgeForMime(const QString &mimeType)
{
    const QString m = mimeType.toLower();
    if (m.contains(QLatin1String("pdf"))) {
        return QStringLiteral("PDF");
    }
    if (m.contains(QLatin1String("epub"))) {
        return QStringLiteral("EPUB");
    }
    if (m.contains(QLatin1String("fictionbook"))) {
        return QStringLiteral("FB2");
    }
    if (m.contains(QLatin1String("comicbook")) || m.contains(QLatin1String("cbz")) || m.contains(QLatin1String("cbr"))) {
        return QStringLiteral("COMIC");
    }
    if (m.contains(QLatin1String("djvu"))) {
        return QStringLiteral("DJVU");
    }
    if (m.contains(QLatin1String("markdown"))) {
        return QStringLiteral("MD");
    }
    if (m.contains(QLatin1String("text/plain"))) {
        return QStringLiteral("TXT");
    }
    if (m.contains(QLatin1String("oxps")) || m.contains(QLatin1String("xps"))) {
        return QStringLiteral("XPS");
    }
    if (m.contains(QLatin1String("mobipocket"))) {
        return QStringLiteral("MOBI");
    }
    if (m.startsWith(QLatin1String("image/"))) {
        return QStringLiteral("IMG");
    }
    return QStringLiteral("BOOK");
}
