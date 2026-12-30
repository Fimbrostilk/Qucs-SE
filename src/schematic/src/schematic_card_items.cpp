#include "schematic_items.h"

#include "schematic_items_internal.h"
#include "qucsse/plotting/plot_renderer.h"
#include "qucsse/plotting/plot_serializer.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QRegularExpression>
#include <QSet>
#include <QStyleOptionGraphicsItem>

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>

#ifdef QUCSSE_HAVE_QT_SVG
#include <QSvgRenderer>
#endif

namespace qucsse::schematic {

namespace {

using detail::activeAppearance;
using detail::activePalette;
using detail::cardBadgeFont;
using detail::cardBodyFont;
using detail::cardTitleFont;
using detail::drawHeaderBadge;
using detail::equationsBadgeColor;
using detail::errorStatusColor;
using detail::lcapyBadgeColor;
using detail::resolvedCardTheme;
using detail::snapToStep;
using detail::texBadgeColor;

const QRegularExpression &lineSplitRegex() {
    static const QRegularExpression re(QStringLiteral("\\r?\\n"));
    return re;
}

QByteArray tintSvgForColor(const QString &svgText, const QColor &targetFg) {
    if (svgText.trimmed().isEmpty() || !targetFg.isValid()) {
        return svgText.toUtf8();
    }
    const QString targetHex = targetFg.name(QColor::HexRgb).toLower();
    QString out = svgText;

    out.replace(QStringLiteral("currentColor"), targetHex, Qt::CaseInsensitive);

    static const QRegularExpression markerRe(
        QStringLiteral("<!--\\s*qucsse-fg:(#[0-9a-fA-F]{6})\\s*-->"));
    const auto mm = markerRe.match(out);
    if (mm.hasMatch()) {
        const QString origHex = mm.captured(1);
        if (origHex.compare(targetHex, Qt::CaseInsensitive) != 0) {
            out.replace(origHex, targetHex, Qt::CaseInsensitive);
            if (origHex.size() == 7 &&
                origHex[1].toLower() == origHex[2].toLower() &&
                origHex[3].toLower() == origHex[4].toLower() &&
                origHex[5].toLower() == origHex[6].toLower()) {
                const QString shortHex =
                    QStringLiteral("#%1%2%3").arg(origHex[1], origHex[3], origHex[5]);
                const QRegularExpression shortBoundRe(
                    QStringLiteral("%1(?![0-9a-fA-F])").arg(QRegularExpression::escape(shortHex)),
                    QRegularExpression::CaseInsensitiveOption);
                out.replace(shortBoundRe, targetHex);
            }
        }
    } else {
        static const QRegularExpression attrHexRe(
            QStringLiteral("(?:fill|stroke)\\s*=\\s*['\"](#[0-9a-fA-F]{3,6})['\"]"),
            QRegularExpression::CaseInsensitiveOption);
        QSet<QString> uniqueColors;
        auto it = attrHexRe.globalMatch(out);
        while (it.hasNext()) {
            uniqueColors.insert(it.next().captured(1).toLower());
        }
        if (uniqueColors.size() == 1) {
            const QString onlyColor = *uniqueColors.constBegin();
            if (onlyColor != targetHex) {
                const QRegularExpression onlyRe(
                    QStringLiteral("%1(?![0-9a-fA-F])").arg(QRegularExpression::escape(onlyColor)),
                    QRegularExpression::CaseInsensitiveOption);
                out.replace(onlyRe, targetHex);
            }
        }
    }

    static const QRegularExpression svgTagRe(QStringLiteral("<svg\\b[^>]*>"));
    const auto sm = svgTagRe.match(out);
    if (sm.hasMatch() && !sm.captured(0).contains(QStringLiteral("fill="), Qt::CaseInsensitive)) {
        QString tag = sm.captured(0);
        tag.insert(4, QStringLiteral(" fill='%1'").arg(targetHex));
        out.replace(sm.capturedStart(0), sm.capturedLength(0), tag);
    }
    return out.toUtf8();
}

QList<HighlightedCodeLine> fallbackHighlightLines(const QString &code, const CodeCardTheme &t) {
    QList<HighlightedCodeLine> out;
    const QStringList lines = code.split(lineSplitRegex());
    for (const QString &l : lines) {
        HighlightedCodeLine hl;
        hl.text = l;
        hl.spans.push_back({0, static_cast<int>(l.size()), t.foreground, false, false});
        out.push_back(std::move(hl));
    }
    return out;
}

} // namespace

// =============================================================================
// EmbeddedPlotGraphicsItem
// =============================================================================

EmbeddedPlotGraphicsItem::EmbeddedPlotGraphicsItem(core::EmbeddedPlotInstance instance,
                                                   const simulation::SimulationDataset *dataset,
                                                   const plotting::CalculationContext *context,
                                                   int gridStep)
    : m_instance(std::move(instance)), m_gridStep(gridStep) {
    if (auto parsed = plotting::PlotSerializer::fromJson(m_instance.figureJson)) {
        m_figureConfig = std::move(*parsed);
    }
    refreshDataset(dataset, context);

    setPos(m_instance.position);
    m_dragStartPos = pos();
    setFlag(QGraphicsItem::ItemIsSelectable, true);
    setFlag(QGraphicsItem::ItemIsMovable, true);
    setFlag(QGraphicsItem::ItemSendsGeometryChanges, true);
    setZValue(0.5);
}

void EmbeddedPlotGraphicsItem::refreshDataset(const simulation::SimulationDataset *dataset,
                                              const plotting::CalculationContext *context) {
    const simulation::SimulationPlot *srcPlot = nullptr;
    if (dataset) {
        for (const auto &p : dataset->plots) {
            if (p.plotName.compare(m_figureConfig.sourcePlotName, Qt::CaseInsensitive) == 0) {
                srcPlot = &p;
                break;
            }
        }
        if (!srcPlot && !dataset->plots.isEmpty()) {
            srcPlot = &dataset->plots.first();
        }
    }
    m_evaluated = plotting::EvaluatedFigure::evaluate(
        m_figureConfig, srcPlot, dataset, context ? &context->variablesByLowerName : nullptr);
    update();
}

QRectF EmbeddedPlotGraphicsItem::resizeHandleRect() const {
    constexpr qreal kGrip = 14.0;
    return QRectF(m_instance.size.width() - kGrip, m_instance.size.height() - kGrip, kGrip, kGrip);
}

void EmbeddedPlotGraphicsItem::setDisplaySize(const QSizeF &newSize) {
    const QSizeF clamped(std::max<qreal>(180.0, newSize.width()),
                         std::max<qreal>(120.0, newSize.height()));
    if (clamped == m_instance.size) {
        return;
    }
    prepareGeometryChange();
    m_instance.size = clamped;
    update();
}

int EmbeddedPlotGraphicsItem::hitTestMarkerAnchor(const QPointF &localPos) const {
    for (int i = static_cast<int>(m_lastLayout.markerHits.size()) - 1; i >= 0; --i) {
        const auto &h = m_lastLayout.markerHits.at(i);
        const QPointF d = localPos - h.anchorPos;
        if (d.x() * d.x() + d.y() * d.y() <= 10.0 * 10.0) {
            return h.markerIndex;
        }
    }
    return -1;
}

int EmbeddedPlotGraphicsItem::hitTestMarkerBox(const QPointF &localPos) const {
    for (int i = static_cast<int>(m_lastLayout.markerHits.size()) - 1; i >= 0; --i) {
        const auto &h = m_lastLayout.markerHits.at(i);
        if (h.boxRect.adjusted(-2.0, -2.0, 2.0, 2.0).contains(localPos)) {
            return h.markerIndex;
        }
    }
    return -1;
}

QPointF EmbeddedPlotGraphicsItem::markerLabelOffset(int markerIndex) const {
    if (markerIndex < 0 || markerIndex >= m_figureConfig.markers.size()) {
        return {};
    }
    return m_figureConfig.markers.at(markerIndex).labelOffset;
}

void EmbeddedPlotGraphicsItem::setMarkerLabelOffset(int markerIndex, const QPointF &offset) {
    if (markerIndex < 0 || markerIndex >= m_figureConfig.markers.size()) {
        return;
    }
    m_figureConfig.markers[markerIndex].labelOffset = offset;
    update();
}

bool EmbeddedPlotGraphicsItem::moveMarkerAnchorToLocalPos(int markerIndex, const QPointF &localPos) {
    if (markerIndex < 0 || markerIndex >= m_figureConfig.markers.size()) {
        return false;
    }
    auto &mk = m_figureConfig.markers[markerIndex];
    const bool isCircular = (m_figureConfig.plotType == plotting::PlotType::Polar ||
                             m_figureConfig.plotType == plotting::PlotType::Smith);
    if (isCircular) {
        if (m_figureConfig.panes.isEmpty() || m_evaluated.panes.isEmpty() ||
            m_lastLayout.polarRadius <= 0.0) {
            return false;
        }
        const int t = mk.traceIndex;
        const auto &pEval = m_evaluated.panes.first();
        if (t < 0 || t >= pEval.traces.size() || !pEval.traces.at(t).valid) {
            return false;
        }
        const bool isSmith = (m_figureConfig.plotType == plotting::PlotType::Smith);
        const double scale = isSmith ? 1.0 : std::max(1e-18, m_lastLayout.polarMaxMag);
        const auto &tr = pEval.traces.at(t);
        const qsizetype n = tr.isComplex ? tr.complexY.size() : tr.y.size();
        double bestDist2 = std::numeric_limits<double>::max();
        double bestX = mk.xValue;
        bool found = false;
        for (qsizetype i = 0; i < n && i < tr.x.size(); ++i) {
            std::complex<double> val =
                tr.isComplex ? tr.complexY.at(i) : std::complex<double>(tr.y.at(i), 0.0);
            if (!std::isfinite(val.real()) || !std::isfinite(val.imag())) {
                continue;
            }
            if (isSmith && m_figureConfig.smithInputIsImpedance) {
                const std::complex<double> z0(std::max(1e-6, m_figureConfig.smithZ0), 0.0);
                const std::complex<double> denom = val + z0;
                if (std::abs(denom) < 1e-18) {
                    continue;
                }
                val = (val - z0) / denom;
            }
            const QPointF pt(
                m_lastLayout.polarCenter.x() + m_lastLayout.polarRadius * (val.real() / scale),
                m_lastLayout.polarCenter.y() - m_lastLayout.polarRadius * (val.imag() / scale));
            const QPointF d = pt - localPos;
            const double d2 = d.x() * d.x() + d.y() * d.y();
            if (d2 < bestDist2) {
                bestDist2 = d2;
                bestX = tr.x.at(i);
                found = true;
            }
        }
        if (found) {
            mk.xValue = bestX;
            update();
        }
        return found;
    }

    if (mk.paneIndex < 0 || mk.paneIndex >= m_lastLayout.paneRects.size()) {
        return false;
    }
    const QRectF &pr = m_lastLayout.paneRects.at(mk.paneIndex);
    const double clampedX = std::clamp(localPos.x(), pr.left(), pr.right());
    mk.xValue = m_lastLayout.screenToDataX(clampedX, pr, mk.paneIndex);
    update();
    return true;
}

QJsonObject EmbeddedPlotGraphicsItem::serializedFigureJson() const {
    return plotting::PlotSerializer::toJson(m_figureConfig);
}

QRectF EmbeddedPlotGraphicsItem::boundingRect() const {
    return QRectF(0.0, 0.0, m_instance.size.width(), m_instance.size.height())
        .adjusted(-2.0, -2.0, 2.0, 2.0);
}

void EmbeddedPlotGraphicsItem::paint(QPainter *painter,
                                     const QStyleOptionGraphicsItem *option,
                                     QWidget *widget) {
    const QPalette pal = activePalette(widget);
    const SchematicAppearance app = activeAppearance(widget);
    const QRectF rect(0.0, 0.0, m_instance.size.width(), m_instance.size.height());
    const bool selected = (option->state & QStyle::State_Selected);

    m_lastLayout = plotting::PlotRenderer::render(painter, rect, m_figureConfig, m_evaluated, pal);

    painter->save();
    const QColor borderCol =
        selected ? app.resolvedSelectionColor(pal) : resolvedCardTheme(pal, app).border;
    painter->setPen(QPen(borderCol, selected ? 2.0 : 1.0,
                         selected ? Qt::DashLine : Qt::SolidLine));
    painter->setBrush(Qt::NoBrush);
    painter->drawRect(rect);

    // Subtle bottom-right resize grip (highlighted when selected)
    const QRectF grip = resizeHandleRect();
    QColor gripCol = selected ? app.resolvedSelectionColor(pal) : borderCol;
    gripCol.setAlphaF(selected ? 0.95 : 0.45);
    painter->setPen(QPen(gripCol, 1.3, Qt::SolidLine, Qt::RoundCap));
    for (int i = 0; i < 3; ++i) {
        const qreal off = 3.5 + i * 3.2;
        painter->drawLine(QPointF(grip.right() - off, grip.bottom() - 2.0),
                          QPointF(grip.right() - 2.0, grip.bottom() - off));
    }
    painter->restore();
}

QVariant EmbeddedPlotGraphicsItem::itemChange(GraphicsItemChange change, const QVariant &value) {
    if (change == ItemPositionChange) {
        return snapToStep(value.toPointF(), m_gridStep);
    }
    return QGraphicsItem::itemChange(change, value);
}

// =============================================================================
// CodeBlockGraphicsItem
// =============================================================================

CodeBlockGraphicsItem::CodeBlockGraphicsItem(core::CodeBlockInstance instance,
                                             const ICodeSyntaxProvider *syntaxProvider,
                                             int gridStep,
                                             bool ghost)
    : m_instance(std::move(instance)), m_syntaxProvider(syntaxProvider), m_gridStep(gridStep),
      m_ghost(ghost) {
    refreshLayout();
    setPos(m_instance.position);
    m_dragStartPos = pos();

    if (!m_ghost) {
        setFlag(QGraphicsItem::ItemIsSelectable, true);
        setFlag(QGraphicsItem::ItemIsMovable, true);
        setFlag(QGraphicsItem::ItemSendsGeometryChanges, true);
    }
    setZValue(m_ghost ? 10.0 : 1.5);
}

void CodeBlockGraphicsItem::setSyntaxProvider(const ICodeSyntaxProvider *provider) {
    m_syntaxProvider = provider;
    update();
}

void CodeBlockGraphicsItem::refreshLayout() {
    prepareGeometryChange();

    const QFontMetricsF titleFm(cardTitleFont());
    const QFontMetricsF bodyFm(cardBodyFont());

    const QString displayTitle = m_instance.title.trimmed().isEmpty()
                                     ? QStringLiteral("SPICE Directives")
                                     : m_instance.title.trimmed();

    qreal headerW = 36.0 + titleFm.horizontalAdvance(displayTitle) + 18.0;
    if (!m_instance.enabled) headerW += 36.0;
    if (m_instance.placement == core::CodeBlockPlacement::Header) headerW += 36.0;
    if (!m_instance.showCode) headerW += 48.0;

    constexpr qreal kHeaderH = 24.0;
    constexpr qreal kPadX = 10.0;
    constexpr qreal kPadY = 7.0;

    if (!m_instance.showCode) {
        m_cardRect = QRectF(0.0, 0.0, std::max<qreal>(140.0, std::ceil(headerW)), kHeaderH);
        return;
    }

    const QString effective = m_instance.effectiveSpiceCode();
    const QStringList lines = effective.trimmed().isEmpty()
                                  ? QStringList{QStringLiteral("Double-click to edit SPICE directives...")}
                                  : effective.split(lineSplitRegex());

    qreal maxLineW = 0.0;
    for (const QString &l : lines) {
        maxLineW = std::max(maxLineW, bodyFm.horizontalAdvance(l));
    }

    const qreal width = std::max({180.0, std::ceil(headerW), std::ceil(maxLineW + kPadX * 2.0)});
    const qreal lineH = std::max<qreal>(14.0, bodyFm.lineSpacing());
    const qreal bodyH = std::max<qreal>(24.0, lines.size() * lineH + kPadY * 2.0);
    m_cardRect = QRectF(0.0, 0.0, width, kHeaderH + bodyH);
}

QRectF CodeBlockGraphicsItem::boundingRect() const {
    return m_cardRect.adjusted(-2.5, -2.5, 2.5, 2.5);
}

void CodeBlockGraphicsItem::paint(QPainter *painter,
                                  const QStyleOptionGraphicsItem *option,
                                  QWidget *widget) {
    const QPalette pal = activePalette(widget);
    const SchematicAppearance app = activeAppearance(widget);
    const bool selected = !m_ghost && (option->state & QStyle::State_Selected);
    const CodeCardTheme theme = resolvedCardTheme(pal, app, m_syntaxProvider);

    painter->save();
    if (m_ghost) {
        painter->setOpacity(0.58);
    } else if (!m_instance.enabled) {
        painter->setOpacity(0.55);
    }

    constexpr qreal kRadius = 6.0;
    constexpr qreal kHeaderH = 24.0;

    QPainterPath cardPath;
    cardPath.addRoundedRect(m_cardRect, kRadius, kRadius);

    painter->setPen(Qt::NoPen);
    painter->setBrush(m_instance.showCode ? theme.background : theme.headerBackground);
    painter->drawPath(cardPath);

    painter->save();
    painter->setClipPath(cardPath);
    const QRectF headerRect(m_cardRect.left(), m_cardRect.top(), m_cardRect.width(), kHeaderH);
    painter->setBrush(theme.headerBackground);
    painter->drawRect(headerRect);

    if (m_instance.showCode) {
        QColor divider = theme.border;
        divider.setAlphaF(0.6);
        painter->setPen(QPen(divider, 1.0));
        painter->drawLine(QPointF(m_cardRect.left(), kHeaderH),
                          QPointF(m_cardRect.right(), kHeaderH));
    }
    painter->restore();

    const QRectF iconRect(m_cardRect.left() + 7.0, m_cardRect.top() + 4.5, 22.0, 15.0);
    const QColor badgeCol = m_instance.isLcapyBlock() ? lcapyBadgeColor(theme) : theme.accent;
    const QString badgeTxt =
        m_instance.isLcapyBlock() ? QStringLiteral("λ") : QStringLiteral("</>");
    drawHeaderBadge(painter, iconRect, badgeTxt, badgeCol);

    const QFont badgeFont = cardBadgeFont();
    qreal pillRight = m_cardRect.right() - 6.0;
    auto drawPill = [&](const QString &text, const QColor &col) {
        const QFontMetricsF fm(badgeFont);
        const qreal pw = fm.horizontalAdvance(text) + 10.0;
        const QRectF pr(pillRight - pw, m_cardRect.top() + 5.0, pw, 14.0);
        drawHeaderBadge(painter, pr, text, col);
        pillRight -= (pw + 4.0);
    };

    if (!m_instance.enabled) {
        drawPill(QStringLiteral("OFF"), errorStatusColor(theme));
    }
    if (!m_instance.showCode) {
        drawPill(QStringLiteral("HIDDEN"), theme.muted);
    }
    if (!m_instance.isLcapyBlock() && m_instance.placement == core::CodeBlockPlacement::Header) {
        drawPill(QStringLiteral("HDR"), theme.accent);
    }

    QFont titleFont = cardTitleFont();
    if (!m_instance.enabled) {
        titleFont.setStrikeOut(true);
    }
    painter->setFont(titleFont);
    painter->setPen(theme.foreground);
    const QString displayTitle = m_instance.title.trimmed().isEmpty()
                                     ? QStringLiteral("SPICE Directives")
                                     : m_instance.title.trimmed();
    const QRectF titleRect(iconRect.right() + 6.0, m_cardRect.top(),
                           std::max<qreal>(10.0, pillRight - iconRect.right() - 8.0), kHeaderH);
    painter->drawText(titleRect, Qt::AlignVCenter | Qt::AlignLeft, displayTitle);

    if (m_instance.showCode) {
        const QFont baseCodeFont = cardBodyFont();
        const QFontMetricsF fm(baseCodeFont);
        const qreal lineH = std::max<qreal>(14.0, fm.lineSpacing());
        const qreal startX = m_cardRect.left() + 10.0;
        qreal baselineY = kHeaderH + 7.0 + fm.ascent();

        const QString effective = m_instance.effectiveSpiceCode();
        if (effective.trimmed().isEmpty()) {
            QFont emptyFont = baseCodeFont;
            emptyFont.setItalic(true);
            painter->setFont(emptyFont);
            painter->setPen(theme.muted);
            painter->drawText(
                QPointF(startX, baselineY),
                m_instance.isLcapyBlock() ? QStringLiteral("Double-click to edit Lcapy code...")
                                          : QStringLiteral("Double-click to edit directives..."));
        } else {
            const QString syntaxMode =
                m_instance.isLcapyBlock() ? QStringLiteral("Python") : QStringLiteral("SPICE");
            const QList<HighlightedCodeLine> highlighted =
                m_syntaxProvider ? m_syntaxProvider->highlightCode(effective, syntaxMode, pal)
                                 : fallbackHighlightLines(effective, theme);

            for (const auto &hl : highlighted) {
                qreal x = startX;
                if (hl.spans.isEmpty()) {
                    painter->setFont(baseCodeFont);
                    painter->setPen(theme.foreground);
                    painter->drawText(QPointF(x, baselineY), hl.text);
                } else {
                    int cursor = 0;
                    QList<CodeColorSpan> sortedSpans = hl.spans;
                    std::stable_sort(sortedSpans.begin(), sortedSpans.end(),
                                     [](const CodeColorSpan &a, const CodeColorSpan &b) {
                                         return a.start < b.start;
                                     });
                    for (const auto &sp : sortedSpans) {
                        const int sStart =
                            std::clamp(sp.start, 0, static_cast<int>(hl.text.size()));
                        if (sStart > cursor) {
                            const QString gap = hl.text.mid(cursor, sStart - cursor);
                            painter->setFont(baseCodeFont);
                            painter->setPen(theme.foreground);
                            painter->drawText(QPointF(x, baselineY), gap);
                            x += fm.horizontalAdvance(gap);
                            cursor = sStart;
                        }
                        const int sEnd = std::clamp(sp.start + sp.length, cursor,
                                                    static_cast<int>(hl.text.size()));
                        if (sEnd > cursor) {
                            const QString chunk = hl.text.mid(cursor, sEnd - cursor);
                            QFont spanFont = baseCodeFont;
                            spanFont.setBold(sp.bold);
                            spanFont.setItalic(sp.italic);
                            painter->setFont(spanFont);
                            painter->setPen(sp.color.isValid() ? sp.color : theme.foreground);
                            painter->drawText(QPointF(x, baselineY), chunk);
                            x += QFontMetricsF(spanFont).horizontalAdvance(chunk);
                            cursor = sEnd;
                        }
                    }
                    if (cursor < hl.text.size()) {
                        const QString tail = hl.text.mid(cursor);
                        painter->setFont(baseCodeFont);
                        painter->setPen(theme.foreground);
                        painter->drawText(QPointF(x, baselineY), tail);
                    }
                }
                baselineY += lineH;
            }
        }
    }

    const QColor borderCol = selected ? app.resolvedSelectionColor(pal) : theme.border;
    painter->setPen(QPen(borderCol, selected ? 2.0 : 1.15, Qt::SolidLine));
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(cardPath);

    painter->restore();
}

QVariant CodeBlockGraphicsItem::itemChange(GraphicsItemChange change, const QVariant &value) {
    if (change == ItemPositionChange && !m_ghost) {
        return snapToStep(value.toPointF(), m_gridStep);
    }
    return QGraphicsItem::itemChange(change, value);
}

// =============================================================================
// SymbolicCardGraphicsItem (Unified Results Display, Lcapy Output & TeX Blocks)
// =============================================================================

SymbolicCardGraphicsItem::SymbolicCardGraphicsItem(core::SymbolicCardInstance instance,
                                                   int gridStep,
                                                   bool ghost)
    : m_instance(std::move(instance)), m_gridStep(gridStep), m_ghost(ghost) {
    setPos(m_instance.position);
    m_dragStartPos = pos();
    setZValue(ghost ? 10.0 : -0.4);
    if (!ghost) {
        setFlags(ItemIsSelectable | ItemIsMovable | ItemSendsGeometryChanges);
    }
    setCachedSvg(m_instance.cachedSvg);
}

SymbolicCardGraphicsItem::~SymbolicCardGraphicsItem() = default;

void SymbolicCardGraphicsItem::updateLiveContent(const QString &summaryText,
                                                 const QString &latex,
                                                 const QString &svg,
                                                 const QString &runtimeStatus) {
    m_instance.summaryText = summaryText;
    m_instance.latex = latex;
    m_instance.runtimeStatus = runtimeStatus;
    setCachedSvg(svg);
}

QRectF SymbolicCardGraphicsItem::resizeHandleRect() const {
    if (m_ghost || useFramelessSvg()) {
        return {};
    }
    constexpr qreal kGrip = 14.0;
    return QRectF(m_cardRect.right() - kGrip, m_cardRect.bottom() - kGrip, kGrip, kGrip);
}

void SymbolicCardGraphicsItem::setDisplaySize(const QSizeF &newSize) {
    const QSizeF clamped(std::max<qreal>(180.0, newSize.width()),
                         std::max<qreal>(64.0, newSize.height()));
    if (clamped == m_instance.size) {
        return;
    }
    m_instance.size = clamped;
    computeLayout();
    update();
}

QString SymbolicCardGraphicsItem::defaultDisplayTitle() const {
    if (!m_instance.title.trimmed().isEmpty()) {
        return m_instance.title.trimmed();
    }
    if (m_instance.analysisType == QStringLiteral("tex_block")) return QStringLiteral("TeX");
    if (m_instance.analysisType == QStringLiteral("live_raw")) return QStringLiteral("Simulator Output");
    if (m_instance.analysisType == QStringLiteral("live_show")) return QStringLiteral("Lcapy Output");
    if (m_instance.analysisType == QStringLiteral("live_draw")) return QStringLiteral("Lcapy Diagram");
    if (m_instance.analysisType == QStringLiteral("live_vars")) return QStringLiteral("Results Display");
    return QStringLiteral("Results Display");
}

QString SymbolicCardGraphicsItem::metaTagText() const {
    if (m_instance.analysisType == QStringLiteral("tex_block")) {
        return QStringLiteral("TeX");
    }
    if (m_instance.analysisType == QStringLiteral("live_raw")) {
        const QString f = m_instance.targetFilter.trimmed();
        return f.isEmpty() ? QStringLiteral("Live · Raw") : QStringLiteral("Raw: %1").arg(f);
    }
    if (m_instance.analysisType == QStringLiteral("live_show")) {
        const QString f = m_instance.targetFilter.trimmed();
        return f.isEmpty() ? QStringLiteral("Live · show()") : QStringLiteral("show: %1").arg(f);
    }
    if (m_instance.analysisType == QStringLiteral("live_draw")) {
        const QString f = m_instance.targetFilter.trimmed();
        return f.isEmpty() ? QStringLiteral("Live · draw()") : QStringLiteral("draw: %1").arg(f);
    }
    if (m_instance.analysisType == QStringLiteral("live_vars")) {
        return QStringLiteral("Live · Vars");
    }
    if (m_instance.analysisType == QStringLiteral("diagram")) {
        return QStringLiteral("Diagram");
    }
    if (!m_instance.omegaValue.trimmed().isEmpty()) {
        return (m_instance.omegaUnit.compare(QStringLiteral("Hz"), Qt::CaseInsensitive) == 0)
                   ? QStringLiteral("f=%1 Hz").arg(m_instance.omegaValue.trimmed())
                   : QStringLiteral("ω=%1 rad/s").arg(m_instance.omegaValue.trimmed());
    }
    return m_instance.symbolicValues ? QStringLiteral("Symbolic") : QStringLiteral("Numeric");
}

QStringList SymbolicCardGraphicsItem::fallbackBodyLines() const {
    if (m_instance.isTexBlock()) {
        QStringList out;
        if (!m_instance.texCode.trimmed().isEmpty()) {
            out = m_instance.texCode.trimmed().split(lineSplitRegex());
            if (out.size() > 6 && !(m_instance.size.isValid() && m_instance.size.height() > 0.0)) {
                out = out.mid(0, 6);
                out << QStringLiteral("...");
            }
        } else {
            out << QStringLiteral("Double-click to write LaTeX equation...");
        }
        return out;
    }
    if (!m_instance.summaryText.trimmed().isEmpty()) {
        return m_instance.summaryText.split(QLatin1Char('\n'));
    }
    if (!m_instance.runtimeStatus.trimmed().isEmpty()) {
        return {m_instance.runtimeStatus.trimmed()};
    }
    if (m_instance.analysisType == QStringLiteral("live_raw")) {
        const QString filt = m_instance.targetFilter.trimmed();
        if (filt.isEmpty()) {
            return {QStringLiteral("Press F5 to display raw simulator output...")};
        }
        return {QStringLiteral("Press F5 to display raw output matching '%1'...").arg(filt)};
    }
    if (m_instance.analysisType == QStringLiteral("live_show")) {
        return {QStringLiteral("Press F5 (Lcapy) to display show() output...")};
    }
    if (m_instance.analysisType == QStringLiteral("live_draw")) {
        return {QStringLiteral("Press F5 (Lcapy) to display draw() diagram...")};
    }
    if (m_instance.analysisType == QStringLiteral("live_vars")) {
        const QString vars = m_instance.variablesText.trimmed();
        if (vars.isEmpty()) {
            return {QStringLiteral("Press F5 to display variables / .meas results...")};
        }
        return {QStringLiteral("Press F5 to display: %1").arg(vars.simplified())};
    }
    return {QStringLiteral("(empty)")};
}

bool SymbolicCardGraphicsItem::useFramelessSvg() const {
    return !m_instance.showFrame && !m_ghost && m_hasValidSvg &&
           m_instance.runtimeStatus.trimmed().isEmpty();
}

void SymbolicCardGraphicsItem::setCachedSvg(const QString &svg) {
    m_instance.cachedSvg = svg;
    m_hasValidSvg = false;
    m_svgTargetSize = QSizeF();
    m_renderedFgColor = QColor();
#ifdef QUCSSE_HAVE_QT_SVG
    if (!svg.trimmed().isEmpty()) {
        if (!m_svgRenderer) {
            m_svgRenderer = std::make_unique<QSvgRenderer>();
        }
        if (m_svgRenderer->load(svg.toUtf8()) && m_svgRenderer->isValid()) {
            const QSizeF defSize = m_svgRenderer->defaultSize();
            if (defSize.width() > 1.0 && defSize.height() > 1.0) {
                const qreal baseScale = 1.18;
                const qreal maxW = 580.0;
                const qreal scale =
                    (defSize.width() * baseScale > maxW) ? (maxW / defSize.width()) : baseScale;
                m_svgTargetSize = QSizeF(defSize.width() * scale, defSize.height() * scale);
                m_hasValidSvg = true;
            }
        }
    }
#endif
    computeLayout();
    update();
}

void SymbolicCardGraphicsItem::computeLayout() {
    prepareGeometryChange();
    const QFontMetricsF titleFm(cardTitleFont());
    const QFontMetricsF bodyFm(cardBodyFont());

    if (useFramelessSvg()) {
        constexpr qreal kPad = 8.0;
        m_cardRect = QRectF(0.0, 0.0, std::ceil(m_svgTargetSize.width() + kPad * 2.0),
                            std::ceil(m_svgTargetSize.height() + kPad * 2.0));
        return;
    }

    if (m_instance.size.isValid() && m_instance.size.width() >= 140.0 &&
        m_instance.size.height() >= 48.0) {
        m_cardRect = QRectF(0.0, 0.0, std::ceil(m_instance.size.width()),
                            std::ceil(m_instance.size.height()));
        return;
    }

    const QString dispTitle = defaultDisplayTitle();
    const QString metaTag = metaTagText();

    constexpr qreal kTitleH = 24.0;
    constexpr qreal kPadX = 12.0;
    constexpr qreal kPadY = 10.0;
    const qreal badgeW = (m_instance.isTexBlock() || m_instance.isRawDisplay()) ? 32.0 : 22.0;
    const qreal headerMinW = badgeW + 18.0 + titleFm.horizontalAdvance(dispTitle) + 18.0 +
                             bodyFm.horizontalAdvance(metaTag) + 14.0;

    qreal bodyW = 240.0;
    qreal bodyH = 28.0;
    if (m_hasValidSvg) {
        bodyW = std::max<qreal>(220.0, m_svgTargetSize.width() + kPadX * 2.0);
        bodyH = std::max<qreal>(32.0, m_svgTargetSize.height() + kPadY * 2.0);
    } else {
        const QStringList lines = fallbackBodyLines();
        const int capLines = m_instance.isRawDisplay() ? 20 : static_cast<int>(lines.size());
        const int effLines = std::min<int>(static_cast<int>(lines.size()), std::max(1, capLines));
        qreal maxLineW = 200.0;
        for (int i = 0; i < effLines; ++i) {
            maxLineW = std::max<qreal>(
                maxLineW, std::min<qreal>(560.0, bodyFm.horizontalAdvance(lines.at(i))));
        }
        const qreal lineH = std::max<qreal>(16.0, bodyFm.lineSpacing() + 3.0);
        bodyW = maxLineW + kPadX * 2.0;
        bodyH = effLines * lineH + kPadY * 2.0;
    }

    const bool hasStatusFooter =
        !m_instance.runtimeStatus.trimmed().isEmpty() &&
        (m_hasValidSvg || !m_instance.summaryText.trimmed().isEmpty() || m_instance.isTexBlock());
    const qreal statusH = hasStatusFooter ? std::max<qreal>(18.0, bodyFm.lineSpacing() + 6.0) : 0.0;

    const qreal totalW = std::max({240.0, headerMinW, bodyW});
    const qreal totalH = kTitleH + bodyH + statusH;
    m_cardRect = QRectF(0.0, 0.0, std::ceil(totalW), std::ceil(totalH));
}

QRectF SymbolicCardGraphicsItem::boundingRect() const {
    return m_cardRect.adjusted(-2.5, -2.5, 2.5, 2.5);
}

void SymbolicCardGraphicsItem::paint(QPainter *painter,
                                     const QStyleOptionGraphicsItem *option,
                                     QWidget *widget) {
    const QPalette pal = activePalette(widget);
    const SchematicAppearance app = activeAppearance(widget);
    const bool selected = !m_ghost && (option->state & QStyle::State_Selected);
    const CodeCardTheme theme = resolvedCardTheme(pal, app);

#ifdef QUCSSE_HAVE_QT_SVG
    if (m_hasValidSvg && m_svgRenderer && !m_instance.cachedSvg.isEmpty()) {
        const QColor desiredFg =
            useFramelessSvg() ? app.resolvedTextColor(pal) : theme.foreground;
        if (desiredFg.isValid() && desiredFg != m_renderedFgColor) {
            const QByteArray tinted = tintSvgForColor(m_instance.cachedSvg, desiredFg);
            if (m_svgRenderer->load(tinted) && m_svgRenderer->isValid()) {
                m_renderedFgColor = desiredFg;
            }
        }
    }
#endif

    painter->save();
    if (m_ghost) {
        painter->setOpacity(0.58);
    }

    if (useFramelessSvg()) {
#ifdef QUCSSE_HAVE_QT_SVG
        if (m_svgRenderer && m_svgRenderer->isValid()) {
            const QPointF topLeft(
                (m_cardRect.width() - m_svgTargetSize.width()) * 0.5,
                (m_cardRect.height() - m_svgTargetSize.height()) * 0.5);
            m_svgRenderer->render(painter, QRectF(topLeft, m_svgTargetSize));
        }
#endif
        if (selected) {
            painter->setPen(QPen(app.resolvedSelectionColor(pal), 1.6, Qt::DashLine));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(m_cardRect, 4.0, 4.0);
        }
        painter->restore();
        return;
    }

    constexpr qreal kRadius = 6.0;
    constexpr qreal kTitleH = 24.0;

    QPainterPath cardPath;
    cardPath.addRoundedRect(m_cardRect, kRadius, kRadius);

    painter->setPen(Qt::NoPen);
    painter->setBrush(theme.background);
    painter->drawPath(cardPath);

    painter->save();
    painter->setClipPath(cardPath);

    painter->setBrush(theme.headerBackground);
    painter->drawRect(QRectF(0.0, 0.0, m_cardRect.width(), kTitleH));

    const bool isTex = m_instance.isTexBlock();
    const bool isRaw = m_instance.isRawDisplay();
    const bool isVars = (m_instance.analysisType == QStringLiteral("live_vars"));
    const QRectF badgeRect(7.0, 4.5, (isTex || isRaw) ? 30.0 : 20.0, 15.0);
    const QColor badgeCol = isTex
                                ? texBadgeColor(theme)
                                : (isRaw ? theme.accent
                                         : (isVars ? equationsBadgeColor(theme)
                                                   : lcapyBadgeColor(theme)));
    const QString badgeTxt = isTex
                                 ? QStringLiteral("TeX")
                                 : (isRaw ? QStringLiteral("RAW")
                                          : (isVars ? QStringLiteral("fx") : QStringLiteral("λ")));
    drawHeaderBadge(painter, badgeRect, badgeTxt, badgeCol);

    painter->setFont(cardTitleFont());
    painter->setPen(theme.foreground);
    const QString dispTitle = defaultDisplayTitle();
    const QString metaTag = metaTagText();
    const QFontMetricsF metaFm(cardBodyFont());
    const qreal metaW = metaFm.horizontalAdvance(metaTag) + 18.0;
    painter->drawText(
        QRectF(badgeRect.right() + 6.0, 0.0,
               std::max<qreal>(30.0, m_cardRect.width() - badgeRect.right() - metaW - 8.0),
               kTitleH),
        Qt::AlignVCenter | Qt::AlignLeft, dispTitle);

    painter->setFont(cardBodyFont());
    painter->setPen(theme.muted);
    painter->drawText(QRectF(0.0, 0.0, m_cardRect.width() - 10.0, kTitleH),
                      Qt::AlignVCenter | Qt::AlignRight, metaTag);

    QColor divCol = theme.border;
    divCol.setAlphaF(0.5);
    painter->setPen(QPen(divCol, 1.0));
    painter->drawLine(QPointF(0.0, kTitleH), QPointF(m_cardRect.width(), kTitleH));

    const bool hasStatusFooter =
        !m_instance.runtimeStatus.trimmed().isEmpty() &&
        (m_hasValidSvg || !m_instance.summaryText.trimmed().isEmpty() || m_instance.isTexBlock());
    const QFont bodyFont = cardBodyFont();
    const QFontMetricsF fm(bodyFont);
    const qreal statusH = hasStatusFooter ? std::max<qreal>(18.0, fm.lineSpacing() + 6.0) : 0.0;
    const QColor errCol = errorStatusColor(theme);

    const QRectF bodyRect(0.0, kTitleH, m_cardRect.width(),
                          m_cardRect.height() - kTitleH - statusH);
    painter->save();
    painter->setClipRect(bodyRect);
#ifdef QUCSSE_HAVE_QT_SVG
    if (m_hasValidSvg && m_svgRenderer && m_svgRenderer->isValid()) {
        QSizeF drawSize = m_svgTargetSize;
        const qreal availW = std::max<qreal>(20.0, bodyRect.width() - 16.0);
        const qreal availH = std::max<qreal>(20.0, bodyRect.height() - 12.0);
        if (m_instance.size.isValid() && m_instance.size.width() > 0.0 &&
            drawSize.width() > 1.0 && drawSize.height() > 1.0) {
            const qreal sc = std::min(availW / drawSize.width(), availH / drawSize.height());
            drawSize = QSizeF(drawSize.width() * sc, drawSize.height() * sc);
        }
        const QPointF topLeft(
            bodyRect.left() + (bodyRect.width() - drawSize.width()) * 0.5,
            bodyRect.top() + (bodyRect.height() - drawSize.height()) * 0.5);
        m_svgRenderer->render(painter, QRectF(topLeft, drawSize));
    } else
#endif
    {
        const qreal lineH = std::max<qreal>(16.0, fm.lineSpacing() + 3.0);
        const QStringList lines = fallbackBodyLines();
        const bool isPlaceholder =
            m_instance.summaryText.trimmed().isEmpty() &&
            (!m_instance.isTexBlock() || m_instance.texCode.trimmed().isEmpty());
        QFont drawFont = bodyFont;
        if (isPlaceholder) {
            drawFont.setItalic(true);
        }
        painter->setFont(drawFont);
        qreal y = bodyRect.top() + 8.0;
        for (const QString &line : lines) {
            if (y + lineH * 0.4 > bodyRect.bottom()) {
                break;
            }
            const qsizetype eqIdx = !isPlaceholder && !m_instance.isTexBlock() && !isRaw
                                        ? line.indexOf(QStringLiteral(" = "))
                                        : -1;
            if (eqIdx > 0) {
                const QString lhs = line.left(eqIdx + 3);
                const QString rhs = line.mid(eqIdx + 3);
                const qreal lhsW = fm.horizontalAdvance(lhs);
                painter->setPen(theme.accent);
                painter->drawText(QRectF(12.0, y, lhsW + 4.0, lineH),
                                  Qt::AlignLeft | Qt::AlignVCenter, lhs);
                painter->setPen(theme.foreground);
                const qreal availW = std::max<qreal>(40.0, m_cardRect.width() - 24.0 - lhsW);
                painter->drawText(QRectF(12.0 + lhsW, y, availW, lineH),
                                  Qt::AlignLeft | Qt::AlignVCenter,
                                  fm.elidedText(rhs, Qt::ElideRight, static_cast<int>(availW)));
            } else {
                const bool isErr = isPlaceholder && !m_instance.runtimeStatus.trimmed().isEmpty();
                painter->setPen(isErr ? errCol : (isPlaceholder ? theme.muted : theme.foreground));
                const qreal availW = std::max<qreal>(40.0, m_cardRect.width() - 24.0);
                painter->drawText(QRectF(12.0, y, availW, lineH), Qt::AlignLeft | Qt::AlignVCenter,
                                  fm.elidedText(line, Qt::ElideRight, static_cast<int>(availW)));
            }
            y += lineH;
        }
    }
    painter->restore();

    if (hasStatusFooter) {
        const QRectF footRect(0.0, m_cardRect.height() - statusH, m_cardRect.width(), statusH);
        painter->setPen(QPen(divCol, 0.8));
        painter->drawLine(footRect.topLeft(), footRect.topRight());
        QFont sf = bodyFont;
        sf.setItalic(true);
        painter->setFont(sf);
        painter->setPen(errCol);
        const QString msg = m_instance.runtimeStatus.trimmed().simplified();
        painter->drawText(
            footRect.adjusted(10.0, 0.0, -10.0, 0.0), Qt::AlignLeft | Qt::AlignVCenter,
            QFontMetricsF(sf).elidedText(
                msg, Qt::ElideRight,
                static_cast<int>(std::max<qreal>(40.0, footRect.width() - 20.0))));
    }

    painter->restore();

    const QColor borderCol = selected ? app.resolvedSelectionColor(pal) : theme.border;
    painter->setPen(QPen(borderCol, selected ? 2.0 : 1.15));
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(cardPath);

    // Subtle bottom-right resize grip
    const QRectF grip = resizeHandleRect();
    if (!grip.isEmpty()) {
        QColor gripCol = selected ? app.resolvedSelectionColor(pal) : theme.border;
        gripCol.setAlphaF(selected ? 0.95 : 0.45);
        painter->setPen(QPen(gripCol, 1.3, Qt::SolidLine, Qt::RoundCap));
        for (int i = 0; i < 3; ++i) {
            const qreal off = 3.5 + i * 3.2;
            painter->drawLine(QPointF(grip.right() - off, grip.bottom() - 2.0),
                              QPointF(grip.right() - 2.0, grip.bottom() - off));
        }
    }
    painter->restore();
}

QVariant SymbolicCardGraphicsItem::itemChange(GraphicsItemChange change, const QVariant &value) {
    if (change == ItemPositionChange && !m_ghost) {
        return snapToStep(value.toPointF(), m_gridStep);
    }
    return QGraphicsItem::itemChange(change, value);
}

} // namespace qucsse::schematic
