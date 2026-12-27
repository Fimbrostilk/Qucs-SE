#include "symbol_editor_dialog.h"

#include "scroll_fade_overlay.h"

#include "qucsse/integrations/python_bridge.h"
#include "qucsse/schematic/symbol_renderer.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QPen>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QStandardPaths>
#include <QTableWidget>
#include <QVBoxLayout>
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

QString sanitizeSymbolFileName(const QString &id) {
    QString out = id;
    out.replace(QLatin1Char(':'), QLatin1Char('_'));
    out.replace(QLatin1Char('/'), QLatin1Char('_'));
    out.replace(QLatin1Char('\\'), QLatin1Char('_'));
    out.replace(QLatin1Char(' '), QLatin1Char('_'));
    if (out.isEmpty()) {
        out = QStringLiteral("custom_symbol");
    }
    if (!out.endsWith(QStringLiteral(".sym.json"), Qt::CaseInsensitive)) {
        out += QStringLiteral(".sym.json");
    }
    return out;
}

QPalette makePreviewPalette(bool dark) {
    QPalette pal;
    if (dark) {
        pal.setColor(QPalette::Window, QColor(30, 32, 36));
        pal.setColor(QPalette::Base, QColor(24, 26, 30));
        pal.setColor(QPalette::WindowText, QColor(235, 238, 244));
        pal.setColor(QPalette::Text, QColor(235, 238, 244));
        pal.setColor(QPalette::Link, QColor(102, 182, 255));
        pal.setColor(QPalette::Highlight, QColor(78, 168, 255));
    } else {
        pal.setColor(QPalette::Window, QColor(248, 249, 251));
        pal.setColor(QPalette::Base, QColor(255, 255, 255));
        pal.setColor(QPalette::WindowText, QColor(24, 28, 34));
        pal.setColor(QPalette::Text, QColor(24, 28, 34));
        pal.setColor(QPalette::Link, QColor(26, 102, 204));
        pal.setColor(QPalette::Highlight, QColor(32, 118, 224));
    }
    return pal;
}

QPixmap renderThemePreview(const core::SymbolDefinition &sym, bool dark, int w, int h) {
    const QPalette pal = makePreviewPalette(dark);
    QPixmap pm(w, h);
    pm.fill(pal.color(QPalette::Base));
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QRectF bounds = sym.boundingRect().adjusted(-10, -10, 10, 10);
    const double sx = (w - 14.0) / std::max(bounds.width(), 1.0);
    const double sy = (h - 14.0) / std::max(bounds.height(), 1.0);
    const double scale = std::min({sx, sy, 1.8});

    p.translate(w / 2.0, h / 2.0);
    p.scale(scale, scale);
    p.translate(-bounds.center());
    schematic::SymbolRenderer::paintSymbol(&p, sym, pal, false, false);
    return pm;
}

} // namespace

