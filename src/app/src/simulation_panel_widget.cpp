#include "simulation_panel_widget.h"

#include "scroll_fade_overlay.h"

#include <QFileInfo>
#include <QFontDatabase>
#include <QHeaderView>
#include <QLabel>
#include <QPlainTextEdit>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace qucsse::app {

SimulationPanelWidget::SimulationPanelWidget(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(4);

    m_statusBanner = new QLabel(tr("Ready — Press F5 to run NGSpice."), this);
    m_statusBanner->setWordWrap(true);
    m_statusBanner->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
    m_statusBanner->setMinimumWidth(0);
    m_statusBanner->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_statusBanner);

    m_tabs = new QTabWidget(this);

    m_logView = new QPlainTextEdit(this);
    m_logView->setReadOnly(true);
    m_logView->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    ScrollFadeOverlay::attach(m_logView);
    m_tabs->addTab(m_logView, tr("NGSpice Log"));

    m_vectorsTree = new QTreeWidget(this);
    m_vectorsTree->setHeaderLabels(
        {tr("Plot / Vector"), tr("Type"), tr("Points"), tr("Min |val|"), tr("Max |val|")});
    m_vectorsTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    ScrollFadeOverlay::attach(m_vectorsTree);
    m_tabs->addTab(m_vectorsTree, tr("Parsed Vectors (.raw)"));

    layout->addWidget(m_tabs, 1);
}

void SimulationPanelWidget::resetForNewRun() {
    m_statusBanner->setText(tr("Running NGSpice..."));
    m_logView->clear();
    m_vectorsTree->clear();
    m_tabs->setCurrentWidget(m_logView);
}

void SimulationPanelWidget::appendLog(const QString &chunk) {
    m_logView->appendPlainText(chunk.trimmed());
}

void SimulationPanelWidget::showResult(const simulation::SimulationRunResult &result) {
    m_vectorsTree->clear();

    if (!result.success) {
        m_statusBanner->setText(tr("Simulation failed: %1").arg(result.errorMessage));
        return;
    }

    if (result.dataset.isEmpty()) {
        m_statusBanner->setText(result.errorMessage.isEmpty()
                                    ? tr("NGSpice completed (no plots produced).")
                                    : result.errorMessage);
        return;
    }

    int totalVectors = 0;
    for (const auto &plot : result.dataset.plots) {
        auto *plotItem = new QTreeWidgetItem(
            m_vectorsTree,
            {plot.plotName.isEmpty() ? plot.title : plot.plotName,
             plot.isComplex ? tr("complex") : tr("real"),
             plot.vectors.isEmpty() ? QStringLiteral("0")
                                    : QString::number(plot.vectors.first().pointCount()),
             QString(), QString()});
        QFont f = plotItem->font(0);
        f.setBold(true);
        plotItem->setFont(0, f);

        for (const auto &vec : plot.vectors) {
            ++totalVectors;
            new QTreeWidgetItem(plotItem, {vec.name, vec.type, QString::number(vec.pointCount()),
                                           QString::number(vec.minMagnitude(), 'g', 5),
                                           QString::number(vec.maxMagnitude(), 'g', 5)});
        }
        plotItem->setExpanded(true);
    }

    const QString shortFile = QFileInfo(result.rawFilePath).fileName();
    m_statusBanner->setText(tr("NGSpice succeeded — %1 plot(s), %2 vector(s) parsed (%3)")
                                .arg(result.dataset.plots.size())
                                .arg(totalVectors)
                                .arg(shortFile.isEmpty() ? result.rawFilePath : shortFile));
    m_statusBanner->setToolTip(result.rawFilePath);
    m_tabs->setCurrentWidget(m_vectorsTree);
}

} // namespace qucsse::app
