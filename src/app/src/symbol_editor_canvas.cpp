#include "symbol_editor_canvas.h"

#include "qucsse/schematic/symbol_renderer.h"

#include <QInputDialog>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QPen>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace qucsse::app {

namespace {

double distPointToSegment(const QPointF &p, const QPointF &a, const QPointF &b) {
    const double dx = b.x() - a.x();
    const double dy = b.y() - a.y();
    const double lenSq = dx * dx + dy * dy;
    double t = 0.0;
    if (lenSq > 1e-9) {
        t = std::clamp(((p.x() - a.x()) * dx + (p.y() - a.y()) * dy) / lenSq, 0.0, 1.0);
    }
    const QPointF proj(a.x() + t * dx, a.y() + t * dy);
    return std::hypot(p.x() - proj.x(), p.y() - proj.y());
}

} // namespace

SymbolEditorCanvas::SymbolEditorCanvas(QWidget *parent) : QWidget(parent) {
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(420, 380);
}

void SymbolEditorCanvas::setSymbol(const core::SymbolDefinition &sym) {
    m_symbol = sym;
    m_undoHistory.clear();
    m_selectedPrim = -1;
    m_selectedPin = -1;
    m_drawing = false;
    m_polyPoints.clear();
    update();
    emit symbolGeometryChanged();
    emit selectionChanged();
}

void SymbolEditorCanvas::setTool(SymbolDrawTool tool) {
    if (m_tool == SymbolDrawTool::Polyline && m_polyPoints.size() >= 2) {
        finishPolyline();
    }
    const bool changed = (m_tool != tool);
    m_tool = tool;
    m_drawing = false;
    m_polyPoints.clear();
    setCursor(tool == SymbolDrawTool::Select ? Qt::ArrowCursor : Qt::CrossCursor);
    update();
    if (changed) {
        emit toolChanged(m_tool);
    }
}

void SymbolEditorCanvas::pushUndoSnapshot() {
    m_undoHistory.push_back(m_symbol);
    if (m_undoHistory.size() > 60) {
        m_undoHistory.removeFirst();
    }
}

void SymbolEditorCanvas::undo() {
    if (m_undoHistory.isEmpty()) {
        return;
    }
    m_symbol = m_undoHistory.takeLast();
    m_selectedPrim = -1;
    m_selectedPin = -1;
    m_drawing = false;
    m_polyPoints.clear();
    update();
    emit symbolGeometryChanged();
    emit selectionChanged();
}

void SymbolEditorCanvas::clearGeometry() {
    pushUndoSnapshot();
    m_symbol.primitives.clear();
    m_symbol.pins.clear();
    m_selectedPrim = -1;
    m_selectedPin = -1;
    update();
    emit symbolGeometryChanged();
    emit selectionChanged();
}

void SymbolEditorCanvas::deleteSelected() {
    if (m_selectedPin >= 0 && m_selectedPin < m_symbol.pins.size()) {
        pushUndoSnapshot();
        m_symbol.pins.removeAt(m_selectedPin);
        m_selectedPin = -1;
        update();
        emit symbolGeometryChanged();
        emit selectionChanged();
    } else if (m_selectedPrim >= 0 && m_selectedPrim < m_symbol.primitives.size()) {
        pushUndoSnapshot();
        m_symbol.primitives.removeAt(m_selectedPrim);
        m_selectedPrim = -1;
        update();
        emit symbolGeometryChanged();
        emit selectionChanged();
    }
}

void SymbolEditorCanvas::selectPrimitive(int index) {
    m_selectedPin = -1;
    m_selectedPrim = (index >= 0 && index < m_symbol.primitives.size()) ? index : -1;
    update();
}

void SymbolEditorCanvas::selectPin(int index) {
    m_selectedPrim = -1;
    m_selectedPin = (index >= 0 && index < m_symbol.pins.size()) ? index : -1;
    update();
}

QPointF SymbolEditorCanvas::screenToWorld(const QPointF &pt) const {
    const QPointF center(width() / 2.0 + m_panOffset.x(), height() / 2.0 + m_panOffset.y());
    return (pt - center) / m_scale;
}