// ===================== SymbolEditorCanvas =====================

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
    m_tool = tool;
    m_drawing = false;
    m_polyPoints.clear();
    setCursor(tool == SymbolDrawTool::Select ? Qt::ArrowCursor : Qt::CrossCursor);
    update();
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

    // Draw minor (10-unit) and major (20-unit schematic pin) grid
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

    emit statusMessage(tr("Cursor: (%1, %2)  |  Pin grid: 20 units  |  Middle-drag to pan, Wheel to zoom")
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

// ===================== SymbolEditorDialog =====================

SymbolEditorDialog::SymbolEditorDialog(const core::SymbolLibrary *library,
                                       const QString &defaultSaveDir,
                                       bool showScrollBars,
                                       QWidget *parent)
    : QDialog(parent), m_library(library), m_defaultSaveDir(defaultSaveDir) {
    setWindowTitle(tr("Symbol Editor — Qucs-SE"));
    resize(1120, 740);

    auto *root = new QVBoxLayout(this);
    root->setSpacing(8);

    // Top action bar
    auto *actionBar = new QHBoxLayout();
    auto *newBtn = new QPushButton(tr("New"), this);
    connect(newBtn, &QPushButton::clicked, this, &SymbolEditorDialog::newBlankSymbol);
    auto *openBtn = new QPushButton(tr("Open .sym.json..."), this);
    connect(openBtn, &QPushButton::clicked, this, &SymbolEditorDialog::openSymbolFile);
    auto *cloneBtn = new QPushButton(tr("Clone Existing..."), this);
    cloneBtn->setEnabled(m_library != nullptr);
    connect(cloneBtn, &QPushButton::clicked, this, &SymbolEditorDialog::cloneFromLibrary);
    auto *ctikzBtn = new QPushButton(tr("Import from CircuiTikZ..."), this);
    ctikzBtn->setToolTip(tr("Compile a CircuiTikZ bipole, node, or TikZ snippet using pdflatex + dvisvgm"));
    connect(ctikzBtn, &QPushButton::clicked, this, &SymbolEditorDialog::importFromCircuitikz);

    auto *saveUserBtn = new QPushButton(tr("Save to User Library"), this);
    connect(saveUserBtn, &QPushButton::clicked, this, &SymbolEditorDialog::saveToUserLibrary);
    auto *saveAsBtn = new QPushButton(tr("Save As..."), this);
    connect(saveAsBtn, &QPushButton::clicked, this, &SymbolEditorDialog::saveSymbolAs);

    actionBar->addWidget(newBtn);
    actionBar->addWidget(openBtn);
    actionBar->addWidget(cloneBtn);
    actionBar->addWidget(ctikzBtn);
    actionBar->addStretch(1);
    actionBar->addWidget(saveUserBtn);
    actionBar->addWidget(saveAsBtn);
    root->addLayout(actionBar);

    auto *splitter = new QSplitter(Qt::Horizontal, this);

    // Left side: drawing controls + canvas + status
    auto *leftPanel = new QWidget(splitter);
    auto *leftLayout = new QVBoxLayout(leftPanel);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(6);

    auto *drawBar = new QHBoxLayout();
    drawBar->addWidget(new QLabel(tr("Tool:"), leftPanel));
    m_toolCombo = new QComboBox(leftPanel);
    m_toolCombo->addItem(tr("Select / Move"), static_cast<int>(SymbolDrawTool::Select));
    m_toolCombo->addItem(tr("Line"), static_cast<int>(SymbolDrawTool::Line));
    m_toolCombo->addItem(tr("Rect"), static_cast<int>(SymbolDrawTool::Rect));
    m_toolCombo->addItem(tr("Ellipse"), static_cast<int>(SymbolDrawTool::Ellipse));
    m_toolCombo->addItem(tr("Arc (180°)"), static_cast<int>(SymbolDrawTool::Arc));
    m_toolCombo->addItem(tr("Polyline (R-Click finish)"), static_cast<int>(SymbolDrawTool::Polyline));
    m_toolCombo->addItem(tr("Text"), static_cast<int>(SymbolDrawTool::Text));
    m_toolCombo->addItem(tr("Pin (20u grid)"), static_cast<int>(SymbolDrawTool::Pin));
    drawBar->addWidget(m_toolCombo);

    drawBar->addWidget(new QLabel(tr("Role:"), leftPanel));
    m_roleCombo = new QComboBox(leftPanel);
    m_roleCombo->addItems({QStringLiteral("component"), QStringLiteral("accent"), QStringLiteral("pin")});
    drawBar->addWidget(m_roleCombo);

    m_closedCheck = new QCheckBox(tr("Closed"), leftPanel);
    m_filledCheck = new QCheckBox(tr("Filled"), leftPanel);
    drawBar->addWidget(m_closedCheck);
    drawBar->addWidget(m_filledCheck);

    drawBar->addWidget(new QLabel(tr("Width:"), leftPanel));
    m_strokeSpin = new QDoubleSpinBox(leftPanel);
    m_strokeSpin->setRange(0.0, 6.0);
    m_strokeSpin->setSingleStep(0.4);
    m_strokeSpin->setSpecialValueText(tr("Auto"));
    drawBar->addWidget(m_strokeSpin);

    drawBar->addWidget(new QLabel(tr("Snap:"), leftPanel));
    m_snapCombo = new QComboBox(leftPanel);
    m_snapCombo->addItem(tr("5"), 5);
    m_snapCombo->addItem(tr("10"), 10);
    m_snapCombo->addItem(tr("20"), 20);
    m_snapCombo->setCurrentIndex(1);
    drawBar->addWidget(m_snapCombo);

    auto *undoBtn = new QPushButton(tr("Undo"), leftPanel);
    auto *delBtn = new QPushButton(tr("Delete"), leftPanel);
    drawBar->addWidget(undoBtn);
    drawBar->addWidget(delBtn);
    leftLayout->addLayout(drawBar);

    m_canvas = new SymbolEditorCanvas(leftPanel);
    leftLayout->addWidget(m_canvas, 1);

    m_canvasStatusLabel = new QLabel(tr("Grid: 20 units (pins snap to 20u)."), leftPanel);
    leftLayout->addWidget(m_canvasStatusLabel);

    connect(m_toolCombo, &QComboBox::currentIndexChanged, this, [this]() {
        m_canvas->setTool(static_cast<SymbolDrawTool>(m_toolCombo->currentData().toInt()));
    });
    connect(m_roleCombo, &QComboBox::currentTextChanged, m_canvas, &SymbolEditorCanvas::setActiveRole);
    connect(m_closedCheck, &QCheckBox::toggled, m_canvas, &SymbolEditorCanvas::setActiveClosed);
    connect(m_filledCheck, &QCheckBox::toggled, m_canvas, &SymbolEditorCanvas::setActiveFilled);
    connect(m_strokeSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), m_canvas,
            &SymbolEditorCanvas::setActiveStrokeWidth);
    connect(m_snapCombo, &QComboBox::currentIndexChanged, this, [this]() {
        m_canvas->setSnapStep(m_snapCombo->currentData().toInt());
    });
    connect(undoBtn, &QPushButton::clicked, m_canvas, &SymbolEditorCanvas::undo);
    connect(delBtn, &QPushButton::clicked, m_canvas, &SymbolEditorCanvas::deleteSelected);
    connect(m_canvas, &SymbolEditorCanvas::statusMessage, m_canvasStatusLabel, &QLabel::setText);
    connect(m_canvas, &SymbolEditorCanvas::symbolGeometryChanged, this,
            &SymbolEditorDialog::refreshListsAndPreviews);

    // Right side: scrollable metadata & theme preview
    auto *scroll = new QScrollArea(splitter);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    const Qt::ScrollBarPolicy sbPolicy =
        showScrollBars ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff;
    scroll->setVerticalScrollBarPolicy(sbPolicy);
    scroll->setHorizontalScrollBarPolicy(sbPolicy);
    ScrollFadeOverlay::attach(scroll);

    auto *rightContainer = new QWidget(scroll);
    auto *rightLayout = new QVBoxLayout(rightContainer);
    rightLayout->setSpacing(10);

    // Light / Dark theme preview
    auto *prevGroup = new QGroupBox(tr("Theme Preview (Light / Dark)"), rightContainer);
    auto *prevRow = new QHBoxLayout(prevGroup);
    m_lightPreviewLabel = new QLabel(prevGroup);
    m_lightPreviewLabel->setFixedSize(145, 92);
    m_lightPreviewLabel->setFrameShape(QFrame::StyledPanel);
    m_lightPreviewLabel->setAlignment(Qt::AlignCenter);
    m_darkPreviewLabel = new QLabel(prevGroup);
    m_darkPreviewLabel->setFixedSize(145, 92);
    m_darkPreviewLabel->setFrameShape(QFrame::StyledPanel);
    m_darkPreviewLabel->setAlignment(Qt::AlignCenter);
    prevRow->addWidget(m_lightPreviewLabel);
    prevRow->addWidget(m_darkPreviewLabel);
    rightLayout->addWidget(prevGroup);

    // Identity group
    auto *idGroup = new QGroupBox(tr("Identity"), rightContainer);
    auto *idForm = new QFormLayout(idGroup);
    m_idEdit = new QLineEdit(idGroup);
    m_nameEdit = new QLineEdit(idGroup);
    m_categoryCombo = new QComboBox(idGroup);
    m_categoryCombo->setEditable(true);
    m_categoryCombo->addItems({QStringLiteral("Custom"), QStringLiteral("Passives"),
                               QStringLiteral("Sources"), QStringLiteral("Semiconductors"),
                               QStringLiteral("Amplifiers"), QStringLiteral("Digital"),
                               QStringLiteral("Connections")});
    m_styleCombo = new QComboBox(idGroup);
    m_styleCombo->setEditable(true);
    m_styleCombo->addItems({QStringLiteral("american"), QStringLiteral("european"), QStringLiteral("custom")});
    m_isGroundCheck = new QCheckBox(tr("Ground Reference (node 0)"), idGroup);
    m_isPowerRailCheck = new QCheckBox(tr("Global Power Rail / Port"), idGroup);
    m_defaultNetEdit = new QLineEdit(idGroup);
    m_defaultNetEdit->setPlaceholderText(tr("e.g. VCC, VDD, PORT"));

    idForm->addRow(tr("ID:"), m_idEdit);
    idForm->addRow(tr("Name:"), m_nameEdit);
    idForm->addRow(tr("Category:"), m_categoryCombo);
    idForm->addRow(tr("Style:"), m_styleCombo);
    idForm->addRow(QString(), m_isGroundCheck);
    idForm->addRow(QString(), m_isPowerRailCheck);
    idForm->addRow(tr("Default Net:"), m_defaultNetEdit);
    rightLayout->addWidget(idGroup);

    // SPICE group
    auto *spiceGroup = new QGroupBox(tr("SPICE Mapping"), rightContainer);
    auto *spiceLayout = new QVBoxLayout(spiceGroup);
    auto *spiceForm = new QFormLayout();
    m_spicePrefixEdit = new QLineEdit(spiceGroup);
    m_spiceTemplateEdit = new QLineEdit(spiceGroup);
    m_spiceTemplateEdit->setPlaceholderText(tr("{designator} {pin:1} {pin:2} {value}"));
    spiceForm->addRow(tr("Prefix:"), m_spicePrefixEdit);
    spiceForm->addRow(tr("Template:"), m_spiceTemplateEdit);
    spiceLayout->addLayout(spiceForm);

    spiceLayout->addWidget(new QLabel(tr("Default Parameters:"), spiceGroup));
    m_paramsTable = new QTableWidget(0, 2, spiceGroup);
    m_paramsTable->setHorizontalHeaderLabels({tr("Param"), tr("Default")});
    m_paramsTable->horizontalHeader()->setStretchLastSection(true);
    m_paramsTable->verticalHeader()->setVisible(false);
    m_paramsTable->setMaximumHeight(110);
    spiceLayout->addWidget(m_paramsTable);

    auto *pBtnRow = new QHBoxLayout();
    auto *addParamBtn = new QPushButton(tr("+ Param"), spiceGroup);
    auto *remParamBtn = new QPushButton(tr("- Param"), spiceGroup);
    connect(addParamBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_paramsTable->rowCount();
        m_paramsTable->insertRow(r);
        m_paramsTable->setItem(r, 0, new QTableWidgetItem(QStringLiteral("value")));
        m_paramsTable->setItem(r, 1, new QTableWidgetItem(QStringLiteral("1k")));
        syncMetadataToSymbol();
    });
    connect(remParamBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_paramsTable->currentRow();
        if (r >= 0) {
            m_paramsTable->removeRow(r);
            syncMetadataToSymbol();
        }
    });
    pBtnRow->addWidget(addParamBtn);
    pBtnRow->addWidget(remParamBtn);
    pBtnRow->addStretch(1);
    spiceLayout->addLayout(pBtnRow);

    spiceLayout->addWidget(new QLabel(tr("Default .model / .subckt / .include blocks:"), spiceGroup));
    m_defaultModelsEdit = new QPlainTextEdit(spiceGroup);
    m_defaultModelsEdit->setMaximumHeight(90);
    spiceLayout->addWidget(m_defaultModelsEdit);
    rightLayout->addWidget(spiceGroup);

    // CircuiTikZ / Lcapy group
    auto *ctGroup = new QGroupBox(tr("CircuiTikZ && Lcapy"), rightContainer);
    auto *ctForm = new QFormLayout(ctGroup);
    m_ctikzElementEdit = new QLineEdit(ctGroup);
    m_lcapyPrefixEdit = new QLineEdit(ctGroup);
    ctForm->addRow(tr("CircuiTikZ Element:"), m_ctikzElementEdit);
    ctForm->addRow(tr("Lcapy Prefix:"), m_lcapyPrefixEdit);
    rightLayout->addWidget(ctGroup);

    // Pins & Primitives lists
    auto *listsGroup = new QGroupBox(tr("Pins && Primitives"), rightContainer);
    auto *listsLayout = new QHBoxLayout(listsGroup);
    m_pinsList = new QListWidget(listsGroup);
    m_pinsList->setMaximumHeight(110);
    m_primsList = new QListWidget(listsGroup);
    m_primsList->setMaximumHeight(110);
    connect(m_pinsList, &QListWidget::currentRowChanged, m_canvas, &SymbolEditorCanvas::selectPin);
    connect(m_primsList, &QListWidget::currentRowChanged, m_canvas,
            &SymbolEditorCanvas::selectPrimitive);
    listsLayout->addWidget(m_pinsList);
    listsLayout->addWidget(m_primsList);
    rightLayout->addWidget(listsGroup);

    rightLayout->addStretch(1);
    scroll->setWidget(rightContainer);

    splitter->addWidget(leftPanel);
    splitter->addWidget(scroll);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    root->addWidget(splitter, 1);

    auto *bottomButtons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(bottomButtons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(bottomButtons);

    // Wire metadata edits
    for (QLineEdit *le : {m_idEdit, m_nameEdit, m_defaultNetEdit, m_spicePrefixEdit,
                          m_spiceTemplateEdit, m_ctikzElementEdit, m_lcapyPrefixEdit}) {
        connect(le, &QLineEdit::editingFinished, this, &SymbolEditorDialog::syncMetadataToSymbol);
    }
    connect(m_categoryCombo, &QComboBox::currentTextChanged, this,
            &SymbolEditorDialog::syncMetadataToSymbol);
    connect(m_styleCombo, &QComboBox::currentTextChanged, this,
            &SymbolEditorDialog::syncMetadataToSymbol);
    connect(m_isGroundCheck, &QCheckBox::toggled, this, &SymbolEditorDialog::syncMetadataToSymbol);
    connect(m_isPowerRailCheck, &QCheckBox::toggled, this, &SymbolEditorDialog::syncMetadataToSymbol);
    connect(m_paramsTable, &QTableWidget::cellChanged, this,
            &SymbolEditorDialog::syncMetadataToSymbol);

    newBlankSymbol();
}

