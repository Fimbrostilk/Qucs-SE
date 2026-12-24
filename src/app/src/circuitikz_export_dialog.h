#pragma once

#include "qucsse/core/schematic_document.h"
#include "qucsse/integrations/python_bridge.h"

#include <QDialog>
#include <QJsonObject>
#include <QStringList>

class QCheckBox;
class QLabel;
class QPlainTextEdit;
class QScrollArea;

namespace qucsse::app {

class SvgPreviewCanvas;

class CircuitikzExportDialog : public QDialog {
    Q_OBJECT

public:
    CircuitikzExportDialog(integrations::PythonBridge *bridge,
                           const core::SchematicDocument &doc,
                           const QStringList &symbolSearchPaths,
                           bool showScrollBars,
                           QWidget *parent = nullptr);

signals:
    void openTextInEditorRequested(const QString &text, const QString &highlightingMode);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void requestExport();
    void renderSvgPreview();
    void exportToFile();
    void onBridgeResponse(quint64 requestId, const QJsonObject &result, const QString &error);

private:
    integrations::PythonBridge *m_bridge = nullptr;
    QJsonObject m_schematicJson;
    QStringList m_symbolPaths;
    quint64 m_pendingExportId = 0;
    quint64 m_pendingSvgId = 0;

    QCheckBox *m_standaloneCheck = nullptr;
    QCheckBox *m_symbolicLabelsCheck = nullptr;
    QPlainTextEdit *m_latexEdit = nullptr;
    QScrollArea *m_svgScroll = nullptr;
    SvgPreviewCanvas *m_svgView = nullptr;
    QLabel *m_statusLabel = nullptr;
};

} // namespace qucsse::app
