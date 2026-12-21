#include "qucsse/plotting/plot_workspace.h"

#include <QLabel>
#include <QVBoxLayout>

namespace qucsse::plotting {

PlotWorkspace::PlotWorkspace(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 12, 12, 12);

    auto *label = new QLabel(
        tr("Plot Workspace (Phase 2)\n"
           "Customizable engineering waveforms, Bode plots, cursors, and math expressions will appear here."),
        this);
    label->setAlignment(Qt::AlignCenter);
    label->setWordWrap(true);
    label->setEnabled(false);

    layout->addWidget(label, 1);
}

} // namespace qucsse::plotting
