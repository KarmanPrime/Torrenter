/*
 * Bittorrent Client using Qt and libtorrent.
 * Copyright (C) 2015 Anton Lashkov <lenton_91@mail.ru>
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

#include "speedwidget.h"

#include <QDateTime>
#include <QFont>
#include <QFrame>
#include <QResizeEvent>
#include <QSizePolicy>
#include <QToolButton>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QVBoxLayout>

#include "base/bittorrent/session.h"
#include "base/bittorrent/sessionstatus.h"
#include "base/bittorrent/cachestatus.h"
#include "base/preferences.h"
#include "base/utils/misc.h"
#include "base/utils/string.h"
#include "gui/themetokens.h"
#include "gui/torrentericons.h"
#include "gui/widgets/segmentedcontrol.h"
#include "propertieswidget.h"
#include "speedplotview.h"


ComboBoxMenuButton::ComboBoxMenuButton(QWidget *parent, QMenu *menu)
    : QComboBox(parent)
    , m_menu(menu)
{
}

void ComboBoxMenuButton::showPopup()
{
    const QPoint p = mapToGlobal(QPoint(0, height()));
    m_menu->popup(p);

    QComboBox::hidePopup();
}

SpeedWidget::SpeedWidget(PropertiesWidget *parent)
    : QWidget(parent)
{
    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(0);

    auto *outer = new QHBoxLayout();
    outer->setContentsMargins(16, 16, 16, 16);
    outer->setSpacing(16);

    m_card = new QFrame(this);
    m_card->setObjectName(u"speedCard"_s);
    m_card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto *cardLayout = new QVBoxLayout(m_card);
    cardLayout->setContentsMargins(16, 16, 16, 16);
    cardLayout->setSpacing(10);

    m_hlayout = new QHBoxLayout();
    m_hlayout->setContentsMargins(0, 0, 0, 0);
    m_hlayout->setSpacing(12);

    // Header readouts: caption + colored dot above a large tabular value.
    const auto makeReadout = [this](const QString &caption, ThemeTokens::Token dotToken,
        QLabel *&valueLabel, QLabel *&unitLabel, QHBoxLayout *&row)
    {
        QWidget *readout = new QWidget(this);
        readout->setObjectName(u"speedReadout"_s);
        readout->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
        auto *layout = new QVBoxLayout(readout);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(1);
        row = new QHBoxLayout();
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(5);
        auto *dot = new QLabel(readout);
        dot->setText(u"●"_s);
        dot->setObjectName(u"speedDot"_s);
        dot->setStyleSheet(u"color: %1; font-size: 8px;"_s.arg(
            ThemeTokens::color(dotToken, ThemeTokens::currentMode()).name()));
        auto *captionLabel = new QLabel(caption, readout);
        captionLabel->setObjectName(u"speedCaption"_s);
        row->addWidget(dot);
        row->addWidget(captionLabel);
        row->addStretch();
        layout->addLayout(row);
        auto *valueRow = new QHBoxLayout();
        valueRow->setContentsMargins(0, 0, 0, 0);
        valueRow->setSpacing(3);
        valueRow->setAlignment(Qt::AlignBottom);
        valueLabel = new QLabel(u"0"_s, readout);
        valueLabel->setObjectName(u"speedValue"_s);
        QFont valueFont = valueLabel->font();
        valueFont.setPixelSize(22);
        valueFont.setWeight(QFont::DemiBold);
        valueFont.setFeature(QFont::Tag("tnum"), 1);
        valueLabel->setFont(valueFont);
        unitLabel = new QLabel(readout);
        unitLabel->setObjectName(u"speedUnit"_s);
        QFont unitFont = unitLabel->font();
        unitFont.setPixelSize(13);
        unitFont.setWeight(QFont::Medium);
        unitFont.setFeature(QFont::Tag("tnum"), 1);
        unitLabel->setFont(unitFont);
        valueLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        unitLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        valueRow->addWidget(valueLabel, 0, Qt::AlignBaseline);
        valueRow->addWidget(unitLabel, 0, Qt::AlignBaseline);
        valueRow->addStretch(1);
        layout->addLayout(valueRow);
        return readout;
    };

    QHBoxLayout *downloadRow = nullptr;
    QHBoxLayout *uploadRow = nullptr;
    m_hlayout->addWidget(makeReadout(tr("Download"), ThemeTokens::Token::StDown, m_downloadValue, m_downloadUnit, downloadRow));
    m_hlayout->addWidget(makeReadout(tr("Upload"), ThemeTokens::Token::StSeed, m_uploadValue, m_uploadUnit, uploadRow));
    m_hlayout->addSpacing(12);

    m_periodLabel = new QLabel(u"<b>" + tr("Period:") + u"</b>");
    m_periodLabel->setObjectName(u"speedPeriodLabel"_s);
    m_periodLabel->hide();

    m_periodCombobox = new QComboBox();
    for (const QString &text : {tr("1m"), tr("5m"), tr("30m"), tr("3h"), tr("6h"), tr("12h"), tr("24h")})
        m_periodCombobox->addItem(text);
    m_periodCombobox->hide();

    m_periodSegments = new SegmentedControl();
    m_periodSegments->setObjectName(u"speedPeriodSegments"_s);
    for (int i = 0; i < m_periodCombobox->count(); ++i)
        m_periodSegments->addSegment(m_periodCombobox->itemText(i), i);
    connect(m_periodSegments, &SegmentedControl::currentIndexChanged, this, &SpeedWidget::onPeriodChange);
    connect(m_periodCombobox, &QComboBox::currentIndexChanged, this, [this](int index)
    {
        if (m_periodSegments->currentIndex() != index)
            m_periodSegments->setCurrentIndex(index);
    });

    m_graphsMenu = new QMenu(this);
    m_graphsMenu->addAction(tr("Total Upload"));
    m_graphsMenu->addAction(tr("Total Download"));
    m_graphsMenu->addAction(tr("Payload Upload"));
    m_graphsMenu->addAction(tr("Payload Download"));
    m_graphsMenu->addAction(tr("Overhead Upload"));
    m_graphsMenu->addAction(tr("Overhead Download"));
    m_graphsMenu->addAction(tr("DHT Upload"));
    m_graphsMenu->addAction(tr("DHT Download"));
    m_graphsMenu->addAction(tr("Tracker Upload"));
    m_graphsMenu->addAction(tr("Tracker Download"));

    m_graphsMenuActions = m_graphsMenu->actions();

    for (int id = SpeedPlotView::UP; id < SpeedPlotView::NB_GRAPHS; ++id)
    {
        QAction *action = m_graphsMenuActions.at(id);
        action->setCheckable(true);
        action->setChecked(true);
        connect(action, &QAction::changed, this, [this, id]() { onGraphChange(id); });
    }

    m_graphsButton = new ComboBoxMenuButton(this, m_graphsMenu);
    m_graphsButton->addItem(tr("Graphs"));
    m_graphsButton->setObjectName(u"graphsMenuButton"_s);
    m_graphsButton->setFixedHeight(28);
    m_graphsButton->setProperty("variant", u"ghost"_s);
    m_graphsButton->setItemIcon(0, TorrenterIcons::icon(u"chart-line"_s,
        ThemeTokens::color(ThemeTokens::Token::Text2, ThemeTokens::currentMode())));

    m_hlayout->addWidget(m_periodLabel);
    m_hlayout->addWidget(m_periodCombobox);
    m_hlayout->addWidget(m_periodSegments);
    m_hlayout->addStretch();
    m_hlayout->addWidget(m_graphsButton);

    m_plot = new SpeedPlotView(m_card);
    connect(BitTorrent::Session::instance(), &BitTorrent::Session::statsUpdated, this, &SpeedWidget::update);
    connect(BitTorrent::Session::instance(), &BitTorrent::Session::statsUpdated, this, &SpeedWidget::updateStats);

    cardLayout->addLayout(m_hlayout);
    cardLayout->addWidget(m_plot, 1);
    outer->addWidget(m_card, 1);

    const auto setTabular = [](QLabel *label)
    {
        QFont font = label->font();
        font.setFeature(QFont::Tag("tnum"), 1);
        label->setFont(font);
    };
    using StatRow = QPair<QString, QString>;
    const auto makeStatsCard = [this, &setTabular](const QString &title, const QString &glyph,
        const QList<StatRow> &rows)
    {
        auto *card = new QFrame(m_statsColumn);
        card->setObjectName(u"statsCard"_s);
        card->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        auto *v = new QVBoxLayout(card);
        v->setContentsMargins(14, 14, 14, 14);
        v->setSpacing(0);
        auto *head = new QHBoxLayout();
        head->setSpacing(8);
        head->setAlignment(Qt::AlignVCenter);
        auto *icon = new QLabel(glyph, card);
        icon->setObjectName(u"statsCardIcon"_s);
        auto *name = new QLabel(title, card);
        name->setObjectName(u"statsCardTitle"_s);
        head->addWidget(icon);
        head->addWidget(name);
        head->addStretch();
        v->addLayout(head);
        v->addSpacing(8);
        for (int i = 0; i < rows.size(); ++i)
        {
            auto *row = new QHBoxLayout();
            row->setContentsMargins(0, 0, 0, 0);
            row->setSpacing(8);
            auto *label = new QLabel(rows.at(i).first, card);
            label->setObjectName(u"statLabel"_s);
            label->setMinimumHeight(30);
            auto *value = new QLabel(u"—"_s, card);
            value->setObjectName(u"statsValue"_s);
            value->setMinimumHeight(30);
            value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            setTabular(value);
            m_statsValues.insert(rows.at(i).second, value);
            row->addWidget(label);
            row->addStretch();
            row->addWidget(value);
            v->addLayout(row);
            if (i < (rows.size() - 1))
            {
                auto *line = new QFrame(card);
                line->setObjectName(u"statsHairline"_s);
                line->setFrameShape(QFrame::NoFrame);
                line->setFixedHeight(1);
                v->addWidget(line);
            }
        }
        return card;
    };

    m_statsColumn = new QFrame(this);
    m_statsColumn->setObjectName(u"speedStatsColumn"_s);
    m_statsColumn->setFixedWidth(300);
    // Hidden until the panel is wide enough; a visible 300px column would inflate minimumSizeHint and crush the sidebar.
    m_statsColumn->hide();
    auto *statsLayout = new QVBoxLayout(m_statsColumn);
    statsLayout->setContentsMargins(0, 0, 0, 0);
    statsLayout->setSpacing(12);
    statsLayout->addWidget(makeStatsCard(tr("All time"), u"∞"_s, {
        {tr("Downloaded"), u"downloaded"_s},
        {tr("Uploaded"), u"uploaded"_s},
        {tr("Share ratio"), u"ratio"_s},
        {tr("Connected peers"), u"peers"_s}
    }));
    statsLayout->addWidget(makeStatsCard(tr("Disk & cache"), u"▤"_s, {
        {tr("Session waste"), u"waste"_s},
        {tr("Total buffer size"), u"buffer"_s},
        {tr("Queued I/O jobs"), u"jobs"_s},
        {tr("Avg. time in queue"), u"jobTime"_s},
        {tr("Total queued size"), u"queued"_s}
    }));
    statsLayout->addStretch(1);
    outer->addWidget(m_statsColumn);

    m_layout->addLayout(outer);

    loadSettings();
    updateStats();

    m_plot->show();
}

SpeedWidget::~SpeedWidget()
{
    qDebug("SpeedWidget::~SpeedWidget() ENTER");
    saveSettings();
    qDebug("SpeedWidget::~SpeedWidget() EXIT");
}

void SpeedWidget::update()
{
    const BitTorrent::SessionStatus &btStatus = BitTorrent::Session::instance()->status();

    SpeedPlotView::SampleData sampleData;
    sampleData[SpeedPlotView::UP] = btStatus.uploadRate;
    sampleData[SpeedPlotView::DOWN] = btStatus.downloadRate;
    sampleData[SpeedPlotView::PAYLOAD_UP] = btStatus.payloadUploadRate;
    sampleData[SpeedPlotView::PAYLOAD_DOWN] = btStatus.payloadDownloadRate;
    sampleData[SpeedPlotView::OVERHEAD_UP] = btStatus.ipOverheadUploadRate;
    sampleData[SpeedPlotView::OVERHEAD_DOWN] = btStatus.ipOverheadDownloadRate;
    sampleData[SpeedPlotView::DHT_UP] = btStatus.dhtUploadRate;
    sampleData[SpeedPlotView::DHT_DOWN] = btStatus.dhtDownloadRate;
    sampleData[SpeedPlotView::TRACKER_UP] = btStatus.trackerUploadRate;
    sampleData[SpeedPlotView::TRACKER_DOWN] = btStatus.trackerDownloadRate;

    m_plot->pushPoint(sampleData);

    // Readouts must track the same averaged sample the plot draws. Lerping
    // raw instantaneous rates held stale bursts after a zero window, so the
    // number disagreed with the newest graph point by orders of magnitude.
    const qreal targetDown = static_cast<qreal>(m_plot->newestValue(SpeedPlotView::DOWN));
    const qreal targetUp = static_cast<qreal>(m_plot->newestValue(SpeedPlotView::UP));
    if (!m_lerpedOnce)
    {
        m_downloadDisplay = targetDown;
        m_uploadDisplay = targetUp;
        m_lerpedOnce = true;
    }
    else
    {
        m_downloadDisplay += (targetDown - m_downloadDisplay) * 0.25;
        m_uploadDisplay += (targetUp - m_uploadDisplay) * 0.25;
    }
    const auto setReadout = [](QLabel *valueLabel, QLabel *unitLabel, const qreal bytesPerSecond)
    {
        const QString formatted = Utils::Misc::friendlyUnit(static_cast<qint64>(bytesPerSecond), true);
        // friendlyUnit() uses a non-breaking space before the unit.
        const int space = formatted.indexOf(u' ');
        const int nbsp = formatted.indexOf(u'\u00A0');
        const int separator = (nbsp > 0) ? nbsp : space;
        valueLabel->setText((separator > 0) ? formatted.left(separator) : formatted);
        unitLabel->setText((separator > 0) ? formatted.mid(separator + 1) : QString {});
    };
    setReadout(m_downloadValue, m_downloadUnit, m_downloadDisplay);
    setReadout(m_uploadValue, m_uploadUnit, m_uploadDisplay);


}

void SpeedWidget::updateStats()
{
    const BitTorrent::SessionStatus &ss = BitTorrent::Session::instance()->status();
    const BitTorrent::CacheStatus &cs = BitTorrent::Session::instance()->cacheStatus();
    const auto set = [this](const QString &key, const QString &value)
    {
        if (QLabel *label = m_statsValues.value(key))
            label->setText(value);
    };

    const qint64 allTimeDownload = ss.allTimeDownload;
    const qint64 allTimeUpload = ss.allTimeUpload;
    set(u"downloaded"_s, Utils::Misc::friendlyUnit(allTimeDownload));
    set(u"uploaded"_s, Utils::Misc::friendlyUnit(allTimeUpload));
    set(u"ratio"_s, ((allTimeDownload > 0) && (allTimeUpload > 0))
        ? Utils::String::fromDouble(static_cast<qreal>(allTimeUpload) / allTimeDownload, 2)
        : u"-"_s);
    set(u"peers"_s, QString::number(ss.peersCount));
    set(u"waste"_s, Utils::Misc::friendlyUnit(ss.totalWasted));
    set(u"buffer"_s, Utils::Misc::friendlyUnit(cs.totalUsedBuffers * 16 * 1024));
    set(u"jobs"_s, QString::number(cs.jobQueueLength));
    set(u"jobTime"_s, tr("%1 μs").arg(cs.averageJobTime));
    set(u"queued"_s, Utils::Misc::friendlyUnit(cs.queuedBytes));
}

void SpeedWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (m_statsColumn != nullptr)
        m_statsColumn->setVisible(width() >= 900);
}

void SpeedWidget::onPeriodChange(int period)
{
    m_plot->setPeriod(static_cast<SpeedPlotView::TimePeriod>(period));
}

void SpeedWidget::onGraphChange(int id)
{
    QAction *action = m_graphsMenuActions.at(id);
    m_plot->setGraphEnable(static_cast<SpeedPlotView::GraphID>(id), action->isChecked());
}

void SpeedWidget::loadSettings()
{
    Preferences *preferences = Preferences::instance();

    const int periodIndex = preferences->getSpeedWidgetPeriod();
    m_periodCombobox->setCurrentIndex(periodIndex);
    m_periodSegments->setCurrentIndex(periodIndex);
    onPeriodChange(periodIndex);

    for (int id = SpeedPlotView::UP; id < SpeedPlotView::NB_GRAPHS; ++id)
    {
        QAction *action = m_graphsMenuActions.at(id);
        const bool enable = preferences->getSpeedWidgetGraphEnable(id);

        action->setChecked(enable);
        m_plot->setGraphEnable(static_cast<SpeedPlotView::GraphID>(id), enable);
    }
}

void SpeedWidget::saveSettings() const
{
    Preferences *preferences = Preferences::instance();

    preferences->setSpeedWidgetPeriod(m_periodCombobox->currentIndex());

    for (int id = SpeedPlotView::UP; id < SpeedPlotView::NB_GRAPHS; ++id)
    {
        QAction *action = m_graphsMenuActions.at(id);
        preferences->setSpeedWidgetGraphEnable(id, action->isChecked());
    }
}
