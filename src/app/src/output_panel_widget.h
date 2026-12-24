#pragma once

#include "qucsse/core/schematic_document.h"
#include "qucsse/simulation/simulation_dataset.h"

#include <QJsonObject>
#include <QString>
#include <QWidget>

class QLabel;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QTabWidget;
class QTreeWidget;

namespace qucsse::app {

class SvgPreviewCanvas;

class OutputPanelWidget : public QWidget {
    Q_OBJECT

public:
    explicit OutputPanelWidget(QWidget *parent = nullptr);

    void setActiveEngine(const QString &engineId, const QString &engineDisplayName);
    void setScrollBarsVisible(bool visible);

    // SPICE CLI engines (NGSpice, Xyce, SpiceOpus)
    void resetForNewSpiceRun(const QString &engineDisplayName);
    void appendSpiceLog(const QString &chunk);
    void showSpiceResult(const simulation::SimulationRunResult &result);

    // Lcapy symbolic engine
    void resetForNewLcapyRun();
    void showLcapyResult(const QJsonObject &result,
                         const QString &bridgeError,
                         const QString &docTitle);

signals:
    void embedSymbolicCardRequested(const qucsse::core::SymbolicCardInstance &card);
    void statusMessageRequested(const QString &message);

private:
    void populateDefaultLcapyVariables();

    QString m_activeEngineId = QStringLiteral("ngspice");
    QString m_activeEngineName = QStringLiteral("NGSpice");
    QString m_lastLcapyText;
    QString m_lastLcapyLatex;
    QString m_lastLcapySvg;
    QString m_lastLcapyTitle;

    QLabel *m_statusBanner = nullptr;
    QStackedWidget *m_stack = nullptr;

    // Page 0: SPICE CLI output (Log + Parsed Vectors)
    QTabWidget *m_spiceTabs = nullptr;
    QPlainTextEdit *m_spiceLogView = nullptr;
    QTreeWidget *m_spiceVectorsTree = nullptr;

    // Page 1: Lcapy Symbolic output (Results + Python Variables)
    QTabWidget *m_lcapyTabs = nullptr;
    QScrollArea *m_lcapySvgScroll = nullptr;
    SvgPreviewCanvas *m_lcapySvgView = nullptr;
    QPlainTextEdit *m_lcapyOutputView = nullptr;
    QPushButton *m_embedSymbolicBtn = nullptr;
    QTreeWidget *m_lcapyVarsTree = nullptr;
};

} // namespace qucsse::app