void SymbolEditorDialog::loadSymbol(const core::SymbolDefinition &sym) {
    m_currentFilePath = sym.sourceFilePath;
    m_canvas->setSymbol(sym);
    syncSymbolToMetadata();
    refreshListsAndPreviews();
}

void SymbolEditorDialog::newBlankSymbol() {
    core::SymbolDefinition sym;
    sym.id = QStringLiteral("custom:new_part");
    sym.name = QStringLiteral("New Custom Symbol");
    sym.category = QStringLiteral("Custom");
    sym.style = QStringLiteral("custom");
    sym.spice.prefix = QStringLiteral("X");
    sym.spice.lineTemplate = QStringLiteral("{designator} {pin:1} {pin:2} {value}");
    sym.spice.defaultParams.insert(QStringLiteral("value"), QStringLiteral("MY_PART"));
    sym.circuitikz.element = QStringLiteral("generic");
    sym.circuitikz.lcapyPrefix = QStringLiteral("X");
    sym.pins = {
        {QStringLiteral("1"), QPointF(-40, 0), QStringLiteral("left")},
        {QStringLiteral("2"), QPointF(40, 0), QStringLiteral("right")},
    };
    sym.primitives = {
        {core::PrimitiveType::Line, QStringLiteral("component"), QPointF(-40, 0), QPointF(-20, 0), {}, {}, false, false, 0.0, 0.0, 0.0, {}, 10.0},
        {core::PrimitiveType::Rect, QStringLiteral("component"), {}, {}, QRectF(-20, -14, 40, 28), {}, false, false, 0.0, 0.0, 0.0, {}, 10.0},
        {core::PrimitiveType::Line, QStringLiteral("component"), QPointF(20, 0), QPointF(40, 0), {}, {}, false, false, 0.0, 0.0, 0.0, {}, 10.0},
    };
    m_currentFilePath.clear();
    m_canvas->setSymbol(sym);
    syncSymbolToMetadata();
    refreshListsAndPreviews();
}

