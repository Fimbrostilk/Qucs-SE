#pragma once

#include "qucsse/core/symbol_definition.h"
#include "qucsse/core/symbol_library.h"

#include <QDialog>
#include <QList>
#include <QString>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;

namespace qucsse::app {

enum class SymbolDrawTool {
    Select,
    Line,
    Rect,
    Ellipse,
    Arc,
    Polyline,
    Text,
    Pin,
};

class SymbolEditorCanvas : public QWidget {
    Q_OBJECT

public:
    explicit SymbolEditorCanvas(QWidget *parent = nullptr);

    void setSymbol(const core::SymbolDefinition &sym);
    const core::SymbolDefinition &symbol() const { return m_symbol; }
    core::SymbolDefinition &mutableSymbol() { return m_symbol; }

    void setTool(SymbolDrawTool tool);
    SymbolDrawTool tool() const { return m_tool; }

    void setSnapStep(int step) { m_snapStep = step; update(); }
    void setActiveRole(const QString &role) { m_activeRole = role; }
    void setActiveFilled(bool filled) { m_activeFilled = filled; }
    void setActiveClosed(bool closed) { m_activeClosed = closed; }
    void setActiveStrokeWidth(double w) { m_activeStrokeWidth = w; }

    void deleteSelected();
    void undo();
    void clearGeometry();

    int selectedPrimitiveIndex() const { return m_selectedPrim; }
    int selectedPinIndex() const { return m_selectedPin; }
    void selectPrimitive(int index);
    void selectPin(int index);

signals:
    void symbolGeometryChanged();
    void selectionChanged();
    void statusMessage(const QString &msg);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    QPointF screenToWorld(const QPointF &pt) const;
    QPointF worldToScreen(const QPointF &pt) const;
    QPointF snapWorld(const QPointF &pt, int step) const;
    void pushUndoSnapshot();
    void finishPolyline();
    int hitTestPin(const QPointF &worldPt) const;
    int hitTestPrimitive(const QPointF &worldPt) const;

    core::SymbolDefinition m_symbol;
    QList<core::SymbolDefinition> m_undoHistory;
    SymbolDrawTool m_tool = SymbolDrawTool::Select;

    double m_scale = 3.2;
    QPointF m_panOffset{0.0, 0.0};
    int m_snapStep = 10;
    QString m_activeRole = QStringLiteral("component");
    bool m_activeFilled = false;
    bool m_activeClosed = false;
    double m_activeStrokeWidth = 0.0;

    bool m_drawing = false;
    bool m_panning = false;
    bool m_draggingSelection = false;
    QPoint m_lastPanScreen;
    QPointF m_dragStartWorld;
    QPointF m_dragCurrentWorld;
    QPointF m_lastMoveWorld;
    QList<QPointF> m_polyPoints;

    int m_selectedPrim = -1;
    int m_selectedPin = -1;
};

class SymbolEditorDialog : public QDialog {
    Q_OBJECT

public:
    SymbolEditorDialog(const core::SymbolLibrary *library,
                       const QString &defaultSaveDir,
                       bool showScrollBars,
                       QWidget *parent = nullptr);

    void loadSymbol(const core::SymbolDefinition &sym);

signals:
    void symbolSaved(const QString &filePath, const QString &symbolId);

private slots:
    void newBlankSymbol();
    void openSymbolFile();
    void cloneFromLibrary();
    void importFromCircuitikz();
    void saveToUserLibrary();
    void saveSymbolAs();
    void syncMetadataToSymbol();
    void refreshListsAndPreviews();

private:
    void syncSymbolToMetadata();
    bool writeSymbolToFile(const QString &filePath);
    QString findExtractorScript() const;

    const core::SymbolLibrary *m_library = nullptr;
    QString m_defaultSaveDir;
    QString m_currentFilePath;
    bool m_syncing = false;

    SymbolEditorCanvas *m_canvas = nullptr;
    QComboBox *m_toolCombo = nullptr;
    QComboBox *m_roleCombo = nullptr;
    QCheckBox *m_filledCheck = nullptr;
    QCheckBox *m_closedCheck = nullptr;
    QDoubleSpinBox *m_strokeSpin = nullptr;
    QComboBox *m_snapCombo = nullptr;
    QLabel *m_canvasStatusLabel = nullptr;

    // Metadata controls
    QLineEdit *m_idEdit = nullptr;
    QLineEdit *m_nameEdit = nullptr;
    QComboBox *m_categoryCombo = nullptr;
    QComboBox *m_styleCombo = nullptr;
    QCheckBox *m_isGroundCheck = nullptr;
    QCheckBox *m_isPowerRailCheck = nullptr;
    QLineEdit *m_defaultNetEdit = nullptr;
    QLineEdit *m_spicePrefixEdit = nullptr;
    QLineEdit *m_spiceTemplateEdit = nullptr;
    QTableWidget *m_paramsTable = nullptr;
    QPlainTextEdit *m_defaultModelsEdit = nullptr;
    QLineEdit *m_ctikzElementEdit = nullptr;
    QLineEdit *m_lcapyPrefixEdit = nullptr;
    QListWidget *m_pinsList = nullptr;
    QListWidget *m_primsList = nullptr;
    QLabel *m_lightPreviewLabel = nullptr;
    QLabel *m_darkPreviewLabel = nullptr;
};

} // namespace qucsse::app
