#pragma once

#include "qucsse/plotting/plot_model.h"

#include <QPalette>
#include <QSize>
#include <QString>

namespace qucsse::plotting {

class PlotExporter {
public:
    static bool exportPng(const QString &filePath,
                          const PlotFigureConfig &config,
                          const EvaluatedFigure &evaluated,
                          const QPalette &palette,
                          const QSize &size = QSize(1600, 1000),
                          bool forcePublicationLight = false,
                          QString *errorMessage = nullptr);

    static bool exportPdf(const QString &filePath,
                          const PlotFigureConfig &config,
                          const EvaluatedFigure &evaluated,
                          const QPalette &palette,
                          bool forcePublicationLight = false,
                          QString *errorMessage = nullptr);

    static bool exportSvg(const QString &filePath,
                          const PlotFigureConfig &config,
                          const EvaluatedFigure &evaluated,
                          const QPalette &palette,
                          const QSize &size = QSize(960, 600),
                          bool forcePublicationLight = false,
                          QString *errorMessage = nullptr);

    static bool exportCsv(const QString &filePath,
                          const PlotFigureConfig &config,
                          const EvaluatedFigure &evaluated,
                          QString *errorMessage = nullptr);
};

} // namespace qucsse::plotting