void SymbolEditorDialog::openSymbolFile() {
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Open Symbol File"), m_defaultSaveDir,
        tr("Qucs-SE Symbol (*.sym.json);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }
    QString err;
    auto sym = core::SymbolDefinition::loadFromFile(path, &err);
    if (!sym.has_value()) {
        QMessageBox::warning(this, tr("Open Symbol Failed"), err);
        return;
    }
    loadSymbol(*sym);
}

void SymbolEditorDialog::cloneFromLibrary() {
    if (!m_library) {
        return;
    }
    const auto all = m_library->allSymbols();
    QStringList items;
    for (const auto &s : all) {
        items << QStringLiteral("%1 — %2 [%3]").arg(s.category, s.name, s.id);
    }
    bool ok = false;
    const QString chosen = QInputDialog::getItem(
        this, tr("Clone Existing Symbol"), tr("Choose a symbol to copy into the editor:"), items, 0,
        false, &ok);
    if (!ok) {
        return;
    }
    const int idx = items.indexOf(chosen);
    if (idx < 0 || idx >= all.size()) {
        return;
    }
    core::SymbolDefinition copy = all.at(idx);
    copy.id = QStringLiteral("custom:%1_copy").arg(copy.id.section(QLatin1Char(':'), -1));
    copy.name += tr(" (Custom)");
    copy.category = QStringLiteral("Custom");
    copy.sourceFilePath.clear();
    loadSymbol(copy);
}

QString SymbolEditorDialog::findExtractorScript() const {
    QStringList candidates;
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty()) {
        candidates << QDir(appDir).filePath(QStringLiteral("../share/qucs-se/tools/circuitikz_extract.py"));
        candidates << QDir(appDir).filePath(QStringLiteral("tools/circuitikz_extract.py"));
    }
#ifdef QUCSSE_SOURCE_TOOLS_DIR
    candidates << QDir(QStringLiteral(QUCSSE_SOURCE_TOOLS_DIR))
                      .filePath(QStringLiteral("circuitikz_extract.py"));
#endif
    candidates << QDir::current().filePath(QStringLiteral("tools/circuitikz_extract.py"));

    for (const QString &p : candidates) {
        if (QFileInfo::exists(p)) {
            return QFileInfo(p).absoluteFilePath();
        }
    }
    return {};
}

