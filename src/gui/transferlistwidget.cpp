/*
 * Bittorrent Client using Qt and libtorrent.
 * Copyright (C) 2023-2026  Vladimir Golovnev <glassez@yandex.ru>
 * Copyright (C) 2006  Christophe Dumez <chris@qbittorrent.org>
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

#include "transferlistwidget.h"

#include <QLabel>
#include <QPushButton>
#include <QResizeEvent>
#include <QSplitter>
#include <QTimer>
#include <QItemSelection>
#include <QItemSelectionModel>
#include <QVBoxLayout>

#include <algorithm>

#include <QClipboard>
#include <QCursor>
#include <QDebug>
#include <QDragLeaveEvent>
#include <QFileDialog>
#include <QFont>
#include <QFontMetrics>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QList>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QToolButton>
#include <QMimeData>
#include <QRegularExpression>
#include <QSet>
#include <QShortcut>
#include <QWheelEvent>

#include "base/bittorrent/session.h"
#include "base/bittorrent/torrent.h"
#include "base/bittorrent/trackerentrystatus.h"
#include "base/global.h"
#include "base/logger.h"
#include "base/path.h"
#include "base/preferences.h"
#include "base/settingsstorage.h"
#include "base/torrentfilter.h"
#include "base/utils/compare.h"
#include "base/utils/fs.h"
#include "base/utils/misc.h"
#include "base/utils/string.h"
#include "autoexpandabledialog.h"
#include "deletionconfirmationdialog.h"
#include "emptystatewidget.h"
#include "interfaces/iguiapplication.h"
#include "mainwindow.h"
#include "optionsdialog.h"
#include "properties/peerlistwidget.h"
#include "properties/propertieswidget.h"
#include "properties/proptabbar.h"
#include "previewselectdialog.h"
#include "speedlimitdialog.h"
#include "torrentcategorydialog.h"
#include "torrentcontentlayoutdialog.h"
#include "torrentcreatordialog.h"
#include "torrentoptionsdialog.h"
#include "trackerentriesdialog.h"
#include "transferlistdelegate.h"
#include "transferlistheaderview.h"
#include "torrentericons.h"
#include "themetokens.h"
#include "transferlistsortmodel.h"
#include "tristateaction.h"
#include "uithememanager.h"
#include "utils.h"
#include "utils/keysequence.h"

#ifdef Q_OS_MACOS
#include "macosshiftclickhandler.h"
#include "macutilities.h"
#endif

namespace
{
    constexpr int DEFAULT_COLUMNS_VERSION = 2;

    QList<BitTorrent::TorrentID> extractIDs(const QList<BitTorrent::Torrent *> &torrents)
    {
        QList<BitTorrent::TorrentID> torrentIDs;
        torrentIDs.reserve(torrents.size());
        for (const BitTorrent::Torrent *torrent : torrents)
            torrentIDs << torrent->id();
        return torrentIDs;
    }

    bool torrentContainsPreviewableFiles(const BitTorrent::Torrent *const torrent)
    {
        if (!torrent->hasMetadata())
            return false;

        for (const Path &filePath : asConst(torrent->filePaths()))
        {
            if (Utils::Misc::isPreviewable(filePath))
                return true;
        }

        return false;
    }

    void removeTorrents(const QList<BitTorrent::Torrent *> &torrents, const bool isDeleteFileSelected)
    {
        auto *session = BitTorrent::Session::instance();
        const BitTorrent::TorrentRemoveOption removeOption = isDeleteFileSelected
                ? BitTorrent::TorrentRemoveOption::RemoveContent : BitTorrent::TorrentRemoveOption::KeepContent;
        for (const BitTorrent::Torrent *torrent : torrents)
            session->removeTorrent(torrent->id(), removeOption);
    }
    // QPainterPath with independently rounded top/bottom edges so contiguous
    // selected rows merge into one shape (first rounds the top, last the
    // bottom, middle rows stay square).
    void addMergedRowShape(QPainterPath &path, const QRectF &rect, const qreal radius,
        const bool roundTop, const bool roundBottom)
    {
        const qreal x0 = rect.left();
        const qreal x1 = rect.right();
        const qreal y0 = rect.top();
        const qreal y1 = rect.bottom();
        const qreal diameter = 2 * radius;
        path.clear();

        if (roundTop)
        {
            path.moveTo(x0 + radius, y0);
            path.lineTo(x1 - radius, y0);
            // Explicit quarter-circle: arcTo(-90, 90) can insert a line to the
            // arc start and produce a diagonal edge on merged selections.
            constexpr qreal kappa = 0.5522847498;
            path.cubicTo(QPointF(x1 - radius + kappa * radius, y0),
                         QPointF(x1, y0 + radius - kappa * radius),
                         QPointF(x1, y0 + radius));
        }
        else
        {
            path.moveTo(x1, y0);
        }

        if (roundBottom)
        {
            path.lineTo(x1, y1 - radius);
            path.arcTo(QRectF(x1 - diameter, y1 - diameter, diameter, diameter), 0, 90);
            path.lineTo(x0 + radius, y1);
            path.arcTo(QRectF(x0, y1 - diameter, diameter, diameter), 90, 90);
        }
        else
        {
            path.lineTo(x1, y1);
            path.lineTo(x0, y1);
        }

        if (roundTop)
        {
            path.lineTo(x0, y0 + radius);
            path.arcTo(QRectF(x0, y0, diameter, diameter), 180, 90);
        }
        else
        {
            path.lineTo(x0, y0);
        }
        path.closeSubpath();
    }
}

TransferListWidget::TransferListWidget(IGUIApplication *app, QWidget *parent)
    : GUIApplicationComponent(app, parent)
    , m_listModel {new TransferListModel(this)}
    , m_sortFilterModel {new TransferListSortModel(this)}
{
    // Create and apply delegate
    setItemDelegate(new TransferListDelegate(this));
    viewport()->installEventFilter(this);

    m_sortFilterModel->setDynamicSortFilter(true);
    m_sortFilterModel->setSourceModel(m_listModel);
    m_sortFilterModel->setFilterKeyColumn(TransferListModel::TR_NAME);
    m_sortFilterModel->setFilterRole(Qt::DisplayRole);
    m_sortFilterModel->setSortCaseSensitivity(Qt::CaseInsensitive);
    m_sortFilterModel->setSortRole(TransferListModel::UnderlyingDataRole);
    setModel(m_sortFilterModel);
    setHeader(new TransferListHeaderView(this));

    // QA-v8 item 1: restore AFTER the new header is installed. Restoring into
    // the old header was discarded when setHeader() replaced it above.
    const bool columnLoaded = loadSettings();
    const int columnsVersion = SettingsStorage::instance()->loadValue(u"TransferList/DefaultColumnsVersion"_s, QVariant {}).toInt();
    const bool applyDefaultColumns = !columnLoaded || (columnsVersion < DEFAULT_COLUMNS_VERSION);

#ifdef TORRENTER_QA_HOOKS
    // QA-v8 item 3: harness only. Cap the client download rate so qa-dl.bin
    // stays in Downloading (mint pill) when the R2 dark capture is taken.
    if (qEnvironmentVariableIsSet("TORRENTER_QA_SLOW_DL"))
        BitTorrent::Session::instance()->setGlobalDownloadSpeedLimit(32 * 1024);

    if (qEnvironmentVariableIsSet("TORRENTER_QA_SELECT"))
    {
        QTimer::singleShot(6000, this, [this]()
        {
            QModelIndex row;
            for (int i = 0; i < model()->rowCount(); ++i)
            {
                const QModelIndex candidate = model()->index(i, TransferListModel::TR_NAME);
                const QString want = qEnvironmentVariableIsSet("TORRENTER_QA_SELECT_NAME")
                    ? QString::fromUtf8(qgetenv("TORRENTER_QA_SELECT_NAME")) : u"qa-dl.bin"_s;
                if (candidate.data().toString().contains(want, Qt::CaseInsensitive))
                {
                    row = model()->index(i, 0);
                    break;
                }
            }
            if (!row.isValid())
                row = model()->index(0, 0);

            if (qEnvironmentVariableIsSet("TORRENTER_QA_TORRENT_OPTIONS"))
                setTorrentOptions();
            if (qEnvironmentVariableIsSet("TORRENTER_QA_DELETE_DIALOG"))
                deleteSelectedTorrents(false);

            if (row.isValid())
            {
                selectionModel()->clearSelection();
                if (qEnvironmentVariableIsSet("TORRENTER_QA_SELECT_RANGE")
                    && (row.row() + 1 < model()->rowCount()))
                {
                    // Show the merged rounded selection on two adjacent rows.
                    const QModelIndex lastRow = model()->index(row.row() + 1, 0);
                    selectionModel()->select(QItemSelection {row, lastRow},
                        QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
                }
                else
                {
                    selectionModel()->select(row,
                        QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
                }
                setCurrentIndex(row);
                scrollTo(row);
            }

            // Keep the bottom details panel open on General for the capture.
            if (qEnvironmentVariableIsSet("TORRENTER_QA_DETAILS"))
            {
                if (PropertiesWidget *properties = this->app()->mainWindow()->propertiesWidget())
                {
                    properties->setVisibility(true);
                    const QByteArray tab = qgetenv("TORRENTER_QA_TAB");
                    const int tabIndex = (tab == "content") ? PropTabBar::FilesTab
                        : (tab == "peers") ? PropTabBar::PeersTab
                        : (tab == "trackers") ? PropTabBar::TrackersTab
                        : (tab == "sources") ? PropTabBar::URLSeedsTab
                        : (tab == "speed") ? PropTabBar::SpeedTab : PropTabBar::MainTab;
                    properties->setCurrentTab(tabIndex);
                    if (qEnvironmentVariableIsSet("TORRENTER_QA_FAKE_PEERS") && properties->getCurrentTorrent())
                        properties->getPeerList()->loadPeers(properties->getCurrentTorrent());
                    if (auto *splitter = qobject_cast<QSplitter *>(properties->parentWidget()))
                    {
                        QList<int> sizes = splitter->sizes();
                        if (qEnvironmentVariableIsSet("TORRENTER_QA_PC_TALL") && (sizes.size() == 2))
                        {
                            const int total = sizes.at(0) + sizes.at(1);
                            const int panelHeight = qMin(560, qMax(200, total - 180));
                            splitter->setSizes({total - panelHeight, panelHeight});
                        }
                        else if ((sizes.size() == 2) && (sizes.at(1) < 300) && ((sizes.at(0) + sizes.at(1)) > 420))
                            splitter->setSizes({sizes.at(0) + sizes.at(1) - 300, 300});
                    }
                }
            }
        });
    }
#endif

    // Visual settings
    setObjectName(u"transferList"_s);
    setUniformRowHeights(true);
    setRootIsDecorated(false);
    setAllColumnsShowFocus(true);
    setSortingEnabled(true);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setItemsExpandable(false);
    setAutoScroll(true);
    setAcceptDrops(true);
    setDragDropMode(QAbstractItemView::DropOnly);
    setDropIndicatorShown(true);
#if defined(Q_OS_MACOS)
    setAttribute(Qt::WA_MacShowFocusRect, false);
    new MacOSShiftClickHandler(this);
#endif
    header()->setFirstSectionMovable(true);
    header()->setStretchLastSection(false);
    header()->setTextElideMode(Qt::ElideRight);

    // Column chooser in the last 28px of the header (design 5.1). It opens
    // the same column-visibility menu that the header context menu uses.
    m_columnChooser = new QToolButton(header());
    m_columnChooser->setObjectName(u"columnChooser"_s);
    m_columnChooser->setFixedSize(28, 34);
    m_columnChooser->setIcon(TorrenterIcons::icon(u"configure"_s, ThemeTokens::Token::Text3, ThemeTokens::currentMode()));
    m_columnChooser->setIconSize({14, 14});
    m_columnChooser->setToolButtonStyle(Qt::ToolButtonIconOnly);
    m_columnChooser->setCursor(Qt::PointingHandCursor);
    m_columnChooser->setToolTip(tr("Column visibility"));
    connect(m_columnChooser, &QToolButton::clicked, this, &TransferListWidget::displayColumnHeaderMenu);
    m_columnChooser->move(header()->width() - 28, 0);

    // Empty state per design mockup 07: dashed illustration, title, two-line
    // body, primary / secondary actions and a pointer to the Search engine.
    m_emptyState = new EmptyStateWidget(viewport());
    connect(m_emptyState, &EmptyStateWidget::openFileRequested
        , this, &TransferListWidget::addTorrentRequested);
    connect(m_emptyState, &EmptyStateWidget::addLinksRequested
        , this, &TransferListWidget::addMagnetLinkRequested);
    connect(m_emptyState, &EmptyStateWidget::clearFilterRequested
        , this, &TransferListWidget::clearEmptyStateFilter);

    // Drop highlight overlay: transparent to the mouse so existing
    // drop-to-add behavior is unchanged.
    m_dropOverlay = new DropHighlightOverlay(viewport());
    m_dropOverlay->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_dropOverlay->setVisible(false);
#ifdef TORRENTER_QA_HOOKS
    if (qEnvironmentVariableIsSet("TORRENTER_QA_DROP"))
    {
        // QA-only hook to verify the drop highlight painting.
        m_dropActive = true;
        m_dropOverlay->setGeometry(viewport()->rect());
        m_dropOverlay->setVisible(true);
        m_dropOverlay->raise();
    }
#endif

    const auto refreshEmptyState = [this]
    {
        QTimer::singleShot(0, this, &TransferListWidget::updateEmptyState);
    };
    connect(m_sortFilterModel, &QAbstractItemModel::rowsInserted, this, refreshEmptyState);
    connect(m_sortFilterModel, &QAbstractItemModel::rowsRemoved, this, refreshEmptyState);
    connect(m_sortFilterModel, &QAbstractItemModel::modelReset, this, refreshEmptyState);
    connect(m_sortFilterModel, &QAbstractItemModel::layoutChanged, this, refreshEmptyState);
    updateEmptyState();

    // Default visible columns (also used for the one-time migration of
    // existing installs). TR_SIZE is deliberately hidden: the header shows
    // TR_TOTAL_SIZE as "Total Size".
    if (applyDefaultColumns)
    {
        const QList<int> defaultVisibleColumns {
            TransferListModel::TR_NAME,
            TransferListModel::TR_TOTAL_SIZE,
            TransferListModel::TR_PROGRESS,
            TransferListModel::TR_STATUS,
            TransferListModel::TR_SEEDS,
            TransferListModel::TR_PEERS,
            TransferListModel::TR_DLSPEED,
            TransferListModel::TR_UPSPEED,
            TransferListModel::TR_ETA,
            TransferListModel::TR_RATIO
        };
        for (int i = 0; i < TransferListModel::NB_COLUMNS; ++i)
            setColumnHidden(i, !defaultVisibleColumns.contains(i));

        // Put the visible columns in the exact default order; hidden columns
        // are left after them. sectionMoved is not connected yet, so this
        // does not write a header state before the migration is complete.
        for (int visual = 0; visual < defaultVisibleColumns.size(); ++visual)
        {
            const int column = defaultVisibleColumns.at(visual);
            const int current = header()->visualIndex(column);
            if (current != visual)
                header()->moveSection(current, visual);
        }

        // Size the data columns from the same 12px/Medium font the delegate
        // uses, so values and status labels are not clipped. Name remains the
        // only stretching column; the other columns keep their default widths.
        QFont cellFont {font()};
        cellFont.setPixelSize(12);
        cellFont.setWeight(QFont::Medium);
        const QFontMetrics metrics {cellFont};

        const auto setDefaultWidth = [this](const int column, const int width)
        {
            header()->resizeSection(column, width);
        };
        // 16px left + 12px right cell padding; values are right-aligned and
        // elide from the left only when the user shrinks the column.
        const auto valueWidth = [&metrics](const QString &sample)
        {
            return metrics.horizontalAdvance(sample) + 30;
        };

        setDefaultWidth(TransferListModel::TR_NAME, 140);
        setDefaultWidth(TransferListModel::TR_TOTAL_SIZE, valueWidth(u"999.9 MiB"_s));
        setDefaultWidth(TransferListModel::TR_PROGRESS, 76);
        // Status pill: 22px text inset + 8px right inset + 16/12px padding.
        setDefaultWidth(TransferListModel::TR_STATUS
            , metrics.horizontalAdvance(m_listModel->longestStatusText()) + 62);
        setDefaultWidth(TransferListModel::TR_SEEDS, valueWidth(u"999 (9999)"_s));
        setDefaultWidth(TransferListModel::TR_PEERS, valueWidth(u"999 (9999)"_s));
        setDefaultWidth(TransferListModel::TR_DLSPEED, valueWidth(u"999.9 MiB/s"_s));
        setDefaultWidth(TransferListModel::TR_UPSPEED, valueWidth(u"999.9 MiB/s"_s));
        setDefaultWidth(TransferListModel::TR_ETA, valueWidth(u"999d 23h"_s));
        setDefaultWidth(TransferListModel::TR_RATIO, 76);
    }

    // Preserve user-saved visibility/order; only enforce defaults on a fresh state.
    header()->setStretchLastSection(false);
    applyStatusAndNameColumnConstraints();

    // Only repair a zero-width Ratio section; do not override the compact
    // default (or a user-chosen width) with a wider minimum.
    if (!isColumnHidden(TransferListModel::TR_RATIO) && (columnWidth(TransferListModel::TR_RATIO) <= 0))
        setColumnWidth(TransferListModel::TR_RATIO, 76);

    //Ensure that at least one column is visible at all times
    bool atLeastOne = false;
    for (int i = 0; i < TransferListModel::NB_COLUMNS; ++i)
    {
        if (!isColumnHidden(i))
        {
            atLeastOne = true;
            break;
        }
    }
    if (!atLeastOne)
        setColumnHidden(TransferListModel::TR_NAME, false);

    //When adding/removing columns between versions some may
    //end up being size 0 when the new version is launched with
    //a conf file from the previous version.
    for (int i = 0; i < TransferListModel::NB_COLUMNS; ++i)
    {
        if ((columnWidth(i) <= 0) && (!isColumnHidden(i)))
            resizeColumnToContents(i);
    }

    setContextMenuPolicy(Qt::CustomContextMenu);

    // Listen for list events
    connect(this, &QAbstractItemView::doubleClicked, this, &TransferListWidget::torrentDoubleClicked);
    connect(this, &QWidget::customContextMenuRequested, this, &TransferListWidget::displayListMenu);
    header()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(header(), &QWidget::customContextMenuRequested, this, &TransferListWidget::displayColumnHeaderMenu);
    connect(header(), &QHeaderView::sectionMoved, this, &TransferListWidget::saveSettings);
    connect(header(), &QHeaderView::sectionResized, this, &TransferListWidget::saveSettings);
    connect(header(), &QHeaderView::sortIndicatorChanged, this, &TransferListWidget::saveSettings);

    const auto *editHotkey = new QShortcut(Qt::Key_F2, this, nullptr, nullptr, Qt::WidgetShortcut);
    connect(editHotkey, &QShortcut::activated, this, &TransferListWidget::renameSelectedTorrent);
    const auto *deleteHotkey = new QShortcut(Utils::KeySequence::deleteItem(), this, nullptr, nullptr, Qt::WidgetShortcut);
    connect(deleteHotkey, &QShortcut::activated, this, &TransferListWidget::softDeleteSelectedTorrents);
    const auto *permDeleteHotkey = new QShortcut(Utils::KeySequence::permanentlyDeleteItem(), this, nullptr, nullptr, Qt::WidgetShortcut);
    connect(permDeleteHotkey, &QShortcut::activated, this, &TransferListWidget::permDeleteSelectedTorrents);
    const auto *doubleClickHotkeyReturn = new QShortcut(Qt::Key_Return, this, nullptr, nullptr, Qt::WidgetShortcut);
    connect(doubleClickHotkeyReturn, &QShortcut::activated, this, &TransferListWidget::torrentDoubleClicked);
    const auto *doubleClickHotkeyEnter = new QShortcut(Qt::Key_Enter, this, nullptr, nullptr, Qt::WidgetShortcut);
    connect(doubleClickHotkeyEnter, &QShortcut::activated, this, &TransferListWidget::torrentDoubleClicked);
    const auto *recheckHotkey = new QShortcut((Qt::CTRL | Qt::Key_R), this, nullptr, nullptr, Qt::WidgetShortcut);
    connect(recheckHotkey, &QShortcut::activated, this, &TransferListWidget::recheckSelectedTorrents);
    const auto *forceStartHotkey = new QShortcut((Qt::CTRL | Qt::Key_M), this, nullptr, nullptr, Qt::WidgetShortcut);
    connect(forceStartHotkey, &QShortcut::activated, this, &TransferListWidget::forceStartSelectedTorrents);

    if (applyDefaultColumns)
    {
        saveSettings();
        SettingsStorage::instance()->storeValue(u"TransferList/DefaultColumnsVersion"_s, DEFAULT_COLUMNS_VERSION);
        SettingsStorage::instance()->save();
    }
}

TransferListWidget::~TransferListWidget()
{
    // Save settings
    saveSettings();
}

TransferListModel *TransferListWidget::getSourceModel() const
{
    return m_listModel;
}

bool TransferListWidget::eventFilter(QObject *obj, QEvent *event)
{
    if ((obj == viewport()) && m_compactMode)
    {
        if (event->type() == QEvent::MouseMove)
        {
            const auto *me = static_cast<QMouseEvent *>(event);
            const int row = indexAt(me->pos()).row();
            if (row != m_hoverFadeRow)
            {
                if (m_hoverFadeRow >= 0)
                    TransferListDelegate::setHoverFade(m_hoverFadeRow, 0);
                m_hoverFadeRow = row;
                m_hoverFadeTarget = (row >= 0) ? 1.0 : 0.0;
                if (!m_hoverFadeTimer.isActive())
                {
                    m_hoverFadeTimer.setInterval(16);
                    connect(&m_hoverFadeTimer, &QTimer::timeout, this, [this]()
                    {
                        const qreal step = static_cast<qreal>(m_hoverFadeTimer.interval()) / 120.0;
                        if (m_hoverFadeAlpha < m_hoverFadeTarget)
                            m_hoverFadeAlpha = qMin(m_hoverFadeTarget, m_hoverFadeAlpha + step);
                        else
                            m_hoverFadeAlpha = qMax(m_hoverFadeTarget, m_hoverFadeAlpha - step);
                        if (m_hoverFadeRow >= 0)
                            TransferListDelegate::setHoverFade(m_hoverFadeRow, m_hoverFadeAlpha);
                        viewport()->update();
                        if (m_hoverFadeAlpha == m_hoverFadeTarget)
                            m_hoverFadeTimer.stop();
                    });
                    m_hoverFadeTimer.start();
                }
            }
        }
        else if (event->type() == QEvent::Leave)
        {
            m_hoverFadeTarget = 0;
            if (!m_hoverFadeTimer.isActive())
                m_hoverFadeTimer.start();
        }
    }
    return QTreeView::eventFilter(obj, event);
}

void TransferListWidget::setCompactMode(bool enabled)
{
    if (m_compactMode == enabled)
        return;

    m_compactMode = enabled;
    TransferListDelegate::setCompactMode(enabled);
    setHeaderHidden(enabled);

    if (enabled)
    {
        m_preCompactHiddenColumns.clear();
        for (int column = 0; column < model()->columnCount(); ++column)
            m_preCompactHiddenColumns.append(isColumnHidden(column));
        for (int column = 0; column < model()->columnCount(); ++column)
            setColumnHidden(column, column != TransferListModel::TR_NAME);
    }
    else
    {
        for (int column = 0; column < m_preCompactHiddenColumns.size(); ++column)
            setColumnHidden(column, m_preCompactHiddenColumns.at(column));
        m_preCompactHiddenColumns.clear();
    }

    applyStatusAndNameColumnConstraints();
    scheduleDelayedItemsLayout();
    viewport()->update();
}

void TransferListWidget::previewFile(const Path &filePath)
{
    Utils::Gui::openPath(filePath);
}

QModelIndex TransferListWidget::mapToSource(const QModelIndex &index) const
{
    Q_ASSERT(index.isValid());
    if (index.model() == m_sortFilterModel)
        return m_sortFilterModel->mapToSource(index);
    return index;
}

QModelIndexList TransferListWidget::mapToSource(const QModelIndexList &indexes) const
{
    QModelIndexList result;
    result.reserve(indexes.size());
    for (const QModelIndex &index : indexes)
        result.append(mapToSource(index));

    return result;
}

QModelIndex TransferListWidget::mapFromSource(const QModelIndex &index) const
{
    Q_ASSERT(index.isValid());
    Q_ASSERT(index.model() == m_sortFilterModel);
    return m_sortFilterModel->mapFromSource(index);
}

void TransferListWidget::torrentDoubleClicked()
{
    const QModelIndexList selectedIndexes = selectionModel()->selectedRows();
    if ((selectedIndexes.size() != 1) || !selectedIndexes.first().isValid())
        return;

    const QModelIndex index = m_listModel->index(mapToSource(selectedIndexes.first()).row());
    BitTorrent::Torrent *const torrent = m_listModel->torrentHandle(index);
    if (!torrent)
        return;

    int action;
    if (torrent->isFinished())
        action = Preferences::instance()->getActionOnDblClOnTorrentFn();
    else
        action = Preferences::instance()->getActionOnDblClOnTorrentDl();

    switch (action)
    {
    case TOGGLE_STOP:
        if (torrent->isStopped())
            torrent->start();
        else
            torrent->stop();
        break;
    case PREVIEW_FILE:
        if (torrentContainsPreviewableFiles(torrent))
        {
            openPreviewSelectDialog(torrent);
        }
        else
        {
            openDestinationFolder(torrent);
        }
        break;
    case OPEN_DEST:
        openDestinationFolder(torrent);
        break;
    case SHOW_OPTIONS:
        setTorrentOptions();
        break;
    }
}

QList<BitTorrent::Torrent *> TransferListWidget::getSelectedTorrents() const
{
    const QModelIndexList selectedRows = selectionModel()->selectedRows();

    QList<BitTorrent::Torrent *> torrents;
    torrents.reserve(selectedRows.size());
    for (const QModelIndex &index : selectedRows)
        torrents << m_listModel->torrentHandle(mapToSource(index));
    return torrents;
}

QList<BitTorrent::Torrent *> TransferListWidget::getVisibleTorrents() const
{
    const int visibleTorrentsCount = m_sortFilterModel->rowCount();

    QList<BitTorrent::Torrent *> torrents;
    torrents.reserve(visibleTorrentsCount);
    for (int i = 0; i < visibleTorrentsCount; ++i)
        torrents << m_listModel->torrentHandle(mapToSource(m_sortFilterModel->index(i, 0)));
    return torrents;
}

void TransferListWidget::setSelectedTorrentsLocation()
{
    const QList<BitTorrent::Torrent *> torrents = getSelectedTorrents();
    if (torrents.isEmpty())
        return;

    const Path oldLocation = torrents[0]->savePath();

    auto *fileDialog = new QFileDialog(this, tr("Choose save path"), oldLocation.data());
    fileDialog->setAttribute(Qt::WA_DeleteOnClose);
    fileDialog->setFileMode(QFileDialog::Directory);
    fileDialog->setOptions(QFileDialog::DontConfirmOverwrite | QFileDialog::ShowDirsOnly | QFileDialog::HideNameFilterDetails);
    connect(fileDialog, &QDialog::accepted, this, [this, fileDialog]()
    {
        const QList<BitTorrent::Torrent *> torrents = getSelectedTorrents();
        if (torrents.isEmpty())
            return;

        const Path newLocation {fileDialog->selectedFiles().constFirst()};
        if (!newLocation.exists())
            return;

        // Actually move storage
        for (BitTorrent::Torrent *const torrent : torrents)
        {
            torrent->setAutoTMMEnabled(false);
            torrent->setSavePath(newLocation);
        }
    });

    fileDialog->open();
}

void TransferListWidget::pauseSession()
{
    BitTorrent::Session::instance()->pause();
}

void TransferListWidget::resumeSession()
{
    BitTorrent::Session::instance()->resume();
}

void TransferListWidget::startSelectedTorrents()
{
    for (BitTorrent::Torrent *const torrent : asConst(getSelectedTorrents()))
        torrent->start();
}

void TransferListWidget::forceStartSelectedTorrents()
{
    for (BitTorrent::Torrent *const torrent : asConst(getSelectedTorrents()))
        torrent->start(BitTorrent::TorrentOperatingMode::Forced);
}

void TransferListWidget::startVisibleTorrents()
{
    for (BitTorrent::Torrent *const torrent : asConst(getVisibleTorrents()))
        torrent->start();
}

void TransferListWidget::forceStartVisibleTorrents()
{
    for (BitTorrent::Torrent *const torrent : asConst(getVisibleTorrents()))
        torrent->start(BitTorrent::TorrentOperatingMode::Forced);
}

void TransferListWidget::stopSelectedTorrents()
{
    for (BitTorrent::Torrent *const torrent : asConst(getSelectedTorrents()))
        torrent->stop();
}

void TransferListWidget::stopVisibleTorrents()
{
    for (BitTorrent::Torrent *const torrent : asConst(getVisibleTorrents()))
        torrent->stop();
}

void TransferListWidget::softDeleteSelectedTorrents()
{
    deleteSelectedTorrents(false);
}

void TransferListWidget::permDeleteSelectedTorrents()
{
    deleteSelectedTorrents(true);
}

void TransferListWidget::deleteSelectedTorrents(const bool deleteLocalFiles)
{
    if (app()->mainWindow()->currentTabWidget() != this) return;

    const QList<BitTorrent::Torrent *> torrents = getSelectedTorrents();
    if (torrents.empty()) return;

    if (Preferences::instance()->confirmTorrentDeletion())
    {
        auto *dialog = new DeletionConfirmationDialog(this, torrents.size(), torrents[0]->name(), deleteLocalFiles);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(dialog, &DeletionConfirmationDialog::accepted, this, [this, dialog]()
        {
            // Some torrents might be removed when waiting for user input, so refetch the torrent list
            // NOTE: this will only work when dialog is modal
            removeTorrents(getSelectedTorrents(), dialog->isRemoveContentSelected());
        });
        dialog->open();
    }
    else
    {
        removeTorrents(torrents, deleteLocalFiles);
    }
}

void TransferListWidget::deleteVisibleTorrents()
{
    const QList<BitTorrent::Torrent *> torrents = getVisibleTorrents();
    if (torrents.empty()) return;

    if (Preferences::instance()->confirmTorrentDeletion())
    {
        auto *dialog = new DeletionConfirmationDialog(this, torrents.size(), torrents[0]->name(), false);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(dialog, &DeletionConfirmationDialog::accepted, this, [this, dialog]()
        {
            // Some torrents might be removed when waiting for user input, so refetch the torrent list
            // NOTE: this will only work when dialog is modal
            removeTorrents(getVisibleTorrents(), dialog->isRemoveContentSelected());
        });
        dialog->open();
    }
    else
    {
        removeTorrents(torrents, false);
    }
}

void TransferListWidget::increaseQueuePosSelectedTorrents()
{
    qDebug() << Q_FUNC_INFO;
    if (app()->mainWindow()->currentTabWidget() == this)
        BitTorrent::Session::instance()->increaseTorrentsQueuePos(extractIDs(getSelectedTorrents()));
}

void TransferListWidget::decreaseQueuePosSelectedTorrents()
{
    qDebug() << Q_FUNC_INFO;
    if (app()->mainWindow()->currentTabWidget() == this)
        BitTorrent::Session::instance()->decreaseTorrentsQueuePos(extractIDs(getSelectedTorrents()));
}

void TransferListWidget::topQueuePosSelectedTorrents()
{
    if (app()->mainWindow()->currentTabWidget() == this)
        BitTorrent::Session::instance()->topTorrentsQueuePos(extractIDs(getSelectedTorrents()));
}

void TransferListWidget::bottomQueuePosSelectedTorrents()
{
    if (app()->mainWindow()->currentTabWidget() == this)
        BitTorrent::Session::instance()->bottomTorrentsQueuePos(extractIDs(getSelectedTorrents()));
}

void TransferListWidget::copySelectedMagnetURIs() const
{
    QStringList magnetUris;
    for (BitTorrent::Torrent *const torrent : asConst(getSelectedTorrents()))
        magnetUris << torrent->createMagnetURI();

    qApp->clipboard()->setText(magnetUris.join(u'\n'));
}

void TransferListWidget::copySelectedNames() const
{
    QStringList torrentNames;
    for (BitTorrent::Torrent *const torrent : asConst(getSelectedTorrents()))
        torrentNames << torrent->name();

    qApp->clipboard()->setText(torrentNames.join(u'\n'));
}

void TransferListWidget::copyContentPaths() const
{
    QStringList contentPaths;
    for (BitTorrent::Torrent *const torrent : asConst(getSelectedTorrents()))
    {
        const Path contentPath = torrent->contentPath();
        if (!contentPath.isEmpty())
            contentPaths << contentPath.toString();
    }

    qApp->clipboard()->setText(contentPaths.join(u'\n'));
}

void TransferListWidget::copySelectedInfohashes(const CopyInfohashPolicy policy) const
{
    const auto selectedTorrents = getSelectedTorrents();
    QStringList infoHashes;
    infoHashes.reserve(selectedTorrents.size());
    switch (policy)
    {
    case CopyInfohashPolicy::Version1:
        for (const BitTorrent::Torrent *torrent : selectedTorrents)
        {
            if (const auto infoHash = torrent->infoHash().v1(); infoHash.isValid())
                infoHashes << infoHash.toString();
        }
        break;
    case CopyInfohashPolicy::Version2:
        for (const BitTorrent::Torrent *torrent : selectedTorrents)
        {
            if (const auto infoHash = torrent->infoHash().v2(); infoHash.isValid())
                infoHashes << infoHash.toString();
        }
        break;
    }

    qApp->clipboard()->setText(infoHashes.join(u'\n'));
}

void TransferListWidget::copySelectedIDs() const
{
    QStringList torrentIDs;
    for (BitTorrent::Torrent *const torrent : asConst(getSelectedTorrents()))
        torrentIDs << torrent->id().toString();

    qApp->clipboard()->setText(torrentIDs.join(u'\n'));
}

void TransferListWidget::copySelectedComments() const
{
    QStringList torrentComments;
    for (const BitTorrent::Torrent *torrent : asConst(getSelectedTorrents()))
    {
        if (!torrent->comment().isEmpty())
            torrentComments << torrent->comment();
    }

    qApp->clipboard()->setText(torrentComments.join(u"\n---------\n"));
}

void TransferListWidget::hideQueuePosColumn(bool hide)
{
    setColumnHidden(TransferListModel::TR_QUEUE_POSITION, hide);
    if (!hide && (columnWidth(TransferListModel::TR_QUEUE_POSITION) == 0))
        resizeColumnToContents(TransferListModel::TR_QUEUE_POSITION);
}

void TransferListWidget::openSelectedTorrentsFolder()
{
    QSet<Path> paths;
#ifdef Q_OS_MACOS
    // On macOS you expect both the files and folders to be opened in their parent
    // folders prehilighted for opening, so we use a custom method.
    for (BitTorrent::Torrent *const torrent : asConst(getSelectedTorrents()))
    {
        const Path contentPath = torrent->contentPath();
        paths.insert(!contentPath.isEmpty() ? contentPath : torrent->savePath());
    }
    MacUtils::openFiles(PathList(paths.cbegin(), paths.cend()));
#else
    for (BitTorrent::Torrent *const torrent : asConst(getSelectedTorrents()))
    {
        const Path contentPath = torrent->contentPath();
        const Path openedPath = (!contentPath.isEmpty() ? contentPath : torrent->savePath());
        if (!paths.contains(openedPath))
        {
            if (torrent->filesCount() == 1)
                Utils::Gui::openFolderSelect(openedPath);
            else
                Utils::Gui::openPath(openedPath);
        }
        paths.insert(openedPath);
    }
#endif // Q_OS_MACOS
}

void TransferListWidget::openDestinationFolder(const BitTorrent::Torrent *const torrent)
{
    const Path contentPath = torrent->contentPath();
    const Path openedPath = (!contentPath.isEmpty() ? contentPath : torrent->savePath());
#ifdef Q_OS_MACOS
    MacUtils::openFiles({openedPath});
#else
    if (torrent->filesCount() == 1)
        Utils::Gui::openFolderSelect(openedPath);
    else
        Utils::Gui::openPath(openedPath);
#endif
}

void TransferListWidget::previewSelectedTorrents()
{
    for (const BitTorrent::Torrent *torrent : asConst(getSelectedTorrents()))
    {
        if (torrentContainsPreviewableFiles(torrent))
        {
            openPreviewSelectDialog(torrent);
        }
        else
        {
            QMessageBox::critical(this, tr("Unable to preview"), tr("The selected torrent \"%1\" does not contain previewable files")
                .arg(torrent->name()));
        }
    }
}

void TransferListWidget::setTorrentOptions()
{
    const QList<BitTorrent::Torrent *> selectedTorrents = getSelectedTorrents();
    if (selectedTorrents.empty()) return;

    auto *dialog = new TorrentOptionsDialog {this, selectedTorrents};
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->open();
}

void TransferListWidget::recheckSelectedTorrents()
{
    if (Preferences::instance()->confirmTorrentRecheck())
    {
        QMessageBox::StandardButton ret = QMessageBox::question(this, tr("Recheck confirmation"), tr("Are you sure you want to recheck the selected torrent(s)?"), QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
        if (ret != QMessageBox::Yes) return;
    }

    for (BitTorrent::Torrent *const torrent : asConst(getSelectedTorrents()))
        torrent->forceRecheck();
}

void TransferListWidget::reannounceSelectedTorrents()
{
    for (BitTorrent::Torrent *const torrent : asConst(getSelectedTorrents()))
    {
        torrent->forceReannounce();
        torrent->forceDHTAnnounce();
    }
}

int TransferListWidget::visibleColumnsCount() const
{
    int count = 0;
    for (int i = 0, iMax = header()->count(); i < iMax; ++i)
    {
        if (!isColumnHidden(i))
            ++count;
    }

    return count;
}

// hide/show columns menu
void TransferListWidget::displayColumnHeaderMenu()
{
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setTitle(tr("Column visibility"));
    menu->setToolTipsVisible(true);

    for (int i = 0; i < TransferListModel::NB_COLUMNS; ++i)
    {
        if (!BitTorrent::Session::instance()->isQueueingSystemEnabled() && (i == TransferListModel::TR_QUEUE_POSITION))
            continue;

        const auto columnName = m_listModel->headerData(i, Qt::Horizontal, Qt::DisplayRole).toString();
        const QVariant columnToolTip = m_listModel->headerData(i, Qt::Horizontal, Qt::ToolTipRole);
        QAction *action = menu->addAction(columnName, this, [this, i](const bool checked)
        {
            if (!checked && (visibleColumnsCount() <= 1))
                return;

            setColumnHidden(i, !checked);

            if (checked && (columnWidth(i) <= 5))
                resizeColumnToContents(i);

            saveSettings();
        });
        action->setCheckable(true);
        action->setChecked(!isColumnHidden(i));
        if (!columnToolTip.isNull())
            action->setToolTip(columnToolTip.toString());
    }

    menu->addSeparator();
    QAction *resizeAction = menu->addAction(tr("Resize columns"), this, [this]()
    {
        for (int i = 0, count = header()->count(); i < count; ++i)
        {
            if (!isColumnHidden(i))
                resizeColumnToContents(i);
        }
        saveSettings();
    });
    resizeAction->setToolTip(tr("Resize all non-hidden columns to the size of their contents"));

    menu->popup(QCursor::pos());
}

void TransferListWidget::setSelectedTorrentsSuperSeeding(const bool enabled) const
{
    for (BitTorrent::Torrent *const torrent : asConst(getSelectedTorrents()))
    {
        if (torrent->hasMetadata())
            torrent->setSuperSeeding(enabled);
    }
}

void TransferListWidget::setSelectedTorrentsSequentialDownload(const bool enabled) const
{
    for (BitTorrent::Torrent *const torrent : asConst(getSelectedTorrents()))
        torrent->setSequentialDownload(enabled);
}

void TransferListWidget::setSelectedFirstLastPiecePrio(const bool enabled) const
{
    for (BitTorrent::Torrent *const torrent : asConst(getSelectedTorrents()))
        torrent->setFirstLastPiecePriority(enabled);
}

void TransferListWidget::setSelectedAutoTMMEnabled(const bool enabled)
{
    if (enabled)
    {
        const QMessageBox::StandardButton btn = QMessageBox::question(this, tr("Enable automatic torrent management")
                , tr("Are you sure you want to enable Automatic Torrent Management for the selected torrent(s)? They may be relocated.")
                , (QMessageBox::Yes | QMessageBox::No), QMessageBox::Yes);
        if (btn != QMessageBox::Yes) return;
    }

    for (BitTorrent::Torrent *const torrent : asConst(getSelectedTorrents()))
        torrent->setAutoTMMEnabled(enabled);
}

void TransferListWidget::askNewCategoryForSelection()
{
    const QString newCategoryName = TorrentCategoryDialog::createCategory(this);
    if (!newCategoryName.isEmpty())
        setSelectionCategory(newCategoryName);
}

void TransferListWidget::askAddTagsForSelection()
{
    const TagSet tags = askTagsForSelection(tr("Add tags"));
    for (const Tag &tag : tags)
        addSelectionTag(tag);
}

void TransferListWidget::editTorrentTrackers()
{
    const QList<BitTorrent::Torrent *> torrents = getSelectedTorrents();
    QList<BitTorrent::TrackerEntry> commonTrackers;

    if (!torrents.empty())
    {
        for (const BitTorrent::TrackerEntryStatus &status : asConst(torrents[0]->trackers()))
            commonTrackers.append({.url = status.url, .tier = status.tier});

        for (const BitTorrent::Torrent *torrent : torrents)
        {
            QSet<BitTorrent::TrackerEntry> trackerSet;
            for (const BitTorrent::TrackerEntryStatus &status : asConst(torrent->trackers()))
                trackerSet.insert({.url = status.url, .tier = status.tier});

            commonTrackers.removeIf([&trackerSet](const BitTorrent::TrackerEntry &entry)
            {
                return !trackerSet.contains(entry);
            });
        }
    }

    auto *trackerDialog = new TrackerEntriesDialog(this);
    trackerDialog->setAttribute(Qt::WA_DeleteOnClose);
    trackerDialog->setTrackers(commonTrackers);

    connect(trackerDialog, &QDialog::accepted, this, [torrents, trackerDialog]()
    {
        for (BitTorrent::Torrent *torrent : torrents)
            torrent->replaceTrackers(trackerDialog->trackers());
    });

    trackerDialog->open();
}

void TransferListWidget::manageTorrentContent()
{
    const QModelIndexList selectedIndexes = selectionModel()->selectedRows();
    if ((selectedIndexes.size() != 1) || !selectedIndexes.first().isValid())
        return;

    const QModelIndex modelIndex = m_listModel->index(mapToSource(selectedIndexes.first()).row(), TransferListModel::TR_NAME);
    BitTorrent::Torrent *const torrent = m_listModel->torrentHandle(modelIndex);
    if (!torrent)
        return;

    auto *dialog = new TorrentContentLayoutDialog(torrent, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(torrent, &QObject::destroyed, dialog, &QDialog::reject);
    dialog->open();
}

void TransferListWidget::exportTorrent()
{
    if (getSelectedTorrents().isEmpty())
        return;

    auto *fileDialog = new QFileDialog(this, tr("Choose folder to save exported .torrent files"));
    fileDialog->setAttribute(Qt::WA_DeleteOnClose);
    fileDialog->setFileMode(QFileDialog::Directory);
    fileDialog->setOptions(QFileDialog::ShowDirsOnly);
    connect(fileDialog, &QFileDialog::fileSelected, this, [this](const QString &dir)
    {
        const QList<BitTorrent::Torrent *> torrents = getSelectedTorrents();
        if (torrents.isEmpty())
            return;

        const Path savePath {dir};
        if (!savePath.exists())
            return;

        const QString errorMsg = tr("Export .torrent file failed. Torrent: \"%1\". Save path: \"%2\". Reason: \"%3\"");

        bool hasError = false;
        for (const BitTorrent::Torrent *torrent : torrents)
        {
            const QString validName = Utils::Fs::toValidFileName(torrent->name());
            QString torrentExportFilename = u"%1.torrent"_s.arg(validName);
            Path newTorrentPath = savePath / Path(torrentExportFilename);
            int counter = 0;
            while (newTorrentPath.exists())
            {
                // Append number to torrent name to make it unique
                torrentExportFilename = u"%1 (%2).torrent"_s.arg(validName).arg(++counter);
                newTorrentPath = savePath / Path(torrentExportFilename);
            }

            if (const nonstd::expected<void, QString> result = torrent->exportToFile(newTorrentPath); !result)
            {
                LogMsg(errorMsg.arg(torrent->name(), newTorrentPath.toString(), result.error()) , Log::WARNING);
                hasError = true;
            }
        }

        if (hasError)
        {
            QMessageBox::warning(this, tr("Export .torrent file error")
                , tr("Errors occurred when exporting .torrent files. Check execution log for details."));
        }
    });

    fileDialog->open();
}

void TransferListWidget::confirmRemoveAllTagsForSelection()
{
    QMessageBox::StandardButton response = QMessageBox::question(
        this, tr("Remove All Tags"), tr("Remove all tags from selected torrents?"),
        QMessageBox::Yes | QMessageBox::No);
    if (response == QMessageBox::Yes)
        clearSelectionTags();
}

TagSet TransferListWidget::askTagsForSelection(const QString &dialogTitle)
{
    TagSet tags;
    bool invalid = true;
    while (invalid)
    {
        bool ok = false;
        invalid = false;
        const QString tagsInput = AutoExpandableDialog::getText(
            this, dialogTitle, tr("Comma-separated tags:"), QLineEdit::Normal, {}, &ok).trimmed();
        if (!ok || tagsInput.isEmpty())
            return {};

        const QStringList tagStrings = tagsInput.split(u',', Qt::SkipEmptyParts);
        tags.clear();
        for (const QString &tagStr : tagStrings)
        {
            const Tag tag {tagStr};
            if (!tag.isValid())
            {
                QMessageBox::warning(this, tr("Invalid tag"), tr("Tag name: '%1' is invalid").arg(tag.toString()));
                invalid = true;
            }

            if (!invalid)
                tags.insert(tag);
        }
    }

    return tags;
}

void TransferListWidget::applyToSelectedTorrents(const std::function<void (BitTorrent::Torrent *const)> &fn)
{
    // Changing the data may affect the layout of the sort/filter model, which in turn may invalidate
    // the indexes previously obtained from selection model before we process them all.
    // Therefore, we must map all the selected indexes to source before start processing them.
    const QModelIndexList sourceRows = mapToSource(selectionModel()->selectedRows());
    for (const QModelIndex &index : sourceRows)
    {
        BitTorrent::Torrent *const torrent = m_listModel->torrentHandle(index);
        Q_ASSERT(torrent);
        fn(torrent);
    }
}

void TransferListWidget::renameSelectedTorrent()
{
    const QModelIndexList selectedIndexes = selectionModel()->selectedRows();
    if ((selectedIndexes.size() != 1) || !selectedIndexes.first().isValid())
        return;

    const QModelIndex mi = m_listModel->index(mapToSource(selectedIndexes.first()).row(), TransferListModel::TR_NAME);
    BitTorrent::Torrent *const torrent = m_listModel->torrentHandle(mi);
    if (!torrent)
        return;

    // Ask for a new Name
    bool ok = false;
    QString name = AutoExpandableDialog::getText(this, tr("Rename"), tr("New name:"), QLineEdit::Normal, torrent->name(), &ok);
    if (ok && !name.isEmpty())
    {
        name.replace(QRegularExpression(u"\r?\n|\r"_s), u" "_s);
        // Rename the torrent
        m_listModel->setData(mi, name, Qt::DisplayRole);
    }
}

void TransferListWidget::setSelectionCategory(const QString &category)
{
    applyToSelectedTorrents([&category](BitTorrent::Torrent *torrent) { torrent->setCategory(category); });
}

void TransferListWidget::addSelectionTag(const Tag &tag)
{
    applyToSelectedTorrents([&tag](BitTorrent::Torrent *const torrent) { torrent->addTag(tag); });
}

void TransferListWidget::removeSelectionTag(const Tag &tag)
{
    applyToSelectedTorrents([&tag](BitTorrent::Torrent *const torrent) { torrent->removeTag(tag); });
}

void TransferListWidget::clearSelectionTags()
{
    applyToSelectedTorrents([](BitTorrent::Torrent *const torrent) { torrent->clearTags(); });
}

void TransferListWidget::displayListMenu()
{
    const QModelIndexList selectedIndexes = selectionModel()->selectedRows();
    if (selectedIndexes.isEmpty())
        return;

    auto *listMenu = new QMenu(this);
    listMenu->setAttribute(Qt::WA_DeleteOnClose);
    listMenu->setToolTipsVisible(true);

    // Create actions

    auto *actionStart = new QAction(UIThemeManager::instance()->getIcon(u"torrent-start"_s, u"media-playback-start"_s), tr("&Start", "Resume/start the torrent"), listMenu);
    connect(actionStart, &QAction::triggered, this, &TransferListWidget::startSelectedTorrents);
    auto *actionStop = new QAction(UIThemeManager::instance()->getIcon(u"torrent-stop"_s, u"media-playback-pause"_s), tr("Sto&p", "Stop the torrent"), listMenu);
    connect(actionStop, &QAction::triggered, this, &TransferListWidget::stopSelectedTorrents);
    auto *actionForceStart = new QAction(UIThemeManager::instance()->getIcon(u"torrent-start-forced"_s, u"media-playback-start"_s), tr("Force Star&t", "Force Resume/start the torrent"), listMenu);
    connect(actionForceStart, &QAction::triggered, this, &TransferListWidget::forceStartSelectedTorrents);
    auto *actionDelete = new QAction(UIThemeManager::instance()->getIcon(u"list-remove"_s), tr("&Remove", "Remove the torrent"), listMenu);
    connect(actionDelete, &QAction::triggered, this, &TransferListWidget::softDeleteSelectedTorrents);
    auto *actionPreviewFile = new QAction(UIThemeManager::instance()->getIcon(u"view-preview"_s), tr("Pre&view file..."), listMenu);
    connect(actionPreviewFile, &QAction::triggered, this, &TransferListWidget::previewSelectedTorrents);
    auto *actionTorrentOptions = new QAction(UIThemeManager::instance()->getIcon(u"configure"_s), tr("Torrent &options..."), listMenu);
    connect(actionTorrentOptions, &QAction::triggered, this, &TransferListWidget::setTorrentOptions);
    auto *actionOpenDestinationFolder = new QAction(UIThemeManager::instance()->getIcon(u"directory"_s), tr("Open destination &folder"), listMenu);
    connect(actionOpenDestinationFolder, &QAction::triggered, this, &TransferListWidget::openSelectedTorrentsFolder);
    auto *actionIncreaseQueuePos = new QAction(UIThemeManager::instance()->getIcon(u"go-up"_s), tr("Move &up", "i.e. move up in the queue"), listMenu);
    connect(actionIncreaseQueuePos, &QAction::triggered, this, &TransferListWidget::increaseQueuePosSelectedTorrents);
    auto *actionDecreaseQueuePos = new QAction(UIThemeManager::instance()->getIcon(u"go-down"_s), tr("Move &down", "i.e. Move down in the queue"), listMenu);
    connect(actionDecreaseQueuePos, &QAction::triggered, this, &TransferListWidget::decreaseQueuePosSelectedTorrents);
    auto *actionTopQueuePos = new QAction(UIThemeManager::instance()->getIcon(u"go-top"_s), tr("Move to &top", "i.e. Move to top of the queue"), listMenu);
    connect(actionTopQueuePos, &QAction::triggered, this, &TransferListWidget::topQueuePosSelectedTorrents);
    auto *actionBottomQueuePos = new QAction(UIThemeManager::instance()->getIcon(u"go-bottom"_s), tr("Move to &bottom", "i.e. Move to bottom of the queue"), listMenu);
    connect(actionBottomQueuePos, &QAction::triggered, this, &TransferListWidget::bottomQueuePosSelectedTorrents);
    auto *actionSetTorrentPath = new QAction(UIThemeManager::instance()->getIcon(u"set-location"_s, u"inode-directory"_s), tr("Set loc&ation..."), listMenu);
    connect(actionSetTorrentPath, &QAction::triggered, this, &TransferListWidget::setSelectedTorrentsLocation);
    auto *actionForceRecheck = new QAction(UIThemeManager::instance()->getIcon(u"force-recheck"_s, u"document-edit-verify"_s), tr("Force rec&heck"), listMenu);
    connect(actionForceRecheck, &QAction::triggered, this, &TransferListWidget::recheckSelectedTorrents);
    auto *actionForceReannounce = new QAction(UIThemeManager::instance()->getIcon(u"reannounce"_s, u"document-edit-verify"_s), tr("Force r&eannounce"), listMenu);
    connect(actionForceReannounce, &QAction::triggered, this, &TransferListWidget::reannounceSelectedTorrents);
    auto *actionCopyMagnetLink = new QAction(UIThemeManager::instance()->getIcon(u"torrent-magnet"_s, u"kt-magnet"_s), tr("&Magnet link"), listMenu);
    connect(actionCopyMagnetLink, &QAction::triggered, this, &TransferListWidget::copySelectedMagnetURIs);
    auto *actionCopyID = new QAction(UIThemeManager::instance()->getIcon(u"help-about"_s, u"edit-copy"_s), tr("Torrent &ID"), listMenu);
    connect(actionCopyID, &QAction::triggered, this, &TransferListWidget::copySelectedIDs);
    auto *actionCopyComment = new QAction(UIThemeManager::instance()->getIcon(u"edit-copy"_s), tr("&Comment"), listMenu);
    connect(actionCopyComment, &QAction::triggered, this, &TransferListWidget::copySelectedComments);
    auto *actionCopyName = new QAction(UIThemeManager::instance()->getIcon(u"name"_s, u"edit-copy"_s), tr("&Name"), listMenu);
    connect(actionCopyName, &QAction::triggered, this, &TransferListWidget::copySelectedNames);
    auto *actionCopyHash1 = new QAction(UIThemeManager::instance()->getIcon(u"hash"_s, u"edit-copy"_s), tr("Info &hash v1"), listMenu);
    connect(actionCopyHash1, &QAction::triggered, this, [this]() { copySelectedInfohashes(CopyInfohashPolicy::Version1); });
    auto *actionCopyHash2 = new QAction(UIThemeManager::instance()->getIcon(u"hash"_s, u"edit-copy"_s), tr("Info h&ash v2"), listMenu);
    connect(actionCopyHash2, &QAction::triggered, this, [this]() { copySelectedInfohashes(CopyInfohashPolicy::Version2); });
    auto *actionCopyContentPath = new QAction(UIThemeManager::instance()->getIcon(u"directory"_s, u"edit-copy"_s), tr("Content &Path"), listMenu);
    connect(actionCopyContentPath, &QAction::triggered, this, &TransferListWidget::copyContentPaths);
    auto *actionSuperSeedingMode = new TriStateAction(tr("Super seeding mode"), listMenu);
    connect(actionSuperSeedingMode, &QAction::triggered, this, &TransferListWidget::setSelectedTorrentsSuperSeeding);
    auto *actionRename = new QAction(UIThemeManager::instance()->getIcon(u"edit-rename"_s), tr("Re&name..."), listMenu);
    connect(actionRename, &QAction::triggered, this, &TransferListWidget::renameSelectedTorrent);
    auto *actionManageContent = new QAction(UIThemeManager::instance()->getIcon(u"edit-rename"_s), tr("Manage content..."), listMenu);
    connect(actionManageContent, &QAction::triggered, this, &TransferListWidget::manageTorrentContent);
    auto *actionSequentialDownload = new TriStateAction(tr("Download in sequential order"), listMenu);
    connect(actionSequentialDownload, &QAction::triggered, this, &TransferListWidget::setSelectedTorrentsSequentialDownload);
    auto *actionFirstLastPiecePrio = new TriStateAction(tr("Download first and last pieces first"), listMenu);
    connect(actionFirstLastPiecePrio, &QAction::triggered, this, &TransferListWidget::setSelectedFirstLastPiecePrio);
    auto *actionAutoTMM = new TriStateAction(tr("Automatic Torrent Management"), listMenu);
    actionAutoTMM->setToolTip(tr("Automatic mode means that various torrent properties (e.g. save path) will be decided by the associated category"));
    connect(actionAutoTMM, &QAction::triggered, this, &TransferListWidget::setSelectedAutoTMMEnabled);
    auto *actionEditTracker = new QAction(UIThemeManager::instance()->getIcon(u"edit-rename"_s), tr("Edit trac&kers..."), listMenu);
    connect(actionEditTracker, &QAction::triggered, this, &TransferListWidget::editTorrentTrackers);
    auto *actionExportTorrent = new QAction(UIThemeManager::instance()->getIcon(u"edit-copy"_s), tr("E&xport .torrent..."), listMenu);
    connect(actionExportTorrent, &QAction::triggered, this, &TransferListWidget::exportTorrent);
    // End of actions

    // Enable/disable stop/start action given the DL state
    bool needsStop = false, needsStart = false, needsForce = false, needsPreview = false;
    bool allSameSuperSeeding = true;
    bool superSeedingMode = false;
    bool allSameSequentialDownloadMode = true, allSamePrioFirstlast = true;
    bool sequentialDownloadMode = false, prioritizeFirstLast = false;
    bool oneHasMetadata = false, oneNotFinished = false;
    bool allSameCategory = true;
    bool allSameAutoTMM = true;
    bool firstAutoTMM = false;
    QString firstCategory;
    bool first = true;
    TagSet tagsInAny;
    TagSet tagsInAll;
    bool hasInfohashV1 = false, hasInfohashV2 = false;
    bool oneCanForceReannounce = false;

    for (const QModelIndex &index : selectedIndexes)
    {
        const BitTorrent::Torrent *torrent = m_listModel->torrentHandle(mapToSource(index));
        if (!torrent)
            continue;

        if (firstCategory.isEmpty() && first)
            firstCategory = torrent->category();
        if (firstCategory != torrent->category())
            allSameCategory = false;

        const TagSet torrentTags = torrent->tags();
        tagsInAny.unite(torrentTags);

        if (first)
        {
            firstAutoTMM = torrent->isAutoTMMEnabled();
            tagsInAll = torrentTags;
        }
        else
        {
            tagsInAll.intersect(torrentTags);
        }

        if (firstAutoTMM != torrent->isAutoTMMEnabled())
             allSameAutoTMM = false;

        if (torrent->hasMetadata())
            oneHasMetadata = true;
        if (!torrent->isFinished())
        {
            oneNotFinished = true;
            if (first)
            {
                sequentialDownloadMode = torrent->isSequentialDownload();
                prioritizeFirstLast = torrent->hasFirstLastPiecePriority();
            }
            else
            {
                if (sequentialDownloadMode != torrent->isSequentialDownload())
                    allSameSequentialDownloadMode = false;
                if (prioritizeFirstLast != torrent->hasFirstLastPiecePriority())
                    allSamePrioFirstlast = false;
            }
        }
        else
        {
            if (!oneNotFinished && allSameSuperSeeding && torrent->hasMetadata())
            {
                if (first)
                    superSeedingMode = torrent->superSeeding();
                else if (superSeedingMode != torrent->superSeeding())
                    allSameSuperSeeding = false;
            }
        }

        if (!torrent->isForced())
            needsForce = true;
        else
            needsStart = true;

        const bool isStopped = torrent->isStopped();
        if (isStopped)
            needsStart = true;
        else
            needsStop = true;

        if (torrent->isErrored() || torrent->hasMissingFiles())
        {
            // If torrent is in "errored" or "missing files" state
            // it cannot keep further processing until you restart it.
            needsStart = true;
            needsForce = true;
        }

        if (torrent->hasMetadata())
            needsPreview = true;

        if (!hasInfohashV1 && torrent->infoHash().v1().isValid())
            hasInfohashV1 = true;
        if (!hasInfohashV2 && torrent->infoHash().v2().isValid())
            hasInfohashV2 = true;

        first = false;

        const bool rechecking = torrent->isChecking();
        if (rechecking)
        {
            needsStart = true;
            needsStop = true;
        }

        const bool queued = torrent->isQueued();
        if (!isStopped && !rechecking && !queued)
            oneCanForceReannounce = true;

        if (oneHasMetadata && oneNotFinished && !allSameSequentialDownloadMode
            && !allSamePrioFirstlast && !allSameSuperSeeding && !allSameCategory
            && needsStart && needsForce && needsStop && needsPreview && !allSameAutoTMM
            && hasInfohashV1 && hasInfohashV2 && oneCanForceReannounce)
        {
            break;
        }
    }

    if (needsStart)
        listMenu->addAction(actionStart);
    if (needsStop)
        listMenu->addAction(actionStop);
    if (needsForce)
        listMenu->addAction(actionForceStart);
    listMenu->addSeparator();
    listMenu->addAction(actionDelete);
    listMenu->addSeparator();
    listMenu->addAction(actionSetTorrentPath);
    if (selectedIndexes.size() == 1)
    {
        listMenu->addAction(actionRename);
        listMenu->addAction(actionManageContent);
    }
    listMenu->addAction(actionEditTracker);

    // Category Menu
    QStringList categories = BitTorrent::Session::instance()->categories();
    std::ranges::sort(categories, Utils::Compare::NaturalLessThan<Qt::CaseInsensitive>());

    QMenu *categoryMenu = listMenu->addMenu(UIThemeManager::instance()->getIcon(u"view-categories"_s), tr("Categor&y"));

    categoryMenu->addAction(UIThemeManager::instance()->getIcon(u"list-add"_s), tr("&New...", "New category...")
        , this, &TransferListWidget::askNewCategoryForSelection);
    categoryMenu->addAction(UIThemeManager::instance()->getIcon(u"edit-clear"_s), tr("&Reset", "Reset category")
        , this, [this]() { setSelectionCategory(u""_s); });
    categoryMenu->addSeparator();

    for (const QString &category : asConst(categories))
    {
        const QString escapedCategory = QString(category).replace(u'&', u"&&"_s);  // avoid '&' becomes accelerator key
        QAction *categoryAction = categoryMenu->addAction(UIThemeManager::instance()->getIcon(u"view-categories"_s), escapedCategory
            , this, [this, category]() { setSelectionCategory(category); });

        if (allSameCategory && (category == firstCategory))
        {
            categoryAction->setCheckable(true);
            categoryAction->setChecked(true);
        }
    }

    // Tag Menu
    QMenu *tagsMenu = listMenu->addMenu(UIThemeManager::instance()->getIcon(u"tags"_s, u"view-categories"_s), tr("Ta&gs"));

    tagsMenu->addAction(UIThemeManager::instance()->getIcon(u"list-add"_s), tr("&Add...", "Add / assign multiple tags...")
        , this, &TransferListWidget::askAddTagsForSelection);
    tagsMenu->addAction(UIThemeManager::instance()->getIcon(u"edit-clear"_s), tr("&Remove All", "Remove all tags")
        , this, [this]()
    {
        if (Preferences::instance()->confirmRemoveAllTags())
            confirmRemoveAllTagsForSelection();
        else
            clearSelectionTags();
    });
    tagsMenu->addSeparator();

    const TagSet tags = BitTorrent::Session::instance()->tags();
    for (const Tag &tag : asConst(tags))
    {
        auto *action = new TriStateAction(Utils::Gui::tagToWidgetText(tag), tagsMenu);
        action->setCloseOnInteraction(false);

        const Qt::CheckState initialState = tagsInAll.contains(tag) ? Qt::Checked
                                            : tagsInAny.contains(tag) ? Qt::PartiallyChecked : Qt::Unchecked;
        action->setCheckState(initialState);

        connect(action, &QAction::toggled, this, [this, tag](const bool checked)
        {
            if (checked)
                addSelectionTag(tag);
            else
                removeSelectionTag(tag);
        });

        tagsMenu->addAction(action);
    }

    actionAutoTMM->setCheckState(allSameAutoTMM
        ? (firstAutoTMM ? Qt::Checked : Qt::Unchecked)
        : Qt::PartiallyChecked);
    listMenu->addAction(actionAutoTMM);

    listMenu->addSeparator();
    listMenu->addAction(actionTorrentOptions);
    if (!oneNotFinished && oneHasMetadata)
    {
        actionSuperSeedingMode->setCheckState(allSameSuperSeeding
            ? (superSeedingMode ? Qt::Checked : Qt::Unchecked)
            : Qt::PartiallyChecked);
        listMenu->addAction(actionSuperSeedingMode);
    }
    listMenu->addSeparator();
    bool addedPreviewAction = false;
    if (needsPreview)
    {
        listMenu->addAction(actionPreviewFile);
        addedPreviewAction = true;
    }
    if (oneNotFinished)
    {
        actionSequentialDownload->setCheckState(allSameSequentialDownloadMode
            ? (sequentialDownloadMode ? Qt::Checked : Qt::Unchecked)
            : Qt::PartiallyChecked);
        listMenu->addAction(actionSequentialDownload);

        actionFirstLastPiecePrio->setCheckState(allSamePrioFirstlast
            ? (prioritizeFirstLast ? Qt::Checked : Qt::Unchecked)
            : Qt::PartiallyChecked);
        listMenu->addAction(actionFirstLastPiecePrio);

        addedPreviewAction = true;
    }

    if (addedPreviewAction)
        listMenu->addSeparator();
    if (oneHasMetadata)
        listMenu->addAction(actionForceRecheck);
    // We can not force reannounce torrents that are stopped/errored/checking/missing files/queued.
    // We may already have the tracker list from magnet url. So we can force reannounce torrents without metadata anyway.
    listMenu->addAction(actionForceReannounce);
    actionForceReannounce->setEnabled(oneCanForceReannounce);
    if (!oneCanForceReannounce)
        actionForceReannounce->setToolTip(tr("Can not force reannounce if torrent is Stopped/Queued/Errored/Checking"));
    listMenu->addSeparator();
    listMenu->addAction(actionOpenDestinationFolder);
    if (BitTorrent::Session::instance()->isQueueingSystemEnabled() && oneNotFinished)
    {
        listMenu->addSeparator();
        QMenu *queueMenu = listMenu->addMenu(
            UIThemeManager::instance()->getIcon(u"queued"_s), tr("&Queue"));
        queueMenu->addAction(actionTopQueuePos);
        queueMenu->addAction(actionIncreaseQueuePos);
        queueMenu->addAction(actionDecreaseQueuePos);
        queueMenu->addAction(actionBottomQueuePos);
    }

    QMenu *copySubMenu = listMenu->addMenu(UIThemeManager::instance()->getIcon(u"edit-copy"_s), tr("&Copy"));
    copySubMenu->addAction(actionCopyName);
    copySubMenu->addAction(actionCopyHash1);
    actionCopyHash1->setEnabled(hasInfohashV1);
    copySubMenu->addAction(actionCopyHash2);
    actionCopyHash2->setEnabled(hasInfohashV2);
    copySubMenu->addAction(actionCopyMagnetLink);
    copySubMenu->addAction(actionCopyID);
    copySubMenu->addAction(actionCopyComment);
    copySubMenu->addAction(actionCopyContentPath);

    actionExportTorrent->setToolTip(tr("Exported torrent is not necessarily the same as the imported"));
    listMenu->addAction(actionExportTorrent);

    listMenu->popup(QCursor::pos());
}

void TransferListWidget::currentChanged(const QModelIndex &current, const QModelIndex &previous)
{
    qDebug("CURRENT CHANGED");

    // Call base class to ensure Qt's accessibility system is notified of focus changes.
    // This is critical for screen readers to announce the currently selected torrent.
    // Without this call, users relying on assistive technologies cannot effectively
    // navigate the torrent list with keyboard arrow keys.
    QTreeView::currentChanged(current, previous);

    BitTorrent::Torrent *torrent = nullptr;
    if (current.isValid())
    {
        torrent = m_listModel->torrentHandle(mapToSource(current));
        // Fix scrolling to the lowermost visible torrent
        QMetaObject::invokeMethod(this, [this, current] { scrollTo(current); }, Qt::QueuedConnection);
    }
    emit currentTorrentChanged(torrent);
}

void TransferListWidget::applyCategoryFilter(const QString &category)
{
    if (category.isNull())
        m_sortFilterModel->disableCategoryFilter();
    else
        m_sortFilterModel->setCategoryFilter(category);
}

void TransferListWidget::applyTagFilter(const std::optional<Tag> &tag)
{
    if (!tag)
        m_sortFilterModel->disableTagFilter();
    else
        m_sortFilterModel->setTagFilter(*tag);
}

void TransferListWidget::applyTrackerFilter(const std::optional<QString> &trackerHost)
{
    m_sortFilterModel->setTrackerFilter(trackerHost);
}

void TransferListWidget::applyAnnounceStatusFilter(const std::optional<BitTorrent::TorrentAnnounceStatus> &announceStatus)
{
    m_sortFilterModel->setAnnounceStatusFilter(announceStatus);
}

void TransferListWidget::applyFilter(const QString &name, const TransferListModel::Column &type)
{
    m_sortFilterModel->setFilterKeyColumn(type);
    const QString pattern = (Preferences::instance()->getRegexAsFilteringPatternForTransferList()
                ? name : Utils::String::wildcardToRegexPattern(name));
    m_sortFilterModel->setFilterRegularExpression(QRegularExpression(pattern, QRegularExpression::CaseInsensitiveOption));
}

void TransferListWidget::applyStatusFilter(const int filterIndex)
{
    const auto filterType = static_cast<TorrentFilter::Status>(filterIndex);
    m_sortFilterModel->setStatusFilter(((filterType >= TorrentFilter::All) && (filterType < TorrentFilter::_Count)) ? filterType : TorrentFilter::All);
    // Select first item if nothing is selected
    if (selectionModel()->selectedRows(0).empty() && (m_sortFilterModel->rowCount() > 0))
    {
        qDebug("Nothing is selected, selecting first row: %s", qUtf8Printable(m_sortFilterModel->index(0, TransferListModel::TR_NAME).data().toString()));
        selectionModel()->setCurrentIndex(m_sortFilterModel->index(0, TransferListModel::TR_NAME), QItemSelectionModel::SelectCurrent | QItemSelectionModel::Rows);
    }
}

void TransferListWidget::saveSettings()
{
    SettingsStorage::instance()->storeValue(u"TransferList/HeaderStateV5"_s, header()->saveState());
}



void TransferListWidget::applyStatusAndNameColumnConstraints()
{
    // QA at 1024x720 measures Name vs Status with the six on-screen
    // columns. The default ten-column layout overflows that width, and
    // QHeaderView::Stretch would then steal leftover from Name. Hide the
    // extra defaults only when the QA harness asks for it.
    if (qEnvironmentVariableIsSet("TORRENTER_QA_SIX_COLUMNS"))
    {
        const QList<int> keep {
            TransferListModel::TR_NAME,
            TransferListModel::TR_TOTAL_SIZE,
            TransferListModel::TR_PROGRESS,
            TransferListModel::TR_STATUS,
            TransferListModel::TR_SEEDS,
            TransferListModel::TR_PEERS
        };
        for (int i = 0; i < TransferListModel::NB_COLUMNS; ++i)
        {
            if (!keep.contains(i) && !isColumnHidden(i))
                setColumnHidden(i, true);
        }
    }

    QFont cellFont {font()};
    cellFont.setPixelSize(12);
    cellFont.setWeight(QFont::Medium);
    const QFontMetrics metrics {cellFont};
    // 16px left + 12px right cell padding, 22px text inset + 8px right
    // pill inset, plus 4px slack so the pill is not flush (same 62 as the
    // existing default). Widest label comes from longestStatusText().
    constexpr int statusChrome = 62;
    const int statusWidth = metrics.horizontalAdvance(m_listModel->longestStatusText()) + statusChrome;
    constexpr int nameMin = 140;

    header()->setStretchLastSection(false);
    for (int i = 0; i < TransferListModel::NB_COLUMNS; ++i)
        header()->setSectionResizeMode(i, QHeaderView::Interactive);
    header()->setSectionResizeMode(TransferListModel::TR_STATUS, QHeaderView::Fixed);
    if (header()->sectionSize(TransferListModel::TR_STATUS) != statusWidth)
        header()->resizeSection(TransferListModel::TR_STATUS, statusWidth);

    // After restoreState or a splitter resize the header may still be
    // unlaid out; resizeEvent reapplies once it has a real width.
    const int headerWidth = header()->width();
    if (headerWidth <= 0)
        return;

    int others = 0;
    for (int i = 0; i < TransferListModel::NB_COLUMNS; ++i)
    {
        if ((i == TransferListModel::TR_NAME) || isColumnHidden(i))
            continue;
        others += header()->sectionSize(i);
    }
    const int nameWidth = qMax(nameMin, headerWidth - others);
    if (header()->sectionSize(TransferListModel::TR_NAME) != nameWidth)
        header()->resizeSection(TransferListModel::TR_NAME, nameWidth);
}

bool TransferListWidget::loadSettings()
{
    // Versioned key: ignore header state saved by older builds (V2/V3/V4)
    // so the design's default ten-column layout is applied exactly once.
    const QByteArray state = SettingsStorage::instance()->loadValue(u"TransferList/HeaderStateV5"_s, QByteArray {});
    if (state.isEmpty())
        return false;
    return header()->restoreState(state);
}

void TransferListWidget::dragEnterEvent(QDragEnterEvent *event)
{
    if (const QMimeData *data = event->mimeData(); data->hasText() || data->hasUrls())
    {
        m_dropActive = true;
        m_dropOverlay->setGeometry(viewport()->rect());
        m_dropOverlay->raise();
        m_dropOverlay->setVisible(true);
        event->setDropAction(Qt::CopyAction);
        event->accept();
    }
}

void TransferListWidget::dragMoveEvent(QDragMoveEvent *event)
{
    event->acceptProposedAction();  // required, otherwise we won't get `dropEvent`
}

void TransferListWidget::dragLeaveEvent(QDragLeaveEvent *event)
{
    m_dropActive = false;
    if (m_dropOverlay)
        m_dropOverlay->setVisible(false);
    QTreeView::dragLeaveEvent(event);
}

void TransferListWidget::mouseMoveEvent(QMouseEvent *event)
{
    QTreeView::mouseMoveEvent(event);
    viewport()->update();  // refresh hover row highlight
}

void TransferListWidget::drawRow(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const auto mode = ThemeTokens::currentMode();
    const int row = index.row();
    const bool selected = option.state.testFlag(QStyle::State_Selected);
    const QModelIndex hovered = indexAt(viewport()->mapFromGlobal(QCursor::pos()));
    const bool hoveredRow = hovered.isValid() && (hovered.row() == row);
    const bool currentRow = (index == currentIndex());
    const bool keyboardFocus = hasFocus() || viewport()->hasFocus();

    // Contiguous selected rows merge into a single rounded shape.
    const auto rowIsSelected = [this](const int r)
    {
        return selectionModel() && selectionModel()->isSelected(model()->index(r, 0));
    };
    const bool roundTop = !rowIsSelected(row - 1);
    const bool roundBottom = !rowIsSelected(row + 1);

    const QRectF shape = QRectF(option.rect).adjusted(6, 0, -6, 0);
    QPainterPath path;
    addMergedRowShape(path, shape, 7, roundTop, roundBottom);

    // Paint our highlight BEHIND the row content.
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    if (selected || hoveredRow)
    {
        const QColor fill = ThemeTokens::color(selected
            ? ThemeTokens::Token::Selected : ThemeTokens::Token::Hover, mode);
        painter->setPen(Qt::NoPen);
        painter->fillPath(path, fill);
    }
    if (selected && currentRow && keyboardFocus)
    {
        // 1px inner ring of accent at 40% opacity.
        QColor accent = ThemeTokens::color(ThemeTokens::Token::Accent, mode);
        accent.setAlphaF(0.40);
        QPen ring {accent};
        ring.setWidthF(1);
        QPainterPath innerPath;
        addMergedRowShape(innerPath, shape.adjusted(0.5, 0.5, -0.5, -0.5), 7, roundTop, roundBottom);
        painter->setPen(ring);
        painter->setBrush(Qt::NoBrush);
        painter->drawPath(innerPath);
    }
    painter->restore();

    // Let Fusion lay out the delegates but never paint its own selection fill.
    QStyleOptionViewItem rowOption {option};
    rowOption.state &= ~QStyle::State_Selected;
    QTreeView::drawRow(painter, rowOption, index);
}

void TransferListWidget::dropEvent(QDropEvent *event)
{
    m_dropActive = false;
    if (m_dropOverlay)
        m_dropOverlay->setVisible(false);
    event->acceptProposedAction();

    QStringList files;

    const QMimeData *mimeData = event->mimeData();
    if (mimeData->hasText())
    {
        const QString text = mimeData->text();
        const QList<QStringView> parts = QStringView(text).split(u'\n', Qt::SkipEmptyParts);
        files.reserve(parts.size());

        for (const QStringView part : parts)
        {
            const QStringView partTrimmed = part.trimmed();
            if (partTrimmed.isEmpty())
                continue;

            const QString file = partTrimmed.toString();
            const QUrl url {file};
            files.append(url.isLocalFile() ? url.toLocalFile() : file);
        }
    }
    else if (mimeData->hasUrls())
    {
        const QList<QUrl> urls = mimeData->urls();
        files.reserve(urls.size());

        for (const QUrl &url : urls)
        {
            if (url.isEmpty())
                continue;

            files.append(url.isLocalFile()
                ? url.toLocalFile()
                : url.toString(QUrl::EncodeSpaces));  // otherwise it will decode spaces
        }
    }

    // differentiate ".torrent" files/links & magnet links from others
    QStringList torrentFiles, otherFiles;
    torrentFiles.reserve(files.size());
    otherFiles.reserve(files.size());
    for (const QString &file : asConst(files))
    {
        if (Utils::Misc::isTorrentLink(file))
            torrentFiles << file;
        else
            otherFiles << file;
    }

    // Download torrents
    if (!torrentFiles.isEmpty())
    {
        for (const QString &file : asConst(torrentFiles))
            app()->addTorrentManager()->addTorrent(file);

        return;
    }

    // Create torrent
    for (const QString &file : asConst(otherFiles))
    {
        auto torrentCreator = new TorrentCreatorDialog(this, Path(file));
        torrentCreator->setAttribute(Qt::WA_DeleteOnClose);
        torrentCreator->show();

        // currently only handle the first entry
        // this is a stub that can be expanded later to create many torrents at once
        break;
    }
}

void TransferListWidget::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers() & Qt::ShiftModifier)
    {
        // Shift + scroll = horizontal scroll
        event->accept();
        QWheelEvent scrollHEvent {event->position(), event->globalPosition()
            , event->pixelDelta(), event->angleDelta().transposed(), event->buttons()
            , event->modifiers(), event->phase(), event->inverted(), event->source()};
        QTreeView::wheelEvent(&scrollHEvent);
        return;
    }

    QTreeView::wheelEvent(event);  // event delegated to base class
}

bool TransferListWidget::previewTorrentFile(const BitTorrent::Torrent *torrent, const int fileIndex, QWidget *errorParent)
{
    // Flush data
    torrent->flushCache();

    const Path path = torrent->actualStorageLocation() / torrent->actualFilePath(fileIndex);
    if (!path.exists())
    {
        QMessageBox::critical(errorParent, tr("Preview impossible")
            , tr("Sorry, we can't preview this file: \"%1\".").arg(path.toString()));
        return false;
    }

    // Qt::QueuedConnection is required to prevent a bug on wayland compositors where the preview won't open.
    // It occurs when the window focus shifts immediately after TransferListWidget::previewFile has been called.
    QMetaObject::invokeMethod(this, [this, path] { previewFile(path); }, Qt::QueuedConnection);
    return true;
}

void TransferListWidget::openPreviewSelectDialog(const BitTorrent::Torrent *torrent)
{
    int previewableFileIndex = -1;
    bool hasMultiplePreviewableFiles = false;
    for (int i = 0; i < torrent->filesCount(); ++i)
    {
        if (!Utils::Misc::isPreviewable(torrent->filePath(i)))
            continue;

        if (previewableFileIndex >= 0)
        {
            hasMultiplePreviewableFiles = true;
            break;
        }

        previewableFileIndex = i;
    }

    if (previewableFileIndex < 0)
        return;

    if (!hasMultiplePreviewableFiles)
    {
        previewTorrentFile(torrent, previewableFileIndex, this);
        return;
    }

    auto *dialog = new PreviewSelectDialog(this, torrent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &PreviewSelectDialog::fileSelected, this, [this, dialog, torrentID = torrent->id()](const int fileIndex)
    {
        const BitTorrent::Torrent *selectedTorrent = BitTorrent::Session::instance()->getTorrent(torrentID);
        if (!selectedTorrent)
        {
            dialog->reject();
            return;
        }

        if (previewTorrentFile(selectedTorrent, fileIndex, dialog))
            dialog->accept();
    });
    dialog->show();
}

void TransferListWidget::resizeEvent(QResizeEvent *event)
{
    QTreeView::resizeEvent(event);
    applyStatusAndNameColumnConstraints();
    if (m_columnChooser)
        m_columnChooser->move(header()->width() - 28, 0);
    if (m_dropOverlay)
        m_dropOverlay->setGeometry(viewport()->rect());
    updateEmptyState();
}

void TransferListWidget::clearEmptyStateFilter()
{
    m_sortFilterModel->setFilterRegularExpression(QRegularExpression());
    applyStatusFilter(0);  // All
}

void TransferListWidget::updateEmptyState()
{
    const bool sourceEmpty = (m_listModel->rowCount() == 0);
    const bool filteredEmpty = (m_sortFilterModel->rowCount() == 0);
    const bool showEmpty = (sourceEmpty || filteredEmpty);

    if (m_emptyState)
    {
        m_emptyState->setVisible(showEmpty);
        if (showEmpty)
        {
            m_emptyState->setGeometry(viewport()->rect());
            m_emptyState->setFilterMode(!sourceEmpty && filteredEmpty);
        }
    }
    if (m_dropOverlay && m_dropActive)
        m_dropOverlay->raise();
    setHorizontalScrollBarPolicy(showEmpty ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
}
