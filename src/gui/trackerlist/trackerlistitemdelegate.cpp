/*
 * Bittorrent Client using Qt and libtorrent.
 * Copyright (C) 2023  Vladimir Golovnev <glassez@yandex.ru>
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 *
 * In addition, as a special exception, the copyright holders give permission to
 * link this program with the OpenSSL project's "OpenSSL" library (or with
 * modified versions of it that use the same license as the "OpenSSL" library),
 * and distribute the linked executables. You must obey the GNU General Public
 * License in all respects for all of the code used other than "OpenSSL".  If you
 * modify file(s), you may extend this exception to your version of the file(s),
 * but you are not obligated to do so. If you do not wish to do so, delete this
 * exception statement from your version.
 */

#include "trackerlistitemdelegate.h"

#include <QApplication>
#include <QFont>
#include <QFontMetrics>
#include <QModelIndex>
#include <QPainter>
#include <QPainterPath>
#include <QStyle>
#include <QWidget>

#include "gui/themetokens.h"
#include "trackerlistmodel.h"
#include "trackerlistwidget.h"

TrackerListItemDelegate::TrackerListItemDelegate(TrackerListWidget *view)
    : QStyledItemDelegate(view)
    , m_view {view}
{
    Q_ASSERT(m_view);
}

void TrackerListItemDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    if (index.column() != TrackerListModel::COL_STATUS)
    {
        QStyledItemDelegate::paint(painter, option, index);
        return;
    }

    // Single paint path for this column. QStyledItemDelegate::paint() calls
    // initStyleOption(), which re-reads DisplayRole from the model, so clearing
    // option.text here is not enough: it would draw a plain status text behind
    // the pill. Draw the row panel through the style, then only the pill.
    painter->save();
    QStyleOptionViewItem panel {option};
    panel.text.clear();
    panel.features &= ~(QStyleOptionViewItem::HasDisplay | QStyleOptionViewItem::HasDecoration
        | QStyleOptionViewItem::HasCheckIndicator);
    const QWidget *widget = option.widget;
    QStyle *style = widget ? widget->style() : QApplication::style();
    style->drawPrimitive(QStyle::PE_PanelItemViewItem, &panel, painter, widget);

    const QString status = index.data(Qt::DisplayRole).toString();
    const auto mode = ThemeTokens::currentMode();
    ThemeTokens::Token token = ThemeTokens::Token::Text3;
    if (status == tr("Working"))
        token = ThemeTokens::Token::StDown;
    else if (status == tr("Updating..."))
        token = ThemeTokens::Token::StCheck;
    else if ((status == tr("Not working")) || (status == tr("Tracker error"))
        || (status == tr("Unreachable")))
        token = ThemeTokens::Token::StError;
    else if ((status == tr("Not contacted yet")) || (status == tr("Disabled")))
        token = ThemeTokens::Token::StPaused;

    const bool highlighted = (option.state & (QStyle::State_Selected | QStyle::State_MouseOver));
    QColor ink = ThemeTokens::color(token, mode);
    if (highlighted)
    {
        // Lift the status hue a little so it stays readable over the
        // selection/hover wash without losing its colour identity.
        ink.setRed(qMin(255, ink.red() + 55));
        ink.setGreen(qMin(255, ink.green() + 55));
        ink.setBlue(qMin(255, ink.blue() + 55));
    }

    QFont font = option.font;
    font.setPixelSize(11);
    font.setWeight(QFont::DemiBold);
    const QFontMetrics metrics {font};
    const int padding = 10;
    const int pillHeight = 22;
    const int maxWidth = option.rect.width() - 16;  // 8px on each side
    const QString text = (maxWidth > (2 * padding))
        ? metrics.elidedText(status, Qt::ElideRight, maxWidth - 2 * padding)
        : QString {};
    const int pillWidth = qMin(maxWidth, metrics.horizontalAdvance(text) + 2 * padding);
    QRect pill;
    if (pillWidth > 0)
    {
        pill = QRect(option.rect.left() + 8, option.rect.center().y() - pillHeight / 2
            , pillWidth, pillHeight);

        painter->setRenderHint(QPainter::Antialiasing, true);
        QPainterPath path;
        path.addRoundedRect(QRectF(pill), 5, 5);
        painter->setPen(QPen(ink, 1));
        painter->setBrush(QColor(ink.red(), ink.green(), ink.blue(), highlighted ? 48 : 20));
        painter->drawPath(path);

        painter->setPen(ink);
        painter->setFont(font);
        painter->drawText(pill, Qt::AlignCenter, text);
    }
    painter->restore();
}

void TrackerListItemDelegate::initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const
{
    QStyledItemDelegate::initStyleOption(option, index);

    if (index.parent().isValid() || !m_view->isExpanded(index.siblingAtColumn(0)))
        return;

    switch (index.column())
    {
    case TrackerListModel::COL_PEERS:
    case TrackerListModel::COL_SEEDS:
    case TrackerListModel::COL_LEECHES:
    case TrackerListModel::COL_TIMES_DOWNLOADED:
    case TrackerListModel::COL_MSG:
    case TrackerListModel::COL_NEXT_ANNOUNCE:
    case TrackerListModel::COL_MIN_ANNOUNCE:
        option->text.clear();
        break;
    default:
        break;
    }
}
