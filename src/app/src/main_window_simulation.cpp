#include "main_window.h"

#include "circuitikz_export_dialog.h"
#include "component_palette_widget.h"
#include "output_panel_widget.h"
#include "property_inspector_widget.h"
#include "tool_dock_widget.h"

#include "qucsse/core/netlist_generator.h"
#include "qucsse/core/schematic_serializer.h"
#include "qucsse/integrations/python_bridge.h"
#include "qucsse/integrations/text_editor_host.h"
#include "qucsse/simulation/simulation_engine.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QMessageBox>
#include <QStandardPaths>
#include <QStatusBar>
#include <QUndoCommand>

namespace qucsse::app {

namespace {

class SetSimulationEngineCommand final : public QUndoCommand {
public:
    SetSimulationEngineCommand(schematic::SchematicCanvas *canvas,
                               QString oldEngine,
                               QString newEngine,
                               std::function<void(const QString &)> onApplied)
        : QUndoCommand(QObject::tr("Change Simulation Engine")),
          m_canvas(canvas),
          m_oldEngine(std::move(oldEngine)),
          m_newEngine(std::move(newEngine)),
          m_onApplied(std::move(onApplied)) {}

    void undo() override { apply(m_oldEngine); }
    void redo() override { apply(m_newEngine); }

private:
    void apply(const QString &eng) {
        if (!m_canvas) {
            return;
        }
        m_canvas->mutableDocument().setSimulationEngine(eng);
        m_canvas->notifyDocumentMutated();
        if (m_onApplied) {
            m_onApplied(eng);
        }
    }