void SymbolEditorDialog::importFromCircuitikz() {
    const QString scriptPath = findExtractorScript();
    if (scriptPath.isEmpty()) {
        QMessageBox::warning(
            this, tr("Extractor Not Found"),
            tr("Could not locate tools/circuitikz_extract.py."));
        return;
    }
    const QString python = qucsse::integrations::PythonBridge::detectBestPythonExecutable();
    if (python.isEmpty()) {
        QMessageBox::warning(this, tr("Python 3 Not Found"),
                             tr("python3 is required to run the CircuiTikZ extractor."));
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Import from CircuiTikZ"));
    dlg.resize(460, 260);
    auto *lay = new QVBoxLayout(&dlg);
    auto *form = new QFormLayout();

    auto *modeCombo = new QComboBox(&dlg);
    modeCombo->addItem(tr("Bipole (e.g. D, zD, leD, pR, vR, L, C)"), QStringLiteral("--bipole"));
    modeCombo->addItem(tr("Node Shape (e.g. npn, pnp, nmos, op amp, american and port)"), QStringLiteral("--node"));
    modeCombo->addItem(tr("Raw TikZ Snippet (inside circuitikz env)"), QStringLiteral("--snippet"));
    form->addRow(tr("Mode:"), modeCombo);

    auto *exprEdit = new QLineEdit(QStringLiteral("pR"), &dlg);
    exprEdit->setPlaceholderText(tr("CircuiTikZ element or snippet"));
    form->addRow(tr("Element / Snippet:"), exprEdit);

    auto *optsEdit = new QLineEdit(QStringLiteral("american"), &dlg);
    form->addRow(tr("Package Options:"), optsEdit);

    auto *spanSpin = new QDoubleSpinBox(&dlg);
    spanSpin->setRange(40.0, 160.0);
    spanSpin->setSingleStep(20.0);
    spanSpin->setValue(80.0);
    form->addRow(tr("Target Size (units):"), spanSpin);

    lay->addLayout(form);
    auto *note = new QLabel(
        tr("Requires local TeX Live (latex/pdflatex + dvisvgm + circuitikz.sty). "
           "Imported vectors are editable and require zero LaTeX at runtime."),
        &dlg);
    note->setWordWrap(true);
    lay->addWidget(note);

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(bb);

    if (dlg.exec() != QDialog::Accepted) {
        return;
    }
    const QString expr = exprEdit->text().trimmed();
    if (expr.isEmpty()) {
        return;
    }

    QStringList args;
    args << scriptPath << modeCombo->currentData().toString() << expr
         << QStringLiteral("--ctikz-options") << optsEdit->text().trimmed()
         << QStringLiteral("--span") << QString::number(spanSpin->value(), 'f', 1)
         << QStringLiteral("--id") << QStringLiteral("custom:%1").arg(expr.simplified().replace(QLatin1Char(' '), QLatin1Char('_')))
         << QStringLiteral("--name") << QStringLiteral("CircuiTikZ %1").arg(expr);

    QProcess proc;
    proc.start(python, args);
    if (!proc.waitForFinished(30000) || proc.exitCode() != 0) {
        const QString errText = QString::fromUtf8(proc.readAllStandardError() + proc.readAllStandardOutput());
        QMessageBox::warning(this, tr("CircuiTikZ Import Failed"),
                             tr("Extractor failed:\n%1").arg(errText.left(1200)));
        return;
    }

    const QByteArray jsonBytes = proc.readAllStandardOutput();
    QJsonParseError pe{};
    const QJsonDocument jdoc = QJsonDocument::fromJson(jsonBytes, &pe);
    if (pe.error != QJsonParseError::NoError || !jdoc.isObject()) {
        QMessageBox::warning(this, tr("CircuiTikZ Import Failed"),
                             tr("Invalid JSON from extractor: %1").arg(pe.errorString()));
        return;
    }

    QString err;
    auto sym = core::SymbolDefinition::fromJson(jdoc.object(), &err);
    if (!sym.has_value()) {
        QMessageBox::warning(this, tr("CircuiTikZ Import Failed"), err);
        return;
    }
    loadSymbol(*sym);
}

void SymbolEditorDialog::syncSymbolToMetadata() {
    m_syncing = true;
    const auto &sym = m_canvas->symbol();
    m_idEdit->setText(sym.id);
    m_nameEdit->setText(sym.name);
    m_categoryCombo->setCurrentText(sym.category);
    m_styleCombo->setCurrentText(sym.style);
    m_isGroundCheck->setChecked(sym.isGround);
    m_isPowerRailCheck->setChecked(sym.isPowerRail);
    m_defaultNetEdit->setText(sym.defaultNetName);
    m_spicePrefixEdit->setText(sym.spice.prefix);
    m_spiceTemplateEdit->setText(sym.spice.lineTemplate);

    m_paramsTable->blockSignals(true);
    m_paramsTable->setRowCount(0);
    for (auto it = sym.spice.defaultParams.cbegin(); it != sym.spice.defaultParams.cend(); ++it) {
        const int r = m_paramsTable->rowCount();
        m_paramsTable->insertRow(r);
        m_paramsTable->setItem(r, 0, new QTableWidgetItem(it.key()));
        m_paramsTable->setItem(r, 1, new QTableWidgetItem(it.value()));
    }
    m_paramsTable->blockSignals(false);

    m_defaultModelsEdit->setPlainText(sym.spice.defaultModels.join(QStringLiteral("\n\n")));
    m_ctikzElementEdit->setText(sym.circuitikz.element);
    m_lcapyPrefixEdit->setText(sym.circuitikz.lcapyPrefix);
    m_syncing = false;
}

void SymbolEditorDialog::syncMetadataToSymbol() {
    if (m_syncing) {
        return;
    }
    auto &sym = m_canvas->mutableSymbol();
    sym.id = m_idEdit->text().trimmed();
    sym.name = m_nameEdit->text().trimmed();
    sym.category = m_categoryCombo->currentText().trimmed();
    sym.style = m_styleCombo->currentText().trimmed();
    sym.isGround = m_isGroundCheck->isChecked();
    sym.isPowerRail = m_isPowerRailCheck->isChecked();
    sym.defaultNetName = m_defaultNetEdit->text().trimmed();
    sym.spice.prefix = m_spicePrefixEdit->text().trimmed();
    sym.spice.lineTemplate = m_spiceTemplateEdit->text().trimmed();

    sym.spice.defaultParams.clear();
    for (int r = 0; r < m_paramsTable->rowCount(); ++r) {
        const auto *kItem = m_paramsTable->item(r, 0);
        const auto *vItem = m_paramsTable->item(r, 1);
        if (kItem && !kItem->text().trimmed().isEmpty()) {
            sym.spice.defaultParams.insert(kItem->text().trimmed(),
                                           vItem ? vItem->text().trimmed() : QString());
        }
    }

    sym.spice.defaultModels.clear();
    const QString modelsText = m_defaultModelsEdit->toPlainText().trimmed();
    if (!modelsText.isEmpty()) {
        sym.spice.defaultModels << modelsText;
    }

    sym.circuitikz.element = m_ctikzElementEdit->text().trimmed();
    sym.circuitikz.lcapyPrefix = m_lcapyPrefixEdit->text().trimmed();
}

void SymbolEditorDialog::refreshListsAndPreviews() {
    const auto &sym = m_canvas->symbol();

    m_pinsList->blockSignals(true);
    m_pinsList->clear();
    for (const auto &pin : sym.pins) {
        m_pinsList->addItem(
            QStringLiteral("Pin %1 (%2, %3)").arg(pin.name).arg(pin.position.x(), 0, 'f', 0).arg(pin.position.y(), 0, 'f', 0));
    }
    m_pinsList->blockSignals(false);

    m_primsList->blockSignals(true);
    m_primsList->clear();
    for (int i = 0; i < sym.primitives.size(); ++i) {
        const auto &pr = sym.primitives.at(i);
        QString label;
        switch (pr.type) {
        case core::PrimitiveType::Line: label = QStringLiteral("Line"); break;
        case core::PrimitiveType::Rect: label = QStringLiteral("Rect"); break;
        case core::PrimitiveType::Ellipse: label = QStringLiteral("Ellipse"); break;
        case core::PrimitiveType::Polyline: label = QStringLiteral("Polyline (%1 pts)").arg(pr.points.size()); break;
        case core::PrimitiveType::Arc: label = QStringLiteral("Arc"); break;
        case core::PrimitiveType::Text: label = QStringLiteral("Text '%1'").arg(pr.text); break;
        }
        m_primsList->addItem(QStringLiteral("#%1 %2").arg(i + 1).arg(label));
    }
    m_primsList->blockSignals(false);

    m_lightPreviewLabel->setPixmap(renderThemePreview(sym, false, 140, 88));
    m_darkPreviewLabel->setPixmap(renderThemePreview(sym, true, 140, 88));
}

bool SymbolEditorDialog::writeSymbolToFile(const QString &filePath) {
    syncMetadataToSymbol();
    const auto &sym = m_canvas->symbol();
    if (sym.id.isEmpty() || sym.name.isEmpty()) {
        QMessageBox::warning(this, tr("Invalid Symbol"),
                             tr("Both Symbol ID and Display Name are required."));
        return false;
    }
    QString err;
    if (!sym.saveToFile(filePath, &err)) {
        QMessageBox::warning(this, tr("Save Symbol Failed"), err);
        return false;
    }
    m_currentFilePath = filePath;
    emit symbolSaved(filePath, sym.id);
    QMessageBox::information(this, tr("Symbol Saved"),
                             tr("Saved symbol '%1' to:\n%2").arg(sym.name, filePath));
    return true;
}

void SymbolEditorDialog::saveToUserLibrary() {
    syncMetadataToSymbol();
    QDir().mkpath(m_defaultSaveDir);
    const QString path =
        QDir(m_defaultSaveDir).filePath(sanitizeSymbolFileName(m_canvas->symbol().id));
    writeSymbolToFile(path);
}

void SymbolEditorDialog::saveSymbolAs() {
    syncMetadataToSymbol();
    QDir().mkpath(m_defaultSaveDir);
    const QString suggested = m_currentFilePath.isEmpty()
                                  ? QDir(m_defaultSaveDir).filePath(
                                        sanitizeSymbolFileName(m_canvas->symbol().id))
                                  : m_currentFilePath;
    QString path = QFileDialog::getSaveFileName(
        this, tr("Save Symbol As"), suggested,
        tr("Qucs-SE Symbol (*.sym.json);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }
    if (!path.endsWith(QStringLiteral(".sym.json"), Qt::CaseInsensitive)) {
        path += QStringLiteral(".sym.json");
    }
    writeSymbolToFile(path);
}

} // namespace qucsse::app
