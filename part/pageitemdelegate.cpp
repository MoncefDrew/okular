/*
    SPDX-FileCopyrightText: 2006 Pino Toscano <pino@kde.org>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "pageitemdelegate.h"

// qt/kde includes
#include <QApplication>
#include <QFontMetrics>
#include <QModelIndex>
#include <QPainter>
#include <QPainterPath>
#include <QStyle>
#include <QTextDocument>
#include <QVariant>

// local includes
#include "gui/tocmodel.h"
#include "settings.h"

#define PAGEITEMDELEGATE_INTERNALMARGIN 3

namespace
{
constexpr int kBarOffset = 2;
constexpr int kBarWidth = 3;
constexpr int kControlGap = 3;
constexpr int kControlWidth = 20;
constexpr int kIconDiameter = 14;
constexpr int kTextGap = 5;

struct StatusColors {
    QColor bar;
    QColor tint;
};

StatusColors colorsForStatus(TOCModel::SectionReadState status, bool isDarkTheme)
{
    switch (status) {
    case TOCModel::Read:
        return {
            isDarkTheme ? QColor(0x3f, 0xb9, 0x50) : QColor(0x1a, 0x7f, 0x37),
            isDarkTheme ? QColor(46, 160, 67, 30) : QColor(46, 160, 67, 20),
        };
    case TOCModel::Partial:
        return {
            isDarkTheme ? QColor(0xd2, 0x99, 0x22) : QColor(0xbf, 0x57, 0x00),
            isDarkTheme ? QColor(210, 153, 34, 28) : QColor(210, 153, 34, 18),
        };
    case TOCModel::Unread:
        return {
            isDarkTheme ? QColor(0xf8, 0x51, 0x49) : QColor(0xcf, 0x22, 0x2e),
            isDarkTheme ? QColor(248, 81, 73, 22) : QColor(248, 81, 73, 14),
        };
    }
    return {};
}

void drawStatusIcon(QPainter *painter, const QRectF &iconRect, TOCModel::SectionReadState status, const QColor &accentColor, bool selected)
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    const QColor effectiveAccent = selected ? accentColor.lighter(125) : accentColor;

    if (status == TOCModel::Read) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(effectiveAccent);
        painter->drawEllipse(iconRect);

        QPainterPath checkPath;
        const qreal x0 = iconRect.left() + iconRect.width() * 0.27;
        const qreal y0 = iconRect.top() + iconRect.height() * 0.52;
        const qreal x1 = iconRect.left() + iconRect.width() * 0.44;
        const qreal y1 = iconRect.top() + iconRect.height() * 0.69;
        const qreal x2 = iconRect.left() + iconRect.width() * 0.74;
        const qreal y2 = iconRect.top() + iconRect.height() * 0.33;
        checkPath.moveTo(x0, y0);
        checkPath.lineTo(x1, y1);
        checkPath.lineTo(x2, y2);
        painter->setPen(QPen(Qt::white, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->setBrush(Qt::NoBrush);
        painter->drawPath(checkPath);
    } else if (status == TOCModel::Partial) {
        // Half-filled amber circle to clearly convey partially completed subsections
        QPainterPath clipCircle;
        clipCircle.addEllipse(iconRect.adjusted(0.8, 0.8, -0.8, -0.8));
        painter->save();
        painter->setClipPath(clipCircle);
        QRectF leftHalf = iconRect;
        leftHalf.setWidth(iconRect.width() * 0.5);
        painter->fillRect(leftHalf, effectiveAccent);
        painter->restore();

        painter->setPen(QPen(effectiveAccent, 1.5));
        painter->setBrush(Qt::NoBrush);
        painter->drawEllipse(iconRect.adjusted(0.8, 0.8, -0.8, -0.8));
    } else {
        // Unread: clean red outline circle with subtle center dot
        painter->setPen(QPen(effectiveAccent, 1.5));
        painter->setBrush(Qt::NoBrush);
        painter->drawEllipse(iconRect.adjusted(0.8, 0.8, -0.8, -0.8));

        const qreal dotRadius = 1.6;
        painter->setPen(Qt::NoPen);
        painter->setBrush(effectiveAccent);
        painter->drawEllipse(iconRect.center(), dotRadius, dotRadius);
    }

    painter->restore();
}
} // namespace

class PageItemDelegate::Private
{
public:
    Private()
    {
    }

    QModelIndex index;
};

PageItemDelegate::PageItemDelegate(QObject *parent)
    : QItemDelegate(parent)
    , d(new Private)
{
}

PageItemDelegate::~PageItemDelegate()
{
    delete d;
}

QRect PageItemDelegate::statusControlRect(const QRect &itemRect, Qt::LayoutDirection direction)
{
    if (direction == Qt::RightToLeft) {
        return QRect(itemRect.right() - kBarOffset - kBarWidth - kControlGap - kControlWidth + 1, itemRect.top(), kControlWidth, itemRect.height());
    }
    return QRect(itemRect.left() + kBarOffset + kBarWidth + kControlGap, itemRect.top(), kControlWidth, itemRect.height());
}

QSize PageItemDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    QSize size = QItemDelegate::sizeHint(option, index);
    if (index.data(TOCModel::ReadingTrackingEnabledRole).toBool()) {
        size.setHeight(qMax(size.height(), 28));
    }
    return size;
}

void PageItemDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    d->index = index;
    if (!index.data(TOCModel::ReadingTrackingEnabledRole).toBool()) {
        QItemDelegate::paint(painter, option, index);
        return;
    }

    QStyleOptionViewItem opt = option;
    const QVariant fontVar = index.data(Qt::FontRole);
    if (fontVar.isValid()) {
        opt.font = qvariant_cast<QFont>(fontVar);
    }

    const bool isDark = opt.palette.color(QPalette::Base).lightness() < 128;
    const bool selected = opt.state.testFlag(QStyle::State_Selected);
    const bool hovered = opt.state.testFlag(QStyle::State_MouseOver);
    const auto status = static_cast<TOCModel::SectionReadState>(index.data(TOCModel::ReadStatusRole).toInt());
    const StatusColors colors = colorsForStatus(status, isDark);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    const QRect itemRect = opt.rect;
    const QRectF bgRect = QRectF(itemRect).adjusted(1.0, 1.0, -1.0, -1.0);

    // Row background: distinguish selected row cleanly from read/unread subtle status tint
    if (selected) {
        const QStyle *style = opt.widget ? opt.widget->style() : QApplication::style();
        style->drawPrimitive(QStyle::PE_PanelItemViewItem, &opt, painter, opt.widget);
    } else {
        painter->setPen(Qt::NoPen);
        painter->setBrush(colors.tint);
        painter->drawRoundedRect(bgRect, 4.0, 4.0);
        if (hovered) {
            painter->setBrush(QColor(128, 128, 128, isDark ? 24 : 16));
            painter->drawRoundedRect(bgRect, 4.0, 4.0);
        }
    }

    // GitHub-inspired colored vertical status indicator on the leading edge
    const bool rtl = opt.direction == Qt::RightToLeft;
    const qreal barX = rtl ? (itemRect.right() - kBarOffset - kBarWidth + 1) : (itemRect.left() + kBarOffset);
    const QRectF barRect(barX, itemRect.top() + 3.0, kBarWidth, qMax(8.0, itemRect.height() - 6.0));
    painter->setPen(Qt::NoPen);
    painter->setBrush(colors.bar);
    painter->drawRoundedRect(barRect, 1.5, 1.5);

    // Independent reading-status icon control beside the vertical bar
    const QRect ctrlRect = statusControlRect(itemRect, opt.direction);
    const QRectF iconRect(ctrlRect.center().x() - kIconDiameter / 2.0, ctrlRect.center().y() - kIconDiameter / 2.0, kIconDiameter, kIconDiameter);
    drawStatusIcon(painter, iconRect, status, colors.bar, selected);

    // Page number column (if enabled) + chapter title
    QString pageText;
    if (Okular::Settings::tocPageColumn()) {
        const QVariant labelVariant = index.data(TOCModel::PageLabelRole);
        const QVariant pageVariant = index.data(TOCModel::PageRole);
        const QString label = labelVariant.toString();
        if (!label.isEmpty()) {
            pageText = label;
        } else if (pageVariant.isValid()) {
            pageText = pageVariant.toString();
        }
    }

    const QFontMetrics fm(opt.font);
    int pageWidth = 0;
    if (!pageText.isEmpty()) {
        pageWidth = fm.horizontalAdvance(pageText) + 10;
    }

    const int contentLeft = rtl ? (itemRect.left() + 6 + pageWidth) : (ctrlRect.right() + kTextGap);
    const int contentRight = rtl ? (ctrlRect.left() - kTextGap) : (itemRect.right() - 6 - pageWidth);
    const QRect textRect(contentLeft, itemRect.top(), qMax(10, contentRight - contentLeft + 1), itemRect.height());

    const QString title = index.data(Qt::DisplayRole).toString();
    const QString elidedTitle = fm.elidedText(title, Qt::ElideRight, textRect.width());

    painter->setFont(opt.font);
    painter->setPen(opt.palette.color(selected ? QPalette::HighlightedText : QPalette::Text));
    painter->drawText(textRect, (rtl ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter, elidedTitle);

    if (!pageText.isEmpty()) {
        const QRect pageRect = rtl ? QRect(itemRect.left() + 4, itemRect.top(), pageWidth - 4, itemRect.height())
                                   : QRect(itemRect.right() - pageWidth + 2, itemRect.top(), pageWidth - 6, itemRect.height());
        QColor pageColor = opt.palette.color(selected ? QPalette::HighlightedText : QPalette::PlaceholderText);
        painter->setPen(pageColor);
        painter->drawText(pageRect, (rtl ? Qt::AlignLeft : Qt::AlignRight) | Qt::AlignVCenter, pageText);
    }

    if (opt.state.testFlag(QStyle::State_HasFocus)) {
        QStyleOptionFocusRect focusOpt;
        focusOpt.state = opt.state;
        focusOpt.direction = opt.direction;
        focusOpt.palette = opt.palette;
        focusOpt.rect = itemRect.adjusted(1, 1, -1, -1);
        const QStyle *style = opt.widget ? opt.widget->style() : QApplication::style();
        style->drawPrimitive(QStyle::PE_FrameFocusRect, &focusOpt, painter, opt.widget);
    }

    painter->restore();
}

void PageItemDelegate::drawDisplay(QPainter *painter, const QStyleOptionViewItem &option, const QRect &rect, const QString &text) const
{
    QVariant pageVariant = d->index.data(TOCModel::PageRole);
    QVariant labelVariant = d->index.data(TOCModel::PageLabelRole);
    if ((labelVariant.metaType().id() != QMetaType::QString && !pageVariant.canConvert(QMetaType {QMetaType::QString})) || !Okular::Settings::tocPageColumn()) {
        QItemDelegate::drawDisplay(painter, option, rect, text);
        return;
    }
    QString label = labelVariant.toString();
    QString page = label.isEmpty() ? pageVariant.toString() : label;
    QTextDocument document;
    document.setPlainText(page);
    document.setDefaultFont(option.font);
    int margindelta = QApplication::style()->pixelMetric(QStyle::PM_FocusFrameHMargin) + 1;
    int pageRectWidth = (int)document.size().width();
    QRect newRect(rect);
    QRect pageRect(rect);
    pageRect.setWidth(pageRectWidth + 2 * margindelta);
    newRect.setWidth(newRect.width() - pageRectWidth - PAGEITEMDELEGATE_INTERNALMARGIN);
    if (option.direction == Qt::RightToLeft) {
        newRect.translate(pageRectWidth + PAGEITEMDELEGATE_INTERNALMARGIN, 0);
    } else {
        pageRect.translate(newRect.width() + PAGEITEMDELEGATE_INTERNALMARGIN - 2 * margindelta, 0);
    }
    QItemDelegate::drawDisplay(painter, option, newRect, text);
    QStyleOptionViewItem newoption(option);
    newoption.displayAlignment = (option.displayAlignment & ~Qt::AlignHorizontal_Mask) | Qt::AlignRight;
    QItemDelegate::drawDisplay(painter, newoption, pageRect, page);
}

#include "moc_pageitemdelegate.cpp"
