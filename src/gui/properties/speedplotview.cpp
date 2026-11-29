/*
 * Bittorrent Client using Qt and libtorrent.
 * Copyright (C) 2021 Prince Gupta <guptaprince8832@gmail.com>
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

#include "speedplotview.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include <QByteArray>
#include <QCoreApplication>
#include <QDataStream>
#include <QDateTime>
#include <QFrame>
#include <QFontMetrics>
#include <QApplication>
#include <QLocale>
#include <QToolTip>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>

#include "base/bittorrent/session.h"
#include "base/global.h"
#include "base/settingsstorage.h"
#include "base/unicodestrings.h"
#include "base/utils/misc.h"
#include "gui/themetokens.h"

namespace
{
    // Versioned history format. Any file without this magic/version (the
    // pre-gap layout) is discarded instead of being misread as samples.
    constexpr quint32 historyMagic = 0x54504C32;  // "TPL2"
    constexpr quint32 historyVersion = 2;

    // Nice Y ticks from the 1 / 2 / 2.5 / 5 x 10^n sequence, chosen in
    // the display unit so the labels are round numbers in that unit.
    struct YScale
    {
        qreal step = 1;  // value per interval, in unit
        qreal max = 4;   // four intervals
        Utils::Misc::SizeUnit unit = Utils::Misc::SizeUnit::Byte;
    };

    YScale niceYScale(qreal value)
    {
        using Utils::Misc::SizeUnit;
        value = std::max<qreal>(value, 1.0);
        SizeUnit unit = SizeUnit::Byte;
        qreal divisor = 1;
        if ((value >= 2048) && (value < 2048.0 * 1024))
        {
            unit = SizeUnit::KibiByte;
            divisor = 1024;
        }
        else if ((value >= 2048.0 * 1024) && (value < 2048.0 * 1024 * 1024))
        {
            unit = SizeUnit::MebiByte;
            divisor = 1024.0 * 1024.0;
        }
        else if (value >= 2048.0 * 1024 * 1024)
        {
            unit = SizeUnit::GibiByte;
            divisor = 1024.0 * 1024.0 * 1024.0;
        }

        const qreal wantedStep = value / divisor / 4.0;
        const qreal magnitude = std::pow<qreal>(10.0, std::floor(std::log10(wantedStep)));
        static const qreal multipliers[] = {1.0, 2.0, 2.5, 5.0, 10.0};
        qreal step = magnitude * 10.0;
        for (const qreal multiplier : multipliers)
        {
            if ((multiplier * magnitude) >= wantedStep)
            {
                step = multiplier * magnitude;
                break;
            }
        }
        return {step, step * 4.0, unit};
    }

    QString formatRate(const qreal value, const Utils::Misc::SizeUnit unit)
    {
        if (value <= 0)
            return u"0"_s;
        const int precision = (value < 10) ? 1 : 0;
        QString text = QLocale::system().toString(value, 'f', precision);
        if (text.endsWith(u".0"))
            text.chop(2);
        return text + QChar::Nbsp + unitString(unit, true);
    }
}

SpeedPlotView::Averager::Averager(const milliseconds duration, const milliseconds resolution)
    : m_resolution {resolution}
    , m_maxDuration {duration}
    , m_sink {static_cast<DataCircularBuffer::size_type>(duration / resolution)}
{
    m_lastSampleTime.start();
}

bool SpeedPlotView::Averager::push(const SampleData &sampleData)
{
    // Accumulator overflow will be hit in worst case on longest used averaging span,
    // defined by resolution. Maximum resolution is 144 seconds
    // Using int32 for accumulator we get overflow when transfer speed reaches 2^31/144 ~~ 14.2 MBytes/s.
    // With quint64 this speed limit is 2^64/144 ~~ 114 PBytes/s.
    // This speed is inaccessible to an ordinary user.
    ++m_counter;
    for (int id = UP; id < NB_GRAPHS; ++id)
        m_accumulator[id] += sampleData[id];

    // One pushed sample may never represent more than the averager's
    // resolution. Session refreshes can be slower than 1s; clamping keeps
    // the x mapping and the trimming window consistent with the buffer.
    const milliseconds elapsed {std::min(milliseconds {m_lastSampleTime.elapsed()}, m_resolution)};
    if (elapsed < m_resolution)
        return false; // still accumulating

    // it is time final averaging calculations
    for (int id = UP; id < NB_GRAPHS; ++id)
        m_accumulator[id] /= m_counter;

    m_currentDuration += elapsed;

    // remove extra data from front if we reached max duration
    if (m_currentDuration > m_maxDuration)
    {
        // once we go above the max duration never go below that
        // otherwise it will cause empty space in graphs
        while (!m_sink.empty()
               && ((m_currentDuration - m_sink.front().duration) >= m_maxDuration))
        {
            m_currentDuration -= m_sink.front().duration;
            m_sink.pop_front();
        }
    }

    // now flush out averaged data
    Q_ASSERT(m_sink.size() < m_sink.capacity());
    m_sink.push_back({elapsed, m_accumulator, m_gapPending});
    m_gapPending = false;

    // reset
    m_accumulator = {};
    m_counter = 0;
    m_lastSampleTime.restart();
    return true;
}

void SpeedPlotView::Averager::seedForQA(const SampleData &sampleData, const int count)
{
    for (int i = 0; i < count; ++i)
        m_sink.push_back({m_resolution, sampleData, false});
    m_currentDuration = m_resolution * count;
    m_lastSampleTime.restart();
}

QByteArray SpeedPlotView::Averager::saveState() const
{
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream << historyMagic << historyVersion;
    stream << static_cast<quint32>(m_sink.size());
    for (const Sample &sample : m_sink)
    {
        stream << static_cast<qint64>(sample.duration.count());
        for (int id = UP; id < NB_GRAPHS; ++id)
            stream << sample.data[id];
        stream << sample.gap;
    }
    return data;
}

bool SpeedPlotView::Averager::restoreState(const QByteArray &data, const bool gap)
{
    m_sink.clear();
    m_currentDuration = 0ms;

    QDataStream stream(data);
    quint32 magic = 0;
    quint32 version = 0;
    stream >> magic >> version;
    if ((magic != historyMagic) || (version != historyVersion))
        return false;  // old/broken format: ignore it completely

    quint32 size = 0;
    stream >> size;
    for (quint32 i = 0; (i < size) && !stream.atEnd(); ++i)
    {
        Sample sample {};
        qint64 duration = 0;
        stream >> duration;
        sample.duration = milliseconds(duration);
        for (int id = UP; id < NB_GRAPHS; ++id)
            stream >> sample.data[id];
        stream >> sample.gap;
        // Never trust a restored duration: a corrupt/legacy file must not
        // create a sample that maps to the far left or spans a visible gap.
        if ((sample.duration <= 0ms) || (sample.duration > m_resolution))
            continue;
        m_sink.push_back(sample);
        m_currentDuration += sample.duration;
    }

    // Drop samples that fall outside this window.
    while (!m_sink.empty() && ((m_currentDuration - m_sink.front().duration) >= m_maxDuration))
    {
        m_currentDuration -= m_sink.front().duration;
        m_sink.pop_front();
    }
    m_gapPending = (gap && !m_sink.empty());
    m_lastSampleTime.restart();
    return true;
}

const SpeedPlotView::DataCircularBuffer &SpeedPlotView::Averager::data() const
{
    return m_sink;
}

SpeedPlotView::SpeedPlotView(QWidget *parent)
    : QGraphicsView {parent}
{
    const auto mode = ThemeTokens::currentMode();
    const auto tokenColor = [mode](const ThemeTokens::Token token) { return ThemeTokens::color(token, mode); };
    const auto makePen = [](const QColor &color, Qt::PenStyle style = Qt::SolidLine)
    {
        QPen pen {color};
        pen.setWidthF(2);
        pen.setStyle(style);
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        if (style == Qt::DashLine)
            pen.setDashPattern(QVector<qreal> {2, 4});
        return pen;
    };

    const QColor down = tokenColor(ThemeTokens::Token::StDown);
    const QColor seed = tokenColor(ThemeTokens::Token::StSeed);
    const QColor check = tokenColor(ThemeTokens::Token::StCheck);
    const QColor stalled = tokenColor(ThemeTokens::Token::StStalled);
    const QColor neutral = tokenColor(ThemeTokens::Token::Text2);
    const QColor error = tokenColor(ThemeTokens::Token::StError);

    m_properties[UP] = GraphProperties(tr("Total Upload"), makePen(seed));
    m_properties[DOWN] = GraphProperties(tr("Total Download"), makePen(down));
    m_properties[PAYLOAD_UP] = GraphProperties(tr("Payload Upload"), makePen(check, Qt::DashLine));
    m_properties[PAYLOAD_DOWN] = GraphProperties(tr("Payload Download"), makePen(check, Qt::DashLine));
    m_properties[OVERHEAD_UP] = GraphProperties(tr("Overhead Upload"), makePen(neutral, Qt::DashLine));
    m_properties[OVERHEAD_DOWN] = GraphProperties(tr("Overhead Download"), makePen(neutral, Qt::DashLine));
    m_properties[DHT_UP] = GraphProperties(tr("DHT Upload"), makePen(stalled, Qt::DashLine));
    m_properties[DHT_DOWN] = GraphProperties(tr("DHT Download"), makePen(stalled, Qt::DashLine));
    m_properties[TRACKER_UP] = GraphProperties(tr("Tracker Upload"), makePen(error, Qt::DashLine));
    m_properties[TRACKER_DOWN] = GraphProperties(tr("Tracker Download"), makePen(error, Qt::DashLine));

    setMouseTracking(true);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setBackgroundBrush(QBrush(Qt::transparent));
    setAutoFillBackground(false);
    viewport()->setAutoFillBackground(false);
    viewport()->setAttribute(Qt::WA_NoSystemBackground, true);
    setStyleSheet(u"QGraphicsView, QWidget { background: transparent; border: none; }"_s);
    setViewportUpdateMode(QGraphicsView::FullViewportUpdate);
    m_lerpTimer.setInterval(16);
    connect(&m_lerpTimer, &QTimer::timeout, this, &SpeedPlotView::updateLerp);
    connect(qApp, &QCoreApplication::aboutToQuit, this, &SpeedPlotView::saveHistory);
    // Windows may be closed into the tray (or killed) without aboutToQuit,
    // so keep the history on disk while the app is running too.
    auto *saveTimer = new QTimer(this);
    saveTimer->setInterval(30s);
    connect(saveTimer, &QTimer::timeout, this, &SpeedPlotView::saveHistory);
    saveTimer->start();
    restoreHistory();
    seedQAData();
}

void SpeedPlotView::setGraphEnable(GraphID id, bool enable)
{
    m_properties[id].enable = enable;
    viewport()->update();
}

void SpeedPlotView::pushPoint(const SpeedPlotView::SampleData &point)
{
    for (Averager *averager : {&m_averager5Min, &m_averager30Min
                                , &m_averager6Hour, &m_averager12Hour
                                , &m_averager24Hour})
    {
        if (averager->push(point))
        {
            if (m_currentAverager == averager)
            {
                if (isVisible() && !m_lerpTimer.isActive())
                    m_lerpTimer.start();
                viewport()->update();
            }
        }
    }
}

quint64 SpeedPlotView::newestValue(const GraphID id) const
{
    const DataCircularBuffer &queue = currentData();
    return queue.empty() ? 0 : queue.back().data[id];
}

void SpeedPlotView::setPeriod(const TimePeriod period)
{
    switch (period)
    {
    case SpeedPlotView::MIN1:
        m_currentMaxDuration = 1min;
        m_currentAverager = &m_averager5Min;
        break;
    case SpeedPlotView::MIN5:
        m_currentMaxDuration = 5min;
        m_currentAverager = &m_averager5Min;
        break;
    case SpeedPlotView::MIN30:
        m_currentMaxDuration = 30min;
        m_currentAverager = &m_averager30Min;
        break;
    case SpeedPlotView::HOUR3:
        m_currentMaxDuration = 3h;
        m_currentAverager = &m_averager6Hour;
        break;
    case SpeedPlotView::HOUR6:
        m_currentMaxDuration = 6h;
        m_currentAverager = &m_averager6Hour;
        break;
    case SpeedPlotView::HOUR12:
        m_currentMaxDuration = 12h;
        m_currentAverager = &m_averager12Hour;
        break;
    case SpeedPlotView::HOUR24:
        m_currentMaxDuration = 24h;
        m_currentAverager = &m_averager24Hour;
        break;
    }

    if (isVisible())
    {
        if (m_displayMax <= 0)
            m_displayMax = static_cast<qreal>(maxYValue()) * 1.15;
        if (!m_lerpTimer.isActive())
            m_lerpTimer.start();
    }
    viewport()->update();
}

const SpeedPlotView::DataCircularBuffer &SpeedPlotView::currentData() const
{
    return m_currentAverager->data();
}

quint64 SpeedPlotView::maxYValue() const
{
    const DataCircularBuffer &queue = currentData();

    quint64 maxYValue = 0;
    for (int id = UP; id < NB_GRAPHS; ++id)
    {

        if (!m_properties[static_cast<GraphID>(id)].enable)
            continue;

        milliseconds duration {0};
        for (int i = static_cast<int>(queue.size()) - 1; i >= 0; --i)
        {
            // Use a short moving average so a single raw spike does not
            // blow up the range for the smooth line we actually draw.
            qreal sum = 0;
            int count = 0;
            for (int j = i; j >= std::max(0, i - 4); --j)
            {
                sum += static_cast<qreal>(queue[j].data[id]);
                ++count;
            }
            maxYValue = std::max(maxYValue, static_cast<quint64>(std::max<qreal>(0, sum / count)));
            duration += queue[i].duration;
            if (duration >= m_currentMaxDuration)
                break;
        }
    }

    return maxYValue;
}

#ifdef TORRENTER_QA_HOOKS
void SpeedPlotView::seedQAData()
{
    if (!qEnvironmentVariableIsSet("TORRENTER_QA_SPEED_DATA") || m_qaSeeded)
        return;
    m_qaSeeded = true;
    for (int i = 0; i < 300; ++i)
    {
        SampleData sample {};
        const double phase = static_cast<double>(i) / 300.0;
        sample[DOWN] = static_cast<quint64>(std::max(0.2, 7.0 + 5.0 * std::sin(phase * 12.0) + 2.5 * std::sin(phase * 31.0)) * 1024 * 1024);
        sample[UP] = static_cast<quint64>(std::max(0.1, 2.0 + 1.4 * std::sin(phase * 9.0 + 1.0)) * 1024 * 1024);
        sample[PAYLOAD_DOWN] = sample[DOWN] * 0.9;
        sample[PAYLOAD_UP] = sample[UP] * 0.9;
        m_averager5Min.seedForQA(sample, 1);
    }
    m_currentAverager = &m_averager5Min;
    m_currentMaxDuration = 5min;
}
#else
void SpeedPlotView::seedQAData() {}
#endif

void SpeedPlotView::saveHistory()
{
    SettingsStorage *storage = SettingsStorage::instance();
    storage->storeValue(u"SpeedPlot/LastSave"_s, QDateTime::currentMSecsSinceEpoch());
    storage->storeValue(u"SpeedPlot/History5Min"_s, m_averager5Min.saveState());
    storage->storeValue(u"SpeedPlot/History30Min"_s, m_averager30Min.saveState());
    storage->storeValue(u"SpeedPlot/History6Hour"_s, m_averager6Hour.saveState());
    storage->storeValue(u"SpeedPlot/History12Hour"_s, m_averager12Hour.saveState());
    storage->storeValue(u"SpeedPlot/History24Hour"_s, m_averager24Hour.saveState());
    storage->save();  // do not rely on the debounced timer during shutdown
}

void SpeedPlotView::restoreHistory()
{
    SettingsStorage *storage = SettingsStorage::instance();
    const qint64 lastSave = storage->loadValue(u"SpeedPlot/LastSave"_s, QVariant {}).toLongLong();
    const bool gap = (lastSave <= 0)
        || ((QDateTime::currentMSecsSinceEpoch() - lastSave) > 60'000);
    const auto restore = [storage, gap](const QString &key, Averager &averager)
    {
        if (!averager.restoreState(storage->loadValue(key, QVariant {}).toByteArray(), gap))
            storage->removeValue(key);  // delete old/broken history on sight
    };
    restore(u"SpeedPlot/History5Min"_s, m_averager5Min);
    restore(u"SpeedPlot/History30Min"_s, m_averager30Min);
    restore(u"SpeedPlot/History6Hour"_s, m_averager6Hour);
    restore(u"SpeedPlot/History12Hour"_s, m_averager12Hour);
    restore(u"SpeedPlot/History24Hour"_s, m_averager24Hour);
}

void SpeedPlotView::updateLerp()
{
    const qreal target = static_cast<qreal>(maxYValue()) * 1.15;
    if (m_displayMax < target)
        m_displayMax = target; // expand immediately to avoid clipping
    else
        m_displayMax += (target - m_displayMax) * 0.08;
    if (std::abs(target - m_displayMax) < 1.0)
    {
        m_displayMax = target;
        m_lerpTimer.stop();
    }
    viewport()->update();
}

void SpeedPlotView::paintEvent(QPaintEvent *)
{
    QPainter painter(viewport());
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QColor lineColor = ThemeTokens::color(ThemeTokens::Token::LineStrong, ThemeTokens::currentMode());
    const QColor lineStrong = ThemeTokens::color(ThemeTokens::Token::LineStrong, ThemeTokens::currentMode());
    const QColor text3 = ThemeTokens::color(ThemeTokens::Token::Text3, ThemeTokens::currentMode());

    const QRect viewportRect = viewport()->rect();
    QRectF plot = QRectF(viewportRect).adjusted(12, 10, -70, -28);
    if (plot.width() < 40 || plot.height() < 40)
        return;

    if (m_displayMax <= 0)
        m_displayMax = static_cast<qreal>(maxYValue()) * 1.15;
    const YScale scale = niceYScale(m_displayMax);
    const qreal yMax = std::max<qreal>(1.0,
        static_cast<qreal>(Utils::Misc::sizeInBytes(scale.step, scale.unit)) * 4.0);

    // Horizontal dashed grid lines (2 on, 4 off). Snap to half pixels so
    // the 1px dashes stay crisp rather than blending into the card.
    QPen gridPen {lineColor};
    gridPen.setWidthF(1);
    gridPen.setStyle(Qt::CustomDashLine);
    gridPen.setDashPattern(QVector<qreal> {2, 4});
    painter.setPen(gridPen);
    for (int i = 0; i <= 4; ++i)
    {
        const qreal y = std::round(plot.top() + (i * plot.height() / 4.0)) + 0.5;
        painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
    }

    // Y labels on the right of the plot.
    QFont labelFont = painter.font();
    labelFont.setPixelSize(11);
    labelFont.setFeature(QFont::Tag("tnum"), 1);
    painter.setFont(labelFont);
    painter.setPen(text3);
    for (int i = 0; i <= 4; ++i)
    {
        const QString label = formatRate(scale.step * (4 - i), scale.unit);
        const qreal y = std::round(plot.top() + (i * plot.height() / 4.0)) + 0.5;
        painter.drawText(QRectF(plot.right() + 6, y - 8, 60, 16), Qt::AlignLeft | Qt::AlignVCenter, label);
    }

    // X labels: relative time underneath.
    const auto relativeTime = [](const milliseconds duration)
    {
        const int seconds = static_cast<int>(duration.count() / 1000);
        if (seconds >= 3600)
            return QString {u"-"_s + QString::number(seconds / 3600) + u":"_s
                + QString::number((seconds % 3600) / 60).rightJustified(2, u'0') + u":"_s
                + QString::number(seconds % 60).rightJustified(2, u'0')};
        return QString {u"-"_s + QString::number(seconds / 60) + u":"_s
            + QString::number(seconds % 60).rightJustified(2, u'0')};
    };
    for (int i = 0; i < 5; ++i)
    {
        const qreal x = plot.left() + (i * plot.width() / 4.0);
        const QString label = (i == 4) ? tr("now") : relativeTime(m_currentMaxDuration * (4 - i) / 4);
        painter.drawText(QRectF(x - 24, plot.bottom() + 6, 48, 16), Qt::AlignHCenter | Qt::AlignVCenter, label);
    }

    const DataCircularBuffer &queue = currentData();
    const milliseconds lastDuration {queue.empty() ? 0ms : queue.back().duration};
    const qreal xTickSize = static_cast<qreal>(plot.width()) / std::max<qreal>(1.0, (m_currentMaxDuration - lastDuration).count());

    // Build chronologically ordered raw points for each visible series.
    struct Series
    {
        GraphID id;
        QVector<QPointF> points;
        QVector<milliseconds> durations;
        QVector<int> sourceIndexes;
        QVector<bool> gaps;
        QPainterPath path;
        QPainterPath fill;
    };
    QList<Series> seriesList;
    const qreal bucketWidth = 5.0;  // about one plotted point per 5 px
    for (const int id : {static_cast<int>(DOWN), static_cast<int>(UP), static_cast<int>(PAYLOAD_DOWN),
             static_cast<int>(PAYLOAD_UP), static_cast<int>(OVERHEAD_DOWN), static_cast<int>(OVERHEAD_UP),
             static_cast<int>(DHT_DOWN), static_cast<int>(DHT_UP), static_cast<int>(TRACKER_DOWN), static_cast<int>(TRACKER_UP)})
    {
        const GraphID graphId = static_cast<GraphID>(id);
        if (!m_properties[graphId].enable)
            continue;

        QVector<QPointF> rawPoints;
        QVector<milliseconds> rawDurations;
        QVector<int> rawIndexes;
        QVector<bool> rawGaps;
        milliseconds duration {0};
        for (int i = static_cast<int>(queue.size()) - 1; i >= 0; --i)
        {
            const qreal x = plot.right() - (duration.count() * xTickSize);
            if (x < plot.left())
                break;  // older than the visible period: skip, never clamp
            const qreal y = plot.bottom() - std::min<qreal>(1.0, static_cast<qreal>(queue[i].data[id]) / yMax) * plot.height();
            rawPoints.prepend(QPointF(x, y));
            rawDurations.prepend(duration);
            rawIndexes.prepend(i);
            rawGaps.prepend(queue[i].gap);
            duration += queue[i].duration;
            if (duration >= m_currentMaxDuration)
                break;
        }
        if (rawPoints.size() < 2)
            continue;

        // Time-based smoothing: 2% of the selected period, minimum 3s.
        // Unlike a fixed bucket count this adapts to the averager's
        // resolution (1s at 5m, 144s at 24h).
        const milliseconds smoothWindow = std::max<milliseconds>(std::chrono::duration_cast<milliseconds>(3s), m_currentMaxDuration / 50);
        QVector<milliseconds> sampleDurations(rawPoints.size(), 1s);
        for (int i = 0; i < (rawPoints.size() - 1); ++i)
            sampleDurations[i] = rawDurations.at(i + 1) - rawDurations.at(i);
        if (rawPoints.size() > 1)
            sampleDurations.last() = sampleDurations.at(rawPoints.size() - 2);

        QVector<qreal> smoothedY(rawPoints.size());
        for (int i = 0; i < rawPoints.size(); ++i)
        {
            qreal sum = 0;
            int count = 0;
            milliseconds covered {0};
            for (int j = i; j >= 0; --j)
            {
                sum += rawPoints.at(j).y();
                ++count;
                covered += sampleDurations.at(j);
                if (covered >= smoothWindow)
                    break;
            }
            smoothedY[i] = sum / count;
        }

        Series series;
        series.id = graphId;

        // Downsample to about one point per 5 px before the spline.
        struct Bucket
        {
            qreal x = 0;
            qreal y = 0;
            qint64 duration = 0;
            int count = 0;
            int index = 0;
            bool gap = false;
        };
        QMap<int, Bucket> buckets;
        qreal lastRawX = -std::numeric_limits<qreal>::infinity();
        for (int i = 0; i < rawPoints.size(); ++i)
        {
            const qreal x = rawPoints.at(i).x();
            if (x < lastRawX - 0.5)
                continue;  // out-of-order sample: drop it rather than bending back
            lastRawX = x;
            const int key = static_cast<int>(std::floor((x - plot.left()) / bucketWidth));
            Bucket &bucket = buckets[key];
            bucket.x += rawPoints.at(i).x();
            bucket.y += smoothedY.at(i);
            bucket.duration += rawDurations.at(i).count();
            ++bucket.count;
            bucket.index = rawIndexes.at(i);
            bucket.gap = bucket.gap || rawGaps.at(i);
        }
        for (auto it = buckets.constBegin(); it != buckets.constEnd(); ++it)
        {
            const Bucket &bucket = it.value();
            series.points.append(QPointF(bucket.x / bucket.count, bucket.y / bucket.count));
            series.durations.append(milliseconds(static_cast<int64_t>(bucket.duration / bucket.count)));
            series.sourceIndexes.append(bucket.index);
            series.gaps.append(bucket.gap);
        }
        if (series.points.size() < 2)
            continue;

        // Catmull-Rom spline converted to cubic Beziers. Control points
        // stay between the two neighbouring samples on Y, so the curve
        // cannot dip below zero or overshoot past them.
        const auto clampControl = [&plot](const QPointF &p1, const QPointF &p2, QPointF p)
        {
            const qreal lo = qMin(p1.y(), p2.y());
            const qreal hi = qMax(p1.y(), p2.y());
            p.setX(qBound(plot.left(), p.x(), plot.right()));
            p.setY(qBound(lo, p.y(), hi));
            return p;
        };
        bool started = false;
        qreal subpathStartX = 0;
        const auto closeSubpath = [&](const QPointF &last)
        {
            series.fill.lineTo(last.x(), plot.bottom());
            series.fill.lineTo(subpathStartX, plot.bottom());
            series.fill.closeSubpath();
        };
        for (int i = 0; i < series.points.size(); ++i)
        {
            const QPointF &p1 = series.points.at(i);
            if (!started || series.gaps.at(i))
            {
                if (started)
                    closeSubpath(series.points.at(i - 1));
                QPointF start = p1;
                if (started)
                {
                    // Make a restart gap readable: leave a short blank span
                    // instead of a 2px seam between adjacent samples.
                    const qreal pad = qMin<qreal>(8, plot.width() * 0.012);
                    const qreal nextX = ((i + 1) < series.points.size())
                        ? series.points.at(i + 1).x() : p1.x();
                    start.rx() = qMin(p1.x() + pad, qMax(p1.x(), nextX - 2));
                }
                series.path.moveTo(start);
                series.fill.moveTo(start);
                subpathStartX = start.x();
                started = true;
            }
            // The last point was reached by the previous segment. Reading
            // at(i + 1) here used to be out of bounds and drew a diagonal to
            // garbage coordinates (usually the plot's top-left corner).
            if ((i + 1) >= series.points.size())
                break;
            if (series.gaps.at(i + 1))
                continue;  // next point starts a new subpath: no connecting line

            const QPointF &p0 = series.points.at(std::max(0, i - 1));
            const QPointF &p2 = series.points.at(i + 1);
            const QPointF &p3 = series.points.at(std::min(static_cast<int>(series.points.size()) - 1, i + 2));
            const QPointF c1 = clampControl(p1, p2, p1 + (p2 - p0) / 6.0);
            const QPointF c2 = clampControl(p1, p2, p2 - (p3 - p1) / 6.0);
            series.path.cubicTo(c1, c2, p2);
            series.fill.cubicTo(c1, c2, p2);
        }
        if (started)
            closeSubpath(series.points.last());
        seriesList.append(series);
    }

    painter.save();
    painter.setClipRect(plot);
    const Series *fillSeries = nullptr;
    for (const Series &series : seriesList)
    {
        if (series.id == DOWN)
        {
            fillSeries = &series;
            break;
        }
    }
    if (fillSeries != nullptr)
    {
        // Gradient fill under Download only, with an 8% left fade-in.
        const int strips = 16;
        const qreal fadeWidth = plot.width() * 0.08;
        const QColor downColor = m_properties[DOWN].pen.color();
        const auto drawFadedFill = [&painter, &plot, &downColor, fillSeries](const QRectF &band, const qreal alpha)
        {
            painter.setClipRect(band);
            QColor start = downColor;
            start.setAlphaF(alpha);
            QColor end = downColor;
            end.setAlphaF(0);
            QLinearGradient gradient(QPointF(0, plot.top()), QPointF(0, plot.bottom()));
            gradient.setColorAt(0, start);
            gradient.setColorAt(1, end);
            painter.fillPath(fillSeries->fill, gradient);
        };
        for (int strip = 0; strip < strips; ++strip)
        {
            const qreal x0 = plot.left() + (fadeWidth * strip / strips);
            const qreal x1 = plot.left() + (fadeWidth * (strip + 1) / strips);
            drawFadedFill(QRectF(x0, plot.top(), x1 - x0, plot.height()), 0.16 * (strip + 1) / strips);
        }
        drawFadedFill(QRectF(plot.left() + fadeWidth, plot.top(),
            plot.right() - plot.left() - fadeWidth, plot.height()), 0.16);
        painter.setClipRect(plot);
    }

    for (const Series &series : seriesList)
    {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(m_properties[series.id].pen);
        painter.drawPath(series.path);
        if (!series.points.isEmpty())
        {
            const QPointF newest = series.points.last();
            QColor halo = m_properties[series.id].pen.color();
            halo.setAlphaF(0.15);
            painter.setPen(Qt::NoPen);
            painter.setBrush(halo);
            painter.drawEllipse(newest, 4.5, 4.5);
            painter.setBrush(m_properties[series.id].pen.color());
            painter.drawEllipse(newest, 1.75, 1.75);
        }
    }

    // Hover crosshair, ring markers and tooltip.
    bool qaHover = false;
#ifdef TORRENTER_QA_HOOKS
    qaHover = qEnvironmentVariableIsSet("TORRENTER_QA_SPEED_HOVER");
    if (qaHover)
        m_hoverPos = QPointF(plot.left() + plot.width() * 0.55, plot.top() + plot.height() * 0.5);
#endif
    if ((m_hovering || qaHover) && plot.contains(m_hoverPos) && !seriesList.isEmpty())
    {
        painter.setPen(QPen {lineStrong, 1});
        painter.drawLine(QPointF(m_hoverPos.x(), plot.top()), QPointF(m_hoverPos.x(), plot.bottom()));
        const Series &hoverSeries = seriesList.first();
        int index = 0;
        qreal bestDistance = std::abs(hoverSeries.points.at(0).x() - m_hoverPos.x());
        for (int i = 1; i < hoverSeries.points.size(); ++i)
        {
            const qreal distance = std::abs(hoverSeries.points.at(i).x() - m_hoverPos.x());
            if (distance < bestDistance)
            {
                bestDistance = distance;
                index = i;
            }
        }
        // Draw the tooltip into the plot itself so it is part of the
        // captured widget (a QToolTip would be a separate top-level window).
        QStringList tipLines {relativeTime(hoverSeries.durations.at(index))};
        QList<QColor> tipColors {ThemeTokens::color(ThemeTokens::Token::TooltipText, ThemeTokens::currentMode())};
        for (const Series &series : seriesList)
        {
            if (index >= series.points.size())
                continue;
            const QPointF marker = series.points.at(index);
            painter.setPen(QPen {m_properties[series.id].pen.color(), 2});
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(marker, 2, 2);  // 4px ring marker
            const int sourceIndex = series.sourceIndexes.at(index);
            const QVariant value = (sourceIndex >= 0 && sourceIndex < static_cast<int>(queue.size()))
                ? QVariant {queue[sourceIndex].data[series.id]} : QVariant {};
            tipLines += m_properties[series.id].name + u": "_s
                + Utils::Misc::friendlyUnit(value.toLongLong(), true);
            tipColors += m_properties[series.id].pen.color();
        }

        QFont tipFont = painter.font();
        tipFont.setPixelSize(11);
        const QFontMetrics tipMetrics {tipFont};
        int tipWidth = 0;
        for (const QString &line : tipLines)
            tipWidth = qMax(tipWidth, tipMetrics.horizontalAdvance(line));
        tipWidth += 42;  // 10px padding + 8px dot + 6px gap + 10px padding + slack
        const int tipHeight = 14 + tipLines.size() * 17;
        QRectF tip(m_hoverPos.x() + 14, m_hoverPos.y() - tipHeight - 10, tipWidth, tipHeight);
        if (tip.right() > viewportRect.right() - 4)
            tip.moveRight(m_hoverPos.x() - 14);
        if (tip.top() < 4)
            tip.moveTop(m_hoverPos.y() + 14);
        if (tip.bottom() > viewportRect.bottom() - 4)
            tip.moveBottom(viewportRect.bottom() - 4);

        painter.setRenderHint(QPainter::Antialiasing, true);
        QPainterPath tipShape;
        tipShape.addRoundedRect(tip, 8, 8);
        painter.setPen(QPen(lineStrong, 1));
        painter.setBrush(ThemeTokens::color(ThemeTokens::Token::TooltipBg, ThemeTokens::currentMode()));
        painter.drawPath(tipShape);

        painter.setFont(tipFont);
        painter.setPen(tipColors.at(0));
        painter.drawText(QRectF(tip.left() + 10, tip.top() + 6, tip.width() - 20, 17),
            Qt::AlignLeft | Qt::AlignVCenter, tipLines.at(0));
        for (int i = 1; i < tipLines.size(); ++i)
        {
            const qreal rowY = tip.top() + 6 + i * 17;
            painter.setPen(Qt::NoPen);
            painter.setBrush(tipColors.at(i));
            painter.drawEllipse(QPointF(tip.left() + 14, rowY + 8), 3.5, 3.5);
            painter.setPen(tipColors.at(i));
            painter.drawText(QRectF(tip.left() + 24, rowY, tip.width() - 34, 17),
                Qt::AlignLeft | Qt::AlignVCenter, tipLines.at(i));
        }
    }
    else
    {
        QToolTip::hideText();
    }
    painter.restore();
}

void SpeedPlotView::mouseMoveEvent(QMouseEvent *event)
{
    m_hovering = true;
    m_hoverPos = event->position();
    viewport()->update();
    QGraphicsView::mouseMoveEvent(event);
}

void SpeedPlotView::leaveEvent(QEvent *event)
{
    m_hovering = false;
    QToolTip::hideText();
    viewport()->update();
    QGraphicsView::leaveEvent(event);
}

void SpeedPlotView::showEvent(QShowEvent *event)
{
    QGraphicsView::showEvent(event);
#ifdef TORRENTER_QA_HOOKS
    if (qEnvironmentVariableIsSet("TORRENTER_QA_SPEED_HOVER"))
    {
        m_hovering = true;
        m_hoverPos = QPointF(viewport()->width() * 0.55, viewport()->height() * 0.5);
    }
#endif
    if (m_displayMax <= 0)
        m_displayMax = static_cast<qreal>(maxYValue()) * 1.15;
    viewport()->update();
}

void SpeedPlotView::hideEvent(QHideEvent *event)
{
    m_lerpTimer.stop();
    QToolTip::hideText();
    m_hovering = false;
    QGraphicsView::hideEvent(event);
}

SpeedPlotView::GraphProperties::GraphProperties()
    : enable(false)
{
}

SpeedPlotView::GraphProperties::GraphProperties(const QString &name, const QPen &pen, bool enable)
    : name(name)
    , pen(pen)
    , enable(enable)
{
}