QPointF SymbolEditorCanvas::worldToScreen(const QPointF &pt) const {
    const QPointF center(width() / 2.0 + m_panOffset.x(), height() / 2.0 + m_panOffset.y());
    return center + pt * m_scale;
}

QPointF SymbolEditorCanvas::snapWorld(const QPointF &pt, int step) const {
    const double s = static_cast<double>(std::max(1, step));
    return QPointF(std::round(pt.x() / s) * s, std::round(pt.y() / s) * s);
}

int SymbolEditorCanvas::hitTestPin(const QPointF &worldPt) const {
    for (int i = static_cast<int>(m_symbol.pins.size()) - 1; i >= 0; --i) {
        const double d = std::hypot(worldPt.x() - m_symbol.pins.at(i).position.x(),
                                    worldPt.y() - m_symbol.pins.at(i).position.y());
        if (d <= 6.5) {
            return i;
        }
    }
    return -1;
}

int SymbolEditorCanvas::hitTestPrimitive(const QPointF &worldPt) const {
    for (int i = static_cast<int>(m_symbol.primitives.size()) - 1; i >= 0; --i) {
        const auto &prim = m_symbol.primitives.at(i);
        switch (prim.type) {
        case core::PrimitiveType::Line:
            if (distPointToSegment(worldPt, prim.p1, prim.p2) <= 5.5) {
                return i;
            }
            break;
        case core::PrimitiveType::Rect:
        case core::PrimitiveType::Ellipse:
        case core::PrimitiveType::Arc:
            if (prim.rect.adjusted(-4, -4, 4, 4).contains(worldPt)) {
                return i;
            }
            break;
        case core::PrimitiveType::Polyline:
            for (int k = 1; k < prim.points.size(); ++k) {
                if (distPointToSegment(worldPt, prim.points.at(k - 1), prim.points.at(k)) <= 5.5) {
                    return i;
                }
            }
            if (prim.closed && prim.points.size() >= 3 &&
                distPointToSegment(worldPt, prim.points.last(), prim.points.first()) <= 5.5) {
                return i;
            }
            break;
        case core::PrimitiveType::Text:
            if (std::hypot(worldPt.x() - prim.p1.x(), worldPt.y() - prim.p1.y()) <= 14.0) {
                return i;
            }
            break;
        }
    }
    return -1;
}

void SymbolEditorCanvas::finishPolyline() {
    if (m_polyPoints.size() >= 2) {
        pushUndoSnapshot();
        core::SymbolPrimitive prim;
        prim.type = core::PrimitiveType::Polyline;
        prim.points = m_polyPoints;
        prim.closed = m_activeClosed;
        prim.filled = m_activeFilled && m_activeClosed;
        prim.role = m_activeRole;
        prim.strokeWidth = m_activeStrokeWidth;
        m_symbol.primitives.push_back(std::move(prim));
        m_selectedPrim = static_cast<int>(m_symbol.primitives.size()) - 1;
        m_selectedPin = -1;
        emit symbolGeometryChanged();
        emit selectionChanged();
    }
    m_polyPoints.clear();
    m_drawing = false;
    update();
}

