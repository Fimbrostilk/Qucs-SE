#pragma once

#include "qucsse/simulation/simulation_dataset.h"

#include <QString>
#include <QWidget>

class QLabel;
class QPlainTextEdit;
class QTabWidget;
class QTreeWidget;

namespace qucsse::app {

class SimulationPanelWidget : public QWidget {
    Q_OBJECT

public:
    explicit SimulationPanelWidget(QWidget *parent = nullptr);

    void resetForNewRun();
    void appendLog(const QString &chunk);
    void showResult(const simulation::SimulationRunResult &result);

private:
    QLabel *m_statusBanner = nullptr;
    QTabWidget *m_tabs = nullptr;
    QPlainTextEdit *m_logView = nullptr;
    QTreeWidget *m_vectorsTree = nullptr;
};

} // namespace qucsse::app