    QPointer<schematic::SchematicCanvas> m_canvas;
    QString m_oldEngine;
    QString m_newEngine;
    std::function<void(const QString &)> m_onApplied;
};

} // namespace

QString MainWindow::activeSimulationEngine() const {
    if (m_canvas) {
        return m_canvas->document().simulationEngine();
    }
    return QStringLiteral("ngspice");
}

void MainWindow::onSimulationEngineSelected(const QString &engineId) {
    const QString key =
        engineId.trimmed().isEmpty() ? QStringLiteral("ngspice") : engineId.trimmed().toLower();
    if (m_canvas && m_canvas->document().simulationEngine() != key) {
        const QString prev = m_canvas->document().simulationEngine();
        m_canvas->undoStack()->push(new SetSimulationEngineCommand(
            m_canvas, prev, key, [this](const QString &applied) { applyActiveEngineUi(applied); }));
    } else {
        applyActiveEngineUi(key);
    }
    const auto spec = simulation::SimulationEngineRegistry::findEngine(key);
    statusBar()->showMessage(tr("Simulation engine switched to %1.").arg(spec.displayName), 3000);
}

void MainWindow::applyActiveEngineUi(const QString &engineId) {
    const auto spec = simulation::SimulationEngineRegistry::findEngine(engineId);
    if (m_engineCombo) {
        const int idx = m_engineCombo->findData(spec.id);
        if (idx >= 0 && m_engineCombo->currentIndex() != idx) {
            m_engineCombo->blockSignals(true);
            m_engineCombo->setCurrentIndex(idx);
            m_engineCombo->blockSignals(false);
        }
    }
    if (m_paletteWidget) {
        m_paletteWidget->setActiveEngine(spec.id);
    }
    if (m_inspectorWidget) {
        m_inspectorWidget->setActiveEngine(spec.id);
    }
    if (m_outputPanel) {
        m_outputPanel->setActiveEngine(spec.id, spec.displayName);
    }
    if (m_runSimAction) {
        m_runSimAction->setText(tr("&Run %1").arg(spec.displayName));
    }
    if (m_exportLatexAction) {
        const bool isLcapy = (spec.id == QStringLiteral("lcapy"));
        m_exportLatexAction->setEnabled(isLcapy);
        m_exportLatexAction->setToolTip(
            isLcapy
                ? tr("Export the active schematic to LaTeX / CircuiTikZ with SVG preview")
                : tr("LaTeX / CircuiTikZ export is currently enabled when using Lcapy (Symbolic)"));
    }
    updateEngineStatusBadge();
    syncNetlistToEditor(true);
}

void MainWindow::updateEngineStatusBadge() {
    if (!m_engineStatusLabel) {
        return;
    }
    const QString engId = activeSimulationEngine();
    const auto spec = simulation::SimulationEngineRegistry::findEngine(engId);
    if (spec.kind == simulation::EngineKind::PythonSymbolic) {
        const auto info = m_pythonBridge ? m_pythonBridge->environmentInfo()
                                         : integrations::PythonEnvironmentInfo{};
        if (info.available && info.hasPackage(QStringLiteral("lcapy"))) {
            m_engineStatusLabel->setText(
                tr("Lcapy %1").arg(info.packages.value(QStringLiteral("lcapy"))));
        } else if (info.available) {
            m_engineStatusLabel->setText(tr("Lcapy: missing (Python %1)").arg(info.pythonVersion));
        } else {
            m_engineStatusLabel->setText(tr("Lcapy: checking..."));
        }
        return;
    }

    const simulation::SimulatorInfo cli = m_ngspiceRunner->detectEngine(spec.id);
    const QString txt = cli.available
                            ? (cli.version.isEmpty() ? cli.displayName : cli.version)
                            : tr("%1: not found").arg(spec.displayName);
    m_engineStatusLabel->setText(txt);
}

void MainWindow::openCircuitikzExportDialog() {
    if (!m_canvas || activeSimulationEngine() != QStringLiteral("lcapy")) {
        return;
    }
    CircuitikzExportDialog dialog(m_pythonBridge, m_canvas->document(), activeSymbolSearchPaths(),
                                  m_showScrollBars, this);
    connect(&dialog, &CircuitikzExportDialog::openTextInEditorRequested, this,
            [this](const QString &text, const QString &mode) {
                m_liveSyncCheck->setChecked(false);
                m_textEditor->setText(text);
                m_textEditor->setHighlightingMode(mode);
                m_editorDock->showPanel();
                statusBar()->showMessage(
                    tr("Opened CircuiTikZ LaTeX in editor (Live Sync paused)."), 3500);
            });
    dialog.exec();
}

void MainWindow::syncNetlistToEditor(bool force) {
    if (!m_canvas || (!force && (!m_liveSyncCheck || !m_liveSyncCheck->isChecked()))) {
        return;
    }

    const QString engId = activeSimulationEngine();
    if (engId == QStringLiteral("lcapy")) {
        if (!m_pythonBridge) {
            return;
        }
        QJsonObject params;
        params.insert(QStringLiteral("schematic"),
                      core::SchematicSerializer::toJsonObject(m_canvas->document()));
        QJsonArray symPaths;
        for (const QString &p : activeSymbolSearchPaths()) {
            symPaths.append(p);
        }
        params.insert(QStringLiteral("symbol_paths"), symPaths);
        m_pendingLcapySyncId =
            m_pythonBridge->sendRequest(QStringLiteral("export_lcapy_script"), params);
        return;
    }

    const core::NetlistResult net = core::NetlistGenerator::generate(
        m_canvas->document(), m_symbolLibrary, core::NetlistGenerator::dialectForEngine(engId));
    QString text = net.netlist;
    if (!net.warnings.isEmpty()) {
        QString header;
        for (const QString &w : net.warnings) {
            header += QStringLiteral("* WARNING: %1\n").arg(w);
        }
        text = header + QLatin1Char('\n') + text;
    }
    m_textEditor->setText(text);
    m_textEditor->setHighlightingMode(QStringLiteral("SPICE"));
}

void MainWindow::runActiveSimulation() {
    const QString engId = activeSimulationEngine();
    if (engId == QStringLiteral("lcapy")) {
        if (m_liveSyncCheck->isChecked()) {
            m_runLcapyAfterSync = true;
            syncNetlistToEditor(true);
        } else {
            executeLcapyScriptFromEditor();
        }
        return;
    }

    if (m_liveSyncCheck->isChecked()) {
        syncNetlistToEditor(true);
    }
    const QString netlistText = m_textEditor->text();
    if (netlistText.trimmed().isEmpty()) {
        QMessageBox::information(this, tr("Empty Netlist"), tr("The netlist editor is empty."));
        return;
    }

    QString workDir;
    const QString schPath = m_canvas ? m_canvas->document().filePath() : QString();
    if (!schPath.isEmpty()) {
        workDir = QFileInfo(schPath).absolutePath();
    }

    m_ngspiceRunner->runNetlistForEngine(engId, netlistText, workDir);
}

void MainWindow::executeLcapyScriptFromEditor() {
    if (!m_pythonBridge) {
        return;
    }
    const QString scriptText = m_textEditor->text();
    if (scriptText.trimmed().isEmpty()) {
        QMessageBox::information(this, tr("Empty Lcapy Script"),
                                 tr("The Lcapy script editor is empty."));
        return;
    }

    m_runSimAction->setEnabled(false);
    m_stopSimAction->setEnabled(true);
    m_outputPanel->resetForNewLcapyRun();
    if (m_autoShowSimOutputOnRun) {
        m_outputDock->showPanel();
    }
    statusBar()->showMessage(tr("Running Lcapy symbolic script..."));

    QJsonObject params;
    params.insert(QStringLiteral("script"), scriptText);
    m_pendingLcapyRunCanvas = m_canvas;
    if (m_canvas) {
        params.insert(QStringLiteral("schematic"),
                      core::SchematicSerializer::toJsonObject(m_canvas->document()));
        QJsonArray targets;
        for (const auto &card : m_canvas->document().symbolicCards()) {
            if (!card.isLiveDisplay() || card.isRawDisplay()) {
                continue;
            }
            QJsonObject tObj;
            tObj.insert(QStringLiteral("id"), card.id);
            if (card.analysisType == QStringLiteral("live_show")) {
                tObj.insert(QStringLiteral("mode"), QStringLiteral("show"));
                tObj.insert(QStringLiteral("target"), card.targetFilter);
            } else if (card.analysisType == QStringLiteral("live_draw")) {
                tObj.insert(QStringLiteral("mode"), QStringLiteral("draw"));
                tObj.insert(QStringLiteral("target"), card.targetFilter);
            } else if (card.analysisType == QStringLiteral("live_vars")) {
                tObj.insert(QStringLiteral("mode"), QStringLiteral("variables"));
                tObj.insert(QStringLiteral("variables"), card.variablesText);
            }
            targets.append(tObj);
        }
        if (!targets.isEmpty()) {
            params.insert(QStringLiteral("display_targets"), targets);
        }
    }
    QJsonArray symPaths;
    for (const QString &p : activeSymbolSearchPaths()) {
        symPaths.append(p);
    }
    params.insert(QStringLiteral("symbol_paths"), symPaths);
    params.insert(QStringLiteral("render_svg"), true);
    params.insert(QStringLiteral("fg_hex"), palette().color(QPalette::Text).name(QColor::HexRgb));
    m_pendingLcapyRunId = m_pythonBridge->sendRequest(QStringLiteral("run_lcapy_script"), params);
}

void MainWindow::stopActiveSimulation() {
    if (activeSimulationEngine() == QStringLiteral("lcapy")) {
        if (m_pythonBridge) {
            m_pythonBridge->restart();
        }
        m_pendingLcapyRunId = 0;
        m_runLcapyAfterSync = false;
        m_runSimAction->setEnabled(true);
        m_stopSimAction->setEnabled(false);
        statusBar()->showMessage(tr("Lcapy execution aborted (Python worker restarted)."), 3500);
        return;
    }
    m_ngspiceRunner->stop();
}

bool MainWindow::isTexCompilerAvailable() const {
    if (m_pythonBridge) {
        const auto env = m_pythonBridge->environmentInfo();
        if (env.available) {
            return env.hasLatex && env.hasDvisvgm;
        }
    }
    auto findTool = [this](const QString &name) -> bool {
        if (!m_latexBinDir.trimmed().isEmpty()) {
            const QDir dir(m_latexBinDir.trimmed());
            for (const QString &cand : {name, name + QStringLiteral(".exe")}) {
                if (QFileInfo::exists(dir.filePath(cand))) {
                    return true;
                }
            }
        }
        return !QStandardPaths::findExecutable(name).isEmpty();
    };
    return (findTool(QStringLiteral("latex")) || findTool(QStringLiteral("pdflatex"))) &&
           findTool(QStringLiteral("dvisvgm"));
}

void MainWindow::renderSymbolicCardSvg(const core::SymbolicCardInstance &card) {
    if (!m_pythonBridge) {
        return;
    }
    if (!isTexCompilerAvailable()) {
        if (m_canvas) {
            m_canvas->setSymbolicCardLiveOutput(
                card.id, card.summaryText, card.latex, card.cachedSvg,
                tr("TeX (latex/dvisvgm) not detected — configure path in Preferences → Simulators."));
        }
        return;
    }
    const QString fgHex = palette().color(QPalette::Text).name(QColor::HexRgb);
    if (card.isTexBlock()) {
        if (card.texCode.trimmed().isEmpty()) {
            return;
        }
        QJsonObject params;
        params.insert(QStringLiteral("tex"), card.texCode);
        params.insert(QStringLiteral("mode"), QStringLiteral("auto"));
        params.insert(QStringLiteral("fg_hex"), fgHex);
        if (card.texAdvancedMode && !card.texPreamble.trimmed().isEmpty()) {
            params.insert(QStringLiteral("preamble"), card.texPreamble);
        }
        const quint64 reqId = m_pythonBridge->sendRequest(QStringLiteral("render_svg"), params);
        m_pendingCardSvgIds.insert(reqId, card.id);
        return;
    }
    if (card.latex.trimmed().isEmpty()) {
        return;
    }
    QJsonObject params;
    params.insert(QStringLiteral("tex"), card.latex);
    const bool isDiagram = (card.analysisType == QStringLiteral("diagram") ||
                            card.analysisType == QStringLiteral("live_draw"));
    params.insert(QStringLiteral("is_math"), !isDiagram);
    params.insert(QStringLiteral("fg_hex"), fgHex);
    const quint64 reqId = m_pythonBridge->sendRequest(QStringLiteral("render_svg"), params);
    m_pendingCardSvgIds.insert(reqId, card.id);
}

void MainWindow::rehydrateSymbolicCardSvgs(schematic::SchematicCanvas *canvas) {
    if (!m_pythonBridge || !canvas) {
        return;
    }
    // Precompiled SVGs embedded in .qse.json display offline without ever recompiling.
    // Only rehydrate cards that have NO cached SVG (e.g. older files) when TeX is available.
    if (!isTexCompilerAvailable()) {
        return;
    }
    for (const auto &card : canvas->document().symbolicCards()) {
        if (!card.cachedSvg.trimmed().isEmpty()) {
            continue;
        }
        if (card.isTexBlock() ? !card.texCode.trimmed().isEmpty()
                              : !card.latex.trimmed().isEmpty()) {
            renderSymbolicCardSvg(card);
        }
    }
}

void MainWindow::onPythonBridgeResponse(quint64 requestId,
                                        const QJsonObject &result,
                                        const QString &error) {
    if (requestId == m_pendingLcapySyncId && requestId != 0) {
        m_pendingLcapySyncId = 0;
        const bool runNext = m_runLcapyAfterSync;
        m_runLcapyAfterSync = false;

        if (!error.isEmpty()) {
            m_textEditor->setText(tr("# Error generating Lcapy script:\n# %1\n").arg(error));
            m_textEditor->setHighlightingMode(QStringLiteral("Python"));
            return;
        }
        if (activeSimulationEngine() == QStringLiteral("lcapy")) {
            m_textEditor->setText(result.value(QStringLiteral("script")).toString());
            m_textEditor->setHighlightingMode(QStringLiteral("Python"));
            if (runNext) {
                executeLcapyScriptFromEditor();
            }
        }
        return;
    }

    if (requestId == m_pendingLcapyRunId && requestId != 0) {
        m_pendingLcapyRunId = 0;
        m_runSimAction->setEnabled(true);
        m_stopSimAction->setEnabled(false);
        auto *targetCanvas =
            m_pendingLcapyRunCanvas ? m_pendingLcapyRunCanvas.data() : m_canvas.data();
        m_pendingLcapyRunCanvas.clear();

        const QString title =
            targetCanvas ? targetCanvas->document().title() : QStringLiteral("Lcapy Result");
        m_outputPanel->showLcapyResult(result, error, title);

        if (targetCanvas) {
            const QJsonArray updates = result.value(QStringLiteral("display_updates")).toArray();
            for (const QJsonValue &uv : updates) {
                const QJsonObject uo = uv.toObject();
                const QString cardId = uo.value(QStringLiteral("id")).toString();
                if (cardId.isEmpty()) {
                    continue;
                }
                targetCanvas->setSymbolicCardLiveOutput(
                    cardId, uo.value(QStringLiteral("summary_text")).toString(),
                    uo.value(QStringLiteral("latex")).toString(),
                    uo.value(QStringLiteral("svg")).toString(),
                    uo.value(QStringLiteral("error")).toString());
            }

            QString rawOut = result.value(QStringLiteral("stdout")).toString();
            const QString errOut = !error.isEmpty() ? error
                                                    : result.value(QStringLiteral("error")).toString();
            if (!errOut.trimmed().isEmpty()) {
                if (!rawOut.isEmpty() && !rawOut.endsWith(QLatin1Char('\n'))) {
                    rawOut += QLatin1Char('\n');
                }
                rawOut += errOut;
            }
            if (!rawOut.isEmpty()) {
                targetCanvas->setRawSimulationOutput(rawOut);
            }
        }

        const bool ok = error.isEmpty() && result.value(QStringLiteral("ok")).toBool(false);
        statusBar()->showMessage(ok ? tr("Lcapy symbolic evaluation finished.")
                                    : tr("Lcapy evaluation failed."),
                                 4000);
        return;
    }

    if (m_pendingCardSvgIds.contains(requestId)) {
        const QString cardId = m_pendingCardSvgIds.take(requestId);
        const bool ok = error.isEmpty() && result.value(QStringLiteral("ok")).toBool(false);
        const QString svg = ok ? result.value(QStringLiteral("svg")).toString() : QString();
        const QString errMsg =
            !error.isEmpty() ? error : result.value(QStringLiteral("error")).toString();
        for (auto *c : allCanvases()) {
            if (const auto *card = c->document().findSymbolicCard(cardId)) {
                if (ok && !svg.isEmpty()) {
                    c->setSymbolicCardCachedSvg(cardId, svg);
                } else {
                    c->setSymbolicCardLiveOutput(cardId, card->summaryText, card->latex, QString(),
                                                 errMsg);
                }
                break;
            }
        }
    }
}

void MainWindow::checkSimulators() {
    QStringList lines;
    for (const auto &spec : simulation::SimulationEngineRegistry::allEngines()) {
        if (spec.kind == simulation::EngineKind::PythonSymbolic) {
            const auto info = m_pythonBridge ? m_pythonBridge->environmentInfo()
                                             : integrations::PythonEnvironmentInfo{};
            lines << QStringLiteral("• %1: %2").arg(spec.displayName, info.summaryString());
        } else {
            const auto cli = m_ngspiceRunner->detectEngine(spec.id);
            lines << QStringLiteral("• %1: %2")
                         .arg(spec.displayName,
                              cli.available ? cli.executablePath : tr("Not found in PATH"));
        }
    }
    QMessageBox::information(this, tr("Simulation Engines Status"), lines.join(QLatin1Char('\n')));
}

} // namespace qucsse::app