void SymbolEditorCanvas::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QPalette pal = palette();
    p.fillRect(rect(), pal.color(QPalette::Base));

    const QPointF topLeftW = screenToWorld(QPointF(0, 0));
    const QPointF botRightW = screenToWorld(QPointF(width(), height()));

    // Draw minor (snap) and major (20-unit schematic pin) grid
    const double minorStep = static_cast<double>(std::max(5, m_snapStep));
    const double pinStep = 20.0;
    const double startX = std::floor(topLeftW.x() / minorStep) * minorStep;
    const double startY = std::floor(topLeftW.y() / minorStep) * minorStep;

    QColor minorCol = pal.color(QPalette::Mid);
    minorCol.setAlphaF(0.28);
    QColor majorCol = pal.color(QPalette::Mid);
    majorCol.setAlphaF(0.65);

    p.save();
    for (double x = startX; x <= botRightW.x(); x += minorStep) {
        const bool isPinX = std::abs(std::fmod(x, pinStep)) < 0.01;
        for (double y = startY; y <= botRightW.y(); y += minorStep) {
            const bool isPinY = std::abs(std::fmod(y, pinStep)) < 0.01;
            const QPointF sp = worldToScreen(QPointF(x, y));
            if (isPinX && isPinY) {
                p.setPen(QPen(majorCol, 2.0));
            } else {
                p.setPen(QPen(minorCol, 1.0));
            }
            p.drawPoint(sp);
        }
    }

    // Origin crosshair
    QColor axisCol = pal.color(QPalette::Highlight);
    axisCol.setAlphaF(0.45);
    p.setPen(QPen(axisCol, 1.0, Qt::DashLine));
    const QPointF originS = worldToScreen(QPointF(0, 0));
    p.drawLine(QPointF(0, originS.y()), QPointF(width(), originS.y()));
    p.drawLine(QPointF(originS.x(), 0), QPointF(originS.x(), height()));
    p.restore();

    // Draw symbol in world coordinates
    p.save();
    p.translate(width() / 2.0 + m_panOffset.x(), height() / 2.0 + m_panOffset.y());
    p.scale(m_scale, m_scale);

    schematic::SymbolRenderer::paintSymbol(&p, m_symbol, pal, false, false);

    // Draw pin labels for clarity in editor
    QFont pinFont = font();
    pinFont.setPointSizeF(6.5);
    p.setFont(pinFont);
    for (int i = 0; i < m_symbol.pins.size(); ++i) {
        const auto &pin = m_symbol.pins.at(i);
        const bool sel = (i == m_selectedPin);
        p.setPen(QPen(sel ? pal.color(QPalette::Highlight) : pal.color(QPalette::Link),
                      sel ? 1.8 : 1.0));
        p.setBrush(sel ? pal.color(QPalette::Highlight) : Qt::NoBrush);
        p.drawEllipse(pin.position, 3.6, 3.6);
        p.drawText(pin.position + QPointF(5.0, -4.0), pin.name);
    }

    // Highlight selected primitive
    if (m_selectedPrim >= 0 && m_selectedPrim < m_symbol.primitives.size()) {
        const auto &prim = m_symbol.primitives.at(m_selectedPrim);
        p.setPen(QPen(pal.color(QPalette::Highlight), 2.4, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        switch (prim.type) {
        case core::PrimitiveType::Line:
            p.drawLine(prim.p1, prim.p2);
            break;
        case core::PrimitiveType::Rect:
        case core::PrimitiveType::Ellipse:
        case core::PrimitiveType::Arc:
            p.drawRect(prim.rect.adjusted(-1.5, -1.5, 1.5, 1.5));
            break;
        case core::PrimitiveType::Polyline:
            if (prim.closed) {
                p.drawPolygon(QPolygonF(prim.points));
            } else {
                p.drawPolyline(QPolygonF(prim.points));
            }
            break;
        case core::PrimitiveType::Text:
            p.drawEllipse(prim.p1, 5.0, 5.0);
            break;
        }
    }

    // Draw interactive creation preview
    if (m_drawing) {
        p.setPen(QPen(pal.color(QPalette::Highlight), 1.6, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        const QRectF dragRect = QRectF(m_dragStartWorld, m_dragCurrentWorld).normalized();
        if (m_tool == SymbolDrawTool::Line) {
            p.drawLine(m_dragStartWorld, m_dragCurrentWorld);
        } else if (m_tool == SymbolDrawTool::Rect) {
            p.drawRect(dragRect);
        } else if (m_tool == SymbolDrawTool::Ellipse) {
            p.drawEllipse(dragRect);
        } else if (m_tool == SymbolDrawTool::Arc) {
            p.drawRect(dragRect);
            p.drawArc(dragRect, 0, 180 * 16);
        } else if (m_tool == SymbolDrawTool::Polyline && !m_polyPoints.isEmpty()) {
            QPolygonF previewPoly(m_polyPoints);
            previewPoly << m_dragCurrentWorld;
            p.drawPolyline(previewPoly);
        }
    }

    p.restore();
}

void SymbolEditorCanvas::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::MiddleButton) {
        m_panning = true;
        m_lastPanScreen = event->pos();
        setCursor(Qt::ClosedHandCursor);
        return;
    }

    if (event->button() == Qt::RightButton) {
        if (m_tool == SymbolDrawTool::Polyline && m_drawing) {
            finishPolyline();
            return;
        }
        m_drawing = false;
        m_polyPoints.clear();
        update();
        return;
    }

    if (event->button() != Qt::LeftButton) {
        return;
    }

    const QPointF worldRaw = screenToWorld(event->position());
    const int step = (m_tool == SymbolDrawTool::Pin) ? 20 : m_snapStep;
    const QPointF snapped = snapWorld(worldRaw, step);

    if (m_tool == SymbolDrawTool::Select) {
        const int pinHit = hitTestPin(worldRaw);
        if (pinHit >= 0) {
            m_selectedPin = pinHit;
            m_selectedPrim = -1;
            m_draggingSelection = true;
            m_lastMoveWorld = snapWorld(worldRaw, 20);
            pushUndoSnapshot();
            update();
            emit selectionChanged();
            return;
        }
        const int primHit = hitTestPrimitive(worldRaw);
        m_selectedPin = -1;
        m_selectedPrim = primHit;
        if (primHit >= 0) {
            m_draggingSelection = true;
            m_lastMoveWorld = snapped;
            pushUndoSnapshot();
        }
        update();
        emit selectionChanged();
        return;
    }

    if (m_tool == SymbolDrawTool::Pin) {
        const QString defaultName = QString::number(m_symbol.pins.size() + 1);
        bool ok = false;
        const QString name = QInputDialog::getText(
            this, tr("Place Pin"), tr("Pin name (e.g. 1, 2, A, K, B, C, E, +, -, out):"),
            QLineEdit::Normal, defaultName, &ok);
        if (ok && !name.trimmed().isEmpty()) {
            pushUndoSnapshot();
            QString dir = QStringLiteral("left");
            if (snapped.x() > 0 && std::abs(snapped.x()) >= std::abs(snapped.y())) {
                dir = QStringLiteral("right");
            } else if (snapped.y() < 0 && std::abs(snapped.y()) > std::abs(snapped.x())) {
                dir = QStringLiteral("up");
            } else if (snapped.y() > 0 && std::abs(snapped.y()) > std::abs(snapped.x())) {
                dir = QStringLiteral("down");
            }
            m_symbol.pins.push_back(core::SymbolPin{name.trimmed(), snapped, dir});
            m_selectedPin = static_cast<int>(m_symbol.pins.size()) - 1;
            m_selectedPrim = -1;
            update();
            emit symbolGeometryChanged();
            emit selectionChanged();
        }
        return;
    }

    if (m_tool == SymbolDrawTool::Text) {
        bool ok = false;
        const QString text = QInputDialog::getText(
            this, tr("Place Text"), tr("Label text inside symbol:"), QLineEdit::Normal,
            QStringLiteral("+"), &ok);
        if (ok && !text.isEmpty()) {
            pushUndoSnapshot();
            core::SymbolPrimitive prim;
            prim.type = core::PrimitiveType::Text;
            prim.p1 = snapped;
            prim.text = text;
            prim.fontSize = 8.5;
            prim.role = m_activeRole;
            m_symbol.primitives.push_back(std::move(prim));
            m_selectedPrim = static_cast<int>(m_symbol.primitives.size()) - 1;
            m_selectedPin = -1;
            update();
            emit symbolGeometryChanged();
            emit selectionChanged();
        }
        return;
    }

    if (m_tool == SymbolDrawTool::Polyline) {
        m_drawing = true;
        m_polyPoints.push_back(snapped);
        m_dragCurrentWorld = snapped;
        update();
        return;
    }

    // Line, Rect, Ellipse, Arc: click-drag
    m_drawing = true;
    m_dragStartWorld = snapped;
    m_dragCurrentWorld = snapped;
    update();
}

void SymbolEditorCanvas::mouseMoveEvent(QMouseEvent *event) {
    if (m_panning) {
        const QPoint delta = event->pos() - m_lastPanScreen;
        m_lastPanScreen = event->pos();
        m_panOffset += QPointF(delta.x(), delta.y());
        update();
        return;
    }

    const QPointF worldRaw = screenToWorld(event->position());
    const int step = (m_tool == SymbolDrawTool::Pin || m_selectedPin >= 0) ? 20 : m_snapStep;
    const QPointF snapped = snapWorld(worldRaw, step);

    emit statusMessage(
        tr("Cursor: (%1, %2)  |  Pin grid: 20 units  |  Middle-drag to pan, Wheel to zoom")
            .arg(snapped.x(), 0, 'f', 0)
            .arg(snapped.y(), 0, 'f', 0));

    if (m_draggingSelection) {
        const QPointF delta = snapped - m_lastMoveWorld;
        if (!delta.isNull()) {
            m_lastMoveWorld = snapped;
            if (m_selectedPin >= 0 && m_selectedPin < m_symbol.pins.size()) {
                m_symbol.pins[m_selectedPin].position += delta;
            } else if (m_selectedPrim >= 0 && m_selectedPrim < m_symbol.primitives.size()) {
                auto &prim = m_symbol.primitives[m_selectedPrim];
                prim.p1 += delta;
                prim.p2 += delta;
                prim.rect.translate(delta);
                for (auto &pt : prim.points) {
                    pt += delta;
                }
            }
            update();
            emit symbolGeometryChanged();
        }
        return;
    }

    if (m_drawing) {
        m_dragCurrentWorld = snapped;
        update();
    }
}

void SymbolEditorCanvas::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::MiddleButton && m_panning) {
        m_panning = false;
        setCursor(m_tool == SymbolDrawTool::Select ? Qt::ArrowCursor : Qt::CrossCursor);
        return;
    }

    if (event->button() == Qt::LeftButton && m_draggingSelection) {
        m_draggingSelection = false;
        emit symbolGeometryChanged();
        return;
    }

    if (event->button() != Qt::LeftButton || !m_drawing || m_tool == SymbolDrawTool::Polyline) {
        return;
    }

    m_drawing = false;
    const QPointF endW = snapWorld(screenToWorld(event->position()), m_snapStep);
    const QRectF r = QRectF(m_dragStartWorld, endW).normalized();

    core::SymbolPrimitive prim;
    prim.role = m_activeRole;
    prim.filled = m_activeFilled;
    prim.strokeWidth = m_activeStrokeWidth;

    bool created = false;
    if (m_tool == SymbolDrawTool::Line && m_dragStartWorld != endW) {
        prim.type = core::PrimitiveType::Line;
        prim.p1 = m_dragStartWorld;
        prim.p2 = endW;
        prim.filled = false;
        created = true;
    } else if (m_tool == SymbolDrawTool::Rect && r.width() > 0 && r.height() > 0) {
        prim.type = core::PrimitiveType::Rect;
        prim.rect = r;
        created = true;
    } else if (m_tool == SymbolDrawTool::Ellipse && r.width() > 0 && r.height() > 0) {
        prim.type = core::PrimitiveType::Ellipse;
        prim.rect = r;
        created = true;
    } else if (m_tool == SymbolDrawTool::Arc && r.width() > 0 && r.height() > 0) {
        prim.type = core::PrimitiveType::Arc;
        prim.rect = r;
        prim.startAngleDeg = 0.0;
        prim.spanAngleDeg = 180.0;
        prim.filled = false;
        created = true;
    }

    if (created) {
        pushUndoSnapshot();
        m_symbol.primitives.push_back(std::move(prim));
        m_selectedPrim = static_cast<int>(m_symbol.primitives.size()) - 1;
        m_selectedPin = -1;
        emit symbolGeometryChanged();
        emit selectionChanged();
    }
    update();
}

void SymbolEditorCanvas::mouseDoubleClickEvent(QMouseEvent *event) {
    if (m_tool == SymbolDrawTool::Polyline && m_drawing) {
        finishPolyline();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void SymbolEditorCanvas::wheelEvent(QWheelEvent *event) {
    const double factor = (event->angleDelta().y() > 0) ? 1.15 : (1.0 / 1.15);
    m_scale = std::clamp(m_scale * factor, 0.8, 12.0);
    update();
    event->accept();
}

void SymbolEditorCanvas::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) {
        deleteSelected();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        if (m_tool == SymbolDrawTool::Polyline && m_drawing) {
            finishPolyline();
            event->accept();
            return;
        }
    }
    if (event->key() == Qt::Key_Escape) {
        m_drawing = false;
        m_polyPoints.clear();
        setTool(SymbolDrawTool::Select);
        event->accept();
        return;
    }
    if (event->matches(QKeySequence::Undo)) {
        undo();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

} // namespace qucsse::app
